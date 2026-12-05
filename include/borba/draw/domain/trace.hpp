#pragma once

#include <cstdint>
#include <vector>

#include "borba/draw/domain/path.hpp"

namespace borba::draw::domain {

/// A two-tone picture: each pixel is ink or paper, rows top to bottom.
struct Bitmap {
    int width = 0;
    int height = 0;
    std::vector<std::uint8_t> ink; ///< One entry per pixel: non-zero is ink.

    /// @param x column
    /// @param y row
    [[nodiscard]] bool inked(int x, int y) const;
};

/// Outlines the inked areas of a bitmap (holes run the other way, so the non-zero rule keeps
/// them empty), simplified within `tolerance_px` and scaled to `pixel_size` millimetres.
/// @param bitmap the picture traced
/// @param pixel_size width of one pixel, in millimetres
/// @param tolerance_px how far, in pixels, the outline may stray from the pixel edges
Path trace(const Bitmap& bitmap, double pixel_size, double tolerance_px);

} // namespace borba::draw::domain
