#pragma once

#include <QList>
#include <QUrl>

#include <functional>

class KJob;
class QObject;
class QString;

class PaneFileOperationCoordinator {
public:
    enum class DeleteMode {
        Trash,
        Permanent
    };

    using RefreshCallback = std::function<void(const QUrl &)>;
    using StatusCallback = std::function<void(const QString &)>;
    struct DuplicateResult {
        // Attempted operations, including failures/cancellation; never queued items.
        int total = 0;
        int failures = 0;
        QString firstError;
    };
    using DuplicateFinishedCallback = std::function<void(const DuplicateResult &)>;
    using DuplicateJobFactory = std::function<KJob *(const QUrl &, const QUrl &, QObject *)>;

    static QList<QUrl> parentDirectoriesForUrls(const QList<QUrl> &urls);
    static QList<QPair<QUrl, QUrl>> duplicateOperationsForUrls(const QList<QUrl> &urls);
    static QString deleteConfirmationTitle(DeleteMode mode);
    static QString deleteConfirmationMessage(const QList<QUrl> &urls, DeleteMode mode);
    static QString deleteSuccessMessage(int itemCount, DeleteMode mode);

    static void watchRefreshAfterJob(
        QObject *context,
        KJob *job,
        RefreshCallback refreshCurrent,
        StatusCallback showStatus,
        const QString &successMessage = QString());

    static void watchMoveRefresh(
        QObject *context,
        KJob *job,
        const QUrl &destination,
        const QList<QUrl> &sourceParents,
        int itemCount,
        RefreshCallback refreshLocation,
        StatusCallback showStatus);

    static void watchCopyRefresh(
        QObject *context,
        KJob *job,
        const QUrl &destination,
        int itemCount,
        RefreshCallback refreshLocation,
        StatusCallback showStatus);

    // Factory returns an already scheduled job whose result is emitted asynchronously,
    // just like FileOpsService::copyAs. The context bounds callbacks and queued work.
    static void runDuplicateOperations(
        QObject *context,
        const QList<QPair<QUrl, QUrl>> &ops,
        DuplicateFinishedCallback finished,
        DuplicateJobFactory jobFactory = {});
};
