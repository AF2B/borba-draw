#pragma once

#include <QPainterPath>

#include "borba/draw/domain/ports.hpp"

/// Qt adapters for the domain ports.
namespace borba::draw::infra {

/// Boolean operations with `QPainterPath`.
class QtPathAlgebra final : public domain::PathAlgebra {
public:
    [[nodiscard]] domain::Path combine(
        const domain::Path& first,
        const domain::Path& second,
        domain::BooleanOperation operation) const override;
};

/// Typesetting with `QFont`; needs a running `QGuiApplication`.
class QtTextEngine final : public domain::TextEngine {
public:
    [[nodiscard]] domain::Size
    measure(const std::string& content, const domain::Font& font) const override;

    [[nodiscard]] domain::Path outline(const domain::TextGeometry& text) const override;
};

/// The letters of a text as a Qt path, in the text's own coordinates, in millimetres.
/// @param text the text
QPainterPath text_path(const domain::TextGeometry& text);

} // namespace borba::draw::infra
