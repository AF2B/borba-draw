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

/// A filled area flattened once, for testing many points against it: `encloses` flattens the
/// outline on every call.
class Region {
public:
    /// @param outline the area, every sub-path closed, non-zero rule
    explicit Region(const Path& outline);

    /// Whether the point is inside the area.
    /// @param point the point tested
    [[nodiscard]] bool encloses(Point point) const;

    /// Bounds of the area, or nothing when it is empty.
    [[nodiscard]] const std::optional<Rect>& bounds() const {
        return bounds_;
    }

private:
    std::vector<Polyline> polylines_;
    std::optional<Rect> bounds_;
};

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

/// Where on a path a point is nearest: segment `segment` of sub-path `subpath`, at parameter `t`.
struct PathLocation {
    std::size_t subpath = 0;
    std::size_t segment = 0;
    double t = 0.0;
    double distance = 0.0;
};

/// The place on the path nearest to a point, or nothing for an empty path.
/// @param path the path searched
/// @param point the point
std::optional<PathLocation> nearest_location(const Path& path, Point point);

/// The path with a node added inside a segment, without changing its shape.
/// @param path the path edited
/// @param location the segment and the parameter where the node goes
std::expected<Path, PathError> with_node_inserted(Path path, const PathLocation& location);

/// The path with one segment bent so that its point at `location.t` moves by `offset`, as a
/// wire pulled at that point: a straight segment becomes a curve, the nodes at its ends stay
/// put, and the pull goes mostly to the handle of the nearer end.
/// @param path the path edited
/// @param location the segment and the parameter held
/// @param offset how far the held point moves
std::expected<Path, PathError>
with_segment_dragged(Path path, const PathLocation& location, Vector offset);

/// Whether a segment is straight or curved.
enum class SegmentShape : std::uint8_t {
    Line,
    Curve,
};

/// The path with the segment that ends at `node` made straight or curved.
/// @param path the path edited
/// @param node the node the segment ends at (not the first node)
/// @param shape straight or curved
std::expected<Path, PathError> with_segment_shape(Path path, NodeRef node, SegmentShape shape);

/// How the two handles of a node relate.
enum class NodeKind : std::uint8_t {
    Cusp,      ///< Independent handles: a corner.
    Smooth,    ///< Handles on one line, lengths free.
    Symmetric, ///< Handles on one line, same length.
};

/// The kind of a node, read from its handles; nodes without two handles are cusps.
/// @param path the path
/// @param node the node
NodeKind node_kind(const Path& path, NodeRef node);

/// The path with a node made cusp, smooth or symmetric (handles straightened as needed).
/// @param path the path edited
/// @param node the node changed
/// @param kind the new kind
Path with_node_kind(Path path, NodeRef node, NodeKind kind);

/// Moves a handle and keeps the node's kind: the opposite handle follows a smooth or
/// symmetric node.
/// @param path the path edited
/// @param handle the handle dragged
/// @param position where it goes
Path with_handle_dragged(Path path, HandleRef handle, Point position);

} // namespace borba::draw::domain
