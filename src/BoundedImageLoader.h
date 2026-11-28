#pragma once

#include <QImage>
#include <QSize>
#include <QString>

class BoundedImageLoader {
public:
    struct Limits {
        qint64 maxFileBytes = 256LL * 1024 * 1024;
        quint64 maxSourcePixelsWithScaledDecode = 100ULL * 1000 * 1000;
        quint64 maxSourcePixelsWithoutScaledDecode = 16ULL * 1000 * 1000;
        quint64 maxDecodedBytes = 64ULL * 1024 * 1024;
        int maxSourceEdge = 32768;
        int maxOutputEdge = 2048;
    };

    struct Result {
        QImage image;
        QString error;
        bool success() const { return !image.isNull() && error.isEmpty(); }
    };

    static Result load(const QString &path, const QSize &requestedSize);
    static Result load(const QString &path, const QSize &requestedSize,
                       const Limits &limits);
    static bool dimensionsAreSafe(const QSize &sourceSize, bool supportsScaledDecode);
    static bool dimensionsAreSafe(const QSize &sourceSize, bool supportsScaledDecode,
                                  const Limits &limits);
};
