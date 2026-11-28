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
#include <QStorageInfo>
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
#include <sys/statvfs.h>
#include <sys/syscall.h>
#include <cerrno>
#include <atomic>
#include <limits>

namespace {

struct ArchiveJobResult {
    bool success = false;
    QString errorMessage;
};

struct ArchiveLimits {
    quint64 maxEntries = 100000;
    quint64 maxExpandedBytes = 16ULL * 1024 * 1024 * 1024;
    quint64 maxSingleFileBytes = 8ULL * 1024 * 1024 * 1024;
    int maxDepth = 128;
    quint64 minimumFreeBytesAfterExtraction = 64ULL * 1024 * 1024;
    quint64 ratioCheckFloorBytes = 64ULL * 1024 * 1024;
    quint64 maxExpansionRatio = 1000;
};

struct ArchiveInventory {
    quint64 entries = 0;
    quint64 expandedBytes = 0;
};

bool cancellationRequested(const std::shared_ptr<std::atomic_bool> &cancelRequested) {
    return cancelRequested && cancelRequested->load(std::memory_order_relaxed);
}

bool archiveEntryPathIsSafe(const QString &relativePath);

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

bool collectArchiveConflicts(const KArchiveDirectory *directory,
                             const QString &relativePrefix,
                             const QString &destinationPath,
                             int depth,
                             const ArchiveLimits &limits,
                             quint64 *entryCount,
                             QList<ArchiveConflict> *conflicts,
                             QSet<QString> *seenPaths,
                             QString *errorMessage) {
    if (!directory || !entryCount || !conflicts || !seenPaths || !errorMessage) return false;
    if (depth > limits.maxDepth) {
        *errorMessage = QStringLiteral("Archive nesting exceeds the conflict-preview safety limit.");
        return false;
    }

    QStringList entryNames = directory->entries();
    std::sort(entryNames.begin(), entryNames.end());
    for (const QString &entryName : entryNames) {
        if (++(*entryCount) > limits.maxEntries) {
            *errorMessage = QStringLiteral("Archive contains too many entries for conflict preview.");
            return false;
        }
        const KArchiveEntry *entry = directory->entry(entryName);
        if (!entry || !archiveEntryPathIsSafe(entryName) || !entry->symLinkTarget().isEmpty()
            || (!entry->isDirectory() && !entry->isFile())) {
            *errorMessage = QStringLiteral("Archive contains an unsafe or unsupported entry.");
            return false;
        }

        const QString relativePath = relativePrefix.isEmpty()
            ? entryName : QStringLiteral("%1/%2").arg(relativePrefix, entryName);
        appendConflictIfNeeded(entry, relativePath, destinationPath, conflicts, seenPaths);
        if (entry->isDirectory()
            && !collectArchiveConflicts(static_cast<const KArchiveDirectory *>(entry), relativePath,
                                        destinationPath, depth + 1, limits, entryCount,
                                        conflicts, seenPaths, errorMessage)) return false;
    }
    return true;
}

QList<ArchiveConflict> listExtractionConflictsImpl(const QString &archivePath,
                                                   const QString &destinationPath,
                                                   QString *errorMessage) {
    QList<ArchiveConflict> conflicts;
    std::unique_ptr<KArchive> archive;
    const KArchiveDirectory *rootDirectory = nullptr;
    if (!openArchiveForReading(archivePath, &archive, &rootDirectory, errorMessage)) return conflicts;

    QSet<QString> seenPaths;
    quint64 entryCount = 0;
    const ArchiveLimits limits;
    if (!collectArchiveConflicts(rootDirectory, QString(), destinationPath, 0, limits,
                                 &entryCount, &conflicts, &seenPaths, errorMessage)) conflicts.clear();
    archive->close();
    return conflicts;
}

bool collectArchiveInventory(const KArchiveDirectory *directory,
                             int depth,
                             const ArchiveLimits &limits,
                             const std::shared_ptr<std::atomic_bool> &cancelRequested,
                             ArchiveInventory *inventory,
                             QString *errorMessage) {
    if (!directory || !inventory || !errorMessage) return false;
    if (depth > limits.maxDepth) {
        *errorMessage = QStringLiteral("Archive nesting exceeds the safety limit of %1 levels.").arg(limits.maxDepth);
        return false;
    }

    const QStringList names = directory->entries();
    for (const QString &name : names) {
        if (cancellationRequested(cancelRequested)) {
            *errorMessage = QStringLiteral("Archive operation cancelled.");
            return false;
        }
        const KArchiveEntry *entry = directory->entry(name);
        if (!entry) {
            *errorMessage = QStringLiteral("Archive contains an unreadable entry.");
            return false;
        }
        if (++inventory->entries > limits.maxEntries) {
            *errorMessage = QStringLiteral("Archive contains more than the safety limit of %1 entries.").arg(limits.maxEntries);
            return false;
        }
        if (!archiveEntryPathIsSafe(name) || !entry->symLinkTarget().isEmpty()
            || (!entry->isDirectory() && !entry->isFile())) {
            *errorMessage = QStringLiteral("Archive contains an unsafe path, symbolic link, or unsupported entry: %1").arg(name);
            return false;
        }
        if (entry->isDirectory()) {
            if (!collectArchiveInventory(static_cast<const KArchiveDirectory *>(entry), depth + 1,
                                         limits, cancelRequested, inventory, errorMessage)) return false;
            continue;
        }
        const auto *file = static_cast<const KArchiveFile *>(entry);
        const qint64 signedSize = file->size();
        if (signedSize < 0 || static_cast<quint64>(signedSize) > limits.maxSingleFileBytes) {
            *errorMessage = QStringLiteral("Archive entry \"%1\" exceeds the per-file safety limit.").arg(name);
            return false;
        }
        const quint64 size = static_cast<quint64>(signedSize);
        if (size > limits.maxExpandedBytes - inventory->expandedBytes) {
            *errorMessage = QStringLiteral("Archive expanded size exceeds the safety limit.");
            return false;
        }
        inventory->expandedBytes += size;
    }
    return true;
}

QString nearestExistingDirectory(QString path) {
    path = QDir::cleanPath(QFileInfo(path).absoluteFilePath());
    while (!QFileInfo(path).isDir()) {
        const QString parent = QFileInfo(path).absolutePath();
        if (parent == path) return QString();
        path = parent;
    }
    return path;
}

bool validateArchiveResources(const KArchiveDirectory *rootDirectory,
                              const QString &archivePath,
                              const QString &destinationPath,
                              const ArchiveLimits &limits,
                              const std::shared_ptr<std::atomic_bool> &cancelRequested,
                              ArchiveInventory *inventory,
                              QString *errorMessage) {
    if (!collectArchiveInventory(rootDirectory, 0, limits, cancelRequested, inventory, errorMessage)) return false;

    const quint64 compressedBytes = static_cast<quint64>(qMax<qint64>(1, QFileInfo(archivePath).size()));
    if (inventory->expandedBytes >= limits.ratioCheckFloorBytes
        && inventory->expandedBytes / compressedBytes > limits.maxExpansionRatio) {
        *errorMessage = QStringLiteral("Archive expansion ratio exceeds the safety limit.");
        return false;
    }

    const QString storagePath = nearestExistingDirectory(destinationPath);
    const QStorageInfo storage(storagePath);
    if (storagePath.isEmpty() || !storage.isValid() || !storage.isReady() || storage.isReadOnly()) {
        *errorMessage = QStringLiteral("Could not verify writable destination storage.");
        return false;
    }
    const quint64 available = static_cast<quint64>(qMax<qint64>(0, storage.bytesAvailable()));
    if (inventory->expandedBytes > available
        || limits.minimumFreeBytesAfterExtraction > available - inventory->expandedBytes) {
        *errorMessage = QStringLiteral("Not enough free space to extract this archive safely.");
        return false;
    }
    return true;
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

bool addPathToArchiveCancellable(KArchive *archive,
                                 const QString &sourcePath,
                                 const QString &destinationPath,
                                 int depth,
                                 const ArchiveLimits &limits,
                                 const std::shared_ptr<std::atomic_bool> &cancelRequested,
                                 ArchiveInventory *inventory,
                                 QString *errorMessage) {
    if (cancellationRequested(cancelRequested)) {
        *errorMessage = QStringLiteral("Archive operation cancelled.");
        return false;
    }
    if (depth > limits.maxDepth) {
        *errorMessage = QStringLiteral("Selection nesting exceeds the safety limit of %1 levels.").arg(limits.maxDepth);
        return false;
    }
    if (++inventory->entries > limits.maxEntries) {
        *errorMessage = QStringLiteral("Selection contains more than the safety limit of %1 entries.").arg(limits.maxEntries);
        return false;
    }

    const QFileInfo info(sourcePath);
    struct stat metadata {};
    if (::lstat(QFile::encodeName(sourcePath).constData(), &metadata) != 0) {
        *errorMessage = QStringLiteral("Archive input became unavailable: %1").arg(sourcePath);
        return false;
    }
    if (S_ISLNK(metadata.st_mode)) {
        if (!archive->writeSymLink(destinationPath, info.symLinkTarget(), QString(), QString(), metadata.st_mode)) {
            *errorMessage = archive->errorString();
            return false;
        }
        return true;
    }
    if (S_ISDIR(metadata.st_mode)) {
        if (!archive->writeDir(destinationPath, QString(), QString(), metadata.st_mode,
                               info.lastRead(), info.lastModified(), info.metadataChangeTime())) {
            *errorMessage = archive->errorString();
            return false;
        }
        const QFileInfoList children = QDir(sourcePath).entryInfoList(
            QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
            QDir::Name | QDir::DirsFirst);
        for (const QFileInfo &child : children) {
            if (!addPathToArchiveCancellable(
                    archive, child.absoluteFilePath(), destinationPath + QLatin1Char('/') + child.fileName(),
                    depth + 1, limits, cancelRequested, inventory, errorMessage)) return false;
        }
        return true;
    }
    if (!S_ISREG(metadata.st_mode) || metadata.st_size < 0) {
        *errorMessage = QStringLiteral("Unsupported archive input type: %1").arg(sourcePath);
        return false;
    }

    const quint64 size = static_cast<quint64>(metadata.st_size);
    if (size > limits.maxSingleFileBytes || size > limits.maxExpandedBytes - inventory->expandedBytes) {
        *errorMessage = QStringLiteral("Archive input exceeds the configured size safety limit: %1").arg(sourcePath);
        return false;
    }
    inventory->expandedBytes += size;

    QFile input(sourcePath);
    if (!input.open(QIODevice::ReadOnly)
        || !archive->prepareWriting(destinationPath, QString(), QString(), metadata.st_size,
                                    metadata.st_mode, info.lastRead(), info.lastModified(), info.metadataChangeTime())) {
        *errorMessage = archive->errorString().isEmpty()
            ? QStringLiteral("Could not stream archive input: %1").arg(sourcePath)
            : archive->errorString();
        return false;
    }
    qint64 written = 0;
    QByteArray buffer(64 * 1024, Qt::Uninitialized);
    while (written < metadata.st_size) {
        if (cancellationRequested(cancelRequested)) {
            *errorMessage = QStringLiteral("Archive operation cancelled.");
            return false;
        }
        const qint64 count = input.read(buffer.data(), qMin<qint64>(buffer.size(), metadata.st_size - written));
        if (count <= 0 || !archive->writeData(buffer.constData(), count)) {
            *errorMessage = archive->errorString().isEmpty()
                ? QStringLiteral("Archive input changed or became unreadable: %1").arg(sourcePath)
                : archive->errorString();
            return false;
        }
        written += count;
    }
    if (!archive->finishWriting(written)) {
        *errorMessage = archive->errorString();
        return false;
    }
    return true;
}

bool collectSourceInventory(const QString &sourcePath,
                            int depth,
                            const ArchiveLimits &limits,
                            const std::shared_ptr<std::atomic_bool> &cancelRequested,
                            ArchiveInventory *inventory,
                            QString *errorMessage) {
    if (cancellationRequested(cancelRequested)) {
        *errorMessage = QStringLiteral("Archive operation cancelled.");
        return false;
    }
    if (depth > limits.maxDepth || ++inventory->entries > limits.maxEntries) {
        *errorMessage = QStringLiteral("Selection exceeds archive entry or nesting safety limits.");
        return false;
    }
    struct stat metadata {};
    if (::lstat(QFile::encodeName(sourcePath).constData(), &metadata) != 0) {
        *errorMessage = QStringLiteral("Archive input became unavailable: %1").arg(sourcePath);
        return false;
    }
    if (S_ISLNK(metadata.st_mode)) return true;
    if (S_ISDIR(metadata.st_mode)) {
        const QFileInfoList children = QDir(sourcePath).entryInfoList(
            QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
            QDir::Name | QDir::DirsFirst);
        for (const QFileInfo &child : children) {
            if (!collectSourceInventory(child.absoluteFilePath(), depth + 1, limits,
                                        cancelRequested, inventory, errorMessage)) return false;
        }
        return true;
    }
    if (!S_ISREG(metadata.st_mode) || metadata.st_size < 0) {
        *errorMessage = QStringLiteral("Unsupported archive input type: %1").arg(sourcePath);
        return false;
    }
    const quint64 size = static_cast<quint64>(metadata.st_size);
    if (size > limits.maxSingleFileBytes || size > limits.maxExpandedBytes - inventory->expandedBytes) {
        *errorMessage = QStringLiteral("Archive input exceeds the configured size safety limit: %1").arg(sourcePath);
        return false;
    }
    inventory->expandedBytes += size;
    return true;
}

ArchiveJobResult createArchiveImpl(const QStringList &sourcePaths, const QString &archivePath,
                                   const std::shared_ptr<std::atomic_bool> &cancelRequested = {},
                                   const ArchiveLimits &limits = {}) {
    if (cancellationRequested(cancelRequested)) {
        return {false, QStringLiteral("Archive operation cancelled.")};
    }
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
    ArchiveInventory sourceInventory;
    QString inventoryError;
    for (const QString &sourcePath : sourcePaths) {
        if (!collectSourceInventory(sourcePath, 0, limits, cancelRequested,
                                    &sourceInventory, &inventoryError)) return {false, inventoryError};
    }
    const QStorageInfo outputStorage(outputParent);
    const quint64 available = outputStorage.isValid() && outputStorage.isReady() && !outputStorage.isReadOnly()
        ? static_cast<quint64>(qMax<qint64>(0, outputStorage.bytesAvailable())) : 0;
    const quint64 overhead = sourceInventory.entries > std::numeric_limits<quint64>::max() / 4096
        ? std::numeric_limits<quint64>::max() : sourceInventory.entries * 4096;
    if (sourceInventory.expandedBytes > available
        || overhead > available - sourceInventory.expandedBytes
        || limits.minimumFreeBytesAfterExtraction > available - sourceInventory.expandedBytes - overhead) {
        return {false, QStringLiteral("Not enough free space to create this archive safely.")};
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

    ArchiveInventory inventory;
    for (const QString &sourcePath : sourcePaths) {
        if (cancellationRequested(cancelRequested)) {
            archive->close();
            return {false, QStringLiteral("Archive operation cancelled.")};
        }
        const QFileInfo sourceInfo(sourcePath);
        if (!sourceInfo.exists() && !sourceInfo.isSymLink()) {
            archive->close();
            return {false, QStringLiteral("\"%1\" no longer exists.").arg(sourcePath)};
        }

        QString destName = sourceInfo.fileName();
        if (destName.isEmpty()) destName = QDir(sourcePath).dirName();

        QString addError;
        if (!addPathToArchiveCancellable(archive.get(), sourcePath, destName, 0, limits,
                                         cancelRequested, &inventory, &addError)) {
            const QString error = addError.trimmed().isEmpty()
                ? archive->errorString().trimmed() : addError.trimmed();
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
    QString workspaceRoot;
    QString error;
    std::shared_ptr<std::atomic_bool> cancelRequested;
    ArchiveLimits limits;
    quint64 extractedBytes = 0;

    int hold(int fd) {
        if (fd >= 0) directories.push_back(std::make_unique<ArchiveDirectoryFd>(fd));
        return fd;
    }

};

bool extractDirectorySafely(const KArchiveDirectory *directory, int destinationFd,
                            ArchiveExtractionTransaction &transaction) {
    QStringList names = directory->entries();
    std::sort(names.begin(), names.end());
    for (const QString &name : names) {
        if (cancellationRequested(transaction.cancelRequested)) {
            transaction.error = QStringLiteral("Archive operation cancelled.");
            return false;
        }
        if (name.contains(QLatin1Char('/')) || !archiveEntryPathIsSafe(name)) {
            transaction.error = QStringLiteral("Unsafe archive entry: %1").arg(name);
            return false;
        }
        const KArchiveEntry *entry = directory->entry(name);
        if (!entry) return false;
        const QByteArray encoded = QFile::encodeName(name);
        const QString target = QStringLiteral("/proc/self/fd/%1/%2").arg(destinationFd).arg(name);
        struct stat info {};
        const bool exists = ::fstatat(destinationFd, encoded.constData(), &info, AT_SYMLINK_NOFOLLOW) == 0;
        if (!exists && errno != ENOENT) return false;
        if (exists && S_ISLNK(info.st_mode)) {
            transaction.error = QStringLiteral("Refusing extraction through or onto a destination symbolic link: %1").arg(name);
            return false;
        }
        const bool mergeDirectory = exists && entry->isDirectory() && S_ISDIR(info.st_mode);
        if (exists && !mergeDirectory) continue;

        if (entry->isDirectory()) {
            if (!mergeDirectory) {
                if (::mkdirat(destinationFd, encoded.constData(), 0755) != 0) return false;
            }
            const int child = transaction.hold(::openat(destinationFd, encoded.constData(),
                O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
            if (child < 0 || !extractDirectorySafely(static_cast<const KArchiveDirectory *>(entry), child, transaction)) return false;
        } else {
            QTemporaryFile file(transaction.workspaceRoot + QStringLiteral("/new-XXXXXX"));
            if (!file.open()) return false;
            const auto *archiveFile = static_cast<const KArchiveFile *>(entry);
            std::unique_ptr<QIODevice> input(archiveFile->createDevice());
            if (!input) return false;
            qint64 total = 0;
            char buffer[65536];
            while (true) {
                if (cancellationRequested(transaction.cancelRequested)) {
                    transaction.error = QStringLiteral("Archive operation cancelled.");
                    return false;
                }
                const qint64 count = input->read(buffer, sizeof(buffer));
                if (count < 0) return false;
                if (count == 0) break;
                if (count > archiveFile->size() - total
                    || static_cast<quint64>(count) > transaction.limits.maxExpandedBytes - transaction.extractedBytes) {
                    transaction.error = QStringLiteral("Archive produced more data than its validated size limits allow.");
                    return false;
                }
                struct statvfs storage {};
                if (::fstatvfs(file.handle(), &storage) != 0 || storage.f_frsize == 0) return false;
                const quint64 available = storage.f_bavail > std::numeric_limits<quint64>::max() / storage.f_frsize
                    ? std::numeric_limits<quint64>::max()
                    : static_cast<quint64>(storage.f_bavail) * static_cast<quint64>(storage.f_frsize);
                if (static_cast<quint64>(count) > available
                    || transaction.limits.minimumFreeBytesAfterExtraction > available - static_cast<quint64>(count)) {
                    transaction.error = QStringLiteral("Extraction stopped before exhausting destination free space.");
                    return false;
                }
                if (file.write(buffer, count) != count) return false;
                total += count;
                transaction.extractedBytes += static_cast<quint64>(count);
            }
            if (total != archiveFile->size() || !file.flush()) return false;
            if (::fchmod(file.handle(), entry->permissions() & 0777) != 0) return false;
            file.close();
            if (!renameNoReplace(file.fileName(), target)) {
                if (errno == EEXIST) continue;
                return false;
            }
        }
    }
    return true;
}


ArchiveJobResult extractArchiveImpl(const QString &archivePath,
                                    const QString &destinationPath,
                                    ArchiveService::ExtractConflictPolicy conflictPolicy,
                                    const std::shared_ptr<std::atomic_bool> &cancelRequested = {},
                                    const ArchiveLimits &limits = {}) {
    Q_UNUSED(conflictPolicy)
    if (archiveFormatForPath(archivePath) == ArchiveFormat::Rar) {
        return {false, QStringLiteral("RAR extraction is disabled: external extractors do not provide validated path containment.")};
    }
    QString error;
    std::unique_ptr<KArchive> archive;
    const KArchiveDirectory *rootDirectory = nullptr;
    if (!openArchiveForReading(archivePath, &archive, &rootDirectory, &error)) return {false, error};

    ArchiveInventory inventory;
    if (!validateArchiveResources(rootDirectory, archivePath, destinationPath, limits,
                                  cancelRequested, &inventory, &error)) return {false, error};

    ArchiveExtractionTransaction transaction;
    transaction.cancelRequested = cancelRequested;
    transaction.limits = limits;
    const int rootFd = transaction.hold(openArchiveDestination(destinationPath, true));
    if (rootFd < 0) {
        return {false, QStringLiteral("Extraction folder is inaccessible or contains a symbolic link.")};
    }
    QTemporaryDir workspace(QStringLiteral("/proc/self/fd/%1/.kmiller-archive-XXXXXX").arg(rootFd));
    if (!workspace.isValid()) return {false, QStringLiteral("Could not create private archive workspace.")};
    if (rootDirectory->entry(QFileInfo(workspace.path()).fileName())) {
        return {false, QStringLiteral("Archive entry conflicts with the private operation folder.")};
    }
    transaction.workspaceRoot = workspace.path();
    const bool extracted = extractDirectorySafely(rootDirectory, rootFd, transaction);
    const bool closed = archive->close();
    if (!extracted || !closed) {
        error = transaction.error.isEmpty() ? QStringLiteral("Failed to extract archive contents.") : transaction.error;
        error += QStringLiteral(" Existing items were not replaced; newly created items may remain.");
        return {false, error};
    }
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

ArchiveService::PreviewResult ArchiveService::previewContents(const QString &archivePath, int maxEntries) {
    PreviewResult result;
    const ArchiveFormat format = archiveFormatForPath(archivePath);
    std::unique_ptr<KArchive> archive = createArchiveHandler(archivePath, format);
    if (!archive) {
        result.errorMessage = QStringLiteral("Unsupported archive format.");
        return result;
    }
    if (!archive->open(QIODevice::ReadOnly)) {
        result.errorMessage = formatOpenError(archivePath, archive->errorString());
        return result;
    }

    const KArchiveDirectory *root = archive->directory();
    if (!root) {
        result.errorMessage = QStringLiteral("Archive contains no readable root directory.");
        return result;
    }

    const int safeLimit = std::clamp(maxEntries, 1, 2000);
    constexpr quint64 kMaxScanEntries = 20000;
    constexpr int kMaxPreviewDepth = 64;

    std::function<void(const KArchiveDirectory *, const QString &, int)> walk =
        [&](const KArchiveDirectory *dir, const QString &prefix, int depth) {
            if (!dir || depth > kMaxPreviewDepth) {
                result.truncated = true;
                return;
            }
            QStringList names = dir->entries();
            std::sort(names.begin(), names.end(), [](const QString &a, const QString &b) {
                return a.compare(b, Qt::CaseInsensitive) < 0;
            });
            for (const QString &name : names) {
                if (result.totalEntries >= kMaxScanEntries) {
                    result.truncated = true;
                    return;
                }
                const KArchiveEntry *entry = dir->entry(name);
                if (!entry) continue;
                const QString relPath = prefix.isEmpty() ? name : prefix + QLatin1Char('/') + name;
                ++result.totalEntries;
                if (entry->isDirectory()) {
                    if (result.entries.size() < safeLimit) {
                        result.entries.push_back({relPath + QLatin1Char('/'), 0, true});
                    } else {
                        result.truncated = true;
                    }
                    walk(static_cast<const KArchiveDirectory *>(entry), relPath, depth + 1);
                } else {
                    const auto *fileEntry = static_cast<const KArchiveFile *>(entry);
                    const quint64 size = fileEntry->size() > 0 ? static_cast<quint64>(fileEntry->size()) : 0;
                    if (size <= std::numeric_limits<quint64>::max() - result.totalUncompressedBytes) {
                        result.totalUncompressedBytes += size;
                    }
                    if (result.entries.size() < safeLimit) {
                        result.entries.push_back({relPath, size, false});
                    } else {
                        result.truncated = true;
                    }
                }
            }
        };

    walk(root, QString(), 0);
    result.success = true;
    return result;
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
    : QObject(parent),
      m_cancelRequested(std::make_shared<std::atomic_bool>(false)) {
}

void ArchiveService::cancel() {
    m_cancelRequested->store(true, std::memory_order_relaxed);
}

void ArchiveService::startCreate(const QStringList &sourcePaths, const QString &archivePath) {
    auto *watcher = new QFutureWatcher<ArchiveJobResult>(this);
    connect(watcher, &QFutureWatcher<ArchiveJobResult>::finished, this, [this, watcher]() {
        const ArchiveJobResult result = watcher->result();
        watcher->deleteLater();
        emit finished(result.success, result.errorMessage);
        deleteLater();
    });

    const auto cancelRequested = m_cancelRequested;
    watcher->setFuture(QtConcurrent::run([sourcePaths, archivePath, cancelRequested]() {
        return createArchiveImpl(sourcePaths, archivePath, cancelRequested);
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

    const auto cancelRequested = m_cancelRequested;
    watcher->setFuture(QtConcurrent::run([archivePath, destinationPath, conflictPolicy, cancelRequested]() {
        return extractArchiveImpl(archivePath, destinationPath, conflictPolicy, cancelRequested);
    }));
}
