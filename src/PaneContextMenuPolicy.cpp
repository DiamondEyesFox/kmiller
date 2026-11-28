#include "PaneContextMenuPolicy.h"
#include "LocalFilePolicy.h"

#include <QFileInfo>

PaneContextMenuPolicy::SelectionContext PaneContextMenuPolicy::selectionContext(
    const QList<QUrl> &urls,
    const QUrl &currentRoot,
    bool canPaste,
    bool clipboardIsCut,
    bool firstIsArchive) {
    SelectionContext context;
    context.urls = urls;
    context.currentRootUrl = currentRoot;
    context.multiSelect = urls.size() > 1;
    context.inTrash = LocalFilePolicy::isTrashUrl(currentRoot);
    context.canPaste = canPaste;
    context.clipboardIsCut = clipboardIsCut;

    if (!urls.isEmpty()) {
        context.firstUrl = urls.first();
        context.firstIsLocal = LocalFilePolicy::isLocalFile(context.firstUrl);
        context.firstSupportsKioOps = LocalFilePolicy::canUseKioFileOps(context.firstUrl);
        if (!context.firstIsLocal) {
            const QString name = context.firstUrl.fileName();
            context.firstFileName = name.isEmpty() ? context.firstUrl.toDisplayString() : name;
            context.firstParentPath.clear();
            context.firstIsDirectory = false;
            context.firstIsArchive = false;
            context.firstIsBrokenSymlink = false;
            return context;
        }
        const QFileInfo firstInfo(context.firstUrl.toLocalFile());
        context.firstFileName = firstInfo.fileName();
        context.firstParentPath = firstInfo.absolutePath();
        context.firstIsDirectory = firstInfo.isDir();
        context.firstIsArchive = firstIsArchive;
        context.firstIsBrokenSymlink = firstInfo.isSymLink() && !QFileInfo::exists(firstInfo.symLinkTarget());
    }

    return context;
}

PaneContextMenuPolicy::MenuText PaneContextMenuPolicy::menuText(const SelectionContext &context) {
    const int count = context.urls.size();

    MenuText text;
    text.open = context.multiSelect ? QString("Open %1 Items").arg(count) : QStringLiteral("Open");
    text.cut = context.multiSelect ? QString("Cut %1 Items").arg(count) : QStringLiteral("Cut");
    text.copy = context.multiSelect ? QString("Copy %1 Items").arg(count) : QStringLiteral("Copy");
    text.duplicate = context.multiSelect ? QString("Duplicate %1 Items").arg(count) : QStringLiteral("Duplicate");
    text.trash = context.multiSelect ? QString("Move %1 Items to Trash").arg(count) : QStringLiteral("Move to Trash");
    text.deletePermanently = context.multiSelect
        ? QString("Delete %1 Items Permanently").arg(count)
        : QStringLiteral("Delete Permanently");
    text.compress = context.multiSelect ? QString("Compress %1 Items...").arg(count) : QStringLiteral("Compress...");
    text.properties = context.multiSelect ? QString("Properties (%1 Items)").arg(count) : QStringLiteral("Properties");

    if (!context.multiSelect && context.firstIsDirectory) {
        text.paste = context.clipboardIsCut
            ? QString("Move Into \"%1\"").arg(context.firstFileName)
            : QString("Paste Into \"%1\"").arg(context.firstFileName);
        text.openTerminal = QString("Open Terminal in \"%1\"").arg(context.firstFileName);
    } else {
        text.paste = context.clipboardIsCut ? QStringLiteral("Move Here") : QStringLiteral("Paste");
        text.openTerminal = QStringLiteral("Open Terminal Here");
    }

    return text;
}

QUrl PaneContextMenuPolicy::pasteDestination(const SelectionContext &context) {
    if (!context.multiSelect && context.firstIsDirectory) {
        return context.firstUrl;
    }
    if (context.firstIsLocal && !context.firstParentPath.isEmpty()) {
        return QUrl::fromLocalFile(context.firstParentPath);
    }
    if (context.currentRootUrl.isValid()) {
        return context.currentRootUrl;
    }
    return context.firstUrl.adjusted(QUrl::RemoveFilename | QUrl::StripTrailingSlash);
}

PaneContextMenuPolicy::ArchiveActionMode PaneContextMenuPolicy::archiveActionMode(const SelectionContext &context) {
    return !context.multiSelect && context.firstIsArchive
        ? ArchiveActionMode::Extract
        : ArchiveActionMode::Compress;
}

bool PaneContextMenuPolicy::canOpenWith(const SelectionContext &context) {
    return !context.multiSelect && context.firstIsLocal;
}

bool PaneContextMenuPolicy::canRevealInParent(const SelectionContext &context) {
    return !context.multiSelect && context.firstIsLocal;
}

bool PaneContextMenuPolicy::canCreateSymlink(const SelectionContext &context) {
    return !context.multiSelect && context.firstIsLocal;
}

bool PaneContextMenuPolicy::canRename(const SelectionContext &context) {
    return !context.multiSelect && !context.inTrash && context.firstSupportsKioOps;
}

bool PaneContextMenuPolicy::canCreateNewFolder(const SelectionContext &context) {
    return !context.inTrash && context.firstSupportsKioOps;
}

bool PaneContextMenuPolicy::canOpenTerminal(const SelectionContext &context) {
    return !context.inTrash && context.firstIsLocal;
}

PaneContextMenuPolicy::EmptySpaceContext PaneContextMenuPolicy::emptySpaceContext(
    const QUrl &currentRoot,
    bool canPaste,
    bool clipboardIsCut) {
    EmptySpaceContext context;
    context.inTrash = LocalFilePolicy::isTrashUrl(currentRoot);
    context.inLocalFolder = LocalFilePolicy::isLocalFile(currentRoot);
    context.supportsKioOps = LocalFilePolicy::canUseKioFileOps(currentRoot);
    context.canPaste = !context.inTrash && context.supportsKioOps && canPaste;
    context.clipboardIsCut = context.canPaste && clipboardIsCut;
    return context;
}

PaneContextMenuPolicy::EmptySpaceMenuText PaneContextMenuPolicy::emptySpaceMenuText(const EmptySpaceContext &context) {
    EmptySpaceMenuText text;
    text.primaryTrashAction = QStringLiteral("Empty Trash");
    text.newFolder = QStringLiteral("New Folder");
    text.newFile = QStringLiteral("New File...");
    text.openTerminal = QStringLiteral("Open Terminal Here");
    text.paste = context.clipboardIsCut ? QStringLiteral("Move Items Here") : QStringLiteral("Paste");
    text.viewMenu = QStringLiteral("View");
    text.iconsView = QStringLiteral("Icons");
    text.detailsView = QStringLiteral("Details");
    text.compactView = QStringLiteral("Compact");
    text.millerView = QStringLiteral("Miller Columns");
    text.showHiddenFiles = QStringLiteral("Show Hidden Files");
    return text;
}

bool PaneContextMenuPolicy::emptySpaceShowsTrashActions(const EmptySpaceContext &context) {
    return context.inTrash;
}

bool PaneContextMenuPolicy::emptySpaceCanCreateItems(const EmptySpaceContext &context) {
    return !context.inTrash && context.supportsKioOps;
}

bool PaneContextMenuPolicy::emptySpaceCanCreateFile(const EmptySpaceContext &context) {
    return !context.inTrash && context.inLocalFolder;
}

bool PaneContextMenuPolicy::emptySpaceCanOpenTerminal(const EmptySpaceContext &context) {
    return !context.inTrash && context.inLocalFolder;
}

bool PaneContextMenuPolicy::emptySpaceCanPaste(const EmptySpaceContext &context) {
    return context.canPaste;
}
