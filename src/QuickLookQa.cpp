#include "QuickLookQa.h"
#include "QuickLookDialog.h"
#include "PdfPaper.h"
#include <KZip>

#include <QApplication>
#include <QDebug>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QMediaPlayer>
#include <QPainter>
#include <QPageSize>
#include <QPdfWriter>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStackedWidget>
#include <QTemporaryDir>
#include <QTextEdit>
#include <QThreadPool>

namespace {
bool writeFixture(const QString &path, const QByteArray &data) {
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(data) == data.size();
}

bool writePdf(const QString &path, bool large = false) {
    QPdfWriter writer(path);
    writer.setResolution(72);
    writer.setPageSize(large ? QPageSize(QSizeF(2000, 2000), QPageSize::Millimeter)
                             : QPageSize(QPageSize::A4));
    QPainter painter(&writer);
    if (!painter.isActive()) return false;
    painter.fillRect(0, 0, writer.width(), writer.height(), Qt::red);
    painter.drawText(20, 40, QStringLiteral("Quick Look page one"));
    if (!large) {
        if (!writer.newPage()) return false;
        painter.fillRect(0, 0, writer.width(), writer.height(), Qt::blue);
        painter.drawText(20, 40, QStringLiteral("Quick Look page two"));
    }
    return painter.end();
}

void sendKey(QuickLookDialog &dialog, int key) {
    dialog.activateWindow();
    QApplication::processEvents();
    QWidget *target = QApplication::focusWidget();
    if (!target || target->window() != &dialog) target = &dialog;
    QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
    QApplication::sendEvent(target, &press);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::NoModifier);
    QApplication::sendEvent(target, &release);
    QApplication::processEvents();
}
}

bool runQuickLookQa(const QString &fixturePath) {
    if (!qobject_cast<QApplication*>(QCoreApplication::instance()) || !QDir(fixturePath).exists()) {
        qCritical() << "Quick Look QA requires QApplication and an existing fixture directory";
        return false;
    }
    QTemporaryDir fixtures(QDir(fixturePath).filePath("quicklook-XXXXXX"));
    if (!fixtures.isValid()) return false;
    const auto path = [&fixtures](const char *name) { return fixtures.filePath(QString::fromLatin1(name)); };
    QImage png(32, 24, QImage::Format_RGB32);
    png.fill(Qt::green);
    if (!writePdf(path("two.pdf")) || !writePdf(path("large.pdf"), true) ||
        !writeFixture(path("text.txt"), "Quick Look text fixture\n") ||
        !writeFixture(path("unsupported.bin"), QByteArray(128, '\0')) ||
        !writeFixture(path("corrupt.pdf"), "%PDF-1.7\nnot a valid PDF\n") ||
        !writeFixture(path("empty.pdf"), {}) ||
        !png.save(path("image.png")) || !QDir().mkdir(path("folder"))) {
        qCritical() << "Quick Look QA fixture generation failed";
        return false;
    }

    int checks = 0;
    int failures = 0;
    auto check = [&](bool success, const char *description) {
        ++checks;
        if (!success) { ++failures; qCritical() << "Quick Look QA FAIL:" << description; }
    };
    QuickLookDialog dialog; // No Pane, saved settings, or playback source required.
    auto *stack = dialog.findChild<QStackedWidget*>("quickLookStack");
    auto *image = dialog.findChild<QLabel*>("quickLookPdfImage");
    auto *count = dialog.findChild<QLabel*>("quickLookPdfPageCount");
    auto *previous = dialog.findChild<QPushButton*>("quickLookPdfPrevious");
    auto *next = dialog.findChild<QPushButton*>("quickLookPdfNext");
    auto *scroll = stack ? stack->widget(1)->findChild<QScrollArea*>() : nullptr;
    if (!stack || !image || !count || !previous || !next || !scroll) {
        qCritical() << "Quick Look QA widget discovery failed";
        return false;
    }
    auto flushAsync = [&] {
        QThreadPool::globalInstance()->waitForDone();
        QApplication::processEvents();
        QApplication::processEvents();
    };
    auto show = [&](const QString &file) {
        dialog.showFile(file);
        flushAsync();
    };
    auto pdfReset = [&] {
        bool disabled = true;
        for (auto *shortcut : dialog.findChildren<QShortcut*>()) {
            if (shortcut->key() == QKeySequence(Qt::Key_PageUp) ||
                shortcut->key() == QKeySequence(Qt::Key_PageDown)) disabled &= !shortcut->isEnabled();
        }
        return image->pixmap().isNull() && count->text().isEmpty() &&
               !previous->isEnabled() && !next->isEnabled() && disabled;
    };
    QImage transparent(8, 8, QImage::Format_ARGB32);
    transparent.fill(Qt::transparent);
    transparent.setPixelColor(2, 2, Qt::black);
    transparent.setPixelColor(3, 3, Qt::red);
    const QImage opaque = onWhitePdfPaper(transparent);
    check(!opaque.hasAlphaChannel() && opaque.pixelColor(0, 0) == QColor(Qt::white)
          && opaque.pixelColor(2, 2) == QColor(Qt::black)
          && opaque.pixelColor(3, 3) == QColor(Qt::red),
          "PDF paper compositing preserves ink and fills transparency white");
    {
        QPdfWriter writer(path("paper.pdf"));
        writer.setResolution(72);
        writer.setPageSize(QPageSize(QPageSize::A4));
        QPainter painter(&writer);
        painter.fillRect(20, 20, 80, 30, Qt::white);
        painter.drawText(20, 70, QStringLiteral("Synthetic form: opaque paper test"));
        painter.end();
    }
    show(path("paper.pdf"));
    const QImage paper = image->pixmap().toImage();
    check(!paper.isNull() && !paper.hasAlphaChannel()
          && paper.pixelColor(paper.width() / 2, paper.height() / 2) == QColor(Qt::white),
          "synthetic PDF unpainted page renders on opaque white paper");
    show(path("two.pdf"));
    check(stack->currentIndex() == 1 && count->text() == "Page 1 of 2", "PDF opens at page one");
    check(!previous->isEnabled() && next->isEnabled(), "first-page button bounds");
    QImage first = image->pixmap().toImage();
    check(!first.isNull() && first.width() <= 2048 && first.height() <= 2048, "bounded PDF image");
    check(image->pixmap().width() <= scroll->viewport()->width()
          && image->pixmap().height() <= scroll->viewport()->height(),
          "PDF initially fits the Quick Look viewport");
    dialog.resize(640, 480);
    QApplication::processEvents();
    check(image->pixmap().width() <= scroll->viewport()->width()
          && image->pixmap().height() <= scroll->viewport()->height(),
          "PDF remains fitted after Quick Look resize");
    // Navigation equality is checked at one stable viewport size.
    first = image->pixmap().toImage();
    sendKey(dialog, Qt::Key_PageUp);
    flushAsync();
    check(count->text() == "Page 1 of 2", "PageUp lower bound");
    sendKey(dialog, Qt::Key_PageDown);
    flushAsync();
    check(count->text() == "Page 2 of 2" && previous->isEnabled() && !next->isEnabled(), "PageDown advances and bounds buttons");
    check(image->pixmap().toImage() != first, "page two renders different pixels");
    sendKey(dialog, Qt::Key_PageDown);
    flushAsync();
    check(count->text() == "Page 2 of 2", "PageDown upper bound");
    previous->click();
    flushAsync();
    check(count->text() == "Page 1 of 2" && image->pixmap().toImage() == first, "previous button renders first page");
    next->click();
    flushAsync();
    check(count->text() == "Page 2 of 2", "next button advances");
    sendKey(dialog, Qt::Key_PageUp);
    flushAsync();
    check(count->text() == "Page 1 of 2", "PageUp returns to first page");
    if (scroll) {
        scroll->verticalScrollBar()->setValue(scroll->verticalScrollBar()->maximum());
        next->click();
        flushAsync();
        check(scroll->verticalScrollBar()->value() == 0, "new PDF page resets scroll position");
    } else check(false, "PDF scroll widget exists");
    show(path("two.pdf"));
    check(count->text() == "Page 1 of 2", "reopening document resets page");

    // Alternate every non-PDF preview with PDF to catch stale document/shortcut state.
    for (const auto &item : {qMakePair("text.txt", 2), qMakePair("image.png", 0),
                             qMakePair("folder", 5), qMakePair("unsupported.bin", 4)}) {
        show(path("two.pdf"));
        next->click();
        show(path(item.first));
        check(stack->currentIndex() == item.second, item.first);
        check(pdfReset(), "leaving PDF clears image, count, buttons and shortcuts");
        sendKey(dialog, Qt::Key_PageDown);
        check(stack->currentIndex() == item.second, "PageDown cannot revive stale PDF");
        if (item.second == 2) {
            auto *text = qobject_cast<QTextEdit*>(stack->currentWidget());
            check(text && text->toPlainText() == "Quick Look text fixture\n", "text content retained");
        }
        if (item.second == 0) {
            auto *label = qobject_cast<QLabel*>(stack->currentWidget());
            check(label && !label->pixmap().isNull(), "image preview populated");
        }
    }
    for (const char *invalid : {"corrupt.pdf", "empty.pdf"}) {
        show(path("two.pdf"));
        next->click();
        show(path(invalid));
        auto *error = qobject_cast<QLabel*>(stack->currentWidget());
        check(stack->currentIndex() == 4 && error && error->text().contains("PDF"), "invalid/empty PDF has clear error");
        check(pdfReset(), "invalid PDF cannot retain previous document");
    }
    show(path("large.pdf"));
    check(stack->currentIndex() == 1 && count->text() == "Page 1 of 1", "large single-page PDF loads");
    check(!previous->isEnabled() && !next->isEnabled() && !image->pixmap().isNull() &&
          image->pixmap().width() <= 2048 && image->pixmap().height() <= 2048, "large PDF render cap and single-page bounds");
    show(path("two.pdf"));
    check(count->text() == "Page 1 of 2", "PDF recovers after invalid/different documents");

    // Archive-contents peek in Quick Look (read-only, off-thread)
    {
        const QString zipFile = path("sample.zip");
        KZip zip(zipFile);
        check(zip.open(QIODevice::WriteOnly), "QA zip created");
        zip.writeFile(QStringLiteral("nested/note.txt"), QByteArray("hello archive\n"));
        zip.close();
        show(zipFile);
        auto *archiveText = qobject_cast<QTextEdit*>(stack->currentWidget());
        check(stack->currentIndex() == 2 && archiveText
              && archiveText->toPlainText().contains(QStringLiteral("nested/note.txt")),
              "archive Quick Look peeks entries read-only");
    }

    // Theme switching on Quick Look (Light/Finder vs Dark)
    dialog.applyTheme(2);
    check(!dialog.isDarkTheme() && dialog.styleSheet().contains(QStringLiteral("#f4f5f7")),
          "Quick Look switches to Light theme");
    dialog.applyTheme(3);
    check(!dialog.isDarkTheme(), "Quick Look matches Finder light theme");
    dialog.applyTheme(1);
    check(dialog.isDarkTheme() && dialog.styleSheet().contains(QStringLiteral("#20242b")),
          "Quick Look restores Dark theme");

    show(path("two.pdf"));
    sendKey(dialog, Qt::Key_Escape);
    check(!dialog.isVisible(), "Escape closes PDF Quick Look");
    show(path("text.txt"));
    sendKey(dialog, Qt::Key_Space);
    check(!dialog.isVisible(), "Space closes text Quick Look");
    show(path("two.pdf"));
    next->setFocus();
    sendKey(dialog, Qt::Key_Space);
    check(!dialog.isVisible(), "Space closes PDF with navigation button focus");
    for (auto *player : dialog.findChildren<QMediaPlayer*>()) {
        check(player->source().isEmpty() && player->playbackState() == QMediaPlayer::StoppedState,
              "QA never sets media source or plays audio");
    }
    dialog.close();
    // Complete only the disposable folder-size work before its fixture disappears.
    QThreadPool::globalInstance()->waitForDone();
    QApplication::processEvents();
    qInfo() << "Quick Look QA:" << checks << "checks," << failures << "failures";
    return failures == 0;
}
