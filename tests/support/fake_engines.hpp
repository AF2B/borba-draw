#pragma once

#include "borba/draw/domain/ports.hpp"

namespace borba::draw::testing {

/// Boolean engine that returns both outlines joined, whatever the operation.
class JoiningAlgebra final : public domain::PathAlgebra {
public:
    [[nodiscard]] domain::Path combine(
        const domain::Path& first,
        const domain::Path& second,
        domain::BooleanOperation operation) const override;

    [[nodiscard]] domain::Path
    stroked(const domain::Path& path, const domain::Stroke& stroke) const override;
};

/// Text engine where every character is a 1 × 2 mm box.
class BoxTextEngine final : public domain::TextEngine {
public:
    static constexpr double CHARACTER_WIDTH = 1.0;
    static constexpr double LINE_HEIGHT = 2.0;

    [[nodiscard]] domain::Size measure(
        const std::string& content,
        const domain::Font& font,
        const domain::TextLayout& layout) const override;
    [[nodiscard]] domain::Path outline(const domain::TextGeometry& text) const override;
};

} // namespace borba::draw::testing
