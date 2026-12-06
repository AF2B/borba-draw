#pragma once

#include <QPainterPath>

#include "borba/draw/domain/ports.hpp"

/// Qt adapters for the domain ports.
namespace borba::draw::infra {

/// Boolean operations and stroke outlines with `QPainterPath`.
class QtPathAlgebra final : public domain::PathAlgebra {
public:
    [[nodiscard]] domain::Path combine(
        const domain::Path& first,
        const domain::Path& second,
        domain::BooleanOperation operation) const override;

    [[nodiscard]] domain::Path
    stroked(const domain::Path& path, const domain::Stroke& stroke) const override;
};

/// Typesetting with `QFont`; needs a running `QGuiApplication`.
class QtTextEngine final : public domain::TextEngine {
public:
    [[nodiscard]] domain::Size measure(
        const std::string& content,
        const domain::Font& font,
        const domain::TextLayout& layout) const override;

    [[nodiscard]] domain::Path outline(const domain::TextGeometry& text) const override;
};

/// The letters of a text as a Qt path, in the text's own coordinates, in millimetres: lines
/// aligned and spaced by its layout, or set along its path.
/// @param text the text
QPainterPath text_path(const domain::TextGeometry& text);

/// The area a pen covers along a Qt path.
/// @param path the line stroked
/// @param stroke width, join, cap and dashes of the pen
QPainterPath stroke_area(const QPainterPath& path, const domain::Stroke& stroke);

/// Qt dash pattern of a stroke, in multiples of its width; empty for a solid line.
/// @param dash the dash style
QList<qreal> dash_pattern(domain::DashStyle dash);

} // namespace borba::draw::infra
