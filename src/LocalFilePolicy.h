#pragma once

#include <QList>
#include <QString>
#include <QUrl>

class LocalFilePolicy {
public:
    static bool isLocalFile(const QUrl &url);
    static bool allLocalFiles(const QList<QUrl> &urls);
    static bool isInternalSearchUrl(const QUrl &url);
    static bool isTrashUrl(const QUrl &url);
    static bool canBrowseLocation(const QUrl &url);
    static QString unsupportedLocationMessage(const QUrl &url, const QString &operation = QString());
};
