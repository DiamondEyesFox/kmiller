#pragma once
#include <QImage>
#include <QPainter>

// PDF paper is opaque even when page content leaves pixels unpainted.
// Do not apply this to ordinary images, whose transparency is intentional.
inline QImage onWhitePdfPaper(const QImage &image) {
    if (image.isNull()) return {};
    QImage paper(image.size(), QImage::Format_RGB32);
    paper.fill(Qt::white);
    QPainter painter(&paper);
    painter.drawImage(0, 0, image);
    painter.end();
    return paper;
}
