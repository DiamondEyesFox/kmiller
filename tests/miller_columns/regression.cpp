#include "MillerView.h"
#include "FileOpsService.h"
#include "LocalFilePolicy.h"
#include "SymlinkItemDelegate.h"

#include <QApplication>
#include <QDir>
#include <QDragEnterEvent>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QElapsedTimer>
#include <QFile>
#include <QFileSystemModel>
#include <QImage>
#include <QKeyEvent>
#include <QListView>
#include <QMimeData>
#include <QPainter>
#include <QPointer>
#include <QStyleOptionViewItem>
#include <QTemporaryDir>
#include <QThread>
#include <QUrl>

#include <cstdio>
#include <functional>

namespace {

bool waitUntil(const std::function<bool()> &ready, int timeoutMs = 5000) {
    QElapsedTimer timer;
    timer.start();
    do {
        QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
        if (ready()) return true;
        QThread::msleep(5);
    } while (timer.elapsed() < timeoutMs);
    return false;
}

int failures = 0;

void check(bool condition, const char *label) {
    fprintf(stderr, "%s miller-columns: %s\n", condition ? "PASS" : "FAIL", label);
    if (!condition) {
        ++failures;
    }
}

} // namespace

int main(int argc, char *argv[]) {
    if (!qEnvironmentVariableIsSet("KIO_ENABLE_WORKER_THREADS")) {
        qputenv("KIO_ENABLE_WORKER_THREADS", "0");
    }
    qputenv("KMILLER_DISABLE_JOB_UI", "1");

    QApplication app(argc, argv);

    QTemporaryDir tempDir;
    check(tempDir.isValid(), "temporary fixture created");
    if (!tempDir.isValid()) return 1;

    const QString base = tempDir.path();
    const QString dirA = base + QStringLiteral("/alpha");
    const QString dirB = dirA + QStringLiteral("/beta");
    const QString dirDest = base + QStringLiteral("/dest");
    const QString dirSub = dirDest + QStringLiteral("/sub");
    check(QDir().mkpath(dirB) && QDir().mkpath(dirSub), "nested directories created");

    const QString srcFile = base + QStringLiteral("/source.txt");
    const QString longFile = dirA + QStringLiteral("/a-very-long-filename-for-column-autofit-testing-1234567890.txt");
    const QString destFile = dirDest + QStringLiteral("/existing.txt");
    for (const QString &p : {srcFile, longFile, destFile}) {
        QFile f(p);
        check(f.open(QIODevice::WriteOnly) && f.write("hello\n") == 6, "fixture file written");
        f.close();
    }

    const QString symDir = base + QStringLiteral("/link-dest");
    check(QFile::link(dirDest, symDir), "symlink directory created");

    // 1. Pure drop-target resolution checks
    {
        QUrl dest;
        check(MillerView::resolveDropTarget({QUrl::fromLocalFile(srcFile)}, dirDest, QString(), false, false, &dest)
                  && dest == QUrl::fromLocalFile(dirDest),
              "move drop into column directory resolves cleanly");
        check(MillerView::resolveDropTarget({QUrl::fromLocalFile(srcFile)}, dirDest, dirSub, false, false, &dest)
                  && dest == QUrl::fromLocalFile(dirSub),
              "move drop onto hovered subdirectory targets subdirectory");
        check(MillerView::resolveDropTarget({QUrl::fromLocalFile(srcFile)}, dirDest, destFile, false, false, &dest)
                  && dest == QUrl::fromLocalFile(dirDest),
              "move drop onto regular file falls back to column directory");
        check(!MillerView::resolveDropTarget({QUrl::fromLocalFile(dirA)}, base, dirA, false, false, &dest),
              "drop folder onto itself rejected");
        check(!MillerView::resolveDropTarget({QUrl::fromLocalFile(dirA)}, dirB, QString(), false, false, &dest),
              "drop folder into its own descendant rejected");
        check(!MillerView::resolveDropTarget({QUrl::fromLocalFile(srcFile)}, base, QString(), false, false, &dest),
              "no-op move into same parent directory rejected");
        check(MillerView::resolveDropTarget({QUrl::fromLocalFile(srcFile)}, base, QString(), true, false, &dest)
                  && dest == QUrl::fromLocalFile(base),
              "copy drop into same parent directory allowed");
        check(!MillerView::resolveDropTarget({QUrl(QStringLiteral("http://example.com/file.txt"))}, dirDest, QString(), false, false, &dest),
              "unsupported non-filesystem drop source rejected");
        check(MillerView::resolveDropTarget({QUrl(QStringLiteral("sftp://example.com/file.txt"))}, dirDest, QString(), false, false, &dest)
                  && dest == QUrl::fromLocalFile(dirDest),
              "supported KIO remote drop source resolves to local Miller column");
        check(MillerView::resolveDropTarget({QUrl::fromLocalFile(srcFile)}, dirA, symDir, false, false, &dest)
                  && dest == QUrl::fromLocalFile(dirA),
              "symlink folder drop target ignored when followSymlinks=false");
        check(MillerView::resolveDropTarget({QUrl::fromLocalFile(srcFile)}, dirA, symDir, false, true, &dest)
                  && dest == QUrl::fromLocalFile(symDir),
              "symlink folder drop target used when followSymlinks=true");
    }

    // 2. Shared model, resize handles, auto-fit, Ctrl+A, drop signal, chevron delegate
    MillerView miller;
    miller.resize(1000, 500);
    miller.show();
    miller.setRootUrl(QUrl::fromLocalFile(dirB));

    QFileSystemModel *shared = miller.sharedModel();
    check(shared != nullptr, "shared QFileSystemModel created");
    check(miller.columnCount() >= 3, "nested column chain constructed");

    bool allShareModel = true;
    bool allHaveHandles = true;
    QListView *baseCol = nullptr;
    QListView *alphaCol = nullptr;
    QListView *betaCol = nullptr;
    for (int i = 0; i < miller.columnCount(); ++i) {
        QListView *col = miller.columnAt(i);
        if (!col || col->model() != shared) allShareModel = false;
        if (!miller.resizeHandleForColumn(col)) allHaveHandles = false;
        const QString colPath = QDir::cleanPath(col->property("millerPath").toString());
        if (colPath == QDir::cleanPath(base)) baseCol = col;
        if (colPath == QDir::cleanPath(dirA)) alphaCol = col;
        if (colPath == QDir::cleanPath(dirB)) betaCol = col;
    }
    check(allShareModel, "every Miller column shares one QFileSystemModel instance");
    check(allHaveHandles, "every Miller column has a paired resize handle");
    check(baseCol && alphaCol && betaCol, "fixture columns located");

    if (baseCol && alphaCol && betaCol) {
        check(waitUntil([&] {
            return shared->rowCount(alphaCol->rootIndex()) >= 2
                && shared->index(longFile).isValid()
                && shared->index(longFile).parent() == alphaCol->rootIndex();
        }), "shared model populated alpha column");

        // Per-column resize + clamping without affecting siblings
        const int baseWidthBefore = baseCol->width();
        miller.resizeColumn(alphaCol, 340);
        QCoreApplication::processEvents();
        check(alphaCol->width() == 340 && baseCol->width() == baseWidthBefore,
              "resizing one column leaves sibling width untouched");
        miller.resizeColumn(alphaCol, 40);
        check(alphaCol->minimumWidth() == 120, "column width clamps to minimum 120px");
        miller.resizeColumn(alphaCol, 2000);
        check(alphaCol->minimumWidth() == 800, "column width clamps to maximum 800px");

        // Double-click auto-fit expands for long filename
        miller.resizeColumn(alphaCol, 150);
        miller.autoFitColumn(alphaCol);
        check(alphaCol->minimumWidth() > 220 && alphaCol->minimumWidth() <= 520,
              "autoFitColumn expands to fit long filename within bounds");

        // Folder chevron delegate rendering smoke + sizeHint allowance
        QModelIndex dirIdx = shared->index(dirB);
        QModelIndex fileIdx = shared->index(longFile);
        check(dirIdx.isValid() && fileIdx.isValid(), "delegate test indexes valid");
        QStyleOptionViewItem opt;
        opt.rect = QRect(0, 0, 220, 24);
        opt.font = alphaCol->font();
        opt.fontMetrics = QFontMetrics(opt.font);
        opt.widget = alphaCol;
        QImage canvas(220, 24, QImage::Format_ARGB32_Premultiplied);
        canvas.fill(Qt::transparent);
        {
            QPainter p(&canvas);
            alphaCol->itemDelegate()->paint(&p, opt, dirIdx);
        }
        bool chevronPainted = false;
        for (int x = 204; x < 218 && !chevronPainted; ++x) {
            for (int y = 4; y < 20; ++y) {
                if (qAlpha(canvas.pixel(x, y)) > 0) {
                    chevronPainted = true;
                    break;
                }
            }
        }
        check(chevronPainted, "directory row paints right-edge disclosure chevron");

        // Ctrl+A selects all items in active column
        alphaCol->setFocus();
        QCoreApplication::processEvents();
        QKeyEvent selectAllKey(QEvent::KeyPress, Qt::Key_A, Qt::ControlModifier);
        QApplication::sendEvent(alphaCol, &selectAllKey);
        QCoreApplication::processEvents();
        check(miller.getSelectedUrls().size() == shared->rowCount(alphaCol->rootIndex()),
              "Ctrl+A selects every item in active Miller column");

        // Real DragEnter -> DragMove -> Drop sequence routes through filesDropped and never bypasses FileOpsService
        struct DropRecord {
            QList<QUrl> urls;
            QUrl destination;
            bool copy = false;
        };
        QVector<DropRecord> drops;
        QObject::connect(&miller, &MillerView::filesDropped, &miller,
                         [&drops](const QList<QUrl> &urls, const QUrl &destination, bool copy) {
            drops.push_back({urls, destination, copy});
        });
        const QPointF dropPos(5, alphaCol->viewport()->height() - 5);
        {
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(srcFile)});
            QDragEnterEvent enter(dropPos, Qt::MoveAction | Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(alphaCol->viewport(), &enter);
            QDragMoveEvent move(dropPos, Qt::MoveAction | Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(alphaCol->viewport(), &move);
            QDropEvent moveDrop(dropPos, Qt::MoveAction | Qt::CopyAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(alphaCol->viewport(), &moveDrop);
            check(enter.isAccepted() && move.isAccepted() && moveDrop.isAccepted() && drops.size() == 1,
                  "move drag-and-drop sequence emits filesDropped");
            if (drops.size() == 1) {
                const DropRecord rec = drops.takeFirst();
                check(rec.destination == QUrl::fromLocalFile(dirA) && !rec.copy,
                      "move drop carries exact column destination and copy=false");
            }
            check(QFileInfo::exists(srcFile), "raw QFileSystemModel did not bypass FileOpsService");
        }
        {
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(srcFile)});
            QDragEnterEvent enter(dropPos, Qt::MoveAction | Qt::CopyAction, &mime, Qt::LeftButton, Qt::ControlModifier);
            QApplication::sendEvent(alphaCol->viewport(), &enter);
            QDropEvent copyDrop(dropPos, Qt::MoveAction | Qt::CopyAction, &mime, Qt::LeftButton, Qt::ControlModifier);
            QApplication::sendEvent(alphaCol->viewport(), &copyDrop);
            check(enter.isAccepted() && copyDrop.isAccepted() && drops.size() == 1,
                  "Ctrl+drop sequence emits filesDropped");
            if (drops.size() == 1) {
                const DropRecord rec = drops.takeFirst();
                check(rec.destination == QUrl::fromLocalFile(dirA) && rec.copy,
                      "Ctrl+drop carries copy=true");
            }
        }
        {
            // Dropping alpha into its own descendant beta must be rejected at drag-enter.
            QMimeData mime;
            mime.setUrls({QUrl::fromLocalFile(dirA)});
            const QPointF betaPos(5, betaCol->viewport()->height() - 5);
            QDragEnterEvent enter(betaPos, Qt::MoveAction, &mime, Qt::LeftButton, Qt::NoModifier);
            QApplication::sendEvent(betaCol->viewport(), &enter);
            check(!enter.isAccepted() && drops.isEmpty(),
                  "self/descendant drag-enter rejected cleanly");
        }

        // Pruning releases column and paired resize handle cleanly
        QPointer<QListView> prunedCol(betaCol);
        QPointer<QWidget> prunedHandle(miller.resizeHandleForColumn(betaCol));
        miller.setRootUrl(QUrl::fromLocalFile(dirA));
        QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
        check(prunedCol.isNull() && prunedHandle.isNull(),
              "pruning downstream column releases both column and resize handle");

        // Hybrid fill-by-default: shallow path expands to fill wide viewport,
        // dragging pins only the resized column, and setColumnWidth resets to flexible.
        miller.setRootUrl(QUrl::fromLocalFile(QStringLiteral("/")));
        QCoreApplication::processEvents();
        QListView *rootCol = miller.columnAt(0);
        check(rootCol && miller.columnCount() == 1 && rootCol->width() > 500,
              "shallow column expands to fill wide viewport by default");
        miller.resizeColumn(rootCol, 280);
        QCoreApplication::processEvents();
        check(rootCol && rootCol->width() == 280 && rootCol->property("millerPinnedWidth").toBool(),
              "dragging divider pins column to chosen width");
        miller.setColumnWidth(210);
        QCoreApplication::processEvents();
        check(rootCol && rootCol->minimumWidth() == 210 && !rootCol->property("millerPinnedWidth").toBool()
              && rootCol->width() > 500,
              "changing preferred width restores flexible fill with new minimum");
    }

    return failures == 0 ? 0 : 1;
}
