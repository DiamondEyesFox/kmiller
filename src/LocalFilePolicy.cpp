#include "LocalFilePolicy.h"

#include <QSet>

bool LocalFilePolicy::isLocalFile(const QUrl &url) {
    return url.isValid() && url.isLocalFile();
}

bool LocalFilePolicy::allLocalFiles(const QList<QUrl> &urls) {
    if (urls.isEmpty()) {
        return false;
    }
    for (const QUrl &url : urls) {
        if (!isLocalFile(url)) {
            return false;
        }
    }
    return true;
}

bool LocalFilePolicy::isInternalSearchUrl(const QUrl &url) {
    return url.isValid() && url.scheme() == QLatin1String("filenamesearch");
}

bool LocalFilePolicy::isTrashUrl(const QUrl &url) {
    return url.isValid() && url.scheme() == QLatin1String("trash");
}

bool LocalFilePolicy::isDeviceOrRemoteUrl(const QUrl &url) {
    if (!url.isValid()) {
        return false;
    }
    static const QSet<QString> kSupportedSchemes = {
        // Connected phones, cameras, and Bluetooth devices (KDE KIO workers)
        QStringLiteral("mtp"),
        QStringLiteral("afc"),
        QStringLiteral("kdeconnect"),
        QStringLiteral("obexftp"),
        QStringLiteral("gphoto2"),
        QStringLiteral("camera"),
        // Network drives, shares, and remote filesystems (KDE KIO workers)
        QStringLiteral("sftp"),
        QStringLiteral("smb"),
        QStringLiteral("fish"),
        QStringLiteral("nfs"),
        QStringLiteral("ftp"),
        QStringLiteral("ftps"),
        QStringLiteral("dav"),
        QStringLiteral("davs"),
        QStringLiteral("webdav"),
        QStringLiteral("webdavs"),
        QStringLiteral("remote"),
    };
    return kSupportedSchemes.contains(url.scheme().toLower());
}

bool LocalFilePolicy::canUseKioFileOps(const QUrl &url) {
    return isLocalFile(url) || isDeviceOrRemoteUrl(url);
}

bool LocalFilePolicy::allKioFileOpsSupported(const QList<QUrl> &urls) {
    if (urls.isEmpty()) {
        return false;
    }
    for (const QUrl &url : urls) {
        if (!canUseKioFileOps(url)) {
            return false;
        }
    }
    return true;
}

bool LocalFilePolicy::canBrowseLocation(const QUrl &url) {
    return isLocalFile(url)
        || isInternalSearchUrl(url)
        || isTrashUrl(url)
        || isDeviceOrRemoteUrl(url);
}

QString LocalFilePolicy::unsupportedLocationMessage(const QUrl &url, const QString &operation) {
    const QString scheme = url.scheme().isEmpty() ? QStringLiteral("unknown") : url.scheme();
    const QString op = operation.trimmed().isEmpty() ? QStringLiteral("This operation") : operation.trimmed();
    if (canBrowseLocation(url)) {
        return QStringLiteral("%1 is available for local files only (not supported on %2 locations).")
            .arg(op, scheme);
    }
    return QStringLiteral("%1 is not supported for %2 locations.")
        .arg(op, scheme);
}
