#include "LocalFilePolicy.h"
#include "PaneContextMenuPolicy.h"
#include "SymlinkItemDelegate.h"

#include <QApplication>
#include <QColor>
#include <QStandardItemModel>
#include <QStyleOptionViewItem>
#include <QUrl>

#include <cstdio>

namespace {

int failures = 0;

void check(bool condition, const char *label) {
    fprintf(stderr, "%s remote-and-links: %s\n", condition ? "PASS" : "FAIL", label);
    if (!condition) {
        ++failures;
    }
}

class TestSymlinkDelegate : public SymlinkItemDelegate {
public:
    using SymlinkItemDelegate::SymlinkItemDelegate;
    void inspectStyleOption(QStyleOptionViewItem *option, const QModelIndex &index) const {
        initStyleOption(option, index);
    }
};

} // namespace

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    // 1. SymlinkItemDelegate italic styling & broken-link presentation
    {
        QStandardItemModel model(3, 2);
        model.setItem(0, 0, new QStandardItem(QStringLiteral("regular-folder")));
        model.setItem(0, 1, new QStandardItem(QStringLiteral("4 KB")));
        model.setItem(1, 0, new QStandardItem(QStringLiteral("bin")));
        model.setItem(1, 1, new QStandardItem(QStringLiteral("7 B")));
        model.setItem(2, 0, new QStandardItem(QStringLiteral("stale-link")));
        model.setItem(2, 1, new QStandardItem(QStringLiteral("0 B")));

        TestSymlinkDelegate delegate([](const QModelIndex &idx) {
            if (idx.column() != 0) return SymlinkItemDelegate::LinkState::None;
            if (idx.row() == 1) return SymlinkItemDelegate::LinkState::Link;
            if (idx.row() == 2) return SymlinkItemDelegate::LinkState::BrokenLink;
            return SymlinkItemDelegate::LinkState::None;
        });

        QStyleOptionViewItem regularOpt;
        delegate.inspectStyleOption(&regularOpt, model.index(0, 0));
        check(!regularOpt.font.italic() && regularOpt.text == QStringLiteral("regular-folder"),
              "regular file renders upright without link suffix");

        QStyleOptionViewItem linkOpt;
        delegate.inspectStyleOption(&linkOpt, model.index(1, 0));
        check(linkOpt.font.italic() && linkOpt.text == QStringLiteral("bin"),
              "valid symlink renders italicized without noisy [link] suffix");

        QStyleOptionViewItem linkCol1Opt;
        delegate.inspectStyleOption(&linkCol1Opt, model.index(1, 1));
        check(!linkCol1Opt.font.italic(),
              "non-name columns of symlink rows stay upright");

        QStyleOptionViewItem brokenOpt;
        delegate.inspectStyleOption(&brokenOpt, model.index(2, 0));
        check(brokenOpt.font.italic()
                  && brokenOpt.text == QStringLiteral("stale-link [broken link]")
                  && brokenOpt.palette.color(QPalette::Text) == QColor(QStringLiteral("#e06c75")),
              "broken symlink renders italicized with [broken link] label and warning tint");
    }

    // 2. LocalFilePolicy device & network scheme boundaries
    {
        const QUrl localUrl = QUrl::fromLocalFile(QStringLiteral("/tmp"));
        check(LocalFilePolicy::isLocalFile(localUrl)
                  && !LocalFilePolicy::isDeviceOrRemoteUrl(localUrl)
                  && LocalFilePolicy::canBrowseLocation(localUrl)
                  && LocalFilePolicy::canUseKioFileOps(localUrl),
              "local file:// URL is local, browsable, and KIO-op-capable");

        const QList<QUrl> supportedRemote = {
            QUrl(QStringLiteral("mtp:/Pixel 9/Internal shared storage/DCIM")),
            QUrl(QStringLiteral("afc:/iPhone/DCIM")),
            QUrl(QStringLiteral("kdeconnect://device123/")),
            QUrl(QStringLiteral("obexftp://00-11-22-33-44-55/")),
            QUrl(QStringLiteral("gphoto2:/camera/")),
            QUrl(QStringLiteral("camera:/canon/")),
            QUrl(QStringLiteral("sftp://user@nas.local/home/user")),
            QUrl(QStringLiteral("smb://nas.local/media")),
            QUrl(QStringLiteral("fish://user@box.local/tmp")),
            QUrl(QStringLiteral("nfs://nas.local/export/data")),
            QUrl(QStringLiteral("ftp://files.example.invalid/pub")),
            QUrl(QStringLiteral("ftps://files.example.invalid/pub")),
            QUrl(QStringLiteral("dav://cloud.example.invalid/remote.php/dav")),
            QUrl(QStringLiteral("davs://cloud.example.invalid/remote.php/dav")),
            QUrl(QStringLiteral("webdav://cloud.example.invalid/share")),
            QUrl(QStringLiteral("webdavs://cloud.example.invalid/share")),
            QUrl(QStringLiteral("remote:/")),
        };
        bool allSupportedOk = true;
        for (const QUrl &u : supportedRemote) {
            if (LocalFilePolicy::isLocalFile(u)
                || !LocalFilePolicy::isDeviceOrRemoteUrl(u)
                || !LocalFilePolicy::canBrowseLocation(u)
                || !LocalFilePolicy::canUseKioFileOps(u)) {
                allSupportedOk = false;
                fprintf(stderr, "  failed supported URL: %s\n", qPrintable(u.toString()));
            }
        }
        check(allSupportedOk, "all phone, camera, and network KIO schemes are browsable and KIO-op-capable without being local");

        const QList<QUrl> blockedSchemes = {
            QUrl(QStringLiteral("http://example.invalid/")),
            QUrl(QStringLiteral("https://example.invalid/file.pdf")),
            QUrl(QStringLiteral("javascript:alert(1)")),
            QUrl(QStringLiteral("mailto:user@example.invalid")),
            QUrl(),
        };
        bool allBlockedOk = true;
        for (const QUrl &u : blockedSchemes) {
            if (LocalFilePolicy::isLocalFile(u)
                || LocalFilePolicy::isDeviceOrRemoteUrl(u)
                || LocalFilePolicy::canBrowseLocation(u)
                || LocalFilePolicy::canUseKioFileOps(u)) {
                allBlockedOk = false;
                fprintf(stderr, "  failed blocked URL: %s\n", qPrintable(u.toString()));
            }
        }
        check(allBlockedOk, "web, mailto, javascript, and empty URLs remain blocked");

        const QUrl trashUrl(QStringLiteral("trash:/"));
        const QUrl searchUrl(QStringLiteral("filenamesearch:/?search=test&url=file:///tmp"));
        check(LocalFilePolicy::canBrowseLocation(trashUrl)
                  && !LocalFilePolicy::isDeviceOrRemoteUrl(trashUrl)
                  && !LocalFilePolicy::canUseKioFileOps(trashUrl),
              "trash:/ remains browsable without being treated as device/remote KIO target");
        check(LocalFilePolicy::canBrowseLocation(searchUrl)
                  && !LocalFilePolicy::isDeviceOrRemoteUrl(searchUrl)
                  && !LocalFilePolicy::canUseKioFileOps(searchUrl),
              "filenamesearch:/ remains browsable without being treated as device/remote KIO target");

        const QUrl sftpUrl(QStringLiteral("sftp://nas.local/home/file.txt"));
        check(!LocalFilePolicy::allLocalFiles({localUrl, sftpUrl}),
              "allLocalFiles rejects mixed local + remote list");
        check(LocalFilePolicy::allKioFileOpsSupported({localUrl, sftpUrl}),
              "allKioFileOpsSupported accepts mixed local + remote list");
        check(!LocalFilePolicy::allKioFileOpsSupported({localUrl, QUrl(QStringLiteral("https://example.invalid"))}),
              "allKioFileOpsSupported rejects list containing unsupported scheme");

        const QString remoteLocalOnlyMsg = LocalFilePolicy::unsupportedLocationMessage(sftpUrl, QStringLiteral("Open Terminal"));
        const QString webBlockedMsg = LocalFilePolicy::unsupportedLocationMessage(QUrl(QStringLiteral("https://example.invalid")), QStringLiteral("Browsing"));
        check(remoteLocalOnlyMsg.contains(QStringLiteral("local files only"), Qt::CaseInsensitive)
                  && remoteLocalOnlyMsg.contains(QStringLiteral("sftp"), Qt::CaseInsensitive),
              "local-only operations on remote URLs report clear local-only message");
        check(webBlockedMsg.contains(QStringLiteral("not supported"), Qt::CaseInsensitive)
                  && webBlockedMsg.contains(QStringLiteral("https"), Qt::CaseInsensitive),
              "unsupported schemes report clear unsupported message");
    }

    // 3. PaneContextMenuPolicy remote/device capabilities vs local-only boundaries
    {
        const QUrl remoteRoot(QStringLiteral("sftp://nas.local/home/cody"));
        const QUrl remoteFile(QStringLiteral("sftp://nas.local/home/cody/notes.txt"));
        const auto remoteSel = PaneContextMenuPolicy::selectionContext({remoteFile}, remoteRoot, true, false, false);
        check(!remoteSel.firstIsLocal
                  && remoteSel.firstSupportsKioOps
                  && remoteSel.firstFileName == QStringLiteral("notes.txt"),
              "remote selection extracts filename and KIO capability cleanly");
        check(PaneContextMenuPolicy::canRename(remoteSel)
                  && PaneContextMenuPolicy::canCreateNewFolder(remoteSel)
                  && PaneContextMenuPolicy::pasteDestination(remoteSel) == remoteRoot,
              "remote selection permits rename, new folder, and paste into current remote root");
        check(!PaneContextMenuPolicy::canOpenWith(remoteSel)
                  && !PaneContextMenuPolicy::canRevealInParent(remoteSel)
                  && !PaneContextMenuPolicy::canCreateSymlink(remoteSel)
                  && !PaneContextMenuPolicy::canOpenTerminal(remoteSel),
              "remote selection keeps local-only actions disabled");

        const QUrl phoneRoot(QStringLiteral("mtp:/Pixel/DCIM"));
        const auto phoneEmpty = PaneContextMenuPolicy::emptySpaceContext(phoneRoot, true, false);
        check(PaneContextMenuPolicy::emptySpaceCanCreateItems(phoneEmpty)
                  && PaneContextMenuPolicy::emptySpaceCanPaste(phoneEmpty)
                  && !PaneContextMenuPolicy::emptySpaceCanCreateFile(phoneEmpty)
                  && !PaneContextMenuPolicy::emptySpaceCanOpenTerminal(phoneEmpty),
              "phone empty-space menu allows New Folder and Paste while keeping New File and Terminal local-only");

        const auto searchEmpty = PaneContextMenuPolicy::emptySpaceContext(
            QUrl(QStringLiteral("filenamesearch:/?search=foo&url=file:///tmp")), true, false);
        check(!PaneContextMenuPolicy::emptySpaceCanCreateItems(searchEmpty)
                  && !PaneContextMenuPolicy::emptySpaceCanPaste(searchEmpty)
                  && !PaneContextMenuPolicy::emptySpaceCanOpenTerminal(searchEmpty),
              "search results empty-space menu disables folder creation, paste, and terminal");
    }

    return failures == 0 ? 0 : 1;
}
