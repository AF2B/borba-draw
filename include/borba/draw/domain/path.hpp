#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <optional>
#include <variant>
#include <vector>

#include "borba/draw/domain/geometry.hpp"

namespace borba::draw::domain {

/// Straight segment from the previous point.
struct LineSegment {
    Point to;

    friend constexpr bool operator==(const LineSegment&, const LineSegment&) = default;
};

/// Cubic Bézier segment from the previous point.
struct CubicSegment {
    Point control1;
    Point control2;
    Point to;

    friend constexpr bool operator==(const CubicSegment&, const CubicSegment&) = default;
};

/// One piece of a sub-path.
using Segment = std::variant<LineSegment, CubicSegment>;

/// Where a segment ends.
/// @param segment the segment
Point end_of(const Segment& segment);

/// Whether a sub-path returns to its start.
enum class Closure : std::uint8_t {
    Open,
    Closed,
};

/// A run of connected segments starting at `start`.
struct SubPath {
    Point start;
    std::vector<Segment> segments;
    Closure closure = Closure::Open;

    friend bool operator==(const SubPath&, const SubPath&) = default;
};

/// An outline made of sub-paths, filled with the non-zero rule.
struct Path {
    std::vector<SubPath> subpaths;

    [[nodiscard]] bool empty() const {
        return subpaths.empty();
    }

    friend bool operator==(const Path&, const Path&) = default;
};

/// A sub-path approximated by straight lines.
struct Polyline {
    std::vector<Point> points;
    Closure closure = Closure::Open;
};

/// Straight lines each cubic segment is split into when flattened.
inline constexpr int CUBIC_FLATTEN_STEPS = 24;

/// Point at parameter `t` of a cubic Bézier curve.
/// @param start where the curve starts
/// @param segment controls and end of the curve
/// @param t parameter between 0 and 1
Point cubic_point(Point start, const CubicSegment& segment, double t);

/// Every sub-path approximated by straight lines.
/// @param path the path flattened
std::vector<Polyline> flatten(const Path& path);

/// The path with every point mapped.
/// @param path the path mapped
/// @param transform the map
Path transformed(const Path& path, const Transform& transform);

/// Bounds of the curve itself (not of its control points), or nothing for an empty path.
/// @param path the path measured
std::optional<Rect> bounds(const Path& path);

/// Whether the point is inside the filled area, every sub-path closed, non-zero rule.
/// @param path the outline
/// @param point the point tested
bool encloses(const Path& path, Point point);

/// Shortest distance from the point to the outline; infinite for an empty path.
/// @param path the outline
/// @param point the point measured
double distance_to_outline(const Path& path, Point point);

/// Both paths as one, `first` sub-paths first.
/// @param first the leading sub-paths
/// @param second the trailing sub-paths
Path concatenated(Path first, const Path& second);

/// A node of a path: the start of a sub-path (node 0) or the end of one of its segments.
struct NodeRef {
    std::size_t subpath = 0;
    std::size_t node = 0;

    friend constexpr bool operator==(const NodeRef&, const NodeRef&) = default;
};

/// Which Bézier handle of a node.
enum class HandleSide : std::uint8_t {
    Incoming, ///< Second control of the segment that ends at the node.
    Outgoing, ///< First control of the segment that starts at the node.
};

/// A Bézier handle of a node.
struct HandleRef {
    NodeRef node;
    HandleSide side = HandleSide::Incoming;

    friend constexpr bool operator==(const HandleRef&, const HandleRef&) = default;
};

/// Why a node edit was refused.
enum class PathError : std::uint8_t {
    NodeNotFound,     ///< The reference points past the path.
    PathWouldBeEmpty, ///< Removing the node would leave no outline at all.
};

/// Every editable node; the closing node of a closed sub-path that repeats its start is skipped.
/// @param path the path
std::vector<NodeRef> nodes(const Path& path);

/// @param path the path
/// @param node the node looked up
std::optional<Point> node_position(const Path& path, NodeRef node);

/// Position of a handle, or nothing when that side of the node is a straight segment.
/// @param path the path
/// @param handle the handle looked up
std::optional<Point> handle_position(const Path& path, HandleRef handle);

/// The path with a node and its two handles moved together.
/// @param path the path edited
/// @param node the node moved
/// @param offset how far it moves
Path with_node_moved(Path path, NodeRef node, Vector offset);

/// The path with one handle placed somewhere else.
/// @param path the path edited
/// @param handle the handle moved
/// @param position where it goes
Path with_handle_moved(Path path, HandleRef handle, Point position);

/// The path without a node; its two segments merge into one.
/// @param path the path edited
/// @param node the node removed
std::expected<Path, PathError> without_node(Path path, NodeRef node);

} // namespace borba::draw::domain
