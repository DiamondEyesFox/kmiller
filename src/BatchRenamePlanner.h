#pragma once

#include <QList>
#include <QString>
#include <QUrl>

class BatchRenamePlanner {
public:
    enum class Mode {
        ReplaceText,
        AddText,
        FormatNumbered
    };

    struct Options {
        Mode mode = Mode::ReplaceText;
        QString findText;
        QString replaceText;
        bool caseSensitive = false;
        QString addText;
        bool addAsPrefix = true;
        QString baseName;
        int startIndex = 1;
        int zeroPadWidth = 2;
        bool preserveExtension = true;
    };

    struct ItemPlan {
        QUrl sourceUrl;
        QString currentName;
        QString proposedName;
        QUrl destinationUrl;
        bool changed = false;
        QString error;

        bool valid() const { return error.isEmpty(); }
    };

    struct Plan {
        QList<ItemPlan> items;
        int changedCount = 0;
        int errorCount = 0;

        bool canExecute() const { return changedCount > 0 && errorCount == 0; }
    };

    static Plan buildPlan(const QList<QUrl> &urls, const Options &options);
};
