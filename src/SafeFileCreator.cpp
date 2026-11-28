#include "SafeFileCreator.h"

#include <QDir>
#include <QFile>

#include <cerrno>
#include <fcntl.h>
#include <unistd.h>

bool SafeFileCreator::isValidFileNameComponent(const QString &name) {
    return !name.isEmpty()
        && name != QStringLiteral(".")
        && name != QStringLiteral("..")
        && !QDir::isAbsolutePath(name)
        && !name.contains(QLatin1Char('/'))
        && !name.contains(QChar::Null);
}

SafeFileCreator::Result SafeFileCreator::createEmptyFile(const QString &directoryPath,
                                                          const QString &name) {
    if (!isValidFileNameComponent(name)) {
        return {Error::InvalidName, QString(), QStringLiteral("Enter one valid file name without a path.")};
    }

    const QByteArray encodedDirectory = QFile::encodeName(directoryPath);
    const int directoryFd = ::open(encodedDirectory.constData(),
                                   O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (directoryFd < 0) {
        return {Error::DestinationUnavailable, QString(),
                QStringLiteral("The destination folder is unavailable or is a symbolic link.")};
    }

    const QByteArray encodedName = QFile::encodeName(name);
    const int fileFd = ::openat(directoryFd,
                                encodedName.constData(),
                                O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC,
                                0644);
    const int savedErrno = errno;
    ::close(directoryFd);

    if (fileFd < 0) {
        if (savedErrno == EEXIST || savedErrno == ELOOP) {
            return {Error::AlreadyExists, QString(),
                    QStringLiteral("An item with that name already exists.")};
        }
        return {Error::CreateFailed, QString(),
                QStringLiteral("The file could not be created safely.")};
    }

    const bool closed = (::close(fileFd) == 0);
    if (!closed) {
        return {Error::CreateFailed, QDir(directoryPath).filePath(name),
                QStringLiteral("The file was created, but finalizing it failed.")};
    }

    return {Error::None, QDir(directoryPath).filePath(name), QString()};
}
