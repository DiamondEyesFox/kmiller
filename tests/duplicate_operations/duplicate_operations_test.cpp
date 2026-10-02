#include "PaneFileOperationCoordinator.h"

#include <KJob>
#include <QPointer>
#include <QTest>
#include <QTimer>
#include <memory>

using Coordinator = PaneFileOperationCoordinator;

// Jobs remain alive after result to prove connection/state cleanup does not
// depend on KJob auto-deletion. Nothing in this harness touches the filesystem.
class AsyncJob final : public KJob {
public:
    AsyncJob(int outcome, QObject *parent) : KJob(parent), m_outcome(outcome) {
        setAutoDelete(false);
        setCapabilities(KJob::Killable);
    }
    void start() override {
        QTimer::singleShot(0, this, [this] {
            if (m_outcome == KJob::KilledJobError) {
                kill(KJob::EmitResult);
            } else {
                setError(m_outcome);
                if (m_outcome) {
                    setErrorText(QStringLiteral("failure-%1").arg(m_outcome));
                }
                emitResult();
            }
        });
    }
protected:
    bool doKill() override { return true; }
private:
    int m_outcome;
};

static QList<QPair<QUrl, QUrl>> operations(int count) {
    QList<QPair<QUrl, QUrl>> result;
    for (int i = 0; i < count; ++i) {
        result.append({QUrl(QStringLiteral("file:///unused/source-%1").arg(i)),
                       QUrl(QStringLiteral("file:///unused/copy-%1").arg(i))});
    }
    return result;
}

class DuplicateOperationsTest : public QObject {
    Q_OBJECT
private slots:
    void outcomes_data() {
        QTest::addColumn<QList<int>>("errors");
        QTest::addColumn<int>("attempted");
        QTest::addColumn<int>("failures");
        QTest::addColumn<QString>("firstError");
        QTest::newRow("success") << QList<int>{0, 0, 0} << 3 << 0 << QString();
        QTest::newRow("ordinary-errors-continue") << QList<int>{101, 0, 102}
            << 3 << 2 << QStringLiteral("failure-101");
        QTest::newRow("all-errors") << QList<int>{101, 102, 103}
            << 3 << 3 << QStringLiteral("failure-101");
        // Cancellation text is supplied by KJob; checked against the actual job.
        QTest::newRow("cancel-first") << QList<int>{KJob::KilledJobError, 0, 0}
            << 1 << 1 << QString();
        QTest::newRow("cancel-middle") << QList<int>{0, KJob::KilledJobError, 0}
            << 2 << 1 << QString();
        QTest::newRow("error-then-cancel") << QList<int>{101, KJob::KilledJobError, 0}
            << 2 << 2 << QStringLiteral("failure-101");
    }
    void outcomes() {
        QFETCH(QList<int>, errors);
        QFETCH(int, attempted);
        QFETCH(int, failures);
        QFETCH(QString, firstError);
        QObject context;
        QObject jobOwner;
        const auto ops = operations(errors.size());
        QList<QPair<QUrl, QUrl>> launched;
        QList<AsyncJob *> jobs;
        int callbacks = 0;
        Coordinator::DuplicateResult result;
        auto token = std::make_shared<int>(1);
        std::weak_ptr<int> lifetime = token;
        Coordinator::runDuplicateOperations(&context, ops,
            [&, token](const auto &value) { ++callbacks; result = value; },
            [&, token](const QUrl &src, const QUrl &dst, QObject *owner) -> KJob * {
                Q_ASSERT(owner == &context);
                const int i = launched.size();
                launched.append({src, dst});
                auto *job = new AsyncJob(errors.at(i), &jobOwner);
                jobs.append(job);
                job->start();
                return job;
            });
        token.reset();
        QCOMPARE(launched.size(), 1); // no eager launch of the rest
        QCOMPARE(callbacks, 0); // fake jobs really are asynchronous
        QVERIFY(!lifetime.expired());
        QTRY_COMPARE(callbacks, 1);
        QCOMPARE(result.total, attempted);
        QCOMPARE(result.failures, failures);
        QCOMPARE(result.total - result.failures, attempted - failures);
        QCOMPARE(launched, ops.mid(0, attempted));
        if (firstError.isEmpty() && failures) {
            firstError = jobs.last()->errorString();
            if (firstError.isEmpty()) {
                firstError = QStringLiteral("Duplicate operation canceled.");
            }
        }
        QCOMPARE(result.firstError, firstError);
        QTRY_VERIFY(lifetime.expired()); // no recursive continuation ownership leak
        QTest::qWait(10);
        QCOMPARE(callbacks, 1);
        QCOMPARE(launched.size(), attempted); // cancellation must not launch later jobs
        QCOMPARE(jobOwner.children().size(), attempted); // jobs still exist
    }
    void destroyedContext() {
        auto context = std::make_unique<QObject>();
        QObject jobOwner;
        int launched = 0;
        int callbacks = 0;
        int jobResults = 0;
        auto token = std::make_shared<int>(1);
        std::weak_ptr<int> lifetime = token;
        Coordinator::runDuplicateOperations(context.get(), operations(3),
            [&, token](const auto &) { ++callbacks; },
            [&, token](const QUrl &, const QUrl &, QObject *) -> KJob * {
                ++launched;
                auto *job = new AsyncJob(0, &jobOwner);
                connect(job, &KJob::result, &jobOwner, [&](KJob *) { ++jobResults; });
                job->start();
                return job;
            });
        token.reset();
        QVERIFY(!lifetime.expired());
        context.reset();
        QVERIFY(lifetime.expired());
        QTRY_COMPARE(jobResults, 1); // result emitted after receiver destruction
        QTest::qWait(10);
        QCOMPARE(callbacks, 0);
        QCOMPARE(launched, 1);
    }
    void emptyList() {
        QObject context;
        int callbacks = 0;
        int launched = 0;
        Coordinator::runDuplicateOperations(&context, {}, [&](const auto &result) {
            ++callbacks;
            QCOMPARE(result.total, 0);
            QCOMPARE(result.failures, 0);
            QVERIFY(result.firstError.isEmpty());
        }, [&](const QUrl &, const QUrl &, QObject *) -> KJob * { ++launched; return nullptr; });
        QCOMPARE(callbacks, 1);
        QCOMPARE(launched, 0);
        // Existing three-argument production call remains source-compatible.
        Coordinator::runDuplicateOperations(&context, {}, [&](const auto &) { ++callbacks; });
        QCOMPARE(callbacks, 2);
    }
    void nullContext() {
        int callbacks = 0;
        int launched = 0;
        Coordinator::runDuplicateOperations(nullptr, operations(3),
            [&](const auto &) { ++callbacks; },
            [&](const QUrl &, const QUrl &, QObject *) -> KJob * { ++launched; return nullptr; });
        QCOMPARE(callbacks, 0);
        QCOMPARE(launched, 0);
    }
    void failedFactory() {
        QObject context;
        int launched = 0;
        int callbacks = 0;
        Coordinator::runDuplicateOperations(&context, operations(3), [&](const auto &result) {
            ++callbacks;
            QCOMPARE(result.total, 3);
            QCOMPARE(result.failures, 3);
            QVERIFY(!result.firstError.isEmpty());
        }, [&](const QUrl &, const QUrl &, QObject *) -> KJob * { ++launched; return nullptr; });
        QCOMPARE(callbacks, 1);
        QCOMPARE(launched, 3);
    }
    void emptyCallback() {
        QObject context;
        int results = 0;
        auto token = std::make_shared<int>(1);
        std::weak_ptr<int> lifetime = token;
        Coordinator::runDuplicateOperations(&context, operations(2), {},
            [&, token](const QUrl &, const QUrl &, QObject *owner) -> KJob * {
                auto *job = new AsyncJob(0, owner);
                connect(job, &KJob::result, &context, [&](KJob *) { ++results; });
                job->start();
                return job;
            });
        token.reset();
        QTRY_COMPARE(results, 2);
        QTRY_VERIFY(lifetime.expired());
    }
};

QTEST_GUILESS_MAIN(DuplicateOperationsTest)
#include "duplicate_operations_test.moc"
