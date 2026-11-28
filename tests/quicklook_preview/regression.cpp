#include "ArchiveService.h"
#include "BoundedPdfRenderer.h"
#include "QuickLookHighlighter.h"

#include <QApplication>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextDocument>
#include <KZip>

#include <cstdio>

namespace {

int failures = 0;

void check(bool condition, const char *label) {
    fprintf(stderr, "%s quicklook-preview: %s\n", condition ? "PASS" : "FAIL", label);
    if (!condition) {
        ++failures;
    }
}

bool writePdf(const QString &path, bool oversized = false) {
    QPdfWriter writer(path);
    writer.setResolution(72);
    writer.setPageSize(oversized ? QPageSize(QSizeF(2000, 2000), QPageSize::Millimeter)
                                 : QPageSize(QPageSize::A4));
    QPainter painter(&writer);
    if (!painter.isActive()) return false;
    painter.fillRect(0, 0, writer.width(), writer.height(), Qt::white);
    painter.drawText(30, 60, QStringLiteral("Page One"));
    if (!oversized) {
        if (!writer.newPage()) return false;
        painter.fillRect(0, 0, writer.width(), writer.height(), Qt::yellow);
        painter.drawText(30, 60, QStringLiteral("Page Two"));
    }
    return painter.end();
}

} // namespace

int main(int argc, char *argv[]) {
    QApplication app(argc, argv);

    QTemporaryDir temp;
    check(temp.isValid(), "temp fixture dir created");
    if (!temp.isValid()) return 1;

    // 1. BoundedPdfRenderer tests
    const QString pdfPath = temp.filePath(QStringLiteral("sample.pdf"));
    const QString largePdfPath = temp.filePath(QStringLiteral("large.pdf"));
    const QString corruptPdfPath = temp.filePath(QStringLiteral("corrupt.pdf"));
    check(writePdf(pdfPath, false) && writePdf(largePdfPath, true), "synthetic PDFs generated");
    {
        QFile bad(corruptPdfPath);
        check(bad.open(QIODevice::WriteOnly) && bad.write("%PDF-1.7\nbroken\n") > 0, "corrupt PDF written");
    }

    const auto p0 = BoundedPdfRenderer::renderPage(pdfPath, 0);
    const auto p1 = BoundedPdfRenderer::renderPage(pdfPath, 1);
    const auto pBadIdx = BoundedPdfRenderer::renderPage(pdfPath, 5);
    const auto pLarge = BoundedPdfRenderer::renderPage(largePdfPath, 0);
    const auto pCorrupt = BoundedPdfRenderer::renderPage(corruptPdfPath, 0);

    check(p0.success() && p0.pageCount == 2 && p0.pageIndex == 0 && !p0.image.hasAlphaChannel(),
          "page 0 renders with opaque white paper and accurate page count");
    check(p1.success() && p1.pageIndex == 1 && p1.image != p0.image,
          "page 1 renders distinct pixels");
    check(!pBadIdx.success() && !pBadIdx.error.isEmpty(), "out-of-range page fails cleanly");
    check(pLarge.success() && pLarge.image.width() <= 2048 && pLarge.image.height() <= 2048,
          "oversized PDF capped within 2048px edge");
    check(!pCorrupt.success() && pCorrupt.error.contains(QStringLiteral("PDF")),
          "corrupt PDF reports clear error");

    // 2. QuickLookHighlighter tests
    check(QuickLookHighlighter::languageForPath(QStringLiteral("main.cpp")) == QuickLookHighlighter::Language::CStyle,
          "C++ detected as CStyle");
    check(QuickLookHighlighter::languageForPath(QStringLiteral("script.py")) == QuickLookHighlighter::Language::Python,
          "Python detected");
    check(QuickLookHighlighter::languageForPath(QStringLiteral("README.md")) == QuickLookHighlighter::Language::Markdown,
          "Markdown detected");
    check(QuickLookHighlighter::languageForPath(QStringLiteral("data.json")) == QuickLookHighlighter::Language::Json,
          "JSON detected");
    check(QuickLookHighlighter::languageForPath(QStringLiteral("CMakeLists.txt")) == QuickLookHighlighter::Language::Config,
          "CMakeLists.txt detected as Config");
    check(QuickLookHighlighter::languageForPath(QStringLiteral("notes.txt")) == QuickLookHighlighter::Language::Plain,
          "Plain text stays Plain");

    QTextDocument doc;
    const QString sampleCode = QStringLiteral("int main() {\n    // comment\n    return 42;\n}\n");
    doc.setPlainText(sampleCode);
    QuickLookHighlighter highlighter(&doc);
    highlighter.configure(QuickLookHighlighter::Language::CStyle, true);
    check(doc.toPlainText() == sampleCode, "syntax highlighter preserves exact plain text");
    check(!doc.firstBlock().layout()->formats().isEmpty(), "C++ line receives syntax highlight formats");
    highlighter.configure(QuickLookHighlighter::Language::CStyle, false);
    check(!highlighter.isDarkPalette() && !doc.firstBlock().layout()->formats().isEmpty(),
          "light palette rehighlights cleanly");

    // 3. ArchiveService::previewContents read-only peek test
    const QString zipPath = temp.filePath(QStringLiteral("bundle.zip"));
    {
        KZip zip(zipPath);
        check(zip.open(QIODevice::WriteOnly), "test zip opened for writing");
        zip.writeFile(QStringLiteral("docs/readme.md"), QByteArray("# Hello\n"));
        zip.writeFile(QStringLiteral("src/app.cpp"), QByteArray("int main() { return 0; }\n"));
        zip.close();
    }

    const QStringList beforeFiles = QDir(temp.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
    const auto fullPreview = ArchiveService::previewContents(zipPath, 100);
    const QStringList afterFiles = QDir(temp.path()).entryList(QDir::AllEntries | QDir::NoDotAndDotDot);
    check(fullPreview.success && fullPreview.totalEntries >= 4 && fullPreview.totalUncompressedBytes == 33,
          "archive preview reports accurate entry count and uncompressed bytes");
    check(beforeFiles == afterFiles, "archive preview does not extract anything to disk");

    const auto cappedPreview = ArchiveService::previewContents(zipPath, 1);
    check(cappedPreview.success && cappedPreview.entries.size() == 1 && cappedPreview.truncated,
          "archive preview enforces maxEntries cap and sets truncated flag");

    const auto badPreview = ArchiveService::previewContents(corruptPdfPath, 50);
    check(!badPreview.success && !badPreview.errorMessage.isEmpty(),
          "non-archive file rejected cleanly by previewContents");

    return failures == 0 ? 0 : 1;
}
