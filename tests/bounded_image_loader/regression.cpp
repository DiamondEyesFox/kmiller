#include "../../src/BoundedImageLoader.h"

#include <QCoreApplication>
#include <QDebug>
#include <QImage>
#include <QTemporaryDir>

static void require(bool value, const char *message) {
    if (!value) { qCritical().noquote() << "FAIL:" << message; std::exit(1); }
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);
    QTemporaryDir fixture;
    require(fixture.isValid(), "fixture");

    const QString path = fixture.filePath(QStringLiteral("ordinary.png"));
    QImage source(100, 50, QImage::Format_ARGB32);
    source.fill(Qt::red);
    require(source.save(path), "save fixture image");

    auto result = BoundedImageLoader::load(path, QSize(20, 20));
    require(result.success(), "bounded load");
    require(result.image.size() == QSize(20, 10), "scaled decode result");

    BoundedImageLoader::Limits limits;
    limits.maxFileBytes = 1;
    require(!BoundedImageLoader::load(path, QSize(20, 20), limits).success(), "encoded size ceiling");

    limits = BoundedImageLoader::Limits{};
    limits.maxSourcePixelsWithScaledDecode = 100;
    limits.maxSourcePixelsWithoutScaledDecode = 100;
    require(!BoundedImageLoader::load(path, QSize(20, 20), limits).success(), "source pixel ceiling");
    require(!BoundedImageLoader::dimensionsAreSafe(QSize(40000, 1), true), "edge ceiling");
    require(!BoundedImageLoader::dimensionsAreSafe(QSize(), true), "invalid dimensions");

    qInfo() << "bounded_image_loader: PASS";
    return 0;
}
