#include "BatchRenamePlanner.h"
#include "SafeFileCreator.h"

#include <QDir>
#include <QFileInfo>
#include <QHash>
#include <QSet>

namespace {

struct SplitName {
    QString stem;
    QString extension; // includes leading dot when non-empty
};

SplitName splitFileName(const QString &name, bool isDir) {
    if (isDir || name.isEmpty()) {
        return {name, QString()};
    }
    // Preserve hidden dotfiles without treating the leading dot as an extension.
    if (name.startsWith(QLatin1Char('.')) && name.indexOf(QLatin1Char('.'), 1) == -1) {
        return {name, QString()};
    }

    const QString lower = name.toLower();
    static const QStringList compoundExtensions = {
        QStringLiteral(".tar.gz"), QStringLiteral(".tar.bz2"), QStringLiteral(".tar.xz"),
        QStringLiteral(".tar.zst"), QStringLiteral(".tar.lz")
    };
    for (const QString &ext : compoundExtensions) {
        if (lower.endsWith(ext) && name.size() > ext.size()) {
            return {name.left(name.size() - ext.size()), name.right(ext.size())};
        }
    }

    const int lastDot = name.lastIndexOf(QLatin1Char('.'));
    if (lastDot <= 0) {
        return {name, QString()};
    }
    return {name.left(lastDot), name.mid(lastDot)};
}

} // namespace

BatchRenamePlanner::Plan BatchRenamePlanner::buildPlan(const QList<QUrl> &urls, const Options &options) {
    Plan plan;
    if (urls.isEmpty()) {
        return plan;
    }

    plan.items.reserve(urls.size());
    QHash<QString, int> destinationCounts;
    QSet<QString> sourcePaths;

    for (const QUrl &url : urls) {
        if (url.isLocalFile()) {
            sourcePaths.insert(QDir::cleanPath(url.toLocalFile()));
        }
    }

    int sequence = options.startIndex;
    for (const QUrl &url : urls) {
        ItemPlan item;
        item.sourceUrl = url;

        if (!url.isLocalFile()) {
            item.currentName = url.toString();
            item.proposedName = item.currentName;
            item.error = QStringLiteral("Only local files can be batch renamed.");
            ++plan.errorCount;
            plan.items.push_back(item);
            continue;
        }

        const QString srcPath = QDir::cleanPath(url.toLocalFile());
        const QFileInfo fi(srcPath);
        item.currentName = fi.fileName();
        const QString parentDir = fi.absolutePath();
        const bool isDir = fi.isDir() && !fi.isSymLink();
        const SplitName parts = splitFileName(item.currentName, isDir);

        QString candidate = item.currentName;
        switch (options.mode) {
        case Mode::ReplaceText: {
            if (!options.findText.isEmpty()) {
                const Qt::CaseSensitivity cs = options.caseSensitive ? Qt::CaseSensitive : Qt::CaseInsensitive;
                if (options.preserveExtension && !parts.extension.isEmpty()) {
                    QString stem = parts.stem;
                    stem.replace(options.findText, options.replaceText, cs);
                    candidate = stem + parts.extension;
                } else {
                    candidate.replace(options.findText, options.replaceText, cs);
                }
            }
            break;
        }
        case Mode::AddText: {
            if (!options.addText.isEmpty()) {
                if (options.addAsPrefix) {
                    candidate = options.addText + item.currentName;
                } else if (options.preserveExtension && !parts.extension.isEmpty()) {
                    candidate = parts.stem + options.addText + parts.extension;
                } else {
                    candidate = item.currentName + options.addText;
                }
            }
            break;
        }
        case Mode::FormatNumbered: {
            const int width = std::clamp(options.zeroPadWidth, 1, 6);
            const QString num = QString::number(sequence).rightJustified(width, QLatin1Char('0'));
            const QString prefix = options.baseName.isEmpty() ? QStringLiteral("Item") : options.baseName;
            const QString ext = options.preserveExtension ? parts.extension : QString();
            candidate = QStringLiteral("%1 %2%3").arg(prefix, num, ext);
            ++sequence;
            break;
        }
        }

        item.proposedName = candidate;
        item.changed = (candidate != item.currentName);
        const QString destPath = QDir::cleanPath(parentDir + QLatin1Char('/') + candidate);
        item.destinationUrl = QUrl::fromLocalFile(destPath);

        if (!SafeFileCreator::isValidFileNameComponent(candidate)) {
            item.error = QStringLiteral("Invalid file name.");
            ++plan.errorCount;
        } else if (item.changed) {
            ++plan.changedCount;
        }

        destinationCounts[destPath] += 1;
        plan.items.push_back(item);
    }

    // Second pass: flag intra-batch duplicates and on-disk collisions (including
    // swaps onto another selected source, so sequential KIO renames stay non-destructive).
    for (ItemPlan &item : plan.items) {
        if (!item.valid() || !item.changed) {
            continue;
        }
        const QString destPath = QDir::cleanPath(item.destinationUrl.toLocalFile());
        if (destinationCounts.value(destPath) > 1) {
            item.error = QStringLiteral("Duplicate target name in batch.");
            ++plan.errorCount;
            continue;
        }
        const QFileInfo destInfo(destPath);
        if (destInfo.exists() || destInfo.isSymLink()) {
            item.error = sourcePaths.contains(destPath)
                ? QStringLiteral("Target collides with another selected item.")
                : QStringLiteral("An item with this name already exists.");
            ++plan.errorCount;
        }
    }

    return plan;
}
