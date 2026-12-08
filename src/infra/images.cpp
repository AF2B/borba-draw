#include "borba/draw/infra/images.hpp"

#include <QBuffer>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QImageReader>
#include <QImageWriter>
#include <QPainter>
#include <algorithm>
#include <array>
#include <cstring>
#include <span>

#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/infra/renderer.hpp"

namespace borba::draw::infra {

namespace {

constexpr double MM_PER_INCH = 25.4;
constexpr double INCHES_PER_METRE = 39.3700787;
constexpr double FALLBACK_DPI = 96.0;
/// Alpha below which a pixel is paper, out of 255.
constexpr int OPAQUE_ENOUGH = 128;

constexpr auto PNG_FORMAT = "png";
constexpr auto JPEG_FORMAT = "jpg";
constexpr int MIN_QUALITY = 1;
constexpr int MAX_QUALITY = 100;
/// Edited JPEG photos are stored again at this quality.
constexpr int EDITED_JPEG_QUALITY = 92;
/// The first bytes of every JPEG file.
constexpr std::array<std::uint8_t, 3> JPEG_SIGNATURE{0xFF, 0xD8, 0xFF};
/// Formats Qt can read but that are not pictures a user imports.
constexpr std::array NOT_IMPORTED{"svg", "svgz", "pdf", "ico", "icns", "cur", "xbm", "xpm"};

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

std::optional<domain::Shape> image_shape(const QImage& image) {
    if (image.isNull()) {
        return std::nullopt;
    }
    QImage plain = image;
    plain.setDotsPerMeterX(0);
    auto data = encoded(plain, ImageEncoding::Png, MAX_QUALITY);
    const double scale = millimetres_per_pixel(plain);
    domain::Shape shape;
    shape.geometry = domain::ImageGeometry{
        {{},
         {static_cast<double>(image.width()) * scale, static_cast<double>(image.height()) * scale}},
        std::move(data)};
    shape.style.stroke.reset();
    return shape;
}

QStringList readable_image_patterns() {
    QStringList patterns;
    for (const QByteArray& format : QImageReader::supportedImageFormats()) {
        const auto excluded = std::ranges::any_of(
            NOT_IMPORTED, [&](const char* name) { return format == QByteArrayView{name}; });
        if (!excluded) {
            patterns << QStringLiteral("*.") + QString::fromLatin1(format);
        }
    }
    return patterns;
}

bool is_readable_image(const QString& path) {
    const QString suffix = QFileInfo{path}.suffix().toLower();
    return !suffix.isEmpty() && readable_image_patterns().contains(QStringLiteral("*.") + suffix);
}

namespace {

domain::Raster raster_from(const QImage& decoded_image) {
    const QImage image = decoded_image.convertToFormat(QImage::Format_RGBA8888);
    domain::Raster raster{image.width(), image.height(), {}};
    raster.pixels.resize(
        static_cast<std::size_t>(image.width()) * static_cast<std::size_t>(image.height()));
    for (int y = 0; y < image.height(); ++y) {
        std::memcpy(
            &raster.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width())],
            image.constScanLine(y),
            static_cast<std::size_t>(image.width()) * sizeof(domain::Rgba));
    }
    return raster;
}

} // namespace

domain::Raster decoded_raster(const domain::ImageData& data) {
    QImage image;
    image.loadFromData(data.encoded.data(), static_cast<int>(data.encoded.size()));
    return raster_from(image);
}

domain::Raster raster_of(const std::shared_ptr<const domain::ImageData>& data) {
    return raster_from(decoded(data));
}

QImage image_of(const domain::Raster& raster) {
    QImage image{raster.width, raster.height, QImage::Format_RGBA8888};
    for (int y = 0; y < raster.height; ++y) {
        std::memcpy(
            image.scanLine(y),
            &raster.pixels[static_cast<std::size_t>(y) * static_cast<std::size_t>(raster.width)],
            static_cast<std::size_t>(raster.width) * sizeof(domain::Rgba));
    }
    return image;
}

std::shared_ptr<const domain::ImageData>
encoded(const QImage& image, ImageEncoding encoding, int quality) {
    QByteArray bytes;
    QBuffer buffer{&bytes};
    buffer.open(QIODevice::WriteOnly);
    switch (encoding) {
    case ImageEncoding::Png:
        image.save(&buffer, PNG_FORMAT);
        break;
    case ImageEncoding::Jpeg: {
        // JPEG has no transparency: transparent pixels are laid on white.
        QImage flat{image.size(), QImage::Format_RGB32};
        flat.fill(Qt::white);
        QPainter painter{&flat};
        painter.drawImage(0, 0, image);
        painter.end();
        flat.save(&buffer, JPEG_FORMAT, std::clamp(quality, MIN_QUALITY, MAX_QUALITY));
        break;
    }
    }
    auto data = std::make_shared<domain::ImageData>();
    data->encoded.assign(bytes.begin(), bytes.end());
    data->width = image.width();
    data->height = image.height();
    return data;
}

std::shared_ptr<const domain::ImageData> encoded(const domain::Raster& raster) {
    return encoded(image_of(raster), ImageEncoding::Png, MAX_QUALITY);
}

std::shared_ptr<const domain::ImageData> encoded_like(
    const domain::Raster& raster, const std::shared_ptr<const domain::ImageData>& original) {
    const bool jpeg =
        original && original->encoded.size() >= JPEG_SIGNATURE.size() &&
        std::equal(JPEG_SIGNATURE.begin(), JPEG_SIGNATURE.end(), original->encoded.begin());
    const bool opaque = std::ranges::all_of(
        raster.pixels, [](domain::Rgba pixel) { return pixel.alpha == domain::CHANNEL_LIMIT; });
    return jpeg && opaque ? encoded(image_of(raster), ImageEncoding::Jpeg, EDITED_JPEG_QUALITY)
                          : encoded(raster);
}

std::shared_ptr<const domain::ImageData> recompressed(
    const std::shared_ptr<const domain::ImageData>& data,
    ImageEncoding encoding,
    int quality,
    int max_side) {
    QImage image = decoded(data);
    if (max_side > 0 && std::max(image.width(), image.height()) > max_side) {
        image = image.scaled(max_side, max_side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return encoded(image, encoding, quality);
}

domain::Transform pixels_to_parent(const domain::Shape& shape, const domain::ImageGeometry& image) {
    const double columns = image.data ? std::max(image.data->width, 1) : 1;
    const double rows = image.data ? std::max(image.data->height, 1) : 1;
    return domain::Transform::scaling(
               {image.bounds.width() / columns, image.bounds.height() / rows}, {})
        .then(domain::Transform::translation(image.bounds.min - domain::Point{}))
        .then(shape.transform);
}

domain::Bitmap covered_pixels(
    const domain::Shape& shape, const domain::ImageGeometry& image, const domain::Path& area) {
    const int columns = image.data ? image.data->width : 0;
    const int rows = image.data ? image.data->height : 0;
    domain::Bitmap mask = domain::Bitmap::blank(std::max(columns, 0), std::max(rows, 0));
    const std::optional<domain::Transform> to_pixels = pixels_to_parent(shape, image).inverted();
    if (columns <= 0 || rows <= 0 || !to_pixels) {
        return mask;
    }
    QImage coverage{columns, rows, QImage::Format_Grayscale8};
    coverage.fill(0);
    {
        // Without antialiasing a pixel is painted exactly when the area holds its centre.
        QPainter painter{&coverage};
        painter.fillPath(to_qt(domain::transformed(area, *to_pixels)), Qt::white);
    }
    for (int y = 0; y < rows; ++y) {
        const std::span<const uchar> line{
            coverage.constScanLine(y), static_cast<std::size_t>(columns)};
        for (int x = 0; x < columns; ++x) {
            if (line[static_cast<std::size_t>(x)] != 0) {
                mask.set(x, y, true);
            }
        }
    }
    return mask;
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
