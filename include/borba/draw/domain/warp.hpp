#pragma once

#include <array>
#include <optional>
#include <vector>

#include "borba/draw/domain/path.hpp"
#include "borba/draw/domain/raster.hpp"

/// Changing the shape of pictures and outlines: real size from a known distance, perspective
/// straightened, envelopes and blends.
namespace borba::draw::domain {

/// The uniform scale about `from` that makes the distance between two points `real_length`;
/// nothing when the points coincide or the length is not positive.
/// @param from first point, which stays where it is
/// @param to second point
/// @param real_length the true distance between them, in millimetres
std::optional<Transform> calibration(Point from, Point to, double real_length);

/// Corners of a quadrilateral, and handles on the sides of an envelope.
inline constexpr std::size_t QUAD_CORNERS = 4;
/// Entries of a 3×3 matrix.
inline constexpr std::size_t MATRIX_ENTRIES = 9;

/// Corners of a quadrilateral, in order: top-left, top-right, bottom-right, bottom-left.
using Quad = std::array<Point, QUAD_CORNERS>;

/// A projective map of the plane (perspective).
struct Homography {
    std::array<double, MATRIX_ENTRIES> m{}; ///< Row-major 3×3 matrix.

    /// The image of a point; the point itself when it maps to infinity.
    /// @param point the point mapped
    [[nodiscard]] Point apply(Point point) const;
};

/// The perspective map that sends each corner of `from` to the same corner of `to`; nothing
/// when three corners of either are in line.
/// @param from source corners
/// @param to target corners
std::optional<Homography> homography(const Quad& from, const Quad& to);

/// A picture seen square-on: the quadrilateral of `source` becomes a `width` × `height`
/// picture, pixels sampled with bilinear interpolation; outside the source is transparent.
/// @param source the picture
/// @param corners the quadrilateral in source pixels, top-left first, clockwise
/// @param width columns of the result
/// @param height rows of the result
Raster straightened(const Raster& source, const Quad& corners, int width, int height);

/// The handles of an envelope: corners, then the middle of each side (top, right, bottom,
/// left), all in page coordinates.
struct Envelope {
    Quad corners;
    std::array<Point, QUAD_CORNERS> middles;

    /// The envelope that leaves a box as it is.
    /// @param box the box enveloped
    static Envelope of(const Rect& box);
};

/// An outline bent by an envelope: its box is mapped onto the patch whose sides run through
/// the envelope's corners and middles (a Coons patch of quadratic sides). Curves are split
/// first so the bend follows them closely.
/// @param path the outline
/// @param box the box the envelope started as
/// @param envelope where the handles are now
Path enveloped(const Path& path, const Rect& box, const Envelope& envelope);

/// Outlines between two shapes (the first sub-path of each), `steps` of them, evenly spaced;
/// the start of each shape is matched to the nearest point of the other.
/// @param from the first shape
/// @param to the last shape
/// @param steps outlines in between
std::vector<Path> blended(const Path& from, const Path& to, int steps);

} // namespace borba::draw::domain
