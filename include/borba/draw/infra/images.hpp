#pragma once

#include <QString>
#include <expected>
#include <memory>

#include "borba/draw/domain/shape.hpp"
#include "borba/draw/domain/trace.hpp"
#include "borba/draw/infra/document_format.hpp"

/// Raster images: reading them into shapes and preparing them for tracing.
namespace borba::draw::infra {

/// Luminance under which a pixel counts as ink when tracing, out of 255.
inline constexpr int DEFAULT_TRACE_THRESHOLD = 128;

/// Reads a PNG, JPEG, WebP, BMP or GIF file as an image shape at its physical size (96 DPI
/// when the file does not say), its top-left corner at the page origin.
/// @param path the image file
std::expected<domain::Shape, FileError> load_image(const QString& path);

/// The ink of an image: pixels darker than `threshold` and not transparent.
/// @param data the encoded image
/// @param threshold luminance limit, 0 to 255
domain::Bitmap bitmap_of(const std::shared_ptr<const domain::ImageData>& data, int threshold);

} // namespace borba::draw::infra
