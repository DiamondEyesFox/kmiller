#include "PropertiesDialog.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QLabel>
#include <QPixmap>
#include <QTemporaryDir>
#include <QUrl>

#include <cstdio>

namespace {

int failures = 0;

void check(bool condition, const char *label) {
    fprintf(stderr, "%s ui-polish: %s\n", condition ? "PASS" : "FAIL", label);
    if (!condition) {
        ++failures;
    }
}

} // namespace

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    // 1. Bundled KMiller app icon loads cleanly from Qt resources
    const QPixmap pngIcon(QStringLiteral(":/icons/kmiller.png"));
    check(!pngIcon.isNull() && pngIcon.width() == 128 && pngIcon.height() == 128,
          "bundled 128x128 kmiller.png resource loads cleanly");
    const QIcon icon(QStringLiteral(":/icons/kmiller.png"));
    check(!icon.isNull() && !icon.pixmap(64, 64).isNull(),
          "QIcon renders bundled KMiller app icon");

    // 2. PropertiesDialog symlink target inspection (valid & broken symlinks)
    QTemporaryDir temp;
    check(temp.isValid(), "temporary fixture created");
    if (!temp.isValid()) return 1;

    const QString targetFile = temp.filePath(QStringLiteral("real.txt"));
    {
        QFile f(targetFile);
        check(f.open(QIODevice::WriteOnly) && f.write("data\n") == 5, "target file created");
    }
    const QString goodLink = temp.filePath(QStringLiteral("good-link"));
    check(QFile::link(targetFile, goodLink), "valid symlink created");

    const QString missingTarget = temp.filePath(QStringLiteral("deleted.txt"));
    const QString brokenLink = temp.filePath(QStringLiteral("broken-link"));
    check(QFile::link(missingTarget, brokenLink), "broken symlink created");

    {
        PropertiesDialog dlg(QUrl::fromLocalFile(targetFile));
        auto *linkLabel = dlg.findChild<QLabel *>(QStringLiteral("propertiesSymlinkTarget"));
        check(linkLabel && linkLabel->isHidden(), "regular file hides Link Target row");
    }
    {
        PropertiesDialog dlg(QUrl::fromLocalFile(goodLink));
        auto *linkLabel = dlg.findChild<QLabel *>(QStringLiteral("propertiesSymlinkTarget"));
        check(linkLabel && !linkLabel->isHidden() && linkLabel->text() == targetFile,
              "valid symlink shows exact Link Target");
    }
    {
        PropertiesDialog dlg(QUrl::fromLocalFile(brokenLink));
        auto *linkLabel = dlg.findChild<QLabel *>(QStringLiteral("propertiesSymlinkTarget"));
        check(linkLabel && !linkLabel->isHidden()
              && linkLabel->text().contains(missingTarget)
              && linkLabel->text().contains(QStringLiteral("broken link")),
              "broken symlink displays target and broken-link indicator without failing");
    }

    return failures == 0 ? 0 : 1;
}
