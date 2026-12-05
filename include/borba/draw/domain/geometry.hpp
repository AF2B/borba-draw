#pragma once

#include <array>
#include <cstddef>
#include <optional>
#include <span>

/// Plane geometry of the drawing: every length is in millimetres, y grows downwards.
namespace borba::draw::domain {

/// Two lengths closer than this, in millimetres, are the same length.
inline constexpr double LENGTH_EPSILON = 1e-9;

/// Corners of a rectangle.
inline constexpr std::size_t CORNER_COUNT = 4;

/// Coefficients of an affine map of the plane.
inline constexpr std::size_t AFFINE_COEFFICIENTS = 6;

/// Fraction of the way that lands halfway.
inline constexpr double HALFWAY = 0.5;

/// A displacement in the drawing plane.
struct Vector {
    double dx = 0.0;
    double dy = 0.0;

    friend constexpr bool operator==(const Vector&, const Vector&) = default;
};

/// A position in the drawing plane.
struct Point {
    double x = 0.0;
    double y = 0.0;

    friend constexpr bool operator==(const Point&, const Point&) = default;
};

/// A width and a height.
struct Size {
    double width = 0.0;
    double height = 0.0;

    friend constexpr bool operator==(const Size&, const Size&) = default;
};

constexpr Point operator+(Point point, Vector offset) {
    return {point.x + offset.dx, point.y + offset.dy};
}

constexpr Point operator-(Point point, Vector offset) {
    return {point.x - offset.dx, point.y - offset.dy};
}

constexpr Vector operator-(Point to, Point from) {
    return {to.x - from.x, to.y - from.y};
}

constexpr Vector operator+(Vector left, Vector right) {
    return {left.dx + right.dx, left.dy + right.dy};
}

constexpr Vector operator*(Vector offset, double factor) {
    return {offset.dx * factor, offset.dy * factor};
}

/// The point with both coordinates multiplied, as seen from the origin.
/// @param point the point
/// @param factor the scale
constexpr Point scaled(Point point, double factor) {
    return {point.x * factor, point.y * factor};
}

/// Euclidean length of a displacement.
/// @param offset the displacement
double length(Vector offset);

/// Euclidean distance between two points.
/// @param from first point
/// @param to second point
double distance(Point from, Point to);

/// Point at fraction `t` of the way from `from` to `to`.
/// @param from where `t = 0` lands
/// @param to where `t = 1` lands
/// @param t the fraction, not clamped
constexpr Point lerp(Point from, Point to, double t) {
    return {from.x + ((to.x - from.x) * t), from.y + ((to.y - from.y) * t)};
}

/// Distance from a point to a segment.
/// @param point the point measured
/// @param start first end of the segment
/// @param end second end of the segment
double distance_to_segment(Point point, Point start, Point end);

/// Axis-aligned rectangle; `min` is the top-left corner, `max` the bottom-right one.
struct Rect {
    Point min;
    Point max;

    /// Smallest rectangle holding both corners, in any order.
    /// @param corner one corner
    /// @param opposite the opposite corner
    static constexpr Rect spanning(Point corner, Point opposite) {
        return {
            {corner.x < opposite.x ? corner.x : opposite.x,
             corner.y < opposite.y ? corner.y : opposite.y},
            {corner.x < opposite.x ? opposite.x : corner.x,
             corner.y < opposite.y ? opposite.y : corner.y}};
    }

    [[nodiscard]] constexpr double width() const {
        return max.x - min.x;
    }

    [[nodiscard]] constexpr double height() const {
        return max.y - min.y;
    }

    [[nodiscard]] constexpr Size size() const {
        return {width(), height()};
    }

    [[nodiscard]] constexpr Point center() const {
        return lerp(min, max, HALFWAY);
    }

    /// Whether the point lies inside or on the border.
    /// @param point the point tested
    [[nodiscard]] constexpr bool contains(Point point) const {
        return point.x >= min.x && point.x <= max.x && point.y >= min.y && point.y <= max.y;
    }

    /// Whether the other rectangle lies wholly inside this one.
    /// @param other the rectangle tested
    [[nodiscard]] constexpr bool contains(const Rect& other) const {
        return contains(other.min) && contains(other.max);
    }

    /// Whether the two rectangles share at least one point.
    /// @param other the rectangle tested
    [[nodiscard]] constexpr bool intersects(const Rect& other) const {
        return min.x <= other.max.x && other.min.x <= max.x && min.y <= other.max.y &&
               other.min.y <= max.y;
    }

    /// Smallest rectangle holding both.
    /// @param other the rectangle joined
    [[nodiscard]] constexpr Rect united(const Rect& other) const {
        return {
            {min.x < other.min.x ? min.x : other.min.x, min.y < other.min.y ? min.y : other.min.y},
            {max.x > other.max.x ? max.x : other.max.x, max.y > other.max.y ? max.y : other.max.y}};
    }

    /// The rectangle grown by `margin` on every side.
    /// @param margin how far each side moves out; negative shrinks
    [[nodiscard]] constexpr Rect inflated(double margin) const {
        return {{min.x - margin, min.y - margin}, {max.x + margin, max.y + margin}};
    }

    /// The four corners, clockwise from the top-left one.
    [[nodiscard]] constexpr std::array<Point, CORNER_COUNT> corners() const {
        return {min, Point{max.x, min.y}, max, Point{min.x, max.y}};
    }

    friend constexpr bool operator==(const Rect&, const Rect&) = default;
};

/// Smallest rectangle holding every point, or nothing for no points.
/// @param points the points bounded
std::optional<Rect> bounding_rect(std::span<const Point> points);

/// Smallest rectangle holding every rectangle, or nothing for no rectangles.
/// @param rects the rectangles bounded
std::optional<Rect> united(std::span<const Rect> rects);

/// An angle, stored in radians.
struct Angle {
    double radians = 0.0;

    /// @param degrees the angle in degrees
    static Angle from_degrees(double degrees);

    [[nodiscard]] double degrees() const;

    friend constexpr bool operator==(const Angle&, const Angle&) = default;
};

/// Scale factors along each axis.
struct Scale {
    double x = 1.0;
    double y = 1.0;
};

/// The six coefficients of an affine map, in SVG order: x' = a·x + c·y + e, y' = b·x + d·y + f.
using AffineMatrix = std::array<double, AFFINE_COEFFICIENTS>;

/// Affine map of the plane: translation, rotation, scale and skew.
class Transform {
public:
    /// The identity.
    constexpr Transform() = default;

    /// @param offset how far every point moves
    static Transform translation(Vector offset);

    /// @param factors scale along x and y
    /// @param origin the point that stays put
    static Transform scaling(Scale factors, Point origin);

    /// @param angle clockwise on screen, since y grows downwards
    /// @param pivot the point that stays put
    static Transform rotation(Angle angle, Point pivot);

    /// @param matrix coefficients in SVG order
    static Transform from_matrix(const AffineMatrix& matrix);

    [[nodiscard]] AffineMatrix matrix() const;

    /// This map followed by `next`.
    /// @param next the map applied second
    [[nodiscard]] Transform then(const Transform& next) const;

    /// @param point the point mapped
    [[nodiscard]] Point apply(Point point) const;

    /// Linear part only: a displacement does not translate.
    /// @param offset the displacement mapped
    [[nodiscard]] Vector apply(Vector offset) const;

    /// The inverse map, or nothing when the map squashes the plane flat.
    [[nodiscard]] std::optional<Transform> inverted() const;

    /// Geometric mean of the scale factors: how much a length grows on average.
    [[nodiscard]] double mean_scale() const;

    [[nodiscard]] bool is_identity() const;

    friend constexpr bool operator==(const Transform&, const Transform&) = default;

private:
    double a_ = 1.0;
    double b_ = 0.0;
    double c_ = 0.0;
    double d_ = 1.0;
    double e_ = 0.0;
    double f_ = 0.0;
};

/// Bounds of a rectangle after a map: the rectangle around its four mapped corners.
/// @param rect the rectangle mapped
/// @param transform the map
Rect transformed_bounds(const Rect& rect, const Transform& transform);

} // namespace borba::draw::domain
