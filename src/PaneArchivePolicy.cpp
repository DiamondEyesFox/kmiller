#include "PaneArchivePolicy.h"

#include <QDir>
#include <QFileInfo>

#include <algorithm>

QList<PaneArchivePolicy::FormatOption> PaneArchivePolicy::formatOptions() {
    return {
        {QStringLiteral("ZIP (.zip)"), QStringLiteral(".zip")},
        {QStringLiteral("7-Zip (.7z)"), QStringLiteral(".7z")},
        {QStringLiteral("Tar (.tar)"), QStringLiteral(".tar")},
        {QStringLiteral("Tar + gzip (.tar.gz)"), QStringLiteral(".tar.gz")},
        {QStringLiteral("Tar + bzip2 (.tar.bz2)"), QStringLiteral(".tar.bz2")},
        {QStringLiteral("Tar + xz (.tar.xz)"), QStringLiteral(".tar.xz")}
    };
}

QStringList PaneArchivePolicy::knownArchiveExtensions() {
    QStringList extensions;
    const QList<FormatOption> options = formatOptions();
    extensions.reserve(options.size());
    for (const FormatOption &option : options) {
        extensions.append(option.extension);
    }
    extensions << QStringLiteral(".tgz")
               << QStringLiteral(".tbz2")
               << QStringLiteral(".tbz")
               << QStringLiteral(".txz")
               << QStringLiteral(".rar");
    std::sort(extensions.begin(), extensions.end(), [](const QString &left, const QString &right) {
        return left.size() > right.size();
    });
    return extensions;
}

QString PaneArchivePolicy::stripKnownArchiveExtension(const QString &name) {
    const QString lowerName = name.toLower();
    const QStringList extensions = knownArchiveExtensions();
    for (const QString &extension : extensions) {
        if (lowerName.endsWith(extension)) {
            return name.left(name.size() - extension.size());
        }
    }
    return name;
}

int PaneArchivePolicy::archiveNameSelectionLength(const QString &archiveName) {
    return stripKnownArchiveExtension(archiveName).size();
}

QString PaneArchivePolicy::uniqueChildPath(const QString &parentDirPath, const QString &preferredName) {
    QDir parentDir(parentDirPath);
    QString candidate = preferredName.trimmed();
    if (candidate.isEmpty()) {
        candidate = QStringLiteral("Extracted");
    }

    QString childPath = parentDir.filePath(candidate);
    int counter = 2;
    while (QFileInfo::exists(childPath)) {
        childPath = parentDir.filePath(QStringLiteral("%1 %2").arg(candidate).arg(counter++));
    }
    return childPath;
}

QString PaneArchivePolicy::summarizeConflictPaths(const QStringList &relativePaths, int maxItems) {
    QStringList lines;
    const int previewCount = qMin(maxItems, relativePaths.size());
    for (int i = 0; i < previewCount; ++i) {
        lines.append(relativePaths.at(i));
    }
    if (relativePaths.size() > previewCount) {
        lines.append(QStringLiteral("..."));
    }
    return lines.join(QLatin1Char('\n'));
}
