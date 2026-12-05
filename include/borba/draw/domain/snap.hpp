#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "borba/draw/domain/geometry.hpp"

namespace borba::draw::domain {

/// What a moving point or box may snap to.
enum class SnapTarget : std::uint8_t {
    Grid,
    Guides,
    Objects,
};

/// Lines to snap to, one list per axis, plus an optional grid.
struct SnapField {
    std::vector<double> xs; ///< Vertical lines: guides, page and object edges and centres.
    std::vector<double> ys; ///< Horizontal lines.
    std::optional<double> grid_spacing;
};

/// Smallest correction that brings one of the moving coordinates onto a target line.
/// @param moving coordinates of the moving thing on one axis
/// @param targets lines on the same axis
/// @param grid_spacing spacing of grid lines on that axis, if the grid is on
/// @param threshold largest correction allowed
std::optional<double> snap_correction(
    std::span<const double> moving,
    std::span<const double> targets,
    std::optional<double> grid_spacing,
    double threshold);

/// The point moved onto the nearest line on each axis within `threshold`.
/// @param point the point snapped
/// @param field the lines
/// @param threshold largest correction, in millimetres
Point snap_point(Point point, const SnapField& field, double threshold);

/// The offset adjusted so that an edge or the centre of the moved box lands on a line.
/// @param box the box before it moves
/// @param offset how far it is about to move
/// @param field the lines
/// @param threshold largest correction, in millimetres
Vector snap_offset(const Rect& box, Vector offset, const SnapField& field, double threshold);

} // namespace borba::draw::domain
