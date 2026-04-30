#include "PaneFileOperationCoordinator.h"
#include "FileOpsService.h"

#include <KIO/CopyJob>
#include <KJob>

#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QSet>
#include <QString>

#include <memory>

QList<QUrl> PaneFileOperationCoordinator::parentDirectoriesForUrls(const QList<QUrl> &urls) {
    QList<QUrl> parents;
    QSet<QString> seen;

    for (const QUrl &url : urls) {
        QUrl parentUrl;
        if (url.isLocalFile()) {
            const QString parentPath = QFileInfo(url.toLocalFile()).absolutePath();
            parentUrl = QUrl::fromLocalFile(parentPath);
        } else {
            parentUrl = url.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
        }

        const QString key = parentUrl.toString();
        if (parentUrl.isValid() && !seen.contains(key)) {
            seen.insert(key);
            parents.append(parentUrl);
        }
    }

    return parents;
}

QList<QPair<QUrl, QUrl>> PaneFileOperationCoordinator::duplicateOperationsForUrls(const QList<QUrl> &urls) {
    QList<QPair<QUrl, QUrl>> duplicateOps;
    duplicateOps.reserve(urls.size());

    for (const QUrl &url : urls) {
        if (!url.isLocalFile()) {
            continue;
        }

        const QString sourcePath = url.toLocalFile();
        const QFileInfo fi(sourcePath);
        const QString baseName = fi.completeBaseName();
        const QString extension = fi.suffix();

        QString duplicateName = extension.isEmpty()
            ? QString("%1 copy").arg(baseName)
            : QString("%1 copy.%2").arg(baseName, extension);
        QString duplicatePath = fi.absolutePath() + "/" + duplicateName;

        int counter = 1;
        while (QFile::exists(duplicatePath)) {
            counter++;
            duplicateName = extension.isEmpty()
                ? QString("%1 copy %2").arg(baseName).arg(counter)
                : QString("%1 copy %2.%3").arg(baseName).arg(counter).arg(extension);
            duplicatePath = fi.absolutePath() + "/" + duplicateName;
        }

        duplicateOps.append({QUrl::fromLocalFile(sourcePath), QUrl::fromLocalFile(duplicatePath)});
    }

    return duplicateOps;
}

QString PaneFileOperationCoordinator::deleteConfirmationTitle(DeleteMode mode) {
    return mode == DeleteMode::Permanent
        ? QStringLiteral("Confirm Permanent Delete")
        : QStringLiteral("Confirm Move to Trash");
}

QString PaneFileOperationCoordinator::deleteConfirmationMessage(const QList<QUrl> &urls, DeleteMode mode) {
    if (urls.isEmpty()) {
        return QString();
    }

    const bool permanent = mode == DeleteMode::Permanent;
    if (urls.size() == 1) {
        const QFileInfo fi(urls.first().toLocalFile());
        const QString name = fi.fileName().isEmpty() ? urls.first().toString() : fi.fileName();
        if (permanent) {
            return QString("Are you sure you want to PERMANENTLY delete \"%1\"?\n\nThis cannot be undone.").arg(name);
        }
        return QString("Are you sure you want to move \"%1\" to Trash?").arg(name);
    }

    if (permanent) {
        return QString("Are you sure you want to PERMANENTLY delete %1 items?\n\nThis cannot be undone.").arg(urls.size());
    }
    return QString("Are you sure you want to move %1 items to Trash?").arg(urls.size());
}

QString PaneFileOperationCoordinator::deleteSuccessMessage(int itemCount, DeleteMode mode) {
    return mode == DeleteMode::Permanent
        ? QString("Deleted %1 item(s).").arg(itemCount)
        : QString("Moved %1 item(s) to Trash.").arg(itemCount);
}

void PaneFileOperationCoordinator::watchRefreshAfterJob(
    QObject *context,
    KJob *job,
    RefreshCallback refreshCurrent,
    StatusCallback showStatus,
    const QString &successMessage) {
    if (!context || !job) {
        return;
    }

    QObject::connect(job, &KJob::result, context, [refreshCurrent, showStatus, successMessage](KJob *finishedJob) {
        if (refreshCurrent) {
            refreshCurrent(QUrl());
        }
        if (finishedJob->error()) {
            if (showStatus) {
                showStatus(finishedJob->errorString());
            }
        } else if (!successMessage.isEmpty() && showStatus) {
            showStatus(successMessage);
        }
    });
}

void PaneFileOperationCoordinator::watchMoveRefresh(
    QObject *context,
    KJob *job,
    const QUrl &destination,
    const QList<QUrl> &sourceParents,
    int itemCount,
    RefreshCallback refreshLocation,
    StatusCallback showStatus) {
    if (!context || !job) {
        return;
    }

    QObject::connect(job, &KJob::result, context, [destination, sourceParents, itemCount, refreshLocation, showStatus](KJob *finishedJob) {
        if (refreshLocation) {
            refreshLocation(destination);
            for (const QUrl &sourceParent : sourceParents) {
                refreshLocation(sourceParent);
            }
        }
        if (finishedJob->error()) {
            if (showStatus) {
                showStatus(finishedJob->errorString());
            }
        } else if (showStatus) {
            showStatus(QString("Moved %1 item(s).").arg(itemCount));
        }
    });
}

void PaneFileOperationCoordinator::watchCopyRefresh(
    QObject *context,
    KJob *job,
    const QUrl &destination,
    int itemCount,
    RefreshCallback refreshLocation,
    StatusCallback showStatus) {
    if (!context || !job) {
        return;
    }

    QObject::connect(job, &KJob::result, context, [destination, itemCount, refreshLocation, showStatus](KJob *finishedJob) {
        if (refreshLocation) {
            refreshLocation(destination);
        }
        if (finishedJob->error()) {
            if (showStatus) {
                showStatus(finishedJob->errorString());
            }
        } else if (showStatus) {
            showStatus(QString("Copied %1 item(s).").arg(itemCount));
        }
    });
}

void PaneFileOperationCoordinator::runDuplicateOperations(
    QObject *context,
    const QList<QPair<QUrl, QUrl>> &ops,
    DuplicateFinishedCallback finished) {
    if (!context) {
        return;
    }

    struct DuplicateState {
        QList<QPair<QUrl, QUrl>> ops;
        int index = 0;
        int failures = 0;
        QString firstError;
    };

    auto state = std::make_shared<DuplicateState>();
    state->ops = ops;

    auto runNext = std::make_shared<std::function<void()>>();
    *runNext = [context, state, runNext, finished]() {
        if (state->index >= state->ops.size()) {
            if (finished) {
                finished({static_cast<int>(state->ops.size()), state->failures, state->firstError});
            }
            return;
        }

        const auto op = state->ops.at(state->index++);
        KIO::CopyJob *job = FileOpsService::copyAs(op.first, op.second, context);
        QObject::connect(job, &KJob::result, context, [state, runNext](KJob *finishedJob) {
            if (finishedJob->error()) {
                state->failures++;
                if (state->firstError.isEmpty()) {
                    state->firstError = finishedJob->errorString();
                }
            }
            (*runNext)();
        });
    };

    (*runNext)();
}
