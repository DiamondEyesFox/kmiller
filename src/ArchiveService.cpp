#include "ArchiveService.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QSet>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtConcurrent/QtConcurrentRun>

#include <K7Zip>
#include <KArchive>
#include <KArchiveEntry>
#include <KArchiveFile>
#include <KArchiveDirectory>
#include <KTar>
#include <KZip>

#include <memory>
#include <algorithm>
#include <vector>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <cerrno>

namespace {

struct ArchiveJobResult {
    bool success = false;
    QString errorMessage;
};

struct ArchiveConflict {
    QString relativePath;
    QString absolutePath;
};

enum class ArchiveFormat {
    Unknown,
    Zip,
    SevenZip,
    Tar,
    TarGz,
    TarBz2,
    TarXz,
    TarZstd,
    TarLzip,
    Rar,
};

ArchiveFormat archiveFormatForPath(const QString &path) {
    const QString lowerPath = path.toLower();

    if (lowerPath.endsWith(".tar.gz") || lowerPath.endsWith(".tgz")) {
        return ArchiveFormat::TarGz;
    }
    if (lowerPath.endsWith(".tar.bz2") || lowerPath.endsWith(".tbz2") || lowerPath.endsWith(".tbz")) {
        return ArchiveFormat::TarBz2;
    }
    if (lowerPath.endsWith(".tar.xz") || lowerPath.endsWith(".txz")) {
        return ArchiveFormat::TarXz;
    }
    if (lowerPath.endsWith(".tar.zst") || lowerPath.endsWith(".tzst")) {
        return ArchiveFormat::TarZstd;
    }
    if (lowerPath.endsWith(".tar.lz") || lowerPath.endsWith(".tlz")) {
        return ArchiveFormat::TarLzip;
    }
    if (lowerPath.endsWith(".7z")) {
        return ArchiveFormat::SevenZip;
    }
    if (lowerPath.endsWith(".zip")) {
        return ArchiveFormat::Zip;
    }
    if (lowerPath.endsWith(".tar")) {
        return ArchiveFormat::Tar;
    }
    if (lowerPath.endsWith(".rar")) {
        return ArchiveFormat::Rar;
    }

    return ArchiveFormat::Unknown;
}

// Linux no-replace rename: unlike QFile::rename, never falls back to copying.
bool renameNoReplace(const QString &from, const QString &to) {
    return ::syscall(SYS_renameat2, AT_FDCWD, QFile::encodeName(from).constData(),
                     AT_FDCWD, QFile::encodeName(to).constData(), RENAME_NOREPLACE) == 0;
}

bool pathExistsOrIsSymlink(const QString &path) {
    const QFileInfo info(path);
    return info.exists() || info.isSymLink();
}

QString formatOpenError(const QString &archivePath, const QString &errorString) {
    const QString message = errorString.trimmed();
    if (!message.isEmpty()) {
        return message;
    }

    return QStringLiteral("Failed to open archive \"%1\".").arg(QFileInfo(archivePath).fileName());
}

std::unique_ptr<KArchive> createArchiveHandler(const QString &archivePath, ArchiveFormat format) {
    switch (format) {
    case ArchiveFormat::Zip:
        return std::make_unique<KZip>(archivePath);
    case ArchiveFormat::SevenZip:
        return std::make_unique<K7Zip>(archivePath);
    case ArchiveFormat::Tar:
        return std::make_unique<KTar>(archivePath);
    case ArchiveFormat::TarGz:
        return std::make_unique<KTar>(archivePath, QStringLiteral("application/gzip"));
    case ArchiveFormat::TarBz2:
        return std::make_unique<KTar>(archivePath, QStringLiteral("application/x-bzip"));
    case ArchiveFormat::TarXz:
        return std::make_unique<KTar>(archivePath, QStringLiteral("application/x-xz"));
    case ArchiveFormat::TarZstd:
        return std::make_unique<KTar>(archivePath, QStringLiteral("application/zstd"));
    case ArchiveFormat::TarLzip:
        return std::make_unique<KTar>(archivePath, QStringLiteral("application/x-lzip"));
    case ArchiveFormat::Unknown:
    case ArchiveFormat::Rar:
        return nullptr;
    }

    return nullptr;
}

bool openArchiveForReading(const QString &archivePath,
                           std::unique_ptr<KArchive> *archiveOut,
                           const KArchiveDirectory **rootDirectoryOut,
                           QString *errorMessage) {
    if (!archiveOut || !rootDirectoryOut) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Internal archive error.");
        }
        return false;
    }

    const ArchiveFormat format = archiveFormatForPath(archivePath);
    if (format == ArchiveFormat::Unknown) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("That archive format is not supported yet.");
        }
        return false;
    }
    if (format == ArchiveFormat::Rar) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Conflict preview is not available for RAR archives.");
        }
        return false;
    }

    std::unique_ptr<KArchive> archive = createArchiveHandler(archivePath, format);
    if (!archive) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not initialize the selected archive format.");
        }
        return false;
    }

    if (!archive->open(QIODevice::ReadOnly)) {
        if (errorMessage) {
            *errorMessage = formatOpenError(archivePath, archive->errorString());
        }
        return false;
    }

    const KArchiveDirectory *rootDirectory = archive->directory();
    if (!rootDirectory) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("The archive did not expose a readable directory tree.");
        }
        archive->close();
        return false;
    }

    *archiveOut = std::move(archive);
    *rootDirectoryOut = rootDirectory;
    return true;
}

void appendConflictIfNeeded(const KArchiveEntry *entry,
                            const QString &relativePath,
                            const QString &destinationPath,
                            QList<ArchiveConflict> *conflicts,
                            QSet<QString> *seenPaths) {
    if (!entry || !conflicts || !seenPaths) {
        return;
    }

    const QString absolutePath = QDir(destinationPath).filePath(relativePath);
    const QFileInfo targetInfo(absolutePath);
    const bool targetExists = targetInfo.exists() || targetInfo.isSymLink();
    const bool targetIsDirectory = targetInfo.isDir() && !targetInfo.isSymLink();
    const bool targetIsSymlink = targetInfo.isSymLink();

    bool conflict = false;
    if (entry->isDirectory()) {
        conflict = targetExists && (!targetIsDirectory || targetIsSymlink);
    } else {
        conflict = targetExists;
    }

    if (!conflict || seenPaths->contains(absolutePath)) {
        return;
    }

    conflicts->append({relativePath, absolutePath});
    seenPaths->insert(absolutePath);
}

void collectArchiveConflicts(const KArchiveDirectory *directory,
                             const QString &relativePrefix,
                             const QString &destinationPath,
                             QList<ArchiveConflict> *conflicts,
                             QSet<QString> *seenPaths) {
    if (!directory || !conflicts || !seenPaths) {
        return;
    }

    QStringList entryNames = directory->entries();
    std::sort(entryNames.begin(), entryNames.end());

    for (const QString &entryName : entryNames) {
        const KArchiveEntry *entry = directory->entry(entryName);
        if (!entry) {
            continue;
        }

        const QString relativePath = relativePrefix.isEmpty()
            ? entryName
            : QStringLiteral("%1/%2").arg(relativePrefix, entryName);

        appendConflictIfNeeded(entry, relativePath, destinationPath, conflicts, seenPaths);
        if (entry->isDirectory()) {
            collectArchiveConflicts(
                static_cast<const KArchiveDirectory *>(entry),
                relativePath,
                destinationPath,
                conflicts,
                seenPaths);
        }
    }
}

QList<ArchiveConflict> listExtractionConflictsImpl(const QString &archivePath,
                                                   const QString &destinationPath,
                                                   QString *errorMessage) {
    QList<ArchiveConflict> conflicts;

    std::unique_ptr<KArchive> archive;
    const KArchiveDirectory *rootDirectory = nullptr;
    if (!openArchiveForReading(archivePath, &archive, &rootDirectory, errorMessage)) {
        return conflicts;
    }

    QSet<QString> seenPaths;
    collectArchiveConflicts(rootDirectory, QString(), destinationPath, &conflicts, &seenPaths);

    archive->close();
    return conflicts;
}

bool movePathForArchiveBackup(const QString &sourcePath, const QString &backupPath, QString *errorMessage) {
    QFileInfo sourceInfo(sourcePath);
    if (!sourceInfo.exists() && !sourceInfo.isSymLink()) {
        return true;
    }

    QDir backupParent(QFileInfo(backupPath).absolutePath());
    if (!backupParent.exists() && !backupParent.mkpath(QStringLiteral("."))) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Could not create archive replacement backup folder.");
        }
        return false;
    }

    if (renameNoReplace(sourcePath, backupPath)) {
        return true;
    }

    if (errorMessage) {
        *errorMessage = QStringLiteral("Could not move existing item \"%1\" aside before archive replacement.").arg(sourcePath);
    }
    return false;
}

bool restoreArchiveBackups(const QList<QPair<QString, QString>> &backups, QString *errorMessage) {
    bool ok = true;
    for (auto it = backups.crbegin(); it != backups.crend(); ++it) {
        const QString originalPath = it->first;
        const QString backupPath = it->second;

        if (!pathExistsOrIsSymlink(backupPath)) {
            continue;
        }

        // Never delete an unexpected destination to recover an original.
        if (!renameNoReplace(backupPath, originalPath)) {
            ok = false;
            if (errorMessage) {
                *errorMessage += QStringLiteral(" Could not restore %1; original retained at %2.")
                                     .arg(originalPath, backupPath);
            }
        }
    }
    return ok;
}

bool archiveEntryPathIsSafe(const QString &relativePath) {
    if (relativePath.isEmpty()) {
        return true;
    }

    const QStringList parts = relativePath.split(QLatin1Char('/'));
    return !QDir::isAbsolutePath(relativePath)
        && !relativePath.contains(QChar::Null)
        && !parts.contains(QStringLiteral(".."))
        && !parts.contains(QStringLiteral("."))
        && !parts.contains(QString());
}

void collectUnsafeArchiveEntries(const KArchiveDirectory *directory,
                                 const QString &relativePrefix,
                                 QStringList *unsafeEntries) {
    if (!directory || !unsafeEntries) {
        return;
    }

    const QStringList entryNames = directory->entries();
    for (const QString &entryName : entryNames) {
        const KArchiveEntry *entry = directory->entry(entryName);
        if (!entry) {
            continue;
        }

        const QString relativePath = relativePrefix.isEmpty()
            ? entryName
            : QStringLiteral("%1/%2").arg(relativePrefix, entryName);

        if (!archiveEntryPathIsSafe(relativePath) || !entry->symLinkTarget().isEmpty()
            || (!entry->isDirectory() && !entry->isFile())) {
            unsafeEntries->append(relativePath);
            continue;
        }

        if (entry->isDirectory()) {
            collectUnsafeArchiveEntries(
                static_cast<const KArchiveDirectory *>(entry),
                relativePath,
                unsafeEntries);
        }
    }
}

bool validateArchiveEntryPaths(const KArchiveDirectory *rootDirectory, QString *errorMessage) {
    QStringList unsafeEntries;
    collectUnsafeArchiveEntries(rootDirectory, QString(), &unsafeEntries);
    if (unsafeEntries.isEmpty()) {
        return true;
    }

    if (errorMessage) {
        const QString first = unsafeEntries.first();
        *errorMessage = QStringLiteral("Archive contains an unsafe path, symbolic link, or unsupported entry and was not extracted: %1").arg(first);
    }
    return false;
}

// Hold directory descriptors throughout the transaction. All destination traversal
// uses O_NOFOLLOW, including ancestors; /proc paths below refer to pinned fds.
struct ArchiveDirectoryFd {
    int fd;
    explicit ArchiveDirectoryFd(int value) : fd(value) {}
    ~ArchiveDirectoryFd() { if (fd >= 0) ::close(fd); }
    ArchiveDirectoryFd(const ArchiveDirectoryFd &) = delete;
    ArchiveDirectoryFd &operator=(const ArchiveDirectoryFd &) = delete;
    QString path() const { return QStringLiteral("/proc/self/fd/%1").arg(fd); }
};

int openArchiveDestination(const QString &path, bool create) {
    const QString absolute = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    int fd = ::open("/", O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    for (const QString &part : absolute.split(QLatin1Char('/'), Qt::SkipEmptyParts)) {
        if (fd < 0) return -1;
        const QByteArray name = QFile::encodeName(part);
        if (create && ::mkdirat(fd, name.constData(), 0755) != 0 && errno != EEXIST) {
            ::close(fd);
            return -1;
        }
        const int next = ::openat(fd, name.constData(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
        ::close(fd);
        fd = next;
    }
    return fd;
}

ArchiveJobResult createArchiveImpl(const QStringList &sourcePaths, const QString &archivePath) {
    if (sourcePaths.isEmpty()) {
        return {false, QStringLiteral("There is nothing to compress.")};
    }

    const ArchiveFormat format = archiveFormatForPath(archivePath);
    if (format == ArchiveFormat::Unknown || format == ArchiveFormat::Rar) {
        return {
            false,
            QStringLiteral("Unsupported archive format. Use .zip, .7z, .tar, .tar.gz, .tar.bz2, or .tar.xz.")
        };
    }

    const QFileInfo archiveInfo(archivePath);
    QDir outputDir(archiveInfo.absolutePath());
    if (!outputDir.exists()) {
        return {false, QStringLiteral("The archive destination folder does not exist.")};
    }

    if (pathExistsOrIsSymlink(archivePath)) {
        return {false, QStringLiteral("The archive output already exists; choose a new name.")};
    }
    const QString outputParent = outputDir.canonicalPath();
    for (const QString &sourcePath : sourcePaths) {
        const QFileInfo source(sourcePath);
        if (!source.exists() || !source.isReadable()) {
            return {false, QStringLiteral("Archive input does not exist or is unreadable: %1").arg(sourcePath)};
        }
        const QString canonical = source.canonicalFilePath();
        if (source.isDir() && (outputParent == canonical
            || outputParent.startsWith(canonical.endsWith(QLatin1Char('/')) ? canonical : canonical + QLatin1Char('/')))) {
            return {false, QStringLiteral("The archive output cannot be inside a source directory.")};
        }
    }
    ArchiveDirectoryFd outputFd(openArchiveDestination(archiveInfo.absolutePath(), false));
    if (outputFd.fd < 0) {
        return {false, QStringLiteral("Archive output folder is inaccessible or contains a symbolic link.")};
    }
    QTemporaryFile temporary(outputFd.path() + QStringLiteral("/.kmiller-create-XXXXXX"));
    if (!temporary.open()) {
        return {false, QStringLiteral("Could not create a private archive output file.")};
    }
    const QString temporaryPath = temporary.fileName();
    temporary.close();
    std::unique_ptr<KArchive> archive = createArchiveHandler(temporaryPath, format);
    if (!archive || !archive->open(QIODevice::WriteOnly)) {
        return {false, QStringLiteral("Could not open the temporary archive output.")};
    }

    for (const QString &sourcePath : sourcePaths) {
        const QFileInfo sourceInfo(sourcePath);
        if (!sourceInfo.exists()) {
            archive->close();
            return {false, QStringLiteral("\"%1\" no longer exists.").arg(sourcePath)};
        }

        QString destName = sourceInfo.fileName();
        if (destName.isEmpty()) {
            destName = QDir(sourcePath).dirName();
        }

        const bool added = sourceInfo.isDir()
            ? archive->addLocalDirectory(sourcePath, destName)
            : archive->addLocalFile(sourcePath, destName);
        if (!added) {
            const QString error = archive->errorString().trimmed();
            archive->close();
            return {
                false,
                error.isEmpty()
                    ? QStringLiteral("Failed to add \"%1\" to the archive.").arg(destName)
                    : error
            };
        }
    }

    if (!archive->close()) {
        return {false, formatOpenError(archivePath, archive->errorString())};
    }

    // Publish only a complete, closed archive; a racing output is never replaced.
    if (!renameNoReplace(temporaryPath, outputFd.path() + QLatin1Char('/') + archiveInfo.fileName())) {
        return {false, QStringLiteral("Could not publish archive without replacing an existing output.")};
    }
    return {true, QString()};
}

struct ArchiveExtractionTransaction {
    std::vector<std::unique_ptr<ArchiveDirectoryFd>> directories;
    QList<QPair<QString, QString>> backups;
    QList<QPair<QString, bool>> created;
    QString backupRoot;
    QString error;

    int hold(int fd) {
        if (fd >= 0) directories.push_back(std::make_unique<ArchiveDirectoryFd>(fd));
        return fd;
    }
};

bool extractDirectorySafely(const KArchiveDirectory *directory, int destinationFd,
                            ArchiveService::ExtractConflictPolicy policy,
                            ArchiveExtractionTransaction &transaction) {
    QStringList names = directory->entries();
    std::sort(names.begin(), names.end());
    for (const QString &name : names) {
        // Entry names must be single components, not merely lexically contained paths.
        if (name.contains(QLatin1Char('/')) || !archiveEntryPathIsSafe(name)) {
            transaction.error = QStringLiteral("Unsafe archive entry: %1").arg(name);
            return false;
        }
        const KArchiveEntry *entry = directory->entry(name);
        if (!entry) return false;
        const QByteArray encoded = QFile::encodeName(name);
        const QString target = QStringLiteral("/proc/self/fd/%1/%2").arg(destinationFd).arg(name);
        struct stat info;
        const bool exists = ::fstatat(destinationFd, encoded.constData(), &info, AT_SYMLINK_NOFOLLOW) == 0;
        if (!exists && errno != ENOENT) return false;
        if (exists && S_ISLNK(info.st_mode)) {
            transaction.error = QStringLiteral("Refusing extraction through or onto a destination symbolic link: %1").arg(name);
            return false;
        }
        const bool mergeDirectory = exists && entry->isDirectory() && S_ISDIR(info.st_mode);
        if (exists && !mergeDirectory) {
            if (policy == ArchiveService::ExtractConflictPolicy::KeepExisting) continue;
            const QString backup = transaction.backupRoot + QLatin1Char('/') + QString::number(transaction.backups.size());
            // Persist a human-usable name map before moving an original. Numbered
            // slots are private and collision-free, but must remain recoverable.
            QFile manifest(transaction.backupRoot + QStringLiteral("/recovery.jsonl"));
            const QByteArray record = QJsonDocument(QJsonObject{
                {QStringLiteral("original"), QFileInfo(target).canonicalFilePath()},
                {QStringLiteral("backup"), QFileInfo(backup).fileName()}
            }).toJson(QJsonDocument::Compact) + '\n';
            if (!manifest.open(QIODevice::WriteOnly | QIODevice::Append)
                || manifest.write(record) != record.size() || !manifest.flush()) return false;
            if (!movePathForArchiveBackup(target, backup, &transaction.error)) return false;
            transaction.backups.append({target, backup});
        }
        if (entry->isDirectory()) {
            if (!mergeDirectory) {
                if (::mkdirat(destinationFd, encoded.constData(), 0755) != 0) return false;
                transaction.created.append({target, true});
            }
            const int child = transaction.hold(::openat(destinationFd, encoded.constData(),
                O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
            if (child < 0 || !extractDirectorySafely(static_cast<const KArchiveDirectory *>(entry), child, policy, transaction)) return false;
        } else {
            // Decode into a private file, never open a destination inode for writing.
            // This also protects existing hard links and racing KeepExisting targets.
            QTemporaryFile file(transaction.backupRoot + QStringLiteral("/new-XXXXXX"));
            if (!file.open()) return false;
            const auto *archiveFile = static_cast<const KArchiveFile *>(entry);
            std::unique_ptr<QIODevice> input(archiveFile->createDevice());
            if (!input) return false;
            qint64 total = 0;
            char buffer[65536];
            while (true) {
                const qint64 count = input->read(buffer, sizeof(buffer));
                if (count < 0) return false;
                if (count == 0) break;
                if (file.write(buffer, count) != count) return false;
                total += count;
            }
            if (total != archiveFile->size() || !file.flush()) return false;
            // Retain ordinary file mode bits, never setuid/setgid/sticky privileges.
            if (::fchmod(file.handle(), entry->permissions() & 0777) != 0) return false;
            file.close();
            if (!renameNoReplace(file.fileName(), target)) {
                if (errno == EEXIST && policy == ArchiveService::ExtractConflictPolicy::KeepExisting) continue;
                return false;
            }
            transaction.created.append({target, false});
        }
    }
    return true;
}

// Shared failure path: leave private originals intact whenever recovery is incomplete.
bool rollbackArchiveExtraction(ArchiveExtractionTransaction &transaction, QTemporaryDir &workspace,
                               QString *error) {
    bool cleaned = true;
    for (auto it = transaction.created.crbegin(); it != transaction.created.crend(); ++it) {
        const QByteArray path = QFile::encodeName(it->first);
        if (::unlinkat(AT_FDCWD, path.constData(), it->second ? AT_REMOVEDIR : 0) != 0 && errno != ENOENT) cleaned = false;
    }
    QString restoreError;
    const bool restored = restoreArchiveBackups(transaction.backups, &restoreError);
    if (!restored || !cleaned) {
        workspace.setAutoRemove(false);
        *error += QStringLiteral(" Recovery incomplete. Original backups retained in %1.%2")
                      .arg(QFileInfo(workspace.path()).canonicalFilePath(), restoreError);
        return false;
    }
    return true;
}

ArchiveJobResult extractArchiveImpl(const QString &archivePath,
                                    const QString &destinationPath,
                                    ArchiveService::ExtractConflictPolicy conflictPolicy) {
    if (archiveFormatForPath(archivePath) == ArchiveFormat::Rar) {
        return {false, QStringLiteral("RAR extraction is disabled: external extractors do not provide validated path containment.")};
    }
    QString error;
    std::unique_ptr<KArchive> archive;
    const KArchiveDirectory *rootDirectory = nullptr;
    if (!openArchiveForReading(archivePath, &archive, &rootDirectory, &error)
        || !validateArchiveEntryPaths(rootDirectory, &error)) return {false, error};

    ArchiveExtractionTransaction transaction;
    const int rootFd = transaction.hold(openArchiveDestination(destinationPath, true));
    if (rootFd < 0) {
        return {false, QStringLiteral("Extraction folder is inaccessible or contains a symbolic link.")};
    }
    QTemporaryDir workspace(QStringLiteral("/proc/self/fd/%1/.kmiller-archive-XXXXXX").arg(rootFd));
    if (!workspace.isValid()) return {false, QStringLiteral("Could not create private archive backup folder.")};
    if (rootDirectory->entry(QFileInfo(workspace.path()).fileName())) {
        return {false, QStringLiteral("Archive entry conflicts with the private operation folder.")};
    }
    transaction.backupRoot = workspace.path();
    const bool extracted = extractDirectorySafely(rootDirectory, rootFd, conflictPolicy, transaction);
    const bool closed = archive->close();
    if (!extracted || !closed) {
        error = transaction.error.isEmpty() ? QStringLiteral("Failed to extract archive contents.") : transaction.error;
        rollbackArchiveExtraction(transaction, workspace, &error);
        return {false, error};
    }
    // Only a fully successful extraction may discard originals.
    return {true, QString()};
}

} // namespace

QString ArchiveService::defaultArchiveExtension() {
    return QStringLiteral(".zip");
}

QString ArchiveService::supportedCreateFormatsHint() {
    return QStringLiteral(".zip, .7z, .tar, .tar.gz, .tar.bz2, or .tar.xz");
}

bool ArchiveService::canCreateArchiveAtPath(const QString &archivePath) {
    const ArchiveFormat format = archiveFormatForPath(archivePath);
    return format != ArchiveFormat::Unknown && format != ArchiveFormat::Rar;
}

bool ArchiveService::canExtractArchive(const QString &archivePath) {
    const ArchiveFormat format = archiveFormatForPath(archivePath);
    if (format == ArchiveFormat::Rar) {
        return false; // External RAR extraction cannot enforce our containment checks.
    }
    return format != ArchiveFormat::Unknown;
}

bool ArchiveService::canPreviewExtractionConflicts(const QString &archivePath) {
    const ArchiveFormat format = archiveFormatForPath(archivePath);
    return format != ArchiveFormat::Unknown && format != ArchiveFormat::Rar;
}

QStringList ArchiveService::listExtractionConflicts(const QUrl &archiveUrl,
                                                    const QString &destinationPath,
                                                    QString *errorMessage) {
    if (errorMessage) {
        errorMessage->clear();
    }

    if (!archiveUrl.isValid() || !archiveUrl.isLocalFile()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("Only local archives are supported.");
        }
        return {};
    }

    const QList<ArchiveConflict> conflicts = listExtractionConflictsImpl(archiveUrl.toLocalFile(), destinationPath, errorMessage);
    QStringList relativePaths;
    relativePaths.reserve(conflicts.size());
    for (const ArchiveConflict &conflict : conflicts) {
        relativePaths.append(conflict.relativePath);
    }
    return relativePaths;
}

ArchiveService *ArchiveService::createArchive(const QList<QUrl> &urls, const QString &archivePath, QObject *parent) {
    auto *service = new ArchiveService(parent);

    QStringList sourcePaths;
    sourcePaths.reserve(urls.size());
    for (const QUrl &url : urls) {
        if (url.isLocalFile()) {
            sourcePaths.append(url.toLocalFile());
        }
    }

    service->startCreate(sourcePaths, archivePath);
    return service;
}

ArchiveService *ArchiveService::extractArchive(const QUrl &archiveUrl,
                                              const QString &destinationPath,
                                              ExtractConflictPolicy conflictPolicy,
                                              QObject *parent) {
    auto *service = new ArchiveService(parent);
    service->startExtract(archiveUrl.toLocalFile(), destinationPath, conflictPolicy);
    return service;
}

ArchiveService::ArchiveService(QObject *parent)
    : QObject(parent) {
}

void ArchiveService::startCreate(const QStringList &sourcePaths, const QString &archivePath) {
    auto *watcher = new QFutureWatcher<ArchiveJobResult>(this);
    connect(watcher, &QFutureWatcher<ArchiveJobResult>::finished, this, [this, watcher]() {
        const ArchiveJobResult result = watcher->result();
        watcher->deleteLater();
        emit finished(result.success, result.errorMessage);
        deleteLater();
    });

    watcher->setFuture(QtConcurrent::run([sourcePaths, archivePath]() {
        return createArchiveImpl(sourcePaths, archivePath);
    }));
}

void ArchiveService::startExtract(const QString &archivePath,
                                  const QString &destinationPath,
                                  ExtractConflictPolicy conflictPolicy) {
    auto *watcher = new QFutureWatcher<ArchiveJobResult>(this);
    connect(watcher, &QFutureWatcher<ArchiveJobResult>::finished, this, [this, watcher]() {
        const ArchiveJobResult result = watcher->result();
        watcher->deleteLater();
        emit finished(result.success, result.errorMessage);
        deleteLater();
    });

    watcher->setFuture(QtConcurrent::run([archivePath, destinationPath, conflictPolicy]() {
        return extractArchiveImpl(archivePath, destinationPath, conflictPolicy);
    }));
}
