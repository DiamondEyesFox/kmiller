#include "PaneSearchPolicy.h"

QString PaneSearchPolicy::activeStyleSheet() {
    return QStringLiteral("QLineEdit { border: 1px solid #6db3ff; border-radius: 4px; }");
}

QString PaneSearchPolicy::statusMessage(const QString &query) {
    return QString("Searching for \"%1\"").arg(query);
}

QUrl PaneSearchPolicy::searchUrl(const QString &query, const QUrl &baseUrl) {
    return QUrl(QStringLiteral("filenamesearch:/?search=%1&url=%2&checkContent=no")
        .arg(QString::fromUtf8(QUrl::toPercentEncoding(query)),
             QString::fromUtf8(QUrl::toPercentEncoding(baseUrl.toString()))));
}
