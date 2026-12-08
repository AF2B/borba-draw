#include <algorithm>
#include <cmath>
#include <limits>

#include "borba/draw/domain/overloaded.hpp"
#include "borba/draw/domain/path.hpp"

namespace borba::draw::domain {

namespace {

/// Samples per segment when searching the nearest point, then refinement rounds.
constexpr int NEAREST_SAMPLES = 48;
constexpr int NEAREST_REFINEMENTS = 24;
constexpr double REFINE_SHRINK = 0.5;
/// Handles closer to a straight line than this sine of an angle count as aligned (about 2°).
constexpr double ALIGNED_SINE = 0.035;
/// Handles whose lengths differ by less than this share are equally long.
constexpr double EQUAL_LENGTH_SHARE = 0.01;
constexpr double ONE_THIRD = 1.0 / 3.0;
constexpr double TWO_THIRDS = 2.0 / 3.0;
// A segment held this close to an end bends as if held here: nearer still, the handle at that
// end would have to move without bound.
constexpr double DRAG_END_MARGIN = 0.05;
// Below a sixth of the way the pull goes wholly to the near handle, above five sixths wholly to
// the far one, and in between it blends smoothly (the curve drag of Inkscape).
constexpr double ONE_SIXTH = 1.0 / 6.0;
constexpr double FIVE_SIXTHS = 5.0 / 6.0;
constexpr double SIXTHS = 6.0;
constexpr double CUBE = 3.0;

Point segment_start(const SubPath& subpath, std::size_t segment) {
    return segment == 0 ? subpath.start : end_of(subpath.segments[segment - 1]);
}

Point point_on(Point start, const Segment& segment, double t) {
    return std::visit(
        Overloaded{
            [&](const LineSegment& line) { return lerp(start, line.to, t); },
            [&](const CubicSegment& cubic) { return cubic_point(start, cubic, t); }},
        segment);
}

PathLocation nearest_on_segment(
    const SubPath& subpath, std::size_t subpath_index, std::size_t segment, Point point) {
    const Point start = segment_start(subpath, segment);
    const Segment& piece = subpath.segments[segment];
    double best_t = 0.0;
    double best = std::numeric_limits<double>::infinity();
    for (int sample = 0; sample <= NEAREST_SAMPLES; ++sample) {
        const double t = static_cast<double>(sample) / NEAREST_SAMPLES;
        const double gap = distance(point_on(start, piece, t), point);
        if (gap < best) {
            best = gap;
            best_t = t;
        }
    }
    double step = 1.0 / NEAREST_SAMPLES;
    for (int round = 0; round < NEAREST_REFINEMENTS; ++round) {
        for (const double candidate : {best_t - step, best_t + step}) {
            const double t = std::clamp(candidate, 0.0, 1.0);
            const double gap = distance(point_on(start, piece, t), point);
            if (gap < best) {
                best = gap;
                best_t = t;
            }
        }
        step *= REFINE_SHRINK;
    }
    return {subpath_index, segment, best_t, best};
}

bool node_valid(const Path& path, NodeRef node) {
    return node.subpath < path.subpaths.size() &&
           node.node <= path.subpaths[node.subpath].segments.size();
}

HandleSide opposite(HandleSide side) {
    switch (side) {
    case HandleSide::Incoming:
        return HandleSide::Outgoing;
    case HandleSide::Outgoing:
        return HandleSide::Incoming;
    }
    return HandleSide::Incoming;
}

Vector unit(Vector offset) {
    const double reach = length(offset);
    return reach < LENGTH_EPSILON ? Vector{} : offset * (1.0 / reach);
}

} // namespace

std::optional<PathLocation> nearest_location(const Path& path, Point point) {
    std::optional<PathLocation> best;
    for (std::size_t subpath = 0; subpath < path.subpaths.size(); ++subpath) {
        const SubPath& piece = path.subpaths[subpath];
        for (std::size_t segment = 0; segment < piece.segments.size(); ++segment) {
            const PathLocation found = nearest_on_segment(piece, subpath, segment, point);
            if (!best || found.distance < best->distance) {
                best = found;
            }
        }
    }
    return best;
}

std::expected<Path, PathError> with_node_inserted(Path path, const PathLocation& location) {
    if (location.subpath >= path.subpaths.size() ||
        location.segment >= path.subpaths[location.subpath].segments.size()) {
        return std::unexpected(PathError::NodeNotFound);
    }
    SubPath& subpath = path.subpaths[location.subpath];
    const Point start = segment_start(subpath, location.segment);
    const double t = std::clamp(location.t, 0.0, 1.0);
    const auto position = subpath.segments.begin() + static_cast<std::ptrdiff_t>(location.segment);
    std::visit(
        Overloaded{
            [&](const LineSegment& line) {
                const LineSegment first{lerp(start, line.to, t)};
                *position = line;
                subpath.segments.insert(position, first);
            },
            [&](const CubicSegment& cubic) {
                const Point p01 = lerp(start, cubic.control1, t);
                const Point p12 = lerp(cubic.control1, cubic.control2, t);
                const Point p23 = lerp(cubic.control2, cubic.to, t);
                const Point p012 = lerp(p01, p12, t);
                const Point p123 = lerp(p12, p23, t);
                const Point split = lerp(p012, p123, t);
                *position = CubicSegment{p123, p23, cubic.to};
                subpath.segments.insert(position, CubicSegment{p01, p012, split});
            }},
        Segment{*position});
    return path;
}

std::expected<Path, PathError>
with_segment_dragged(Path path, const PathLocation& location, Vector offset) {
    if (location.subpath >= path.subpaths.size() ||
        location.segment >= path.subpaths[location.subpath].segments.size()) {
        return std::unexpected(PathError::NodeNotFound);
    }
    SubPath& subpath = path.subpaths[location.subpath];
    const Point start = segment_start(subpath, location.segment);
    Segment& segment = subpath.segments[location.segment];
    CubicSegment curve = std::visit(
        Overloaded{
            [&](const LineSegment& line) {
                return CubicSegment{
                    lerp(start, line.to, ONE_THIRD), lerp(start, line.to, TWO_THIRDS), line.to};
            },
            [](const CubicSegment& cubic) { return cubic; }},
        segment);
    const double t = std::clamp(location.t, DRAG_END_MARGIN, 1.0 - DRAG_END_MARGIN);
    double far_share = 1.0;
    if (t <= ONE_SIXTH) {
        far_share = 0.0;
    } else if (t <= HALFWAY) {
        far_share = std::pow(((SIXTHS * t) - 1.0) * HALFWAY, CUBE) * HALFWAY;
    } else if (t <= FIVE_SIXTHS) {
        far_share =
            ((1.0 - std::pow(((SIXTHS * (1.0 - t)) - 1.0) * HALFWAY, CUBE)) * HALFWAY) + HALFWAY;
    }
    // The point at t moves by 3(1-t)²t·first + 3(1-t)t²·second, which these make the offset.
    const double rest = 1.0 - t;
    curve.control1 = curve.control1 + (offset * ((1.0 - far_share) / (CUBE * t * rest * rest)));
    curve.control2 = curve.control2 + (offset * (far_share / (CUBE * t * t * rest)));
    segment = curve;
    return path;
}

std::expected<Path, PathError> with_segment_shape(Path path, NodeRef node, SegmentShape shape) {
    if (!node_valid(path, node) || node.node == 0) {
        return std::unexpected(PathError::NodeNotFound);
    }
    SubPath& subpath = path.subpaths[node.subpath];
    const std::size_t segment = node.node - 1;
    const Point start = segment_start(subpath, segment);
    const Point end = end_of(subpath.segments[segment]);
    switch (shape) {
    case SegmentShape::Line:
        subpath.segments[segment] = LineSegment{end};
        break;
    case SegmentShape::Curve:
        if (std::holds_alternative<LineSegment>(subpath.segments[segment])) {
            subpath.segments[segment] =
                CubicSegment{lerp(start, end, ONE_THIRD), lerp(start, end, TWO_THIRDS), end};
        }
        break;
    }
    return path;
}

NodeKind node_kind(const Path& path, NodeRef node) {
    const auto anchor = node_position(path, node);
    const auto incoming = handle_position(path, {node, HandleSide::Incoming});
    const auto outgoing = handle_position(path, {node, HandleSide::Outgoing});
    if (!anchor || !incoming || !outgoing) {
        return NodeKind::Cusp;
    }
    const Vector in_arm = *anchor - *incoming;
    const Vector out_arm = *outgoing - *anchor;
    const double in_length = length(in_arm);
    const double out_length = length(out_arm);
    if (in_length < LENGTH_EPSILON || out_length < LENGTH_EPSILON) {
        return NodeKind::Cusp;
    }
    const double sine =
        ((in_arm.dx * out_arm.dy) - (in_arm.dy * out_arm.dx)) / (in_length * out_length);
    const double cosine =
        ((in_arm.dx * out_arm.dx) + (in_arm.dy * out_arm.dy)) / (in_length * out_length);
    if (std::abs(sine) > ALIGNED_SINE || cosine <= 0.0) {
        return NodeKind::Cusp;
    }
    const double longest = std::max(in_length, out_length);
    return std::abs(in_length - out_length) <= longest * EQUAL_LENGTH_SHARE ? NodeKind::Symmetric
                                                                            : NodeKind::Smooth;
}

Path with_node_kind(Path path, NodeRef node, NodeKind kind) {
    const auto anchor = node_position(path, node);
    const auto incoming = handle_position(path, {node, HandleSide::Incoming});
    const auto outgoing = handle_position(path, {node, HandleSide::Outgoing});
    if (!anchor || !incoming || !outgoing) {
        return path;
    }
    const Vector in_arm = *anchor - *incoming;
    const Vector out_arm = *outgoing - *anchor;
    const Vector direction = unit(unit(in_arm) + unit(out_arm));
    if (length(direction) < LENGTH_EPSILON) {
        return path;
    }
    double in_length = length(in_arm);
    double out_length = length(out_arm);
    switch (kind) {
    case NodeKind::Cusp:
        return path;
    case NodeKind::Smooth:
        break;
    case NodeKind::Symmetric:
        in_length = (in_length + out_length) * HALFWAY;
        out_length = in_length;
        break;
    }
    path = with_handle_moved(
        std::move(path), {node, HandleSide::Incoming}, *anchor - (direction * in_length));
    return with_handle_moved(
        std::move(path), {node, HandleSide::Outgoing}, *anchor + (direction * out_length));
}

Path with_handle_dragged(Path path, HandleRef handle, Point position) {
    const NodeKind kind = node_kind(path, handle.node);
    const auto anchor = node_position(path, handle.node);
    const HandleRef other{handle.node, opposite(handle.side)};
    const auto other_position = handle_position(path, other);
    path = with_handle_moved(std::move(path), handle, position);
    if (!anchor || !other_position) {
        return path;
    }
    const Vector arm = position - *anchor;
    switch (kind) {
    case NodeKind::Cusp:
        return path;
    case NodeKind::Smooth:
        return with_handle_moved(
            std::move(path), other, *anchor - (unit(arm) * length(*other_position - *anchor)));
    case NodeKind::Symmetric:
        return with_handle_moved(std::move(path), other, *anchor - arm);
    }
    return path;
}

} // namespace borba::draw::domain
