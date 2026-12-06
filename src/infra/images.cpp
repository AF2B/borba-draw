#include "borba/draw/infra/images.hpp"

#include <QFile>
#include <QImage>

#include "borba/draw/infra/renderer.hpp"

namespace borba::draw::infra {

namespace {

constexpr double MM_PER_INCH = 25.4;
constexpr double INCHES_PER_METRE = 39.3700787;
constexpr double FALLBACK_DPI = 96.0;
/// Alpha below which a pixel is paper, out of 255.
constexpr int OPAQUE_ENOUGH = 128;

double millimetres_per_pixel(const QImage& image) {
    const double dpi =
        image.dotsPerMeterX() > 0 ? image.dotsPerMeterX() / INCHES_PER_METRE : FALLBACK_DPI;
    return MM_PER_INCH / dpi;
}

} // namespace

std::expected<domain::Shape, FileError> load_image(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(FileError::CannotRead);
    }
    const QByteArray bytes = file.readAll();
    QImage image;
    if (!image.loadFromData(bytes)) {
        return std::unexpected(FileError::Malformed);
    }
    auto data = std::make_shared<domain::ImageData>();
    data->encoded.assign(bytes.begin(), bytes.end());
    data->width = image.width();
    data->height = image.height();
    const double scale = millimetres_per_pixel(image);
    domain::Shape shape;
    shape.geometry = domain::ImageGeometry{
        {{},
         {static_cast<double>(image.width()) * scale, static_cast<double>(image.height()) * scale}},
        std::move(data)};
    shape.style.stroke.reset();
    return shape;
}

domain::Bitmap bitmap_of(const std::shared_ptr<const domain::ImageData>& data, int threshold) {
    const QImage image = decoded(data).convertToFormat(QImage::Format_ARGB32);
    domain::Bitmap bitmap{image.width(), image.height(), {}};
    bitmap.ink.resize(
        static_cast<std::size_t>(image.width()) * static_cast<std::size_t>(image.height()));
    for (int y = 0; y < image.height(); ++y) {
        for (int x = 0; x < image.width(); ++x) {
            const QRgb pixel = image.pixel(x, y);
            const bool ink = qAlpha(pixel) >= OPAQUE_ENOUGH && qGray(pixel) < threshold;
            bitmap.ink
                [(static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width())) +
                 static_cast<std::size_t>(x)] = ink ? 1 : 0;
        }
    }
    return bitmap;
}

} // namespace borba::draw::infra
