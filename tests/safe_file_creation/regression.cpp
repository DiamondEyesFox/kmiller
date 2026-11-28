#include "../../src/SafeFileCreator.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QDebug>

#include <cstdlib>

static void require(bool condition, const char *message) {
    if (!condition) {
        qCritical().noquote() << "FAIL:" << message;
        std::exit(1);
    }
}

static QByteArray readAll(const QString &path) {
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), "fixture read");
    return file.readAll();
}

static void writeAll(const QString &path, const QByteArray &contents) {
    QFile file(path);
    require(file.open(QIODevice::WriteOnly | QIODevice::Truncate), "fixture write");
    require(file.write(contents) == contents.size(), "fixture complete write");
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir fixture;
    require(fixture.isValid(), "temporary fixture");

    for (const QString &invalid : {QString(), QStringLiteral("."), QStringLiteral(".."),
                                   QStringLiteral("../escape"), QStringLiteral("sub/file"),
                                   QStringLiteral("/absolute")}) {
        require(!SafeFileCreator::isValidFileNameComponent(invalid), "invalid name rejected");
        require(!SafeFileCreator::createEmptyFile(fixture.path(), invalid).success(),
                "invalid name not created");
    }

    const auto created = SafeFileCreator::createEmptyFile(fixture.path(), QStringLiteral("new.txt"));
    require(created.success(), "ordinary file created");
    require(QFileInfo(created.path).isFile() && readAll(created.path).isEmpty(),
            "created file is empty regular file");

    writeAll(created.path, "preserve me");
    const auto existing = SafeFileCreator::createEmptyFile(fixture.path(), QStringLiteral("new.txt"));
    require(existing.error == SafeFileCreator::Error::AlreadyExists, "existing file rejected");
    require(readAll(created.path) == "preserve me", "existing file not truncated");

    const QString target = fixture.filePath(QStringLiteral("target.txt"));
    const QString link = fixture.filePath(QStringLiteral("link.txt"));
    writeAll(target, "symlink target");
    require(QFile::link(target, link), "symlink fixture");
    const auto symlink = SafeFileCreator::createEmptyFile(fixture.path(), QStringLiteral("link.txt"));
    require(symlink.error == SafeFileCreator::Error::AlreadyExists, "symlink rejected");
    require(readAll(target) == "symlink target", "symlink target not truncated");

    const QString realDirectory = fixture.filePath(QStringLiteral("real"));
    const QString linkedDirectory = fixture.filePath(QStringLiteral("linked"));
    require(QDir().mkdir(realDirectory), "real directory fixture");
    require(QFile::link(realDirectory, linkedDirectory), "directory symlink fixture");
    const auto throughDirectoryLink = SafeFileCreator::createEmptyFile(linkedDirectory, QStringLiteral("blocked.txt"));
    require(throughDirectoryLink.error == SafeFileCreator::Error::DestinationUnavailable,
            "destination symlink rejected");
    require(!QFileInfo::exists(QDir(realDirectory).filePath(QStringLiteral("blocked.txt"))),
            "destination symlink target untouched");

    qInfo() << "safe_file_creation: all tests passed";
    return 0;
}
