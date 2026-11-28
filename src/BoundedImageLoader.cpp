#include "BoundedImageLoader.h"

#include <QFile>
#include <QImageIOHandler>
#include <QImageReader>

#include <algorithm>
#include <sys/stat.h>

bool BoundedImageLoader::dimensionsAreSafe(const QSize &sourceSize,
                                           bool supportsScaledDecode) {
    return dimensionsAreSafe(sourceSize, supportsScaledDecode, Limits{});
}

bool BoundedImageLoader::dimensionsAreSafe(const QSize &sourceSize,
                                           bool supportsScaledDecode,
                                           const Limits &limits) {
    if (!sourceSize.isValid() || sourceSize.isEmpty()
        || sourceSize.width() > limits.maxSourceEdge
        || sourceSize.height() > limits.maxSourceEdge) return false;

    const quint64 width = static_cast<quint64>(sourceSize.width());
    const quint64 height = static_cast<quint64>(sourceSize.height());
    const quint64 pixelLimit = supportsScaledDecode
        ? limits.maxSourcePixelsWithScaledDecode
        : limits.maxSourcePixelsWithoutScaledDecode;
    return height == 0 || width <= pixelLimit / height;
}

BoundedImageLoader::Result BoundedImageLoader::load(const QString &path,
                                                     const QSize &requestedSize) {
    return load(path, requestedSize, Limits{});
}

BoundedImageLoader::Result BoundedImageLoader::load(const QString &path,
                                                     const QSize &requestedSize,
                                                     const Limits &limits) {
    QFile file(path);
    struct stat metadata {};
    if (!file.open(QIODevice::ReadOnly)
        || ::fstat(file.handle(), &metadata) != 0
        || !S_ISREG(metadata.st_mode)
        || metadata.st_size < 0
        || metadata.st_size > limits.maxFileBytes) {
        return {QImage(), QStringLiteral("Image file is unavailable or exceeds the encoded-size safety limit.")};
    }

    // Metadata validation and decoding share one already-open file description,
    // so a pathname replacement cannot swap in a different encoded payload.
    QImageReader reader(&file);
    reader.setAutoTransform(true);
    if (!reader.canRead()) return {QImage(), QStringLiteral("Unreadable image.")};

    const bool supportsScaledDecode = reader.supportsOption(QImageIOHandler::ScaledSize);
    const QSize sourceSize = reader.size();
    if (!dimensionsAreSafe(sourceSize, supportsScaledDecode, limits)) {
        return {QImage(), QStringLiteral("Image dimensions exceed the preview safety limit.")};
    }

    QSize target = requestedSize.isValid() && !requestedSize.isEmpty()
        ? requestedSize : QSize(limits.maxOutputEdge, limits.maxOutputEdge);
    target.setWidth(std::clamp(target.width(), 1, limits.maxOutputEdge));
    target.setHeight(std::clamp(target.height(), 1, limits.maxOutputEdge));
    const QSize decodeSize = sourceSize.scaled(target, Qt::KeepAspectRatio);
    if (supportsScaledDecode && decodeSize != sourceSize) reader.setScaledSize(decodeSize);

    QImage image = reader.read();
    if (image.isNull()) return {QImage(), reader.errorString().isEmpty()
        ? QStringLiteral("Unreadable image.") : reader.errorString()};
    if (static_cast<quint64>(image.sizeInBytes()) > limits.maxDecodedBytes) {
        return {QImage(), QStringLiteral("Decoded image exceeds the preview memory safety limit.")};
    }
    if (image.size() != decodeSize) {
        image = image.scaled(decodeSize, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return {image, QString()};
}
