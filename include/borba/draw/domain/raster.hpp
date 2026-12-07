#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "borba/draw/domain/geometry.hpp"

/// Pixels of raster images and the masks drawn from them, kept free of any image library so
/// that tracing and the bitmap commands are plain, testable functions.
namespace borba::draw::domain {

/// Largest value of an 8-bit channel or luminance.
inline constexpr int CHANNEL_LIMIT = 255;
/// Number of distinct 8-bit values.
inline constexpr int CHANNEL_LEVELS = 256;
/// Largest colour tolerance, in percent.
inline constexpr int MAX_TOLERANCE_PERCENT = 100;

/// A pixel: sRGB with straight alpha, 8 bits per channel.
struct Rgba {
    std::uint8_t red = 0;
    std::uint8_t green = 0;
    std::uint8_t blue = 0;
    std::uint8_t alpha = 0;

    friend constexpr bool operator==(const Rgba&, const Rgba&) = default;
};

/// A rectangle of pixels.
struct PixelRect {
    int x = 0;
    int y = 0;
    int width = 0;
    int height = 0;

    friend constexpr bool operator==(const PixelRect&, const PixelRect&) = default;
};

/// A picture: pixels row by row, top to bottom.
struct Raster {
    int width = 0;
    int height = 0;
    std::vector<Rgba> pixels; ///< `width * height` pixels.

    /// The pixel at a column and row; transparent outside the picture.
    /// @param x column
    /// @param y row
    [[nodiscard]] Rgba at(int x, int y) const;

    /// Whether the picture has no pixel.
    [[nodiscard]] bool empty() const {
        return width <= 0 || height <= 0;
    }
};

/// A two-tone picture: each pixel is ink or paper, rows top to bottom.
struct Bitmap {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> ink; ///< One entry per pixel: non-zero is ink.

    /// A bitmap of paper only.
    /// @param width columns
    /// @param height rows
    static Bitmap blank(int width, int height);

    /// Whether a pixel is ink; outside the picture everything is paper.
    /// @param x column
    /// @param y row
    [[nodiscard]] bool inked(int x, int y) const;

    /// Marks a pixel; nothing happens outside the picture.
    /// @param x column
    /// @param y row
    /// @param value whether it becomes ink
    void set(int x, int y, bool value);

    /// How many pixels are ink.
    [[nodiscard]] std::size_t ink_count() const;
};

/// Perceived brightness of a pixel, 0 (black) to 255 (white), ignoring alpha.
/// @param pixel the pixel
int luminance(Rgba pixel);

/// Euclidean distance of two colours in RGB, 0 to about 441.
/// @param left one colour
/// @param right the other
double colour_distance(Rgba left, Rgba right);

/// The colour distance that a tolerance in percent allows.
/// @param percent 0 (the same colour only) to 100 (every colour)
double distance_of_tolerance(int percent);

/// Whether a pixel is opaque enough to count as part of the picture.
/// @param pixel the pixel
bool visible(Rgba pixel);

/// The luminance that best splits the visible pixels into dark and light (Otsu's method).
/// @param raster the picture
int otsu_threshold(const Raster& raster);

/// Which pixels become ink when a picture is split by brightness.
enum class InkTone : std::uint8_t {
    Dark,  ///< Pixels darker than the threshold.
    Light, ///< Pixels at least as light as the threshold.
};

/// The colour most of the picture's border has (the mean of its most common colour group);
/// transparent when no border pixel is visible.
/// @param raster the picture
Rgba dominant_border_colour(const Raster& raster);

/// The pixels of one tone, transparent pixels never included.
/// @param raster the picture
/// @param threshold luminance limit, 0 to 255
/// @param tone which side of the threshold is ink
Bitmap tone_mask(const Raster& raster, int threshold, InkTone tone);

/// The background of a photo: pixels close in colour to the picture's border colour and
/// connected to the border without crossing a sharp edge, plus every transparent pixel.
/// @param raster the picture
/// @param tolerance_percent how far, in percent, a background pixel may stray from the border
/// @param min_hole enclosed areas of the background colour of at least this many pixels count
///        too (the backdrop seen through a hole); 0 keeps to the area reached from the border
Bitmap background_mask(const Raster& raster, int tolerance_percent, std::size_t min_hole);

/// The connected region of similar colour around a pixel (the magic wand); empty when the
/// pixel lies outside the picture or is transparent.
/// @param raster the picture
/// @param x column clicked
/// @param y row clicked
/// @param tolerance_percent how far, in percent, a pixel of the region may stray from the clicked
/// one
Bitmap region_at(const Raster& raster, int x, int y, int tolerance_percent);

/// The mask with ink and paper swapped.
/// @param mask the mask
Bitmap inverted(const Bitmap& mask);

/// The mask without ink specks smaller than `min_area` pixels and with paper holes smaller
/// than `min_area` filled.
/// @param mask the mask
/// @param min_area smallest area kept, in pixels
Bitmap despeckled(const Bitmap& mask, std::size_t min_area);

/// The mask with ragged edges evened: a pixel is ink when most of its 3×3 neighbourhood is.
/// @param mask the mask
Bitmap majority_smoothed(const Bitmap& mask);

/// The mask with every hole filled: paper that does not reach the border becomes ink.
/// @param mask the mask
Bitmap holes_filled(const Bitmap& mask);

/// Average colour of the inked pixels of a mask, or nothing when the mask has no ink.
/// @param raster the picture
/// @param mask which pixels count, same size as the picture
std::optional<Rgba> mean_colour(const Raster& raster, const Bitmap& mask);

/// The picture with each channel replaced by the median of its neighbourhood, which removes
/// noise and keeps edges.
/// @param raster the picture
/// @param radius neighbourhood half-size in pixels; 0 returns the picture unchanged
Raster median_filtered(const Raster& raster, int radius);

/// The picture shrunk, by averaging, so that its longer side is at most `max_side` pixels.
/// @param raster the picture
/// @param max_side longest side kept; a smaller picture is returned unchanged
Raster downscaled(const Raster& raster, int max_side);

/// The part of the picture inside a rectangle, clipped to the picture.
/// @param raster the picture
/// @param area the rectangle kept
Raster cropped(const Raster& raster, PixelRect area);

/// The picture with every pixel outside an outline made transparent, so tracing sees only
/// what the outline holds (transparent pixels are backdrop to every tracing mode).
/// @param raster the picture
/// @param outline a closed outline in pixel coordinates (0,0 is the top-left corner of the
///                first pixel), even-odd rule; fewer than three points clear everything
Raster cleared_outside(const Raster& raster, std::span<const Point> outline);

/// Brightness and contrast changes, each from -100 to 100; 0 changes nothing.
struct ToneAdjustment {
    int brightness = 0;
    int contrast = 0;
};

/// The picture with brightness and contrast changed; alpha is kept.
/// @param raster the picture
/// @param adjustment the change
Raster adjusted(const Raster& raster, ToneAdjustment adjustment);

/// The picture in shades of grey; alpha is kept.
/// @param raster the picture
Raster greyscale(const Raster& raster);

/// The picture in black and white only, split at a luminance; alpha is kept.
/// @param raster the picture
/// @param threshold luminance limit, 0 to 255
Raster black_and_white(const Raster& raster, int threshold);

/// The picture with its colours inverted; alpha is kept.
/// @param raster the picture
Raster negative(const Raster& raster);

/// The picture with the masked pixels made transparent.
/// @param raster the picture
/// @param mask pixels erased, same size as the picture
Raster erased(const Raster& raster, const Bitmap& mask);

} // namespace borba::draw::domain
