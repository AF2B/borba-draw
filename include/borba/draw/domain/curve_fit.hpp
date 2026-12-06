#pragma once

#include <optional>
#include <span>
#include <vector>

#include "borba/draw/domain/path.hpp"

/// Fitting of Bézier curves to sampled points (P. J. Schneider, "An Algorithm for
/// Automatically Fitting Digitized Curves", Graphics Gems, 1990).
namespace borba::draw::domain {

/// Segments that pass within `tolerance` of every point, in order, from the first point to the
/// last: straight lines where the points are straight, cubic curves elsewhere. Pieces are split
/// at the worst point until they fit; the curve stays smooth at every split.
/// @param points the samples, at least two; fewer give no segment
/// @param start_tangent direction leaving the first point; estimated from the points when absent
/// @param end_tangent direction arriving at the last point; estimated when absent
/// @param tolerance largest distance allowed between a point and the curve
std::vector<Segment> fit_curve(
    std::span<const Point> points,
    std::optional<Vector> start_tangent,
    std::optional<Vector> end_tangent,
    double tolerance);

/// The unit vector of a direction, or nothing for a direction of no length.
/// @param direction the direction
std::optional<Vector> unit(Vector direction);

} // namespace borba::draw::domain
