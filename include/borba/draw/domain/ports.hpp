#pragma once

#include <cstdint>
#include <string>

#include "borba/draw/domain/path.hpp"
#include "borba/draw/domain/shape.hpp"

/// Services the domain needs but cannot provide without a graphics engine: the adapters live
/// in the infrastructure layer.
namespace borba::draw::domain {

/// How two filled areas combine.
enum class BooleanOperation : std::uint8_t {
    Union,     ///< Area covered by either.
    Subtract,  ///< Area of the first not covered by the second.
    Intersect, ///< Area covered by both.
};

/// Set operations on filled outlines.
class PathAlgebra {
public:
    PathAlgebra() = default;
    PathAlgebra(const PathAlgebra&) = delete;
    PathAlgebra& operator=(const PathAlgebra&) = delete;
    PathAlgebra(PathAlgebra&&) = delete;
    PathAlgebra& operator=(PathAlgebra&&) = delete;
    virtual ~PathAlgebra() = default;

    /// @param first the left operand
    /// @param second the right operand
    /// @param operation how they combine
    [[nodiscard]] virtual Path
    combine(const Path& first, const Path& second, BooleanOperation operation) const = 0;

    /// The area a stroke covers, as a filled outline.
    /// @param path the line stroked
    /// @param stroke width, join and cap of the pen
    [[nodiscard]] virtual Path stroked(const Path& path, const Stroke& stroke) const = 0;
};

/// Typesetting: how big a text is and what its letters look like as outlines.
class TextEngine {
public:
    TextEngine() = default;
    TextEngine(const TextEngine&) = delete;
    TextEngine& operator=(const TextEngine&) = delete;
    TextEngine(TextEngine&&) = delete;
    TextEngine& operator=(TextEngine&&) = delete;
    virtual ~TextEngine() = default;

    /// Size of the text block, in millimetres.
    /// @param content the lines, separated by `\n`
    /// @param font the typeface
    /// @param layout alignment and spacing
    [[nodiscard]] virtual Size
    measure(const std::string& content, const Font& font, const TextLayout& layout) const = 0;

    /// The letters as filled outlines, in the text's own coordinates.
    /// @param text the text outlined
    [[nodiscard]] virtual Path outline(const TextGeometry& text) const = 0;
};

} // namespace borba::draw::domain
