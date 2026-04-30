#pragma once

#include <QString>
#include <QUrl>

class PaneSearchPolicy {
public:
    static QString activeStyleSheet();
    static QString statusMessage(const QString &query);
    static QUrl searchUrl(const QString &query, const QUrl &baseUrl);
};
