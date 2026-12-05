#pragma once

#include <cstdint>
#include <span>
#include <vector>

#include "borba/draw/domain/geometry.hpp"

namespace borba::draw::domain {

/// Edge or centre line that shapes are lined up on.
enum class Alignment : std::uint8_t {
    Left,
    CenterHorizontal, ///< Same x for every centre.
    Right,
    Top,
    CenterVertical, ///< Same y for every centre.
    Bottom,
};

/// Direction along which shapes are spread.
enum class Axis : std::uint8_t {
    Horizontal,
    Vertical,
};

/// How far each rectangle must move to line up with the bounds of all of them.
/// @param boxes the bounds of the shapes aligned
/// @return one offset per box, in the same order
std::vector<Vector> align_offsets(std::span<const Rect> boxes, Alignment alignment);

/// How far each rectangle must move so that their centres are evenly spaced between the two
/// outermost ones, which stay put.
/// @param boxes the bounds of the shapes spread
/// @param axis the direction of the spread
/// @return one offset per box, in the same order
std::vector<Vector> distribute_offsets(std::span<const Rect> boxes, Axis axis);

/// Offsets of the copies of a grid array, row by row, the original cell left out.
/// @param rows rows of the grid, at least 1
/// @param columns columns of the grid, at least 1
/// @param spacing distance between neighbouring cells
std::vector<Vector> grid_array(int rows, int columns, Vector spacing);

/// Maps of the copies of a circular array around `center`, the original left out.
/// @param count total number of items, the original included
/// @param center the pivot
/// @param sweep the angle covered; a full turn spreads the items evenly
std::vector<Transform> circular_array(int count, Point center, Angle sweep);

} // namespace borba::draw::domain
