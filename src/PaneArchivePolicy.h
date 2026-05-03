#pragma once

#include <QList>
#include <QString>

class PaneArchivePolicy {
public:
    struct FormatOption {
        QString label;
        QString extension;
    };

    static QList<FormatOption> formatOptions();
    static QStringList knownArchiveExtensions();
    static QString stripKnownArchiveExtension(const QString &name);
    static int archiveNameSelectionLength(const QString &archiveName);
    static QString uniqueChildPath(const QString &parentDirPath, const QString &preferredName);
    static QString summarizeConflictPaths(const QStringList &relativePaths, int maxItems = 5);
};
