#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stop_token>

#include "borba/draw/domain/path.hpp"
#include "borba/draw/domain/raster.hpp"

/// Tracing: turning the ink of a bitmap into paths, in pixel units (one pixel is one unit, the
/// top-left corner of the bitmap is the origin).
namespace borba::draw::domain {

/// What happens to the holes of traced shapes.
enum class HoleRule : std::uint8_t {
    Keep, ///< Holes stay empty (the letter O keeps its counter).
    Fill, ///< Only outer outlines are kept, as for a cutting outline.
};

/// Outline defaults: half smoothing, corners sharper than 130°, curves within ¾ of a pixel.
inline constexpr double DEFAULT_SMOOTHING = 0.5;
inline constexpr double DEFAULT_CORNER_ANGLE = 130.0;
inline constexpr double DEFAULT_ACCURACY = 0.75;

/// How outlines are drawn from the pixel grid.
struct OutlineOptions {
    double smoothing = DEFAULT_SMOOTHING; ///< 0 follows the pixel steps, 1 rounds them fully.
    double corner_angle =
        DEFAULT_CORNER_ANGLE;           ///< Turns sharper than this many degrees stay corners.
    double accuracy = DEFAULT_ACCURACY; ///< How far, in pixels, curves may stray from the outline.
    std::size_t min_area = 0;           ///< Loops of fewer pixels are dropped as noise.
    HoleRule holes = HoleRule::Keep;    ///< Whether holes are kept.
};

/// Smooth outlines of the inked areas: Bézier curves, straight lines where the outline is
/// straight, sharp corners where it turns sharply. Holes run the other way, so the non-zero
/// rule keeps them empty. Nothing when stopped.
/// @param bitmap the picture traced
/// @param options how the outlines are drawn
/// @param stop asks the tracing to give up
std::optional<Path>
trace_outline(const Bitmap& bitmap, const OutlineOptions& options, const std::stop_token& stop);

/// Lines through the middle of the strokes of a bitmap, for line art and handwriting.
struct Centrelines {
    Path path;                 ///< Open paths, closed where a stroke loops.
    double stroke_width = 0.0; ///< Average width of the strokes, in pixels.
};

/// The middle lines of the inked strokes (the bitmap is thinned to one pixel, then followed).
/// Nothing when stopped.
/// @param bitmap the picture traced
/// @param options smoothing, corners and accuracy of the lines
/// @param stop asks the tracing to give up
std::optional<Centrelines>
trace_centrelines(const Bitmap& bitmap, const OutlineOptions& options, const std::stop_token& stop);

/// Outlines the inked areas of a bitmap as straight-sided polygons (holes run the other way),
/// simplified within `tolerance_px` and scaled to `pixel_size` millimetres.
/// @param bitmap the picture traced
/// @param pixel_size width of one pixel, in millimetres
/// @param tolerance_px how far, in pixels, the outline may stray from the pixel edges
Path trace(const Bitmap& bitmap, double pixel_size, double tolerance_px);

/// Nodes of a path: the start of each sub-path plus the end of each segment.
/// @param path the path counted
std::size_t node_count(const Path& path);

} // namespace borba::draw::domain
