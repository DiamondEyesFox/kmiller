#pragma once

#include <QKeySequence>
#include <QString>
#include <QUrl>

class PaneContextMenuPolicy {
public:
    enum class ArchiveActionMode {
        Compress,
        Extract
    };

    struct SelectionContext {
        QList<QUrl> urls;
        QUrl firstUrl;
        QUrl currentRootUrl;
        QString firstFileName;
        QString firstParentPath;
        bool multiSelect = false;
        bool firstIsLocal = false;
        bool firstSupportsKioOps = false;
        bool firstIsDirectory = false;
        bool firstIsArchive = false;
        bool firstIsBrokenSymlink = false;
        bool inTrash = false;
        bool canPaste = false;
        bool clipboardIsCut = false;
    };

    struct MenuText {
        QString open;
        QString cut;
        QString copy;
        QString paste;
        QString duplicate;
        QString trash;
        QString deletePermanently;
        QString compress;
        QString openTerminal;
        QString properties;
    };

    struct EmptySpaceContext {
        bool inTrash = false;
        bool inLocalFolder = false;
        bool supportsKioOps = false;
        bool canPaste = false;
        bool clipboardIsCut = false;
    };

    struct EmptySpaceMenuText {
        QString primaryTrashAction;
        QString newFolder;
        QString newFile;
        QString openTerminal;
        QString paste;
        QString viewMenu;
        QString iconsView;
        QString detailsView;
        QString compactView;
        QString millerView;
        QString showHiddenFiles;
    };

    static SelectionContext selectionContext(
        const QList<QUrl> &urls,
        const QUrl &currentRoot,
        bool canPaste,
        bool clipboardIsCut,
        bool firstIsArchive);

    static MenuText menuText(const SelectionContext &context);
    static QUrl pasteDestination(const SelectionContext &context);
    static ArchiveActionMode archiveActionMode(const SelectionContext &context);

    static bool canOpenWith(const SelectionContext &context);
    static bool canRevealInParent(const SelectionContext &context);
    static bool canCreateSymlink(const SelectionContext &context);
    static bool canRename(const SelectionContext &context);
    static bool canCreateNewFolder(const SelectionContext &context);
    static bool canOpenTerminal(const SelectionContext &context);

    static EmptySpaceContext emptySpaceContext(const QUrl &currentRoot, bool canPaste, bool clipboardIsCut);
    static EmptySpaceMenuText emptySpaceMenuText(const EmptySpaceContext &context);
    static bool emptySpaceShowsTrashActions(const EmptySpaceContext &context);
    static bool emptySpaceCanCreateItems(const EmptySpaceContext &context);
    static bool emptySpaceCanCreateFile(const EmptySpaceContext &context);
    static bool emptySpaceCanOpenTerminal(const EmptySpaceContext &context);
    static bool emptySpaceCanPaste(const EmptySpaceContext &context);
};
