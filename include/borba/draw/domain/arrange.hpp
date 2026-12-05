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

} // namespace borba::draw::domain
