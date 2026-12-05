#pragma once

#include <array>
#include <cstdint>
#include <expected>
#include <string>
#include <string_view>

namespace borba::draw::domain {

/// Why a hexadecimal colour could not be read.
enum class ColorError : std::uint8_t {
    MissingHash,   ///< The text does not start with `#`.
    InvalidLength, ///< Neither `#RRGGBB` nor `#RRGGBBAA`.
    InvalidDigit,  ///< A character is not a hexadecimal digit.
};

/// An sRGB colour with straight (not premultiplied) alpha, 8 bits per channel.
class Color {
public:
    /// Largest value of a channel: fully on, or fully opaque.
    static constexpr std::uint8_t CHANNEL_MAX = 255;

    /// Opaque colour.
    /// @param red red channel
    /// @param green green channel
    /// @param blue blue channel
    static constexpr Color rgb(std::uint8_t red, std::uint8_t green, std::uint8_t blue) {
        return Color{red, green, blue, CHANNEL_MAX};
    }

    /// Colour with explicit alpha.
    /// @param red red channel
    /// @param green green channel
    /// @param blue blue channel
    /// @param alpha 0 is transparent, CHANNEL_MAX opaque
    static constexpr Color
    rgba(std::uint8_t red, std::uint8_t green, std::uint8_t blue, std::uint8_t alpha) {
        return Color{red, green, blue, alpha};
    }

    /// Reads `#RRGGBB` or `#RRGGBBAA`, case-insensitive.
    /// @param text the hexadecimal notation
    static std::expected<Color, ColorError> from_hex(std::string_view text);

    /// `#RRGGBB` when opaque, `#RRGGBBAA` otherwise, upper case.
    [[nodiscard]] std::string to_hex() const;

    [[nodiscard]] constexpr std::uint8_t red() const {
        return red_;
    }

    [[nodiscard]] constexpr std::uint8_t green() const {
        return green_;
    }

    [[nodiscard]] constexpr std::uint8_t blue() const {
        return blue_;
    }

    [[nodiscard]] constexpr std::uint8_t alpha() const {
        return alpha_;
    }

    /// Same colour, another alpha.
    /// @param alpha the new alpha
    [[nodiscard]] constexpr Color with_alpha(std::uint8_t alpha) const {
        return Color{red_, green_, blue_, alpha};
    }

    friend constexpr bool operator==(const Color&, const Color&) = default;

private:
    constexpr Color(std::uint8_t red, std::uint8_t green, std::uint8_t blue, std::uint8_t alpha)
        : red_(red)
        , green_(green)
        , blue_(blue)
        , alpha_(alpha) {}

    std::uint8_t red_;
    std::uint8_t green_;
    std::uint8_t blue_;
    std::uint8_t alpha_;
};

/// The BORBA brand palette (Borba Design System, `tipografia.md`): the only colours the
/// interface uses and the swatches offered for drawing.
namespace brand {

inline constexpr Color MIDNIGHT = Color::rgb(0x00, 0x05, 0x10);
inline constexpr Color POPOVER = Color::rgb(0x00, 0x08, 0x1A);
inline constexpr Color WHITE = Color::rgb(0xFF, 0xFF, 0xFF);
inline constexpr Color GREY = Color::rgb(0x88, 0x99, 0xA6);
inline constexpr Color ELECTRIC_BLUE = Color::rgb(0x00, 0x74, 0xD9);
inline constexpr Color MUTED = Color::rgb(0x33, 0x33, 0x33);
inline constexpr Color DESTRUCTIVE = Color::rgb(0xEF, 0x44, 0x44);
inline constexpr Color STATUS_OK = Color::rgb(0x22, 0xC5, 0x5E);
inline constexpr Color BLACK = Color::rgb(0x00, 0x00, 0x00);

/// Name of a brand swatch; the interface translates it.
enum class SwatchName : std::uint8_t {
    Midnight,
    Popover,
    White,
    Grey,
    ElectricBlue,
    Muted,
    Destructive,
    StatusOk,
    Black,
};

/// A named colour of the brand palette.
struct Swatch {
    SwatchName name;
    Color color;
};

/// Every brand swatch, in the order the palette shows them.
inline constexpr std::array SWATCHES{
    Swatch{SwatchName::Black, BLACK},
    Swatch{SwatchName::Midnight, MIDNIGHT},
    Swatch{SwatchName::Popover, POPOVER},
    Swatch{SwatchName::Muted, MUTED},
    Swatch{SwatchName::Grey, GREY},
    Swatch{SwatchName::White, WHITE},
    Swatch{SwatchName::ElectricBlue, ELECTRIC_BLUE},
    Swatch{SwatchName::StatusOk, STATUS_OK},
    Swatch{SwatchName::Destructive, DESTRUCTIVE},
};

} // namespace brand

} // namespace borba::draw::domain
