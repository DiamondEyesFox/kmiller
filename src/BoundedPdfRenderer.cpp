#include "BoundedPdfRenderer.h"
#include "PdfPaper.h"

#include <poppler-qt6.h>

#include <algorithm>
#include <cmath>
#include <memory>

BoundedPdfRenderer::Result BoundedPdfRenderer::renderPage(const QString &path,
                                                          int pageIndex,
                                                          double targetDpi,
                                                          double maxEdgePixels) {
    if (path.isEmpty()) {
        return {0, -1, QImage(), QStringLiteral("Unreadable, empty or locked PDF")};
    }

    std::unique_ptr<Poppler::Document> doc = Poppler::Document::load(path);
    if (!doc || doc->isLocked() || doc->numPages() <= 0) {
        return {0, -1, QImage(), QStringLiteral("Unreadable, empty or locked PDF")};
    }

    const int totalPages = doc->numPages();
    if (pageIndex < 0 || pageIndex >= totalPages) {
        return {totalPages, -1, QImage(),
                QStringLiteral("PDF page %1 is out of range").arg(pageIndex + 1)};
    }

    doc->setRenderHint(Poppler::Document::Antialiasing);
    doc->setRenderHint(Poppler::Document::TextAntialiasing);

    QImage rendered;
    {
        // Keep Poppler::Page scoped strictly inside its owning Poppler::Document.
        std::unique_ptr<Poppler::Page> page(doc->page(pageIndex));
        if (page) {
            const QSizeF points = page->pageSizeF();
            if (std::isfinite(points.width()) && std::isfinite(points.height())
                && points.width() > 0.0 && points.height() > 0.0) {
                const double safeDpi = std::clamp(targetDpi, 18.0, 300.0);
                const double safeMaxEdge = std::clamp(maxEdgePixels, 64.0, 2048.0);
                const double dpi = std::min(
                    safeDpi,
                    safeMaxEdge * 72.0 / std::max(points.width(), points.height()));
                rendered = onWhitePdfPaper(page->renderToImage(dpi, dpi));
            }
        }
    }

    if (rendered.isNull()) {
        return {totalPages, -1, QImage(),
                QStringLiteral("Failed to render PDF page %1").arg(pageIndex + 1)};
    }

    return {totalPages, pageIndex, rendered, QString()};
}
