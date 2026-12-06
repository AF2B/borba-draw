#pragma once

#include <optional>
#include <stop_token>
#include <vector>

#include "borba/draw/domain/geometry.hpp"
#include "borba/draw/domain/raster.hpp"

// Shared by the tracers of this folder; not part of the domain interface.
namespace borba::draw::domain {

/// The boundaries between ink and paper, as loops of pixel-grid corners with ink on the right:
/// outer outlines have a positive signed area, holes a negative one. Nothing when stopped.
/// @param bitmap the picture
/// @param stop asks the walk to give up
std::optional<std::vector<std::vector<Point>>>
pixel_loops(const Bitmap& bitmap, const std::stop_token& stop);

/// Signed area of a closed loop (positive when it turns clockwise on screen, y down).
/// @param loop the corners
double signed_area(const std::vector<Point>& loop);

} // namespace borba::draw::domain
