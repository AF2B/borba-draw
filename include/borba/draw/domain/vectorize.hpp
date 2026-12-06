#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <stop_token>
#include <vector>

#include "borba/draw/domain/color.hpp"
#include "borba/draw/domain/path.hpp"
#include "borba/draw/domain/raster.hpp"
#include "borba/draw/domain/trace.hpp"

/// Vectorisation of pictures (in the manner of PowerTRACE): clean-up, separation of the
/// subject, then outlines, colour areas or centrelines.
namespace borba::draw::domain {

/// What tracing produces.
enum class TraceMode : std::uint8_t {
    Outline,    ///< One filled shape: the subject's silhouette.
    Colours,    ///< One filled shape per colour, stacked without gaps.
    Centreline, ///< Open strokes through the middle of the lines.
};

/// How the subject is told apart from the rest, for outlines and centrelines.
enum class Separation : std::uint8_t {
    Background, ///< Everything but the backdrop of the photo (found from the border).
    Dark,       ///< Pixels darker than the threshold.
    Light,      ///< Pixels lighter than the threshold.
};

/// Ready-made settings for common pictures.
enum class TracePreset : std::uint8_t {
    CuttingOutline, ///< A photographed piece (metal, wood) to cut: silhouette, backdrop removed.
    Logo,           ///< Few flat colours, sharp corners.
    Clipart,        ///< More colours, smooth curves.
    LineArt,        ///< Black ink drawing, outlined.
    Sketch,         ///< Pen strokes and signatures, as centrelines.
    Photo,          ///< Many colours, detailed.
};

/// Every preset, in the order offered.
inline constexpr std::array TRACE_PRESETS{
    TracePreset::CuttingOutline,
    TracePreset::Logo,
    TracePreset::Clipart,
    TracePreset::LineArt,
    TracePreset::Sketch,
    TracePreset::Photo,
};

/// Everything that decides how a picture is traced.
struct TraceSettings {
    TraceMode mode = TraceMode::Outline;
    Separation separation = Separation::Background;
    std::optional<int> threshold;  ///< Luminance split, 0 to 255; automatic (Otsu) when absent.
    int background_tolerance = 0;  ///< Percent a backdrop pixel may stray from the border colour.
    int colours = 0;               ///< Colours kept, for colour tracing.
    int merge_tolerance = 0;       ///< Colours closer than this percent become one.
    bool remove_background = true; ///< Colour tracing leaves the backdrop out.
    int noise_radius = 0;          ///< Median filter radius, in traced pixels; 0 is off.
    int detail = 0;                ///< Longest side traced, in pixels; larger pictures shrink.
    OutlineOptions outline;        ///< Smoothing, corners, accuracy, speckles and holes.
};

/// The settings of a preset.
/// @param preset the preset
TraceSettings preset_settings(TracePreset preset);

/// How a traced piece is painted.
enum class PieceStyle : std::uint8_t {
    Filled,  ///< The path is filled with the colour.
    Stroked, ///< The path is drawn as a line of the colour.
};

/// One traced shape, in the pixel coordinates of the original picture.
struct TracedPiece {
    Path path;
    Color colour = Color::rgb(0, 0, 0);
    PieceStyle style = PieceStyle::Filled;
    double stroke_width = 0.0; ///< Line width for stroked pieces, in original pixels.
};

/// The outcome of a trace, bottom piece first.
struct TraceResult {
    std::vector<TracedPiece> pieces;
    std::size_t nodes = 0; ///< Nodes of every piece together.
};

/// Traces a picture. Nothing when stopped; no pieces when nothing was found.
/// @param raster the picture
/// @param settings how it is traced
/// @param stop asks the tracing to give up
std::optional<TraceResult>
vectorize(const Raster& raster, const TraceSettings& settings, const std::stop_token& stop);

/// The subject of a picture, as `settings` separates it, at the picture's own size.
/// @param raster the picture
/// @param settings separation, threshold, tolerance, noise and speckles used
Bitmap subject_mask(const Raster& raster, const TraceSettings& settings);

} // namespace borba::draw::domain
