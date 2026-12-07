#pragma once

#include <QImage>
#include <cstdlib>

namespace borba::draw::testing {

/// How far apart two paintings of the same thing may round: where a picture is painted in
/// strips, lines are clipped at each strip's edge, which moves their antialiasing a few levels.
inline constexpr int ANTIALIAS_ROUNDING = 8;

/// Same size and, pixel by pixel, every channel within rounding of the other picture's.
/// @param first one picture
/// @param second the other
inline bool alike(const QImage& first, const QImage& second) {
    if (first.size() != second.size()) {
        return false;
    }
    for (int y = 0; y < first.height(); ++y) {
        for (int x = 0; x < first.width(); ++x) {
            const QRgb one = first.pixel(x, y);
            const QRgb other = second.pixel(x, y);
            if (std::abs(qRed(one) - qRed(other)) > ANTIALIAS_ROUNDING ||
                std::abs(qGreen(one) - qGreen(other)) > ANTIALIAS_ROUNDING ||
                std::abs(qBlue(one) - qBlue(other)) > ANTIALIAS_ROUNDING ||
                std::abs(qAlpha(one) - qAlpha(other)) > ANTIALIAS_ROUNDING) {
                return false;
            }
        }
    }
    return true;
}

} // namespace borba::draw::testing
