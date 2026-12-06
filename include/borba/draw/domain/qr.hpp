#pragma once

#include <cstdint>
#include <expected>
#include <string_view>
#include <vector>

#include "borba/draw/domain/path.hpp"

/// QR codes (ISO/IEC 18004, byte mode), drawn as outlines ready to engrave or cut.
namespace borba::draw::domain {

/// How much of a damaged code can still be read back.
enum class QrCorrection : std::uint8_t {
    Low,      ///< About 7 %.
    Medium,   ///< About 15 %.
    Quartile, ///< About 25 %.
    High,     ///< About 30 %.
};

/// Why a text could not become a QR code.
enum class QrError : std::uint8_t {
    TooLong, ///< More than a version 40 code holds at that correction level.
};

/// The modules of a QR code, row by row, without the quiet zone.
struct QrCode {
    int version = 0;                ///< 1 to 40.
    int size = 0;                   ///< Modules per side: 17 + 4 × version.
    std::vector<std::uint8_t> dark; ///< One entry per module, row by row: non-zero is dark.

    /// Whether a module is dark; outside the code everything is light.
    /// @param x column
    /// @param y row
    [[nodiscard]] bool is_dark(int x, int y) const;
};

/// Light modules a reader needs around a code, on each side.
inline constexpr int QR_QUIET_ZONE = 4;

/// The smallest QR code holding the bytes of `text` (UTF-8) at a correction level, with the
/// mask the standard's penalty rules prefer.
/// @param text what the code says, such as a web address
/// @param correction how much damage it survives
std::expected<QrCode, QrError> qr_encode(std::string_view text, QrCorrection correction);

/// The dark modules as outlines, neighbouring modules merged into one shape, with the code's
/// top-left corner at `origin` (the quiet zone is left empty around it).
/// @param code the code
/// @param module side of one module, in millimetres
/// @param origin where the top-left module starts
Path qr_outline(const QrCode& code, double module, Point origin);

} // namespace borba::draw::domain
