#pragma once

#include <QByteArray>
#include <QString>
#include <expected>
#include <vector>

#include "borba/draw/domain/shape.hpp"
#include "borba/draw/infra/document_format.hpp"

namespace borba::draw::infra {

/// Reads an SVG drawing as editable shapes, in millimetres.
///
/// Supported: rect, circle, ellipse, line, polyline, polygon, path, text and nested groups,
/// with transforms, presentation attributes and inline `style`. Gradients, patterns, images,
/// clipping and `use` are skipped; unsupported paint falls back to black.
/// @param bytes the SVG file contents
/// @return the top-level shapes, back to front, ids not assigned yet
std::expected<std::vector<domain::Shape>, FileError> import_svg(const QByteArray& bytes);

/// @param path the SVG file read
std::expected<std::vector<domain::Shape>, FileError> import_svg_file(const QString& path);

} // namespace borba::draw::infra
