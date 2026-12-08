#pragma once

#include <QImage>
#include <QString>
#include <QStringList>
#include <cstdint>
#include <expected>
#include <memory>

#include "borba/draw/domain/raster.hpp"
#include "borba/draw/domain/shape.hpp"
#include "borba/draw/infra/document_format.hpp"

/// Raster images: reading them into shapes and preparing them for tracing.
namespace borba::draw::infra {

/// Luminance under which a pixel counts as ink when tracing, out of 255.
inline constexpr int DEFAULT_TRACE_THRESHOLD = 128;

/// Reads a PNG, JPEG, WebP, BMP or GIF file as an image shape at its physical size (96 DPI
/// when the file does not say), its top-left corner at the page origin.
/// @param path the image file
std::expected<domain::Shape, FileError> load_image(const QString& path);

/// An image shape for pixels that come from no file (the clipboard, a drop), at 96 DPI, its
/// top-left corner at the page origin; nothing for an empty image.
/// @param image the pixels
std::optional<domain::Shape> image_shape(const QImage& image);

/// The file patterns of every image format this installation reads (`*.png *.tif ...`).
QStringList readable_image_patterns();

/// Whether a file is an image this installation reads, judging by its extension.
/// @param path the file
bool is_readable_image(const QString& path);

/// The pixels of an encoded image. Call it from the interface thread: decoding is cached.
/// @param data the encoded image
domain::Raster raster_of(const std::shared_ptr<const domain::ImageData>& data);

/// The pixels of an encoded image, decoded on the spot: safe on any thread, never cached.
/// @param data the encoded image
domain::Raster decoded_raster(const domain::ImageData& data);

/// Pixels as a Qt image, straight alpha.
/// @param raster the pixels
QImage image_of(const domain::Raster& raster);

/// How image pixels are stored in the document.
enum class ImageEncoding : std::uint8_t {
    Png,  ///< Lossless, keeps transparency.
    Jpeg, ///< Lossy and small, for photos; transparency becomes white.
};

/// Pixels encoded for the document.
/// @param image the pixels
/// @param encoding how they are stored
/// @param quality JPEG quality, 1 to 100; ignored for PNG
std::shared_ptr<const domain::ImageData>
encoded(const QImage& image, ImageEncoding encoding, int quality);

/// Edited pixels encoded the way the original image was: JPEG photos stay JPEG (at high
/// quality) unless the edit made some pixels transparent; everything else is PNG.
/// @param raster the edited pixels
/// @param original the image they come from
std::shared_ptr<const domain::ImageData> encoded_like(
    const domain::Raster& raster, const std::shared_ptr<const domain::ImageData>& original);

/// Pixels encoded losslessly (PNG) for the document.
/// @param raster the pixels
std::shared_ptr<const domain::ImageData> encoded(const domain::Raster& raster);

/// The image re-encoded, shrunk first so that its longer side is at most `max_side` pixels.
/// @param data the encoded image
/// @param encoding how it is stored again
/// @param quality JPEG quality, 1 to 100
/// @param max_side longest side kept; 0 keeps the size
std::shared_ptr<const domain::ImageData> recompressed(
    const std::shared_ptr<const domain::ImageData>& data,
    ImageEncoding encoding,
    int quality,
    int max_side);

/// The map from the pixels of an image shape (one unit per pixel, origin at its top-left
/// corner) to the coordinates of the shape's parent.
/// @param shape an image shape
/// @param image its geometry
domain::Transform pixels_to_parent(const domain::Shape& shape, const domain::ImageGeometry& image);

/// The pixels of an image shape that an area covers: a pixel counts when the area holds its
/// centre. Paper only when the shape squashes its picture flat or has none.
/// @param shape an image shape
/// @param image its geometry
/// @param area the area, in the coordinates of the shape's parent
/// @return one entry per pixel of the picture, rows top to bottom
domain::Bitmap covered_pixels(
    const domain::Shape& shape, const domain::ImageGeometry& image, const domain::Path& area);

/// The ink of an image: pixels darker than `threshold` and not transparent.
/// @param data the encoded image
/// @param threshold luminance limit, 0 to 255
domain::Bitmap bitmap_of(const std::shared_ptr<const domain::ImageData>& data, int threshold);

} // namespace borba::draw::infra
