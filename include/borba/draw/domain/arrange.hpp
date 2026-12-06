#pragma once

#include <cstdint>
#include <optional>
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

/// What a transformation typed in numbers does.
enum class TransformKind : std::uint8_t {
    Position, ///< Moves by (x, y), or puts the reference point at (x, y).
    Rotate,   ///< Turns by an angle, counter-clockwise, around the reference point.
    Scale,    ///< Scales by percentages; a negative one mirrors.
    Size,     ///< Resizes to a width and height in millimetres.
    Skew,     ///< Slants by horizontal and vertical angles.
};

/// One of the nine points of a box that a transformation keeps or aims.
enum class Reference : std::uint8_t {
    TopLeft,
    Top,
    TopRight,
    Left,
    Centre,
    Right,
    BottomLeft,
    Bottom,
    BottomRight,
};

/// How a position is read.
enum class Placement : std::uint8_t {
    Relative, ///< An offset from where the selection is.
    Absolute, ///< Where the reference point goes on the page.
};

/// A transformation typed in numbers, as in a transformation panel.
struct NumericTransform {
    TransformKind kind = TransformKind::Position;
    double first = 0.0;  ///< x, angle, horizontal percentage, width or horizontal skew.
    double second = 0.0; ///< y, vertical percentage, height or vertical skew; unused by Rotate.
    Placement placement = Placement::Relative;
    Reference reference = Reference::Centre;
};

/// The point of a box at a reference.
/// @param box the box
/// @param reference which of its nine points
Point reference_point(const Rect& box, Reference reference);

/// The map of a numeric transformation of the selection whose bounds are `box`; nothing when
/// it would squash the selection flat (a zero scale or size, a skew of 90°).
/// @param box the bounds of the selection
/// @param request what to do
std::optional<Transform> numeric_map(const Rect& box, const NumericTransform& request);

/// The maps of `copies` successive copies: the first applies `map` once, the second twice…
/// @param map the step from one copy to the next
/// @param copies how many copies
std::vector<Transform> repeated(const Transform& map, int copies);

} // namespace borba::draw::domain
