#include "borba/draw/domain/shape.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "borba/draw/domain/overloaded.hpp"

namespace borba::draw::domain {

namespace {

/// Distance of the Bézier controls that best approximate a quarter circle of radius 1.
constexpr double QUARTER_ARC_KAPPA = 0.5522847498307936;
/// A polygon starts at the top of its ellipse: a quarter turn back from the x axis.
constexpr double POLYGON_START_TURN = -0.5;

SubPath ellipse_subpath(const Rect& bounds) {
    const Point center = bounds.center();
    const double radius_x = bounds.width() * HALFWAY;
    const double radius_y = bounds.height() * HALFWAY;
    const double control_x = radius_x * QUARTER_ARC_KAPPA;
    const double control_y = radius_y * QUARTER_ARC_KAPPA;
    const Point right{center.x + radius_x, center.y};
    const Point bottom{center.x, center.y + radius_y};
    const Point left{center.x - radius_x, center.y};
    const Point top{center.x, center.y - radius_y};
    return SubPath{
        right,
        {CubicSegment{{right.x, right.y + control_y}, {bottom.x + control_x, bottom.y}, bottom},
         CubicSegment{{bottom.x - control_x, bottom.y}, {left.x, left.y + control_y}, left},
         CubicSegment{{left.x, left.y - control_y}, {top.x - control_x, top.y}, top},
         CubicSegment{{top.x + control_x, top.y}, {right.x, right.y - control_y}, right}},
        Closure::Closed};
}

SubPath sharp_rectangle(const Rect& bounds) {
    const auto [top_left, top_right, bottom_right, bottom_left] = bounds.corners();
    return SubPath{
        top_left,
        {LineSegment{top_right}, LineSegment{bottom_right}, LineSegment{bottom_left}},
        Closure::Closed};
}

SubPath rounded_rectangle(const Rect& bounds, double radius) {
    const double control = radius * (1.0 - QUARTER_ARC_KAPPA);
    const Point min = bounds.min;
    const Point max = bounds.max;
    return SubPath{
        {min.x + radius, min.y},
        {LineSegment{{max.x - radius, min.y}},
         CubicSegment{{max.x - control, min.y}, {max.x, min.y + control}, {max.x, min.y + radius}},
         LineSegment{{max.x, max.y - radius}},
         CubicSegment{{max.x, max.y - control}, {max.x - control, max.y}, {max.x - radius, max.y}},
         LineSegment{{min.x + radius, max.y}},
         CubicSegment{{min.x + control, max.y}, {min.x, max.y - control}, {min.x, max.y - radius}},
         LineSegment{{min.x, min.y + radius}},
         CubicSegment{{min.x, min.y + control}, {min.x + control, min.y}, {min.x + radius, min.y}}},
        Closure::Closed};
}

Path rectangle_outline(const RectangleGeometry& rectangle) {
    const double largest_radius =
        std::min(rectangle.bounds.width(), rectangle.bounds.height()) * HALFWAY;
    const double radius = std::clamp(rectangle.corner_radius, 0.0, largest_radius);
    if (radius < LENGTH_EPSILON) {
        return Path{{sharp_rectangle(rectangle.bounds)}};
    }
    return Path{{rounded_rectangle(rectangle.bounds, radius)}};
}

Path polygon_outline(const PolygonGeometry& polygon) {
    const Point center = polygon.bounds.center();
    const double radius_x = polygon.bounds.width() * HALFWAY;
    const double radius_y = polygon.bounds.height() * HALFWAY;
    const int count = polygon.sides.count();
    const double step = 2.0 * std::numbers::pi / static_cast<double>(count);
    const double start_angle = POLYGON_START_TURN * std::numbers::pi;
    const auto vertex = [&](int index) {
        const double angle = start_angle + (step * static_cast<double>(index));
        return Point{
            center.x + (radius_x * std::cos(angle)), center.y + (radius_y * std::sin(angle))};
    };
    SubPath subpath{vertex(0), {}, Closure::Closed};
    subpath.segments.reserve(static_cast<std::size_t>(count - 1));
    for (int index = 1; index < count; ++index) {
        subpath.segments.emplace_back(LineSegment{vertex(index)});
    }
    return Path{{subpath}};
}

double stroke_half_width(const Style& style) {
    return style.stroke ? style.stroke->width * HALFWAY : 0.0;
}

bool outline_hit(const Path& outline, const Style& style, Point local, double tolerance) {
    if (style.fill && encloses(outline, local)) {
        return true;
    }
    return distance_to_outline(outline, local) <= tolerance + stroke_half_width(style);
}

} // namespace

std::expected<Opacity, StyleError> Opacity::of(double value) {
    if (std::isnan(value) || value < TRANSPARENT || value > OPAQUE) {
        return std::unexpected(StyleError::OpacityOutOfRange);
    }
    return Opacity{value};
}

std::expected<double, StyleError> checked_stroke_width(double width) {
    if (std::isnan(width) || width < 0.0 || width > MAX_STROKE_WIDTH_MM) {
        return std::unexpected(StyleError::StrokeWidthOutOfRange);
    }
    return width;
}

std::expected<PolygonSides, PolygonError> PolygonSides::of(int count) {
    if (count < MIN) {
        return std::unexpected(PolygonError::TooFewSides);
    }
    if (count > MAX) {
        return std::unexpected(PolygonError::TooManySides);
    }
    return PolygonSides{count};
}

bool operator==(const GroupGeometry& left, const GroupGeometry& right) {
    return left.children == right.children;
}

ShapeKind kind_of(const Geometry& geometry) {
    return std::visit(
        Overloaded{
            [](const RectangleGeometry&) { return ShapeKind::Rectangle; },
            [](const EllipseGeometry&) { return ShapeKind::Ellipse; },
            [](const PolygonGeometry&) { return ShapeKind::Polygon; },
            [](const PathGeometry&) { return ShapeKind::Path; },
            [](const TextGeometry&) { return ShapeKind::Text; },
            [](const GroupGeometry&) { return ShapeKind::Group; }},
        geometry);
}

std::optional<Path> primitive_outline(const Geometry& geometry) {
    return std::visit(
        Overloaded{
            [](const RectangleGeometry& rectangle) -> std::optional<Path> {
                return rectangle_outline(rectangle);
            },
            [](const EllipseGeometry& ellipse) -> std::optional<Path> {
                return Path{{ellipse_subpath(ellipse.bounds)}};
            },
            [](const PolygonGeometry& polygon) -> std::optional<Path> {
                return polygon_outline(polygon);
            },
            [](const PathGeometry& free) -> std::optional<Path> { return free.path; },
            [](const TextGeometry&) -> std::optional<Path> { return std::nullopt; },
            [](const GroupGeometry&) -> std::optional<Path> { return std::nullopt; }},
        geometry);
}

std::optional<Rect> local_bounds(const Geometry& geometry) {
    return std::visit(
        Overloaded{
            [](const RectangleGeometry& rectangle) -> std::optional<Rect> {
                return rectangle.bounds;
            },
            [](const EllipseGeometry& ellipse) -> std::optional<Rect> { return ellipse.bounds; },
            [](const PolygonGeometry& polygon) -> std::optional<Rect> {
                return bounds(polygon_outline(polygon));
            },
            [](const PathGeometry& free) -> std::optional<Rect> { return bounds(free.path); },
            [](const TextGeometry& text) -> std::optional<Rect> {
                return Rect{
                    text.origin, text.origin + Vector{text.extent.width, text.extent.height}};
            },
            [](const GroupGeometry& group) -> std::optional<Rect> {
                std::optional<Rect> result;
                for (const Shape& child : group.children) {
                    if (const std::optional<Rect> piece = bounds(child)) {
                        result = result ? result->united(*piece) : *piece;
                    }
                }
                return result;
            }},
        geometry);
}

std::optional<Rect> bounds(const Shape& shape) {
    if (const std::optional<Path> outline = primitive_outline(shape.geometry)) {
        return domain::bounds(domain::transformed(*outline, shape.transform));
    }
    if (const auto* group = std::get_if<GroupGeometry>(&shape.geometry)) {
        std::optional<Rect> result;
        for (const Shape& child : group->children) {
            if (const std::optional<Rect> piece = bounds(transformed(child, shape.transform))) {
                result = result ? result->united(*piece) : *piece;
            }
        }
        return result;
    }
    const std::optional<Rect> local = local_bounds(shape.geometry);
    if (!local) {
        return std::nullopt;
    }
    return transformed_bounds(*local, shape.transform);
}

bool hits(const Shape& shape, Point point, double tolerance) {
    const std::optional<Transform> inverse = shape.transform.inverted();
    if (!inverse) {
        return false;
    }
    const Point local = inverse->apply(point);
    const double local_tolerance =
        tolerance / std::max(shape.transform.mean_scale(), LENGTH_EPSILON);
    if (const std::optional<Path> outline = primitive_outline(shape.geometry)) {
        return outline_hit(*outline, shape.style, local, local_tolerance);
    }
    if (const auto* group = std::get_if<GroupGeometry>(&shape.geometry)) {
        return std::ranges::any_of(group->children, [&](const Shape& child) {
            return hits(child, local, local_tolerance);
        });
    }
    const std::optional<Rect> area = local_bounds(shape.geometry);
    if (!area) {
        return false;
    }
    const Vector margin{local_tolerance, local_tolerance};
    return Rect{area->min - margin, area->max + margin}.contains(local);
}

Shape transformed(Shape shape, const Transform& extra) {
    shape.transform = shape.transform.then(extra);
    return shape;
}

} // namespace borba::draw::domain
