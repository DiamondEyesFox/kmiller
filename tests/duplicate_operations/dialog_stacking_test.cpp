#include "FileOpsService.h"
#include <KIO/CopyJob>
#include <KIO/RenameDialog>
#include <KJobWidgets>
#include <QApplication>
#include <QEvent>
#include <QFile>
#include <QPointer>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QTest>
#include <QWindow>
#include <memory>

class ConflictShowProbe final : public QObject {
public:
    int showCount = 0;
    bool everyParentWasExposed = true;

protected:
    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::Show) {
            if (auto *dialog = qobject_cast<KIO::RenameDialog *>(watched)) {
                ++showCount;
                QWidget *parent = dialog->parentWidget();
                everyParentWasExposed = everyParentWasExposed
                    && parent && parent->windowHandle()
                    && parent->windowHandle()->isExposed();
            }
        }
        return false;
    }
};

class DialogStackingTest : public QObject {
    Q_OBJECT
private slots:
    void conflictParentAndCancel_data() {
        QTest::addColumn<bool>("cancelProgress");
        QTest::newRow("conflict-cancel") << false;
        QTest::newRow("progress-cancel") << true;
    }
    void conflictParentAndCancel() {
        QFETCH(bool, cancelProgress);
        QTemporaryDir fixture;
        QVERIFY(fixture.isValid());
        QWidget owner;
        owner.show();
        QTRY_VERIFY(owner.windowHandle()->isExposed());
        ConflictShowProbe showProbe;
        qApp->installEventFilter(&showProbe);
        struct Operation {
            QString src, dest;
            QPointer<KIO::CopyJob> job;
            QPointer<QWidget> progress;
            QPointer<KIO::RenameDialog> conflict;
            std::shared_ptr<QSignalSpy> parentChanges;
        };
        QList<Operation> ops;
        for (int i = 0; i < 2; ++i) {
            Operation op;
            op.src = fixture.filePath(QString("src%1.txt").arg(i));
            op.dest = fixture.filePath(QString("dest%1.txt").arg(i));
            QFile source(op.src), destination(op.dest);
            QVERIFY(source.open(QIODevice::WriteOnly));
            QCOMPARE(source.write("SOURCE"), 6);
            source.close();
            QVERIFY(destination.open(QIODevice::WriteOnly));
            QCOMPARE(destination.write("ORIGINAL"), 8);
            destination.close();
            op.job = FileOpsService::copyAs(QUrl::fromLocalFile(op.src),
                                          QUrl::fromLocalFile(op.dest), &owner);
            QVERIFY(op.job);
            op.progress = KJobWidgets::window(op.job);
            QVERIFY(op.progress);
            QVERIFY2(op.progress != &owner, "job must own the exact fallback progress window");
            QVERIFY(op.progress->inherits("KWidgetJobTrackerPrivate::ProgressWidget"));
            ops.append(op);
        }
        QVERIFY(ops[0].progress != ops[1].progress);
        for (auto &op : ops) {
            QTRY_VERIFY_WITH_TIMEOUT(op.progress->findChild<KIO::RenameDialog *>(), 5000);
            op.conflict = op.progress->findChild<KIO::RenameDialog *>();
            QTRY_VERIFY(op.conflict->isVisible());
            QCOMPARE(op.conflict->parentWidget(), op.progress.data());
            QCOMPARE(op.conflict->windowHandle()->transientParent(), op.progress->windowHandle());
            QCOMPARE(op.progress->windowHandle()->transientParent(), owner.windowHandle());
            QVERIFY(!op.conflict->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
            QVERIFY(!op.progress->windowFlags().testFlag(Qt::WindowStaysOnTopHint));
            op.parentChanges = std::make_shared<QSignalSpy>(op.conflict->windowHandle(), &QWindow::transientParentChanged);
        }
        QCOMPARE(showProbe.showCount, 2);
        QVERIFY2(showProbe.everyParentWasExposed,
                 "progress must be exposed before a conflict dialog's first show");
        QTest::qWait(700); // exceed KWidgetJobTracker's delayed show
        for (auto &op : ops) {
            QVERIFY(op.progress->isVisible());
            QCOMPARE(op.parentChanges->count(), 0); // parent is stable after first map
            QTest::qWait(30);
            QCOMPARE(op.parentChanges->count(), 0); // no reparent/focus loop
            QCOMPARE(op.conflict->windowHandle()->transientParent(), op.progress->windowHandle());
            QSignalSpy result(op.job, &KJob::result);
            if (cancelProgress) {
                // Invoke the real KDE progress widget's Cancel slot, no file shortcuts.
                QVERIFY(QMetaObject::invokeMethod(op.progress, "cancelClicked", Qt::DirectConnection));
            } else {
                op.conflict->reject();
            }
            QTRY_COMPARE_WITH_TIMEOUT(result.count(), 1, 5000);
            QTRY_VERIFY(!op.conflict || !op.conflict->isVisible());
            QTRY_VERIFY(!op.progress || !op.progress->isVisible());
            QFile source(op.src), destination(op.dest);
            QVERIFY(source.open(QIODevice::ReadOnly));
            QCOMPARE(source.readAll(), QByteArray("SOURCE"));
            QVERIFY(destination.open(QIODevice::ReadOnly));
            QCOMPARE(destination.readAll(), QByteArray("ORIGINAL"));
        }
    }
};

int main(int argc, char **argv) {
    qputenv("KIO_ENABLE_WORKER_THREADS", "0");
    qunsetenv("KMILLER_DISABLE_JOB_UI");
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    DialogStackingTest test;
    return QTest::qExec(&test, argc, argv);
}
#include "dialog_stacking_test.moc"
