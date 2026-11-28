#include "PaneFileOperationCoordinator.h"
#include "FileOpsService.h"

#include <KIO/CopyJob>
#include <KJob>

#include <QFile>
#include <QFileInfo>
#include <QObject>
#include <QPointer>
#include <QSet>
#include <QString>

#include <memory>

static QString duplicateNameForFileInfo(const QFileInfo &fi, int copyNumber) {
    QString extension = fi.completeSuffix();
    QString baseName = fi.fileName();
    if (!extension.isEmpty()) {
        baseName.chop(extension.size() + 1);
    }

    if (baseName.isEmpty()) {
        baseName = fi.fileName();
        extension.clear();
    }

    if (copyNumber <= 1) {
        return extension.isEmpty()
            ? QStringLiteral("%1 copy").arg(baseName)
            : QStringLiteral("%1 copy.%2").arg(baseName, extension);
    }

    return extension.isEmpty()
        ? QStringLiteral("%1 copy %2").arg(baseName).arg(copyNumber)
        : QStringLiteral("%1 copy %2.%3").arg(baseName).arg(copyNumber).arg(extension);
}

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

        QString duplicateName = duplicateNameForFileInfo(fi, 1);
        QString duplicatePath = fi.absolutePath() + "/" + duplicateName;

        int counter = 1;
        while (QFile::exists(duplicatePath)) {
            counter++;
            duplicateName = duplicateNameForFileInfo(fi, counter);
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
        const QUrl &first = urls.first();
        QString name;
        if (first.isLocalFile()) {
            name = QFileInfo(first.toLocalFile()).fileName();
        } else {
            name = first.fileName();
        }
        if (name.isEmpty()) {
            name = first.toDisplayString();
        }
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
    DuplicateFinishedCallback finished,
    DuplicateJobFactory jobFactory) {
    if (!context) {
        return;
    }
    if (!jobFactory) {
        jobFactory = [](const QUrl &source, const QUrl &destination, QObject *owner) -> KJob * {
            return FileOpsService::copyAs(source, destination, owner);
        };
    }

    struct DuplicateState : std::enable_shared_from_this<DuplicateState> {
        QPointer<QObject> context;
        QList<QPair<QUrl, QUrl>> ops;
        DuplicateResult result;
        DuplicateFinishedCallback finished;
        DuplicateJobFactory jobFactory;

        void complete() {
            if (context && finished) {
                finished(result);
            }
        }

        void runNext() {
            // Only the active result connection owns the continuation state. There
            // is no self-owning std::function cycle, even if the context is destroyed.
            while (context && result.total < ops.size()) {
                const auto op = ops.at(result.total++);
                KJob *job = jobFactory(op.first, op.second, context.data());
                if (!context) {
                    return;
                }
                if (!job) {
                    ++result.failures;
                    if (result.firstError.isEmpty()) {
                        result.firstError = QStringLiteral("Could not start duplicate operation.");
                    }
                    continue;
                }
                QObject::connect(job, &KJob::result, context.data(),
                    [state = shared_from_this()](KJob *finishedJob) {
                        if (finishedJob->error()) {
                            ++state->result.failures;
                            if (state->result.firstError.isEmpty()) {
                                state->result.firstError = finishedJob->errorString();
                                if (state->result.firstError.isEmpty()
                                    && finishedJob->error() == KJob::KilledJobError) {
                                    state->result.firstError = QStringLiteral("Duplicate operation canceled.");
                                }
                            }
                        }
                        if (finishedJob->error() == KJob::KilledJobError) {
                            state->complete();
                        } else {
                            state->runNext();
                        }
                    }, Qt::SingleShotConnection);
                return;
            }
            complete();
        }
    };

    auto state = std::make_shared<DuplicateState>();
    state->context = context;
    state->ops = ops;
    state->finished = std::move(finished);
    state->jobFactory = std::move(jobFactory);
    state->runNext();
}
