#include "borba/draw/domain/path.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

#include "borba/draw/domain/overloaded.hpp"

namespace borba::draw::domain {

namespace {

/// Sub-paths with fewer distinct nodes than this have no outline left.
constexpr std::size_t MIN_NODES_PER_SUBPATH = 2;

/// Binomial coefficient of the two inner Bernstein polynomials of a cubic.
constexpr double CUBIC_INNER_WEIGHT = 3.0;

double cross(Vector left, Vector right) {
    return (left.dx * right.dy) - (left.dy * right.dx);
}

bool repeats_start(const SubPath& subpath) {
    return subpath.closure == Closure::Closed && !subpath.segments.empty() &&
           distance(end_of(subpath.segments.back()), subpath.start) < LENGTH_EPSILON;
}

std::size_t distinct_node_count(const SubPath& subpath) {
    const std::size_t all = subpath.segments.size() + 1;
    return repeats_start(subpath) ? all - 1 : all;
}

Polyline flatten_subpath(const SubPath& subpath) {
    Polyline polyline{{subpath.start}, subpath.closure};
    Point current = subpath.start;
    for (const Segment& segment : subpath.segments) {
        std::visit(
            Overloaded{
                [&polyline](const LineSegment& line) { polyline.points.push_back(line.to); },
                [&polyline, current](const CubicSegment& cubic) {
                    for (int step = 1; step <= CUBIC_FLATTEN_STEPS; ++step) {
                        const double t = static_cast<double>(step) / CUBIC_FLATTEN_STEPS;
                        polyline.points.push_back(cubic_point(current, cubic, t));
                    }
                }},
            segment);
        current = end_of(segment);
    }
    return polyline;
}

/// Winding number of a closed polygon around a point (Sunday's crossing rule).
int winding_number(std::span<const Point> polygon, Point point) {
    int winding = 0;
    for (std::size_t index = 0; index < polygon.size(); ++index) {
        const Point from = polygon[index];
        const Point to = polygon[(index + 1) % polygon.size()];
        const double side = cross(to - from, point - from);
        if (from.y <= point.y) {
            if (to.y > point.y && side > 0.0) {
                ++winding;
            }
        } else if (to.y <= point.y && side < 0.0) {
            --winding;
        }
    }
    return winding;
}

Point* point_at(SubPath& subpath, std::size_t node) {
    if (node == 0) {
        return &subpath.start;
    }
    return std::visit(
        [](auto& segment) -> Point* { return &segment.to; }, subpath.segments.at(node - 1));
}

CubicSegment* cubic_at(SubPath& subpath, std::size_t segment_index) {
    if (segment_index >= subpath.segments.size()) {
        return nullptr;
    }
    return std::get_if<CubicSegment>(&subpath.segments[segment_index]);
}

// Read-only twins of the two above: looking a node up must not copy its sub-path, which on a
// traced outline holds tens of thousands of segments.
const Point* point_at(const SubPath& subpath, std::size_t node) {
    if (node == 0) {
        return &subpath.start;
    }
    return std::visit(
        [](const auto& segment) -> const Point* { return &segment.to; },
        subpath.segments.at(node - 1));
}

const CubicSegment* cubic_at(const SubPath& subpath, std::size_t segment_index) {
    if (segment_index >= subpath.segments.size()) {
        return nullptr;
    }
    return std::get_if<CubicSegment>(&subpath.segments[segment_index]);
}

/// Segment whose `control2` is the incoming handle of the node, if any.
std::optional<std::size_t> incoming_segment(const SubPath& subpath, std::size_t node) {
    if (node > 0) {
        return node - 1;
    }
    if (repeats_start(subpath)) {
        return subpath.segments.size() - 1;
    }
    return std::nullopt;
}

bool valid(const Path& path, NodeRef node) {
    return node.subpath < path.subpaths.size() &&
           node.node <= path.subpaths[node.subpath].segments.size();
}

Segment merged(const Segment& before, const Segment& after, Point before_start) {
    const auto* first = std::get_if<CubicSegment>(&before);
    const auto* second = std::get_if<CubicSegment>(&after);
    if (first == nullptr && second == nullptr) {
        return LineSegment{end_of(after)};
    }
    const Point control1 = first != nullptr ? first->control1 : before_start;
    const Point control2 = second != nullptr ? second->control2 : end_of(after);
    return CubicSegment{control1, control2, end_of(after)};
}

Point start_of_segment(const SubPath& subpath, std::size_t segment_index) {
    return segment_index == 0 ? subpath.start : end_of(subpath.segments[segment_index - 1]);
}

void remove_node(SubPath& subpath, std::size_t node) {
    auto& segments = subpath.segments;
    if (node == 0) {
        const bool closes_on_start = repeats_start(subpath);
        subpath.start = end_of(segments.front());
        segments.erase(segments.begin());
        if (closes_on_start && !segments.empty()) {
            *point_at(subpath, segments.size()) = subpath.start;
        }
        return;
    }
    if (node == segments.size()) {
        segments.pop_back();
        return;
    }
    const auto before = static_cast<std::ptrdiff_t>(node - 1);
    segments[node - 1] =
        merged(segments[node - 1], segments[node], start_of_segment(subpath, node - 1));
    segments.erase(segments.begin() + before + 1);
}

} // namespace

Point end_of(const Segment& segment) {
    return std::visit([](const auto& piece) { return piece.to; }, segment);
}

Point cubic_point(Point start, const CubicSegment& segment, double t) {
    const double rest = 1.0 - t;
    const double weight_start = rest * rest * rest;
    const double weight_control1 = CUBIC_INNER_WEIGHT * rest * rest * t;
    const double weight_control2 = CUBIC_INNER_WEIGHT * rest * t * t;
    const double weight_end = t * t * t;
    return {
        (weight_start * start.x) + (weight_control1 * segment.control1.x) +
            (weight_control2 * segment.control2.x) + (weight_end * segment.to.x),
        (weight_start * start.y) + (weight_control1 * segment.control1.y) +
            (weight_control2 * segment.control2.y) + (weight_end * segment.to.y)};
}

std::vector<Polyline> flatten(const Path& path) {
    std::vector<Polyline> polylines;
    polylines.reserve(path.subpaths.size());
    for (const SubPath& subpath : path.subpaths) {
        polylines.push_back(flatten_subpath(subpath));
    }
    return polylines;
}

Path transformed(const Path& path, const Transform& transform) {
    Path mapped = path;
    for (SubPath& subpath : mapped.subpaths) {
        subpath.start = transform.apply(subpath.start);
        for (Segment& segment : subpath.segments) {
            std::visit(
                Overloaded{
                    [&transform](LineSegment& line) { line.to = transform.apply(line.to); },
                    [&transform](CubicSegment& cubic) {
                        cubic.control1 = transform.apply(cubic.control1);
                        cubic.control2 = transform.apply(cubic.control2);
                        cubic.to = transform.apply(cubic.to);
                    }},
                segment);
        }
    }
    return mapped;
}

std::optional<Rect> bounds(const Path& path) {
    std::optional<Rect> result;
    for (const Polyline& polyline : flatten(path)) {
        const std::optional<Rect> piece = bounding_rect(polyline.points);
        if (piece) {
            result = result ? result->united(*piece) : *piece;
        }
    }
    return result;
}

bool encloses(const Path& path, Point point) {
    return Region{path}.encloses(point);
}

Region::Region(const Path& outline)
    : polylines_(flatten(outline))
    , bounds_(domain::bounds(outline)) {}

bool Region::encloses(Point point) const {
    if (!bounds_ || !bounds_->contains(point)) {
        return false;
    }
    int winding = 0;
    for (const Polyline& polyline : polylines_) {
        winding += winding_number(polyline.points, point);
    }
    return winding != 0;
}

double distance_to_outline(const Path& path, Point point) {
    double nearest = std::numeric_limits<double>::infinity();
    for (const Polyline& polyline : flatten(path)) {
        const auto& points = polyline.points;
        if (points.size() == 1) {
            nearest = std::min(nearest, distance(point, points.front()));
        }
        for (std::size_t index = 1; index < points.size(); ++index) {
            nearest =
                std::min(nearest, distance_to_segment(point, points[index - 1], points[index]));
        }
        if (polyline.closure == Closure::Closed && points.size() > 1) {
            nearest = std::min(nearest, distance_to_segment(point, points.back(), points.front()));
        }
    }
    return nearest;
}

Path concatenated(Path first, const Path& second) {
    first.subpaths.insert(first.subpaths.end(), second.subpaths.begin(), second.subpaths.end());
    return first;
}

std::vector<NodeRef> nodes(const Path& path) {
    std::vector<NodeRef> refs;
    for (std::size_t subpath = 0; subpath < path.subpaths.size(); ++subpath) {
        const std::size_t count = distinct_node_count(path.subpaths[subpath]);
        for (std::size_t node = 0; node < count; ++node) {
            refs.push_back({subpath, node});
        }
    }
    return refs;
}

std::optional<Point> node_position(const Path& path, NodeRef node) {
    if (!valid(path, node)) {
        return std::nullopt;
    }
    return *point_at(path.subpaths[node.subpath], node.node);
}

std::optional<Point> handle_position(const Path& path, HandleRef handle) {
    if (!valid(path, handle.node)) {
        return std::nullopt;
    }
    const SubPath& subpath = path.subpaths[handle.node.subpath];
    switch (handle.side) {
    case HandleSide::Incoming: {
        const std::optional<std::size_t> segment = incoming_segment(subpath, handle.node.node);
        const CubicSegment* cubic = segment ? cubic_at(subpath, *segment) : nullptr;
        return cubic != nullptr ? std::optional{cubic->control2} : std::nullopt;
    }
    case HandleSide::Outgoing: {
        const CubicSegment* cubic = cubic_at(subpath, handle.node.node);
        return cubic != nullptr ? std::optional{cubic->control1} : std::nullopt;
    }
    }
    return std::nullopt;
}

Path with_node_moved(Path path, NodeRef node, Vector offset) {
    if (!valid(path, node)) {
        return path;
    }
    SubPath& subpath = path.subpaths[node.subpath];
    const bool closes_on_start = node.node == 0 && repeats_start(subpath);
    Point* anchor = point_at(subpath, node.node);
    *anchor = *anchor + offset;
    if (closes_on_start) {
        Point* closing = point_at(subpath, subpath.segments.size());
        *closing = *closing + offset;
    }
    if (const auto incoming = incoming_segment(subpath, node.node)) {
        if (CubicSegment* cubic = cubic_at(subpath, *incoming)) {
            cubic->control2 = cubic->control2 + offset;
        }
    }
    if (CubicSegment* cubic = cubic_at(subpath, node.node)) {
        cubic->control1 = cubic->control1 + offset;
    }
    return path;
}

Path with_handle_moved(Path path, HandleRef handle, Point position) {
    if (!valid(path, handle.node)) {
        return path;
    }
    SubPath& subpath = path.subpaths[handle.node.subpath];
    switch (handle.side) {
    case HandleSide::Incoming:
        if (const auto incoming = incoming_segment(subpath, handle.node.node)) {
            if (CubicSegment* cubic = cubic_at(subpath, *incoming)) {
                cubic->control2 = position;
            }
        }
        break;
    case HandleSide::Outgoing:
        if (CubicSegment* cubic = cubic_at(subpath, handle.node.node)) {
            cubic->control1 = position;
        }
        break;
    }
    return path;
}

std::expected<Path, PathError> without_node(Path path, NodeRef node) {
    if (!valid(path, node)) {
        return std::unexpected(PathError::NodeNotFound);
    }
    SubPath& subpath = path.subpaths[node.subpath];
    if (distinct_node_count(subpath) <= MIN_NODES_PER_SUBPATH) {
        path.subpaths.erase(path.subpaths.begin() + static_cast<std::ptrdiff_t>(node.subpath));
    } else {
        remove_node(subpath, node.node);
    }
    if (path.empty()) {
        return std::unexpected(PathError::PathWouldBeEmpty);
    }
    return path;
}

} // namespace borba::draw::domain
