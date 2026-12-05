#pragma once

#include <compare>
#include <cstdint>
#include <expected>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "borba/draw/domain/color.hpp"
#include "borba/draw/domain/geometry.hpp"
#include "borba/draw/domain/path.hpp"

namespace borba::draw::domain {

/// Identity of a shape, unique inside its document.
struct ShapeId {
    std::uint64_t value = 0;

    friend constexpr auto operator<=>(const ShapeId&, const ShapeId&) = default;
};

/// Whether a shape or layer is drawn.
enum class Visibility : std::uint8_t {
    Visible,
    Hidden,
};

/// Whether a shape or layer accepts edits.
enum class Lock : std::uint8_t {
    Unlocked,
    Locked,
};

/// How two stroked segments meet.
enum class LineJoin : std::uint8_t {
    Miter,
    Round,
    Bevel,
};

/// How an open stroke ends.
enum class LineCap : std::uint8_t {
    Butt,
    Round,
    Square,
};

/// Stroke width of a new shape, in millimetres (a fine pen).
inline constexpr double DEFAULT_STROKE_WIDTH_MM = 0.35;

/// The outline drawn along a shape.
struct Stroke {
    Color color = brand::BLACK;
    double width = DEFAULT_STROKE_WIDTH_MM;
    LineJoin join = LineJoin::Miter;
    LineCap cap = LineCap::Butt;

    friend bool operator==(const Stroke&, const Stroke&) = default;
};

/// Why a style value was refused.
enum class StyleError : std::uint8_t {
    OpacityOutOfRange,     ///< Opacity outside [0, 1].
    StrokeWidthOutOfRange, ///< Stroke width negative or absurdly large.
};

/// How opaque a whole shape is, from 0 (invisible) to 1 (solid).
class Opacity {
public:
    static constexpr double TRANSPARENT = 0.0;
    static constexpr double OPAQUE = 1.0;

    /// @param value between TRANSPARENT and OPAQUE
    static std::expected<Opacity, StyleError> of(double value);

    static constexpr Opacity opaque() {
        return Opacity{OPAQUE};
    }

    [[nodiscard]] constexpr double value() const {
        return value_;
    }

    friend constexpr bool operator==(const Opacity&, const Opacity&) = default;

private:
    constexpr explicit Opacity(double value)
        : value_(value) {}

    double value_;
};

/// Widest stroke accepted, in millimetres.
inline constexpr double MAX_STROKE_WIDTH_MM = 1000.0;

/// Checks a stroke width before it reaches a shape.
/// @param width the width, in millimetres
std::expected<double, StyleError> checked_stroke_width(double width);

/// Paint of a shape: an absent fill or stroke is not painted.
struct Style {
    std::optional<Color> fill;
    std::optional<Stroke> stroke = Stroke{};
    Opacity opacity = Opacity::opaque();

    friend bool operator==(const Style&, const Style&) = default;
};

/// Rectangle with optionally rounded corners.
struct RectangleGeometry {
    Rect bounds;
    double corner_radius = 0.0;

    friend bool operator==(const RectangleGeometry&, const RectangleGeometry&) = default;
};

/// Ellipse inscribed in its bounds.
struct EllipseGeometry {
    Rect bounds;

    friend bool operator==(const EllipseGeometry&, const EllipseGeometry&) = default;
};

/// Why a polygon side count was refused.
enum class PolygonError : std::uint8_t {
    TooFewSides,
    TooManySides,
};

/// Number of sides of a regular polygon.
class PolygonSides {
public:
    static constexpr int MIN = 3;
    static constexpr int MAX = 64;
    static constexpr int DEFAULT = 5;

    /// @param count between MIN and MAX
    static std::expected<PolygonSides, PolygonError> of(int count);

    static constexpr PolygonSides standard() {
        return PolygonSides{DEFAULT};
    }

    [[nodiscard]] constexpr int count() const {
        return count_;
    }

    friend constexpr bool operator==(const PolygonSides&, const PolygonSides&) = default;

private:
    constexpr explicit PolygonSides(int count)
        : count_(count) {}

    int count_;
};

/// Regular polygon inscribed in the ellipse of its bounds, first vertex on top.
struct PolygonGeometry {
    Rect bounds;
    PolygonSides sides = PolygonSides::standard();

    friend bool operator==(const PolygonGeometry&, const PolygonGeometry&) = default;
};

/// Free outline made of lines and Bézier curves.
struct PathGeometry {
    Path path;

    friend bool operator==(const PathGeometry&, const PathGeometry&) = default;
};

/// Weight of a typeface.
enum class FontWeight : std::uint8_t {
    Regular,
    Bold,
};

/// Slant of a typeface.
enum class FontSlant : std::uint8_t {
    Upright,
    Italic,
};

/// Typeface of a text, sized in typographic points.
struct Font {
    std::string family;
    double size_pt = 0.0;
    FontWeight weight = FontWeight::Regular;
    FontSlant slant = FontSlant::Upright;

    friend bool operator==(const Font&, const Font&) = default;
};

/// Millimetres in one typographic point (1/72 inch).
inline constexpr double MM_PER_POINT = 25.4 / 72.0;

/// Lines of text whose block starts at `origin` (top-left); `extent` is its measured size.
struct TextGeometry {
    Point origin;
    std::string content;
    Font font;
    Size extent;

    friend bool operator==(const TextGeometry&, const TextGeometry&) = default;
};

struct Shape;

/// Shapes moved and styled as one.
struct GroupGeometry {
    std::vector<Shape> children;

    friend bool operator==(const GroupGeometry& left, const GroupGeometry& right);
};

/// What a shape is, in its own coordinates.
using Geometry = std::variant<
    RectangleGeometry,
    EllipseGeometry,
    PolygonGeometry,
    PathGeometry,
    TextGeometry,
    GroupGeometry>;

/// Kind of a shape, one per alternative of `Geometry`.
enum class ShapeKind : std::uint8_t {
    Rectangle,
    Ellipse,
    Polygon,
    Path,
    Text,
    Group,
};

/// An object of the drawing: geometry in its own coordinates, mapped to the page by `transform`.
struct Shape {
    ShapeId id;
    std::string name;
    Geometry geometry;
    Transform transform;
    Style style;
    Visibility visibility = Visibility::Visible;
    Lock lock = Lock::Unlocked;

    friend bool operator==(const Shape&, const Shape&) = default;
};

/// @param geometry the geometry classified
ShapeKind kind_of(const Geometry& geometry);

/// Outline of a geometric shape in its own coordinates; nothing for text and groups.
/// @param geometry the geometry outlined
std::optional<Path> primitive_outline(const Geometry& geometry);

/// Bounds of the geometry in the shape's own coordinates.
/// @param geometry the geometry measured
std::optional<Rect> local_bounds(const Geometry& geometry);

/// Bounds of the shape in its parent's coordinates (the page for a top-level shape).
/// @param shape the shape measured
std::optional<Rect> bounds(const Shape& shape);

/// Whether a click at `point` (parent coordinates) lands on the shape.
/// @param shape the shape tested
/// @param point where the click lands
/// @param tolerance how far from the outline still counts, in millimetres
bool hits(const Shape& shape, Point point, double tolerance);

/// The shape with `extra` applied after its own transform.
/// @param shape the shape moved
/// @param extra the map applied on top
Shape transformed(Shape shape, const Transform& extra);

} // namespace borba::draw::domain
