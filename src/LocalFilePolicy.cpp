#include "LocalFilePolicy.h"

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

bool LocalFilePolicy::canBrowseLocation(const QUrl &url) {
    return isLocalFile(url) || isInternalSearchUrl(url) || isTrashUrl(url);
}

QString LocalFilePolicy::unsupportedLocationMessage(const QUrl &url, const QString &operation) {
    const QString scheme = url.scheme().isEmpty() ? QStringLiteral("unknown") : url.scheme();
    const QString op = operation.trimmed().isEmpty() ? QStringLiteral("This operation") : operation.trimmed();
    return QStringLiteral("%1 is available for local files only in this KMiller pre-release. Unsupported location scheme: %2.")
        .arg(op, scheme);
}
