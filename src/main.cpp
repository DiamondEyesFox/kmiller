#include "MainWindow.h"
#include "ArchiveService.h"
#ifdef KMILLER_ENABLE_QA
#include "UiRegressionQa.h"
#include "QuickLookQa.h"
#endif
#include "DialogUtils.h"
#include "FileChooserPortal.h"
#include "FileOpsService.h"
#include "LocalFilePolicy.h"
#include "OpenWithService.h"
#include "Pane.h"
#include "PaneContextMenuPolicy.h"
#include "PaneFileOperationCoordinator.h"
#include "PaneSearchPolicy.h"
#include "PaneSettingsApplier.h"
#include "PaneArchivePolicy.h"
#include "SymlinkItemDelegate.h"
#include <QApplication>
#include <QCommandLineParser>
#include <QCommandLineOption>
#include <QDebug>
#include <QDir>
#include <QEventLoop>
#include <QFileInfo>
#include <QGuiApplication>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#ifdef KMILLER_ENABLE_QA
#include <QJsonDocument>
#include <QJsonObject>
#endif

#include <cstdio>
#ifdef KMILLER_ENABLE_QA
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
#endif

#include <KZip>
#include <KCoreDirLister>
#include <KDirLister>
#include <KDirModel>
#include <KUrlNavigator>
#include <KIO/CopyJob>
#include <KIO/DeleteJob>
#include <KIO/MkdirJob>
#include <KJob>

#ifdef KMILLER_ENABLE_QA
static bool qaSandboxBoundaryAllows(const QString &requestedPath, QString *errorMessage) {
    const QString rootValue = qEnvironmentVariable("KMILLER_QA_SANDBOX_ROOT");
    const QString nonce = qEnvironmentVariable("KMILLER_QA_SANDBOX_NONCE");
    if (rootValue.isEmpty() || nonce.isEmpty()) {
        *errorMessage = QStringLiteral("QA refused: sandbox identity is missing.");
        return false;
    }

    const QString root = QFileInfo(rootValue).canonicalFilePath();
    if (root.isEmpty()) {
        *errorMessage = QStringLiteral("QA refused: sandbox root is unavailable.");
        return false;
    }

    struct statvfs rootFs {};
    struct statvfs hostFs {};
    if (::statvfs(QFile::encodeName(root).constData(), &rootFs) != 0
        || ::statvfs("/", &hostFs) != 0
        || (rootFs.f_flag & ST_RDONLY) != 0
        || (hostFs.f_flag & ST_RDONLY) == 0) {
        *errorMessage = QStringLiteral("QA refused: expected read-only host and writable fixture boundary are not active.");
        return false;
    }
    if (QFileInfo::exists(QStringLiteral("/run/dbus/system_bus_socket"))) {
        *errorMessage = QStringLiteral("QA refused: host system bus is exposed.");
        return false;
    }

    struct stat rootStat {};
    if (::lstat(QFile::encodeName(root).constData(), &rootStat) != 0 || !S_ISDIR(rootStat.st_mode)) {
        *errorMessage = QStringLiteral("QA refused: sandbox root identity is invalid.");
        return false;
    }

    QFile manifest(QDir(root).filePath(QStringLiteral(".kmiller-qa-sandbox.json")));
    if (!manifest.open(QIODevice::ReadOnly)) {
        *errorMessage = QStringLiteral("QA refused: generated sandbox manifest is missing.");
        return false;
    }
    const QJsonDocument document = QJsonDocument::fromJson(manifest.readAll());
    const QJsonObject object = document.object();
    if (!document.isObject()
        || object.value(QStringLiteral("version")).toInt() != 1
        || object.value(QStringLiteral("root")).toString() != root
        || object.value(QStringLiteral("nonce")).toString() != nonce
        || object.value(QStringLiteral("device")).toString() != QString::number(rootStat.st_dev)
        || object.value(QStringLiteral("inode")).toString() != QString::number(rootStat.st_ino)) {
        *errorMessage = QStringLiteral("QA refused: sandbox manifest does not match the active fixture root.");
        return false;
    }

    if (!requestedPath.isEmpty()) {
        const QString requested = QFileInfo(requestedPath).canonicalFilePath();
        const QString rootPrefix = root.endsWith(QLatin1Char('/')) ? root : root + QLatin1Char('/');
        if (requested.isEmpty() || (requested != root && !requested.startsWith(rootPrefix))) {
            *errorMessage = QStringLiteral("QA refused: requested fixture is outside the generated sandbox root.");
            return false;
        }
    }
    return true;
}

static bool waitForJob(KJob *job, const QString &label) {
    if (!job) {
        fprintf(stderr, "KMiller QA failed to create job: %s\n", qPrintable(label));
        return false;
    }

    bool finished = false;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(job, &KJob::result, &loop, [&]() {
        finished = true;
        loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start(15000);
    loop.exec();

    if (!finished) {
        job->kill(KJob::Quietly);
        fprintf(stderr, "KMiller QA job timed out: %s\n", qPrintable(label));
        return false;
    }
    if (job->error()) {
        fprintf(stderr, "KMiller QA job failed: %s -- %s\n", qPrintable(label), qPrintable(job->errorString()));
        return false;
    }
    return true;
}

static bool waitForJobFailure(KJob *job, const QString &label) {
    if (!job) {
        fprintf(stderr, "KMiller QA failed to create job: %s\n", qPrintable(label));
        return false;
    }

    bool finished = false;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(job, &KJob::result, &loop, [&]() {
        finished = true;
        loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start(15000);
    loop.exec();

    if (!finished) {
        job->kill(KJob::Quietly);
        fprintf(stderr, "KMiller QA job timed out while expecting failure: %s\n", qPrintable(label));
        return false;
    }
    if (!job->error()) {
        fprintf(stderr, "KMiller QA job unexpectedly succeeded: %s\n", qPrintable(label));
        return false;
    }
    return true;
}

static bool waitForJobFinished(KJob *job, const QString &label) {
    if (!job) {
        fprintf(stderr, "KMiller QA failed to create job: %s\n", qPrintable(label));
        return false;
    }

    bool finished = false;
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(job, &KJob::result, &loop, [&]() {
        finished = true;
        loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    timeout.start(15000);
    loop.exec();

    if (!finished) {
        job->kill(KJob::Quietly);
        fprintf(stderr, "KMiller QA job timed out: %s\n", qPrintable(label));
        return false;
    }
    return true;
}

static bool waitForArchive(ArchiveService *service, const QString &label) {
    if (!service) {
        qCritical() << "QA failed to create archive service:" << label;
        return false;
    }

    bool success = false;
    QString errorMessage;
    QEventLoop loop;
    QObject::connect(service, &ArchiveService::finished, &loop, [&](bool ok, const QString &error) {
        success = ok;
        errorMessage = error;
        loop.quit();
    });
    loop.exec();

    if (!success) {
        qCritical() << "QA archive job failed:" << label << errorMessage;
        return false;
    }
    return true;
}

static bool waitForArchiveFailure(ArchiveService *service, const QString &label, const QString &expectedErrorFragment = QString()) {
    if (!service) {
        qCritical() << "QA failed to create archive service:" << label;
        return false;
    }

    bool success = false;
    QString errorMessage;
    QEventLoop loop;
    QObject::connect(service, &ArchiveService::finished, &loop, [&](bool ok, const QString &error) {
        success = ok;
        errorMessage = error;
        loop.quit();
    });
    loop.exec();

    if (success) {
        qCritical() << "QA archive job unexpectedly succeeded:" << label;
        return false;
    }
    if (!expectedErrorFragment.isEmpty() && !errorMessage.contains(expectedErrorFragment, Qt::CaseInsensitive)) {
        qCritical() << "QA archive failure did not contain expected message:" << label << errorMessage;
        return false;
    }
    return true;
}

static bool runQaFixture(const QString &fixturePath) {
    auto qaStep = [](const char *label) {
        fprintf(stderr, "KMiller QA fixture step: %s\n", label);
        fflush(stderr);
    };

    QDir fixture(fixturePath);
    if (!fixture.exists()) {
        qCritical() << "QA fixture does not exist:" << fixturePath;
        return false;
    }

    const QString alpha = fixture.filePath("alpha.txt");
    const QString duplicate = fixture.filePath("alpha-duplicate.txt");
    const QString copied = fixture.filePath("created-folder/alpha.txt");
    const QString moved = fixture.filePath("subdir/alpha-duplicate.txt");
    const QString beta = fixture.filePath("subdir/beta.txt");
    const QString renamed = fixture.filePath("subdir/beta-renamed.txt");
    const QString createdDir = fixture.filePath("created-folder");

    if (!QFileInfo::exists(alpha)) {
        qCritical() << "QA fixture missing alpha.txt";
        return false;
    }

    qaStep("mkdir");
    if (!waitForJob(FileOpsService::mkdir(QUrl::fromLocalFile(createdDir), nullptr), "mkdir")) {
        return false;
    }
    if (!QFileInfo(createdDir).isDir()) {
        qCritical() << "QA mkdir did not create expected folder";
        return false;
    }

    qaStep("copy");
    if (!waitForJob(FileOpsService::copy({QUrl::fromLocalFile(alpha)}, QUrl::fromLocalFile(createdDir), nullptr), "copy")) {
        return false;
    }
    if (!QFileInfo::exists(copied)) {
        qCritical() << "QA copy did not create expected file";
        return false;
    }

    qaStep("copyAs duplicate");
    if (!waitForJob(FileOpsService::copyAs(QUrl::fromLocalFile(alpha), QUrl::fromLocalFile(duplicate), nullptr), "copyAs duplicate")) {
        return false;
    }
    if (!QFileInfo::exists(duplicate)) {
        qCritical() << "QA duplicate did not create expected file";
        return false;
    }

    qaStep("move");
    if (!waitForJob(FileOpsService::move({QUrl::fromLocalFile(duplicate)}, QUrl::fromLocalFile(fixture.filePath("subdir")), nullptr), "move")) {
        return false;
    }
    if (QFileInfo::exists(duplicate) || !QFileInfo::exists(moved)) {
        qCritical() << "QA move left unexpected file state";
        return false;
    }

    qaStep("rename");
    if (!waitForJob(FileOpsService::rename(QUrl::fromLocalFile(beta), QUrl::fromLocalFile(renamed), nullptr), "rename")) {
        return false;
    }
    if (QFileInfo::exists(beta) || !QFileInfo::exists(renamed)) {
        qCritical() << "QA rename left unexpected file state";
        return false;
    }

    qaStep("delete moved duplicate");
    if (!waitForJob(FileOpsService::del({QUrl::fromLocalFile(moved)}, nullptr), "delete moved duplicate")) {
        return false;
    }
    if (QFileInfo::exists(moved)) {
        qCritical() << "QA delete left unexpected file state";
        return false;
    }

    const QString missingSource = fixture.filePath("missing-source.txt");
    const QString missingDest = fixture.filePath("missing-copy-dest");
    QDir().mkpath(missingDest);
    qaStep("copy missing source");
    if (!waitForJobFailure(
            FileOpsService::copy({QUrl::fromLocalFile(missingSource)}, QUrl::fromLocalFile(missingDest), nullptr),
            "copy missing source")) {
        return false;
    }
    if (!QDir(missingDest).entryList(QDir::Files | QDir::NoDotAndDotDot).isEmpty()) {
        qCritical() << "QA missing-source copy unexpectedly created files";
        return false;
    }

    const QString blockedDest = fixture.filePath("blocked-destination");
    QDir().mkpath(blockedDest);
    QFile::setPermissions(blockedDest, QFileDevice::ReadOwner | QFileDevice::ExeOwner);
    qaStep("copy into unwritable destination");
    const bool blockedCopyFailed = waitForJobFailure(
        FileOpsService::copy({QUrl::fromLocalFile(alpha)}, QUrl::fromLocalFile(blockedDest), nullptr),
        "copy into unwritable destination");
    QFile::setPermissions(blockedDest,
        QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner |
        QFileDevice::ReadGroup | QFileDevice::WriteGroup | QFileDevice::ExeGroup);
    if (!blockedCopyFailed) {
        return false;
    }
    if (QFileInfo::exists(QDir(blockedDest).filePath("alpha.txt"))) {
        qCritical() << "QA unwritable destination copy unexpectedly created target";
        return false;
    }

    const QString plannedConflictSource = fixture.filePath("copy-conflict.txt");
    QFile conflictFile(plannedConflictSource);
    if (!conflictFile.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fprintf(stderr, "KMiller QA fixture failed to create duplicate conflict source: %s\n", qPrintable(plannedConflictSource));
        return false;
    }
    conflictFile.write("existing\n");
    conflictFile.close();
    const QString plannedFirstCopy = fixture.filePath("copy-conflict copy.txt");
    QFile plannedCollision(plannedFirstCopy);
    if (!plannedCollision.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
        fprintf(stderr, "KMiller QA fixture failed to create duplicate planning collision: %s\n", qPrintable(plannedFirstCopy));
        return false;
    }
    plannedCollision.write("collision\n");
    plannedCollision.close();
    const QList<QPair<QUrl, QUrl>> conflictOps = PaneFileOperationCoordinator::duplicateOperationsForUrls({
        QUrl::fromLocalFile(plannedConflictSource)
    });
    if (conflictOps.size() != 1 || QFileInfo(conflictOps.first().second.toLocalFile()).fileName() != QStringLiteral("copy-conflict copy 2.txt")) {
        fprintf(stderr, "KMiller QA fixture duplicate planning did not avoid existing conflict target\n");
        return false;
    }

    fprintf(stderr, "KMiller QA fixture operations passed\n");
    return true;
}

static bool runQaUiLogic(const QString &fixturePath) {
    QDir fixture(fixturePath);
    if (!fixture.exists()) {
        qCritical() << "QA UI fixture does not exist:" << fixturePath;
        return false;
    }

    const QUrl fixtureUrl = QUrl::fromLocalFile(fixture.absolutePath());
    const QUrl linkUrl = QUrl::fromLocalFile(fixture.filePath("link-to-subdir"));

    Pane pane(fixtureUrl);
    if (pane.currentUrl() != fixtureUrl) {
        qCritical() << "QA pane did not initialize at fixture path";
        return false;
    }

    pane.setFollowSymlinks(false);
    if (pane.canNavigateIntoDirectoryForTesting(linkUrl)) {
        qCritical() << "QA follow-symlinks=false still allowed symlink navigation";
        return false;
    }

    pane.setFollowSymlinks(true);
    if (!pane.canNavigateIntoDirectoryForTesting(linkUrl)) {
        qCritical() << "QA follow-symlinks=true blocked symlink navigation";
        return false;
    }

    MainWindow window(fixtureUrl);
    window.show();

    // KIO directory listing is asynchronous. Destroying a just-created view
    // after one event tick can block worker shutdown during its handshake.
    // Exercise actual completion, not a fixed sleep or a forced-success exit.
    QEventLoop readyLoop;
    QTimer poll;
    QTimer deadline;
    deadline.setSingleShot(true);
    bool ready = false;
    const auto isFixtureLister = [&fixture](KCoreDirLister *lister) {
        if (!lister || !lister->url().isLocalFile()) return false;
        const QString listed = QDir::cleanPath(lister->url().toLocalFile());
        const QString root = QDir::cleanPath(fixture.absolutePath());
        return listed == root || listed.startsWith(root + QLatin1Char('/'));
    };
    QObject::connect(&poll, &QTimer::timeout, &readyLoop, [&]() {
        const auto listers = pane.findChildren<KCoreDirLister *>()
            + window.findChildren<KCoreDirLister *>();
        for (auto *lister : listers) {
            if (isFixtureLister(lister) && !lister->isFinished()) return;
        }
        const auto models = pane.findChildren<KDirModel *>() + window.findChildren<KDirModel *>();
        for (auto *model : models) {
            if (isFixtureLister(model->dirLister()) && !model->dirLister()->isFinished()) return;
        }
        ready = true;
        readyLoop.quit();
    });
    QObject::connect(&deadline, &QTimer::timeout, &readyLoop, &QEventLoop::quit);
    poll.start(20);
    deadline.start(30000);
    readyLoop.exec();
    if (!ready) {
        const auto listers = pane.findChildren<KCoreDirLister *>()
            + window.findChildren<KCoreDirLister *>();
        for (auto *lister : listers) {
            if (isFixtureLister(lister) && !lister->isFinished()) {
                fprintf(stderr, "QA unfinished fixture lister: %s\n", qPrintable(lister->url().toString()));
            }
        }
        const auto models = pane.findChildren<KDirModel *>() + window.findChildren<KDirModel *>();
        for (auto *model : models) {
            if (isFixtureLister(model->dirLister()) && !model->dirLister()->isFinished()) {
                fprintf(stderr, "QA unfinished fixture model lister: %s\n",
                        qPrintable(model->dirLister()->url().toString()));
            }
        }
        fprintf(stderr, "QA UI fixture directory listings did not finish within 30 seconds\n");
        return false;
    }

    fprintf(stderr, "QA UI logic checks passed\n");
    return true;
}

static bool runQaLocalFilePolicy(const QString &fixturePath) {
    QDir fixture(fixturePath);
    if (!fixture.exists()) {
        fprintf(stderr, "KMiller QA local-file policy fixture does not exist: %s\n", qPrintable(fixturePath));
        return false;
    }

    const QUrl localUrl = QUrl::fromLocalFile(fixture.absolutePath());
    const QUrl sftpUrl(QStringLiteral("sftp://example.invalid/home/user"));
    const QUrl smbUrl(QStringLiteral("smb://nas.local/media"));
    const QUrl mtpUrl(QStringLiteral("mtp:/Phone/DCIM"));
    const QUrl afcUrl(QStringLiteral("afc:/iPhone/DCIM"));
    const QUrl kdeConnectUrl(QStringLiteral("kdeconnect://device-id/"));
    const QUrl remoteUrl(QStringLiteral("remote:/"));
    const QUrl httpUrl(QStringLiteral("http://example.invalid/index.html"));
    const QUrl httpsUrl(QStringLiteral("https://example.invalid/page"));
    const QUrl trashUrl(QStringLiteral("trash:/"));
    const QUrl searchUrl(QStringLiteral("filenamesearch:/?search=alpha&url=file:///tmp&checkContent=no"));

    if (!LocalFilePolicy::isLocalFile(localUrl)
        || !LocalFilePolicy::canBrowseLocation(localUrl)
        || !LocalFilePolicy::canUseKioFileOps(localUrl)) {
        fprintf(stderr, "KMiller QA local-file policy rejected local file URL\n");
        return false;
    }
    for (const QUrl &supportedRemote : {sftpUrl, smbUrl, mtpUrl, afcUrl, kdeConnectUrl, remoteUrl}) {
        if (LocalFilePolicy::isLocalFile(supportedRemote)
            || !LocalFilePolicy::isDeviceOrRemoteUrl(supportedRemote)
            || !LocalFilePolicy::canBrowseLocation(supportedRemote)
            || !LocalFilePolicy::canUseKioFileOps(supportedRemote)) {
            fprintf(stderr, "KMiller QA local-file policy rejected supported device/remote URL: %s\n",
                    qPrintable(supportedRemote.toString()));
            return false;
        }
    }
    for (const QUrl &blockedUrl : {httpUrl, httpsUrl}) {
        if (LocalFilePolicy::isLocalFile(blockedUrl)
            || LocalFilePolicy::isDeviceOrRemoteUrl(blockedUrl)
            || LocalFilePolicy::canBrowseLocation(blockedUrl)
            || LocalFilePolicy::canUseKioFileOps(blockedUrl)) {
            fprintf(stderr, "KMiller QA local-file policy allowed unsupported web URL: %s\n",
                    qPrintable(blockedUrl.toString()));
            return false;
        }
    }
    if (!LocalFilePolicy::canBrowseLocation(trashUrl) || !LocalFilePolicy::canBrowseLocation(searchUrl)) {
        fprintf(stderr, "KMiller QA local-file policy rejected supported internal KIO URL\n");
        return false;
    }
    if (LocalFilePolicy::allLocalFiles({localUrl, sftpUrl})) {
        fprintf(stderr, "KMiller QA local-file policy treated mixed URL list as local\n");
        return false;
    }
    if (!LocalFilePolicy::allKioFileOpsSupported({localUrl, sftpUrl, mtpUrl})) {
        fprintf(stderr, "KMiller QA local-file policy rejected mixed local/KIO URL list\n");
        return false;
    }

    Pane pane(localUrl);
    QString statusMessage;
    QObject::connect(&pane, &Pane::statusChanged, &pane, [&](int, int, qint64, const QString &extraInfo) {
        statusMessage = extraInfo;
    });
    pane.setRoot(httpUrl);
    if (pane.currentUrl() != localUrl) {
        fprintf(stderr, "KMiller QA local-file policy navigated to unsupported URL\n");
        return false;
    }
    if (!statusMessage.contains(QStringLiteral("not supported"), Qt::CaseInsensitive)
        || !statusMessage.contains(QStringLiteral("http"), Qt::CaseInsensitive)) {
        fprintf(stderr, "KMiller QA local-file policy did not report useful unsupported-location status\n");
        return false;
    }
    const QString localOnlyMsg = pane.unsupportedLocationMessageForTesting(sftpUrl, QStringLiteral("Open Terminal"));
    if (!localOnlyMsg.contains(QStringLiteral("local files only"), Qt::CaseInsensitive)
        || !localOnlyMsg.contains(QStringLiteral("sftp"), Qt::CaseInsensitive)) {
        fprintf(stderr, "KMiller QA local-file policy did not distinguish local-only operations on remote URLs\n");
        return false;
    }
    if (!pane.canBrowseLocationForTesting(trashUrl)
        || !pane.canBrowseLocationForTesting(sftpUrl)
        || !pane.canBrowseLocationForTesting(mtpUrl)
        || pane.canBrowseLocationForTesting(httpUrl)) {
        fprintf(stderr, "KMiller QA pane browse test helper disagrees with policy\n");
        return false;
    }

    fprintf(stderr, "KMiller QA local-file policy checks passed\n");
    return true;
}

static bool runQaOpenWith(const QString &filePath) {
    const QFileInfo fileInfo(filePath);
    if (!fileInfo.exists() || !fileInfo.isFile()) {
        qCritical() << "QA Open With file does not exist:" << filePath;
        return false;
    }

    const QList<OpenWithApp> apps = OpenWithService::applicationsForFile(fileInfo.absoluteFilePath());
    if (apps.isEmpty()) {
        qCritical() << "QA Open With found no applications for:" << filePath;
        return false;
    }

    qInfo() << "QA Open With found" << apps.size() << "application(s) for" << fileInfo.fileName();
    return true;
}

static bool runQaArchive(const QString &fixturePath) {
    QDir fixture(fixturePath);
    if (!fixture.exists()) {
        qCritical() << "QA archive fixture does not exist:" << fixturePath;
        return false;
    }

    const QString alpha = fixture.filePath("alpha.txt");
    const QString archivePath = fixture.filePath("archive-qa.zip");
    const QString extractDir = fixture.filePath("archive-extract");
    const QString extractedAlpha = QDir(extractDir).filePath("alpha.txt");
    const QString traversalArchivePath = fixture.filePath("archive-traversal.zip");
    const QString traversalExtractDir = fixture.filePath("archive-traversal-extract");
    const QString escapedPath = fixture.filePath("evil.txt");
    const QString escapedPath2 = fixture.filePath("evil2.txt");
    // Keep even hostile absolute-path probes inside this disposable fixture.
    const QString absoluteEscapePath = fixture.absoluteFilePath("archive-absolute-escape.txt");

    if (!QFileInfo::exists(alpha)) {
        qCritical() << "QA archive fixture missing alpha.txt";
        return false;
    }
    if (!ArchiveService::canCreateArchiveAtPath(archivePath) || !ArchiveService::canExtractArchive(archivePath)) {
        qCritical() << "QA archive format unexpectedly unsupported:" << archivePath;
        return false;
    }

    if (!waitForArchive(
            ArchiveService::createArchive({QUrl::fromLocalFile(alpha)}, archivePath, nullptr),
            "create zip")) {
        return false;
    }
    if (!QFileInfo::exists(archivePath)) {
        qCritical() << "QA archive creation did not create expected file";
        return false;
    }

    if (!waitForArchive(
            ArchiveService::extractArchive(
                QUrl::fromLocalFile(archivePath),
                extractDir,
                ArchiveService::ExtractConflictPolicy::KeepExisting,
                nullptr),
            "extract zip")) {
        return false;
    }
    if (!QFileInfo::exists(extractedAlpha)) {
        qCritical() << "QA archive extraction did not create expected file";
        return false;
    }

    QString conflictError;
    const QStringList conflicts = ArchiveService::listExtractionConflicts(
        QUrl::fromLocalFile(archivePath),
        extractDir,
        &conflictError);
    if (!conflictError.isEmpty() || !conflicts.contains(QStringLiteral("alpha.txt"))) {
        qCritical() << "QA archive conflict detection failed:" << conflictError << conflicts;
        return false;
    }

    {
        QFile::remove(absoluteEscapePath);
        KZip maliciousZip(traversalArchivePath);
        if (!maliciousZip.open(QIODevice::WriteOnly)) {
            qCritical() << "QA failed to create traversal archive";
            return false;
        }
        if (!maliciousZip.writeFile(QStringLiteral("../evil.txt"), QByteArray("escape\n"))) {
            qCritical() << "QA failed to write traversal archive entry";
            maliciousZip.close();
            return false;
        }
        if (!maliciousZip.writeFile(QStringLiteral("nested/../../evil2.txt"), QByteArray("escape2\n"))) {
            qCritical() << "QA failed to write nested traversal archive entry";
            maliciousZip.close();
            return false;
        }
        if (!maliciousZip.writeFile(absoluteEscapePath, QByteArray("absolute\n"))) {
            qCritical() << "QA failed to write absolute traversal archive entry";
            maliciousZip.close();
            return false;
        }
        if (!maliciousZip.close()) {
            qCritical() << "QA failed to close traversal archive";
            return false;
        }
    }

    if (!waitForArchiveFailure(
            ArchiveService::extractArchive(
                QUrl::fromLocalFile(traversalArchivePath),
                traversalExtractDir,
                ArchiveService::ExtractConflictPolicy::KeepExisting,
                nullptr),
            "reject traversal zip",
            QStringLiteral("unsafe path"))) {
        QFile::remove(absoluteEscapePath);
        return false;
    }
    if (QFileInfo::exists(escapedPath) || QFileInfo::exists(escapedPath2) || QFileInfo::exists(absoluteEscapePath)) {
        qCritical() << "QA archive traversal escaped extraction target";
        QFile::remove(absoluteEscapePath);
        return false;
    }
    QFile::remove(absoluteEscapePath);

    const QString preserveDir = fixture.filePath("archive-preserve");
    QDir().mkpath(preserveDir);
    const QString preserveTarget = QDir(preserveDir).filePath("alpha.txt");
    {
        QFile existing(preserveTarget);
        if (!existing.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            qCritical() << "QA failed to create archive conflict target";
            return false;
        }
        existing.write("old contents\n");
    }

    if (!waitForArchive(
            ArchiveService::extractArchive(
                QUrl::fromLocalFile(archivePath),
                preserveDir,
                ArchiveService::ExtractConflictPolicy::KeepExisting,
                nullptr),
            "preserve existing zip entry")) {
        return false;
    }
    QFile preserved(preserveTarget);
    if (!preserved.open(QIODevice::ReadOnly) || preserved.readAll() != QByteArray("old contents\n")) {
        qCritical() << "QA archive extraction changed existing content";
        return false;
    }

    qInfo() << "QA archive checks passed";
    return true;
}

static bool runQaDialogText() {
    QMessageBox box;
    box.setWindowTitle(QStringLiteral("KMiller Dialog Text QA"));
    box.setIcon(QMessageBox::Warning);
    box.setText(QStringLiteral("Dialog primary text must be readable."));
    box.setInformativeText(QStringLiteral("Dialog informative text must also be readable."));
    box.setStandardButtons(QMessageBox::Ok | QMessageBox::Cancel);
    box.ensurePolished();
    box.show();
    QCoreApplication::processEvents();

    const QList<QLabel *> labels = box.findChildren<QLabel *>();
    bool sawExpectedText = false;
    for (QLabel *label : labels) {
        if (label && label->isVisible() && label->text().contains(QStringLiteral("readable"), Qt::CaseInsensitive)) {
            sawExpectedText = true;
            const QColor textColor = label->palette().color(QPalette::WindowText);
            const QColor backgroundColor = label->palette().color(QPalette::Window);
            if (textColor == backgroundColor) {
                qCritical() << "QA dialog text color matches background:" << textColor << backgroundColor;
                box.close();
                return false;
            }
        }
    }
    box.close();

    if (!sawExpectedText) {
        qCritical() << "QA dialog did not expose expected text labels";
        return false;
    }

    qInfo() << "QA dialog text checks passed";
    return true;
}

static bool runQaContextMenuPolicy(const QString &fixturePath) {
    QDir fixture(fixturePath);
    if (!fixture.exists()) {
        qCritical() << "QA context menu fixture does not exist:" << fixturePath;
        return false;
    }

    const QUrl rootUrl = QUrl::fromLocalFile(fixture.absolutePath());
    const QUrl fileUrl = QUrl::fromLocalFile(fixture.filePath("alpha.txt"));
    const QUrl folderUrl = QUrl::fromLocalFile(fixture.filePath("subdir"));

    auto singleFile = PaneContextMenuPolicy::selectionContext({fileUrl}, rootUrl, true, false, false);
    auto singleFileText = PaneContextMenuPolicy::menuText(singleFile);
    if (singleFileText.open != QStringLiteral("Open")
        || singleFileText.paste != QStringLiteral("Paste")
        || singleFileText.openTerminal != QStringLiteral("Open Terminal Here")
        || !PaneContextMenuPolicy::canOpenWith(singleFile)
        || !PaneContextMenuPolicy::canRevealInParent(singleFile)) {
        qCritical() << "QA context menu single-file policy failed";
        return false;
    }
    if (PaneContextMenuPolicy::pasteDestination(singleFile) != rootUrl) {
        qCritical() << "QA context menu single-file paste destination failed";
        return false;
    }

    auto singleFolder = PaneContextMenuPolicy::selectionContext({folderUrl}, rootUrl, true, true, false);
    auto singleFolderText = PaneContextMenuPolicy::menuText(singleFolder);
    if (!singleFolderText.paste.startsWith(QStringLiteral("Move Into"))
        || !singleFolderText.openTerminal.startsWith(QStringLiteral("Open Terminal in"))
        || PaneContextMenuPolicy::pasteDestination(singleFolder) != folderUrl) {
        qCritical() << "QA context menu folder policy failed";
        return false;
    }

    auto multi = PaneContextMenuPolicy::selectionContext({fileUrl, folderUrl}, rootUrl, false, false, false);
    auto multiText = PaneContextMenuPolicy::menuText(multi);
    if (multiText.open != QStringLiteral("Open 2 Items")
        || multiText.cut != QStringLiteral("Cut 2 Items")
        || multiText.trash != QStringLiteral("Move 2 Items to Trash")
        || PaneContextMenuPolicy::canOpenWith(multi)
        || PaneContextMenuPolicy::canRename(multi)) {
        qCritical() << "QA context menu multi-selection policy failed";
        return false;
    }

    auto trashContext = PaneContextMenuPolicy::selectionContext(
        {fileUrl},
        QUrl(QStringLiteral("trash:/")),
        false,
        false,
        false);
    if (PaneContextMenuPolicy::canCreateNewFolder(trashContext)
        || PaneContextMenuPolicy::canOpenTerminal(trashContext)) {
        qCritical() << "QA context menu trash policy failed";
        return false;
    }

    auto emptyNormal = PaneContextMenuPolicy::emptySpaceContext(rootUrl, true, true);
    auto emptyNormalText = PaneContextMenuPolicy::emptySpaceMenuText(emptyNormal);
    if (!PaneContextMenuPolicy::emptySpaceCanCreateItems(emptyNormal)
        || !PaneContextMenuPolicy::emptySpaceCanOpenTerminal(emptyNormal)
        || !PaneContextMenuPolicy::emptySpaceCanPaste(emptyNormal)
        || emptyNormalText.paste != QStringLiteral("Move Items Here")) {
        qCritical() << "QA empty-space normal policy failed";
        return false;
    }

    auto emptyTrash = PaneContextMenuPolicy::emptySpaceContext(QUrl(QStringLiteral("trash:/")), true, true);
    if (!PaneContextMenuPolicy::emptySpaceShowsTrashActions(emptyTrash)
        || PaneContextMenuPolicy::emptySpaceCanCreateItems(emptyTrash)
        || PaneContextMenuPolicy::emptySpaceCanPaste(emptyTrash)) {
        qCritical() << "QA empty-space trash policy failed";
        return false;
    }

    qInfo() << "QA context menu policy checks passed";
    return true;
}

static bool runQaSearchPolicy() {
    const QUrl baseUrl = QUrl::fromLocalFile(QStringLiteral("/tmp/kmiller search base"));
    const QUrl searchUrl = PaneSearchPolicy::searchUrl(QStringLiteral("alpha beta"), baseUrl);

    if (searchUrl.scheme() != QStringLiteral("filenamesearch")) {
        qCritical() << "QA search policy produced wrong scheme:" << searchUrl;
        return false;
    }
    const QUrlQuery searchQuery(searchUrl);
    if (!searchQuery.hasQueryItem(QStringLiteral("search"))
        || !searchQuery.hasQueryItem(QStringLiteral("url"))
        || searchQuery.queryItemValue(QStringLiteral("checkContent")) != QStringLiteral("no")) {
        qCritical() << "QA search policy produced unexpected URL:" << searchUrl;
        return false;
    }
    if (!PaneSearchPolicy::statusMessage(QStringLiteral("needle")).contains(QStringLiteral("needle"))) {
        qCritical() << "QA search policy status text omitted query";
        return false;
    }
    if (!PaneSearchPolicy::activeStyleSheet().contains(QStringLiteral("#6db3ff"))) {
        qCritical() << "QA search policy active style missing expected accent";
        return false;
    }

    qInfo() << "QA search policy checks passed";
    return true;
}

static bool runQaSearchUi(const QString &fixturePath) {
    QDir fixture(fixturePath);
    if (!fixture.exists()) {
        qCritical() << "QA search UI fixture does not exist:" << fixturePath;
        return false;
    }

    const QUrl fixtureUrl = QUrl::fromLocalFile(fixture.absolutePath());
    Pane pane(fixtureUrl);
    pane.setViewMode(Pane::Miller);
    pane.show();
    pane.activateWindow();
    QCoreApplication::processEvents();

    auto *search = pane.findChild<QLineEdit *>(QStringLiteral("paneSearchBox"));
    auto *navigator = pane.findChild<KUrlNavigator *>(QStringLiteral("paneNavigator"));
    if (!search || !navigator) {
        qCritical() << "QA search UI could not find search box or navigator";
        return false;
    }

    search->setFocus(Qt::OtherFocusReason);
    search->setText(QStringLiteral("needle-kmiller-alpha"));

    QEventLoop loop;
    QTimer::singleShot(700, &loop, &QEventLoop::quit);
    loop.exec();
    QCoreApplication::processEvents();

    if (pane.currentUrl().scheme() != QStringLiteral("filenamesearch")) {
        qCritical() << "QA search UI did not enter filenamesearch mode:" << pane.currentUrl();
        return false;
    }
    if (navigator->locationUrl().scheme() == QStringLiteral("filenamesearch")) {
        qCritical() << "QA search UI exposed raw search URL in navigator:" << navigator->locationUrl();
        return false;
    }
    if (!search->hasFocus()) {
        QWidget *focused = QApplication::focusWidget();
        qCritical() << "QA search UI lost search focus to:"
                    << (focused ? focused->metaObject()->className() : "none");
        return false;
    }
    if (!pane.isSearchResultsActiveForTesting()) {
        qCritical() << "QA search UI did not activate dedicated search results view";
        return false;
    }
    if (pane.currentViewMode() != Pane::Miller) {
        qCritical() << "QA search UI changed user-facing view mode during search:" << pane.currentViewMode();
        return false;
    }

    search->clear();
    QCoreApplication::processEvents();
    if (pane.currentUrl().scheme() == QStringLiteral("filenamesearch")) {
        qCritical() << "QA search UI did not restore original folder after clearing search:" << pane.currentUrl();
        return false;
    }
    if (pane.currentViewMode() != Pane::Miller) {
        qCritical() << "QA search UI did not restore pre-search view mode:" << pane.currentViewMode();
        return false;
    }
    if (!search->hasFocus()) {
        QWidget *focused = QApplication::focusWidget();
        qCritical() << "QA search UI lost focus after clearing search to:"
                    << (focused ? focused->metaObject()->className() : "none");
        return false;
    }

    qInfo() << "QA search UI checks passed";
    return true;
}

static bool runQaArchivePolicy(const QString &fixturePath) {
    QDir fixture(fixturePath);
    if (!fixture.exists()) {
        qCritical() << "QA archive policy fixture does not exist:" << fixturePath;
        return false;
    }

    if (PaneArchivePolicy::stripKnownArchiveExtension(QStringLiteral("backup.tar.gz")) != QStringLiteral("backup")
        || PaneArchivePolicy::stripKnownArchiveExtension(QStringLiteral("photos.TGZ")) != QStringLiteral("photos")
        || PaneArchivePolicy::stripKnownArchiveExtension(QStringLiteral("notes.txt")) != QStringLiteral("notes.txt")) {
        qCritical() << "QA archive policy extension stripping failed";
        return false;
    }

    if (PaneArchivePolicy::archiveNameSelectionLength(QStringLiteral("backup.tar.gz")) != QStringLiteral("backup").size()) {
        qCritical() << "QA archive policy selection length failed";
        return false;
    }

    if (!fixture.mkdir(QStringLiteral("Existing"))) {
        qCritical() << "QA archive policy failed to create collision folder";
        return false;
    }

    const QString unique = PaneArchivePolicy::uniqueChildPath(fixture.absolutePath(), QStringLiteral("Existing"));
    if (!unique.endsWith(QStringLiteral("Existing 2"))) {
        qCritical() << "QA archive policy unique child path failed:" << unique;
        return false;
    }

    const QString fallback = PaneArchivePolicy::uniqueChildPath(fixture.absolutePath(), QStringLiteral("   "));
    if (!fallback.endsWith(QStringLiteral("Extracted"))) {
        qCritical() << "QA archive policy empty-name fallback failed:" << fallback;
        return false;
    }

    const QString conflictPreview = PaneArchivePolicy::summarizeConflictPaths(
        QStringList()
            << QStringLiteral("one.txt")
            << QStringLiteral("two.txt")
            << QStringLiteral("three.txt"),
        2);
    if (conflictPreview != QStringLiteral("one.txt\ntwo.txt\n...")) {
        qCritical() << "QA archive policy conflict summary failed:" << conflictPreview;
        return false;
    }

    qInfo() << "QA archive policy checks passed";
    return true;
}

static bool runQaFileOperationPolicy(const QString &fixturePath) {
    QDir fixture(fixturePath);
    if (!fixture.exists()) {
        qCritical() << "QA file-operation policy fixture does not exist:" << fixturePath;
        return false;
    }

    const QString alpha = fixture.filePath(QStringLiteral("alpha.txt"));
    const QString alphaCopy = fixture.filePath(QStringLiteral("alpha copy.txt"));
    const QString tarball = fixture.filePath(QStringLiteral("archive.tar.gz"));
    const QString dotfile = fixture.filePath(QStringLiteral(".bashrc"));
    const QString folder = fixture.filePath(QStringLiteral("subdir"));

    QFile alphaCopyFile(alphaCopy);
    if (!alphaCopyFile.open(QIODevice::WriteOnly)) {
        qCritical() << "QA file-operation policy failed to create copy collision";
        return false;
    }
    alphaCopyFile.close();

    QFile tarballFile(tarball);
    if (!tarballFile.open(QIODevice::WriteOnly)) {
        qCritical() << "QA file-operation policy failed to create tarball";
        return false;
    }
    tarballFile.close();

    QFile dotfileFile(dotfile);
    if (!dotfileFile.open(QIODevice::WriteOnly)) {
        qCritical() << "QA file-operation policy failed to create dotfile";
        return false;
    }
    dotfileFile.close();

    const QList<QPair<QUrl, QUrl>> ops = PaneFileOperationCoordinator::duplicateOperationsForUrls({
        QUrl::fromLocalFile(alpha),
        QUrl::fromLocalFile(tarball),
        QUrl::fromLocalFile(dotfile),
        QUrl::fromLocalFile(folder)
    });

    QStringList targets;
    for (const auto &op : ops) {
        targets.append(QFileInfo(op.second.toLocalFile()).fileName());
    }

    if (!targets.contains(QStringLiteral("alpha copy 2.txt"))
        || !targets.contains(QStringLiteral("archive copy.tar.gz"))
        || !targets.contains(QStringLiteral(".bashrc copy"))
        || !targets.contains(QStringLiteral("subdir copy"))) {
        qCritical() << "QA file-operation policy duplicate target names failed:" << targets;
        return false;
    }

    qInfo() << "QA file-operation policy checks passed";
    return true;
}

static bool runQaSymlinkDisplayPolicy() {
    if (SymlinkItemDelegate::decoratedText(QStringLiteral("folder"), SymlinkItemDelegate::LinkState::None, 0)
            != QStringLiteral("folder")
        || SymlinkItemDelegate::decoratedText(QStringLiteral("folder"), SymlinkItemDelegate::LinkState::Link, 0)
            != QStringLiteral("folder")
        || SymlinkItemDelegate::decoratedText(QStringLiteral("folder"), SymlinkItemDelegate::LinkState::BrokenLink, 0)
            != QStringLiteral("folder [broken link]")
        || SymlinkItemDelegate::decoratedText(QStringLiteral("folder"), SymlinkItemDelegate::LinkState::Link, 1)
            != QStringLiteral("folder")
        || SymlinkItemDelegate::isItalicForState(SymlinkItemDelegate::LinkState::None, 0)
        || !SymlinkItemDelegate::isItalicForState(SymlinkItemDelegate::LinkState::Link, 0)
        || !SymlinkItemDelegate::isItalicForState(SymlinkItemDelegate::LinkState::BrokenLink, 0)
        || SymlinkItemDelegate::isItalicForState(SymlinkItemDelegate::LinkState::Link, 1)) {
        qCritical() << "QA symlink display policy failed";
        return false;
    }

    qInfo() << "QA symlink display policy checks passed";
    return true;
}

static bool runQaSettingsApplier(const QString &fixturePath) {
    QDir fixture(fixturePath);
    if (!fixture.exists()) {
        qCritical() << "QA settings fixture does not exist:" << fixturePath;
        return false;
    }

    Pane pane(QUrl::fromLocalFile(fixture.absolutePath()));
    pane.setFollowSymlinks(false);
    if (pane.canNavigateIntoDirectoryForTesting(QUrl::fromLocalFile(fixture.filePath("link-to-subdir")))) {
        qCritical() << "QA settings applier follow-symlinks=false failed";
        return false;
    }

    pane.setFollowSymlinks(true);
    if (!pane.canNavigateIntoDirectoryForTesting(QUrl::fromLocalFile(fixture.filePath("link-to-subdir")))) {
        qCritical() << "QA settings applier follow-symlinks=true failed";
        return false;
    }

    pane.setShowHiddenFiles(true);
    if (!pane.showHiddenFiles()) {
        qCritical() << "QA settings applier show-hidden state failed";
        return false;
    }
    pane.setShowThumbnails(false);
    pane.setMillerColumnWidth(180);

    qInfo() << "QA settings applier checks passed";
    return true;
}
#endif

int main(int argc, char *argv[]) {
    // KIO threaded local workers can deadlock during immediate view teardown
    // (directory listings and Places free-space jobs). Use KIO's supported
    // process isolation by default, before any Qt/KIO initialization. Explicit
    // administrator/user overrides remain authoritative. This is app-local.
    if (!qEnvironmentVariableIsSet("KIO_ENABLE_WORKER_THREADS")) {
        qputenv("KIO_ENABLE_WORKER_THREADS", "0");
    }
    QApplication app(argc, argv);
    app.setApplicationName("KMiller");
    app.setOrganizationName("DiamondEyesFox");
    app.setApplicationVersion(KMILLER_VERSION_STR);
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("kmiller"), QIcon(QStringLiteral(":/icons/kmiller.png"))));
    app.setStyleSheet(DialogUtils::readableMessageBoxStyleSheet());

    QCommandLineParser parser;
    parser.setApplicationDescription("Finder-style file manager with Miller Columns and Quick Look");
    parser.addVersionOption();
    parser.addHelpOption();
#ifdef KMILLER_ENABLE_QA
    QCommandLineOption qaWorkerPolicyOption("qa-worker-policy", "Report effective KIO worker policy without starting file jobs.");
    parser.addOption(qaWorkerPolicyOption);
#endif

    // Portal mode option
    QCommandLineOption portalOption(
        QStringList() << "portal",
        "Run as xdg-desktop-portal FileChooser backend"
    );
    parser.addOption(portalOption);

    QCommandLineOption appIdOption(
        QStringList() << "app-id",
        "Override the Wayland app id / desktop file name for this instance.",
        "app-id"
    );
    parser.addOption(appIdOption);

    QCommandLineOption pathOption(
        QStringList() << "path",
        "Open KMiller at the given local folder path.",
        "path"
    );
    parser.addOption(pathOption);
    parser.addPositionalArgument("path", "Local folder or file to open (a file opens its parent).", "[path]");
#ifdef KMILLER_ENABLE_QA
    QCommandLineOption qaStartupLocationOption("qa-startup-location",
        "Report the resolved normal-startup URL without opening a window.");
    parser.addOption(qaStartupLocationOption);

    QCommandLineOption qaFixtureOption(
        QStringList() << "qa-fixture",
        "Run noninteractive QA operations against the given disposable fixture path and exit.",
        "path"
    );
    parser.addOption(qaFixtureOption);

    QCommandLineOption qaUiLogicOption(
        QStringList() << "qa-ui-logic",
        "Run noninteractive UI logic checks against the given disposable fixture path and exit.",
        "path"
    );
    parser.addOption(qaUiLogicOption);
    QCommandLineOption qaUiRegressionsOption("qa-ui-regressions",
        "Run Miller-first UI regressions in a disposable fixture.", "path");
    parser.addOption(qaUiRegressionsOption);
    QCommandLineOption qaQuickLookOption("qa-quicklook", "Run disposable Quick Look widget regressions.", "path");
    parser.addOption(qaQuickLookOption);

    QCommandLineOption qaOpenWithOption(
        QStringList() << "qa-open-with",
        "Run noninteractive Open With app-discovery QA against the given local file and exit.",
        "path"
    );
    parser.addOption(qaOpenWithOption);

    QCommandLineOption qaArchiveOption(
        QStringList() << "qa-archive",
        "Run noninteractive archive create/extract/conflict QA against the given disposable fixture path and exit.",
        "path"
    );
    parser.addOption(qaArchiveOption);

    QCommandLineOption qaDialogTextOption(
        QStringList() << "qa-dialog-text",
        "Run noninteractive dialog text readability QA and exit."
    );
    parser.addOption(qaDialogTextOption);

    QCommandLineOption qaContextMenuPolicyOption(
        QStringList() << "qa-context-menu-policy",
        "Run noninteractive context menu policy QA against the given disposable fixture path and exit.",
        "path"
    );
    parser.addOption(qaContextMenuPolicyOption);

    QCommandLineOption qaSearchPolicyOption(
        QStringList() << "qa-search-policy",
        "Run noninteractive search policy QA and exit."
    );
    parser.addOption(qaSearchPolicyOption);

    QCommandLineOption qaSearchUiOption(
        QStringList() << "qa-search-ui",
        "Run noninteractive search focus/navigation UI QA against the given disposable fixture path and exit.",
        "path"
    );
    parser.addOption(qaSearchUiOption);

    QCommandLineOption qaArchivePolicyOption(
        QStringList() << "qa-archive-policy",
        "Run noninteractive archive naming/path policy QA against the given disposable fixture path and exit.",
        "path"
    );
    parser.addOption(qaArchivePolicyOption);

    QCommandLineOption qaFileOperationPolicyOption(
        QStringList() << "qa-file-operation-policy",
        "Run noninteractive file-operation policy QA against the given disposable fixture path and exit.",
        "path"
    );
    parser.addOption(qaFileOperationPolicyOption);

    QCommandLineOption qaLocalFilePolicyOption(
        QStringList() << "qa-local-file-policy",
        "Run noninteractive local-file/unsupported-location policy QA against the given disposable fixture path and exit.",
        "path"
    );
    parser.addOption(qaLocalFilePolicyOption);

    QCommandLineOption qaSymlinkDisplayPolicyOption(
        QStringList() << "qa-symlink-display-policy",
        "Run noninteractive symlink display policy QA and exit."
    );
    parser.addOption(qaSymlinkDisplayPolicyOption);

    QCommandLineOption qaSettingsApplierOption(
        QStringList() << "qa-settings-applier",
        "Run noninteractive settings applier QA against the given disposable fixture path and exit.",
        "path"
    );
    parser.addOption(qaSettingsApplierOption);
#endif

    parser.process(app);
#ifdef KMILLER_ENABLE_QA
    if (parser.isSet(qaWorkerPolicyOption)) {
        fprintf(stdout, "KIO_ENABLE_WORKER_THREADS=%s\n", qgetenv("KIO_ENABLE_WORKER_THREADS").constData());
        return 0;
    }
#endif

    if (parser.isSet(appIdOption)) {
        const QString appId = parser.value(appIdOption).trimmed();
        if (!appId.isEmpty()) {
            QGuiApplication::setDesktopFileName(appId);
        }
    }

    if (parser.isSet(portalOption)) {
        // Portal mode: register D-Bus service and wait for requests
        qDebug() << "Starting KMiller in FileChooser portal mode...";

        FileChooserPortal portal;
        if (!portal.registerService()) {
            qCritical() << "Failed to register FileChooser portal service";
            return 1;
        }

        qDebug() << "FileChooser portal ready, waiting for requests...";
        return app.exec();
    }

#ifdef KMILLER_ENABLE_QA
    const QList<const QCommandLineOption *> sandboxedQaOptions = {
        &qaFixtureOption, &qaQuickLookOption, &qaUiRegressionsOption, &qaUiLogicOption,
        &qaOpenWithOption, &qaArchiveOption, &qaDialogTextOption,
        &qaContextMenuPolicyOption, &qaSearchPolicyOption, &qaSearchUiOption,
        &qaArchivePolicyOption, &qaFileOperationPolicyOption, &qaLocalFilePolicyOption,
        &qaSymlinkDisplayPolicyOption, &qaSettingsApplierOption
    };
    bool sandboxedQaRequested = false;
    QString sandboxedQaPath;
    for (const QCommandLineOption *option : sandboxedQaOptions) {
        if (!parser.isSet(*option)) continue;
        sandboxedQaRequested = true;
        if (!parser.value(*option).isEmpty()) sandboxedQaPath = parser.value(*option);
        break;
    }
    if (sandboxedQaRequested) {
        QString sandboxError;
        if (!qaSandboxBoundaryAllows(sandboxedQaPath, &sandboxError)) {
            fprintf(stderr, "%s\n", qPrintable(sandboxError));
            return 2;
        }
    }

    if (parser.isSet(qaFixtureOption)) {
        return runQaFixture(parser.value(qaFixtureOption)) ? 0 : 1;
    }

    if (parser.isSet(qaQuickLookOption)) {
        return runQuickLookQa(parser.value(qaQuickLookOption)) ? 0 : 1;
    }

    if (parser.isSet(qaUiRegressionsOption)) {
        return runUiRegressionQa(parser.value(qaUiRegressionsOption)) ? 0 : 1;
    }

    if (parser.isSet(qaUiLogicOption)) {
        return runQaUiLogic(parser.value(qaUiLogicOption)) ? 0 : 1;
    }

    if (parser.isSet(qaOpenWithOption)) {
        return runQaOpenWith(parser.value(qaOpenWithOption)) ? 0 : 1;
    }

    if (parser.isSet(qaArchiveOption)) {
        return runQaArchive(parser.value(qaArchiveOption)) ? 0 : 1;
    }

    if (parser.isSet(qaDialogTextOption)) {
        return runQaDialogText() ? 0 : 1;
    }

    if (parser.isSet(qaContextMenuPolicyOption)) {
        return runQaContextMenuPolicy(parser.value(qaContextMenuPolicyOption)) ? 0 : 1;
    }

    if (parser.isSet(qaSearchPolicyOption)) {
        return runQaSearchPolicy() ? 0 : 1;
    }

    if (parser.isSet(qaSearchUiOption)) {
        return runQaSearchUi(parser.value(qaSearchUiOption)) ? 0 : 1;
    }

    if (parser.isSet(qaArchivePolicyOption)) {
        return runQaArchivePolicy(parser.value(qaArchivePolicyOption)) ? 0 : 1;
    }

    if (parser.isSet(qaFileOperationPolicyOption)) {
        return runQaFileOperationPolicy(parser.value(qaFileOperationPolicyOption)) ? 0 : 1;
    }

    if (parser.isSet(qaLocalFilePolicyOption)) {
        return runQaLocalFilePolicy(parser.value(qaLocalFilePolicyOption)) ? 0 : 1;
    }

    if (parser.isSet(qaSymlinkDisplayPolicyOption)) {
        return runQaSymlinkDisplayPolicy() ? 0 : 1;
    }

    if (parser.isSet(qaSettingsApplierOption)) {
        return runQaSettingsApplier(parser.value(qaSettingsApplierOption)) ? 0 : 1;
    }
#endif

    // Normal file manager mode
    QUrl initialUrl = QUrl::fromLocalFile("/");
    const QStringList positional = parser.positionalArguments();
    if (positional.size() > 1) parser.showHelp(1);
    const QString requestedPath = parser.isSet(pathOption) ? parser.value(pathOption)
        : positional.value(0);
    if (!requestedPath.isEmpty()) {
        const QFileInfo fi(requestedPath);
        if (fi.exists()) {
            initialUrl = QUrl::fromLocalFile(fi.isDir() ? fi.absoluteFilePath() : fi.absolutePath());
        }
    }
#ifdef KMILLER_ENABLE_QA
    if (parser.isSet(qaStartupLocationOption)) {
        fprintf(stdout, "%s\n", qPrintable(initialUrl.toString(QUrl::FullyEncoded)));
        return 0;
    }
#endif

    const bool allowRestoreTabs = requestedPath.isEmpty();
    MainWindow w(initialUrl, allowRestoreTabs);
    w.show();
    return app.exec();
}
