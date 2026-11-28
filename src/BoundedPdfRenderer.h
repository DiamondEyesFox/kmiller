#pragma once

#include <QImage>
#include <QString>

class BoundedPdfRenderer {
public:
    struct Result {
        int pageCount = 0;
        int pageIndex = -1;
        QImage image;
        QString error;

        bool success() const { return !image.isNull() && error.isEmpty() && pageCount > 0; }
    };

    // Thread-safe: opens the PDF independently on the calling thread, renders
    // the requested page onto opaque white paper with either edge capped at
    // maxEdgePixels, and closes the document before returning.
    static Result renderPage(const QString &path,
                             int pageIndex,
                             double targetDpi = 150.0,
                             double maxEdgePixels = 2048.0);
};
