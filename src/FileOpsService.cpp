#include "FileOpsService.h"

#include <KIO/CopyJob>
#include <KIO/DeleteJob>
#include <KIO/FileUndoManager>
#include <KIO/JobUiDelegateFactory>
#include <KIO/JobUiDelegate>
#include <KIO/MkdirJob>
#include <KIO/OpenUrlJob>
#include <KIO/Paste>
#include <KIO/WidgetsAskUserActionHandler>
#include <KIO/SimpleJob>
#include <KJobUiDelegate>

#include <KJobWidgets>
#include <QApplication>
#include <QDateTime>
#include <QEvent>
#include <QPointer>
#include <QTimer>
#include <QWindow>
#include <QClipboard>
#include <QGuiApplication>
#include <QMimeData>
#include <QtGlobal>
#include <QWidget>
#include <functional>
#include <utility>

class InvokeWhenExposed final : public QObject {
public:
    InvokeWhenExposed(QWindow *window, QObject *parent, std::function<void()> callback)
        : QObject(parent), m_window(window), m_callback(std::move(callback)) {
        window->installEventFilter(this);
        if (window->isExposed()) {
            scheduleCallback();
        }
    }

protected:
    bool eventFilter(QObject *, QEvent *event) override {
        if (event->type() == QEvent::Expose && m_window && m_window->isExposed()) {
            scheduleCallback();
        }
        return false;
    }

private:
    void scheduleCallback() {
        if (!m_callback) {
            return;
        }
        if (m_window) {
            m_window->removeEventFilter(this);
        }
        auto callback = std::move(m_callback);
        QTimer::singleShot(0, this, [this, callback = std::move(callback)]() mutable {
            callback();
            deleteLater();
        });
    }

    QPointer<QWindow> m_window;
    std::function<void()> m_callback;
};

class ExposedParentAskUserActionHandler final : public KIO::WidgetsAskUserActionHandler {
public:
    using KIO::WidgetsAskUserActionHandler::WidgetsAskUserActionHandler;

    void askUserRename(KJob *job,
                       const QString &title,
                       const QUrl &src,
                       const QUrl &dest,
                       KIO::RenameDialog_Options options,
                       KIO::filesize_t sizeSrc,
                       KIO::filesize_t sizeDest,
                       const QDateTime &ctimeSrc,
                       const QDateTime &ctimeDest,
                       const QDateTime &mtimeSrc,
                       const QDateTime &mtimeDest) override {
        QWidget *parent = KJobWidgets::window(job);
        if (!parent) {
            KIO::WidgetsAskUserActionHandler::askUserRename(
                job, title, src, dest, options, sizeSrc, sizeDest,
                ctimeSrc, ctimeDest, mtimeSrc, mtimeDest);
            return;
        }

        parent->winId();
        QWindow *parentWindow = parent->windowHandle();
        if (parentWindow->isExposed()) {
            KIO::WidgetsAskUserActionHandler::askUserRename(
                job, title, src, dest, options, sizeSrc, sizeDest,
                ctimeSrc, ctimeDest, mtimeSrc, mtimeDest);
            return;
        }

        QPointer<ExposedParentAskUserActionHandler> handler(this);
        QPointer<KJob> guardedJob(job);
        new InvokeWhenExposed(parentWindow, this,
            [handler, guardedJob, title, src, dest, options, sizeSrc, sizeDest,
             ctimeSrc, ctimeDest, mtimeSrc, mtimeDest] {
                if (handler && guardedJob) {
                    handler->KIO::WidgetsAskUserActionHandler::askUserRename(
                        guardedJob, title, src, dest, options, sizeSrc, sizeDest,
                        ctimeSrc, ctimeDest, mtimeSrc, mtimeDest);
                }
            });
        parent->show();
    }
};

class CopyJobUiDelegate final : public KIO::JobUiDelegate {
public:
    explicit CopyJobUiDelegate(QWidget *window)
        : KIO::JobUiDelegate(KJobUiDelegate::AutoHandlingEnabled,
                             window,
                             {new ExposedParentAskUserActionHandler}) {}
};

template <typename T>
static T* adoptJobParent(T *job, QObject *parent) {
    if (job && parent) {
        job->setParent(parent);
    }
    return job;
}

template <typename T>
static T* configureJobUi(T *job, QObject *parent, bool exposeConflictParent = false) {
    job = adoptJobParent(job, parent);
    if (!job) {
        return nullptr;
    }

    QWidget *window = nullptr;
    if (auto *widget = qobject_cast<QWidget *>(parent)) {
        window = widget->window();
    }

    if (qEnvironmentVariableIsSet("KMILLER_DISABLE_JOB_UI")) {
        return job;
    }

    KJobUiDelegate *delegate = exposeConflictParent
        ? static_cast<KJobUiDelegate *>(new CopyJobUiDelegate(window))
        : KIO::createDefaultJobUiDelegate(KJobUiDelegate::AutoHandlingEnabled, window);
    if (delegate) {
        job->setUiDelegate(delegate);
    }

    return job;
}

static KIO::CopyJob* configureCopyJob(KIO::CopyJob *job, QObject *parent) {
    job = configureJobUi(job, parent, true);
    if (job) {
        KIO::FileUndoManager::self()->recordCopyJob(job);
    }
    return job;
}

// KIO registers its progress tracker synchronously during job construction.
// Capture only the fallback widget created by this operation, not a window
// found later by title/focus (which could belong to a concurrent operation).
// The private class name is a fail-safe recognition guard, not private API/ABI:
// if KDE changes it or the result is ambiguous, leave the default UI untouched.
template <typename Factory>
static KIO::CopyJob *startCopyJob(Factory create, QObject *parent) {
    const auto before = QApplication::topLevelWidgets();
    auto *job = configureCopyJob(create(), parent);
    if (!job || qEnvironmentVariableIsSet("KMILLER_DISABLE_JOB_UI")) {
        return job;
    }
    QWidget *progress = nullptr;
    for (auto *candidate : QApplication::topLevelWidgets()) {
        if (!before.contains(candidate)
            && candidate->inherits("KWidgetJobTrackerPrivate::ProgressWidget")) {
            if (progress) {
                return job; // never associate an ambiguous operation
            }
            progress = candidate;
        }
    }
    if (!progress) {
        return job; // notification-based tracking remains unchanged
    }
    if (auto *owner = qobject_cast<QWidget *>(parent)) {
        owner = owner->window();
        owner->winId();
        progress->winId();
        progress->windowHandle()->setTransientParent(owner->windowHandle());
    }
    // Standard KIO rename/skip dialogs now inherit this exact progress window.
    // No raise(), activateWindow(), setFocus() or WindowStaysOnTopHint.
    KJobWidgets::setWindow(job, progress);
    QPointer<QWidget> originalWindow = qobject_cast<QWidget *>(parent);
    QObject::connect(progress, &QObject::destroyed, job, [job, originalWindow] {
        KJobWidgets::setWindow(job, originalWindow ? originalWindow->window() : nullptr);
    });
    return job;
}

template <typename T>
static T* configureUndoableJob(T *job,
                               KIO::FileUndoManager::CommandType commandType,
                               const QList<QUrl> &src,
                               const QUrl &dst,
                               QObject *parent) {
    job = configureJobUi(job, parent);
    if (job) {
        KIO::FileUndoManager::self()->recordJob(commandType, src, dst, job);
    }
    return job;
}

void FileOpsService::setClipboardUrls(const QList<QUrl> &urls, bool cut) {
    if (urls.isEmpty()) {
        if (QClipboard *clipboard = QGuiApplication::clipboard()) {
            clipboard->clear();
        }
        return;
    }

    auto *mimeData = new QMimeData();
    mimeData->setUrls(urls);
    KIO::setClipboardDataCut(mimeData, cut);

    QByteArray gnomeData = cut ? "cut" : "copy";
    for (const QUrl &url : urls) {
        gnomeData += '\n' + url.toEncoded();
    }
    mimeData->setData("x-special/gnome-copied-files", gnomeData);

    QGuiApplication::clipboard()->setMimeData(mimeData);
}

bool FileOpsService::isClipboardCutOperation(const QMimeData *mimeData) {
    if (!mimeData) {
        return false;
    }

    if (KIO::isClipboardDataCut(mimeData)) {
        return true;
    }

    const QByteArray gnomeData = mimeData->data("x-special/gnome-copied-files");
    return gnomeData.startsWith("cut\n") || gnomeData.startsWith("cut\r");
}

KIO::OpenUrlJob* FileOpsService::openUrl(const QUrl &url, QObject *parent) {
    auto *job = configureJobUi(new KIO::OpenUrlJob(url), parent);
    job->start();
    return job;
}

KIO::CopyJob* FileOpsService::copy(const QList<QUrl> &urls, const QUrl &destination, QObject *parent) {
    return startCopyJob([&] { return KIO::copy(urls, destination); }, parent);
}

KIO::CopyJob* FileOpsService::copyAs(const QUrl &src, const QUrl &destination, QObject *parent) {
    return startCopyJob([&] { return KIO::copyAs(src, destination); }, parent);
}

KIO::CopyJob* FileOpsService::move(const QList<QUrl> &urls, const QUrl &destination, QObject *parent) {
    return startCopyJob([&] { return KIO::move(urls, destination); }, parent);
}

KIO::CopyJob* FileOpsService::trash(const QList<QUrl> &urls, QObject *parent) {
    return startCopyJob([&] { return KIO::trash(urls); }, parent);
}

KIO::DeleteJob* FileOpsService::del(const QList<QUrl> &urls, QObject *parent) {
    return configureJobUi(KIO::del(urls), parent);
}

KIO::SimpleJob* FileOpsService::rename(const QUrl &src, const QUrl &destination, QObject *parent) {
    return configureUndoableJob(
        KIO::rename(src, destination, KIO::HideProgressInfo),
        KIO::FileUndoManager::Rename,
        {src},
        destination,
        parent);
}

KIO::MkdirJob* FileOpsService::mkdir(const QUrl &url, QObject *parent) {
    return configureUndoableJob(
        KIO::mkdir(url),
        KIO::FileUndoManager::Mkdir,
        {},
        url,
        parent);
}
