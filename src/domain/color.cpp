#include "borba/draw/domain/color.hpp"

#include <array>
#include <optional>

namespace borba::draw::domain {

namespace {

constexpr char HEX_PREFIX = '#';
constexpr std::size_t RGB_HEX_LENGTH = 7;
constexpr std::size_t RGBA_HEX_LENGTH = 9;
constexpr std::size_t DIGITS_PER_CHANNEL = 2;
/// Red, green, blue and alpha.
constexpr std::size_t CHANNEL_COUNT = 4;
constexpr unsigned HEX_BASE = 16;
constexpr unsigned DECIMAL_DIGITS = 10;
constexpr std::string_view HEX_DIGITS = "0123456789ABCDEF";

std::optional<unsigned> hex_value(char digit) {
    if (digit >= '0' && digit <= '9') {
        return static_cast<unsigned>(digit - '0');
    }
    if (digit >= 'a' && digit <= 'f') {
        return static_cast<unsigned>(digit - 'a') + DECIMAL_DIGITS;
    }
    if (digit >= 'A' && digit <= 'F') {
        return static_cast<unsigned>(digit - 'A') + DECIMAL_DIGITS;
    }
    return std::nullopt;
}

std::expected<std::uint8_t, ColorError> channel_at(std::string_view text, std::size_t offset) {
    const std::optional<unsigned> high = hex_value(text[offset]);
    const std::optional<unsigned> low = hex_value(text[offset + 1]);
    if (!high || !low) {
        return std::unexpected(ColorError::InvalidDigit);
    }
    return static_cast<std::uint8_t>((*high * HEX_BASE) + *low);
}

void append_channel(std::string& text, std::uint8_t channel) {
    text.push_back(HEX_DIGITS[channel / HEX_BASE]);
    text.push_back(HEX_DIGITS[channel % HEX_BASE]);
}

} // namespace

std::expected<Color, ColorError> Color::from_hex(std::string_view text) {
    if (text.empty() || text.front() != HEX_PREFIX) {
        return std::unexpected(ColorError::MissingHash);
    }
    if (text.size() != RGB_HEX_LENGTH && text.size() != RGBA_HEX_LENGTH) {
        return std::unexpected(ColorError::InvalidLength);
    }
    std::array<std::uint8_t, CHANNEL_COUNT> channels{0, 0, 0, CHANNEL_MAX};
    const std::size_t channel_count = (text.size() - 1) / DIGITS_PER_CHANNEL;
    for (std::size_t index = 0; index < channel_count; ++index) {
        const auto channel = channel_at(text, 1 + (index * DIGITS_PER_CHANNEL));
        if (!channel) {
            return std::unexpected(channel.error());
        }
        channels.at(index) = *channel;
    }
    const auto [red, green, blue, alpha] = channels;
    return Color::rgba(red, green, blue, alpha);
}

std::string Color::to_hex() const {
    std::string text(1, HEX_PREFIX);
    text.reserve(RGBA_HEX_LENGTH);
    append_channel(text, red_);
    append_channel(text, green_);
    append_channel(text, blue_);
    if (alpha_ != CHANNEL_MAX) {
        append_channel(text, alpha_);
    }
    return text;
}

} // namespace borba::draw::domain
