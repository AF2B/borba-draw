#pragma once

#include <cstddef>
#include <cstdint>
#include <expected>
#include <string_view>

#include "borba/draw/domain/path.hpp"

namespace borba::draw::infra {

/// Why the `d` attribute of an SVG path could not be read.
struct PathDataError {
    /// What went wrong.
    enum class Kind : std::uint8_t {
        ExpectedCommand, ///< A character that starts no command.
        ExpectedNumber,  ///< A command is missing an argument.
        ExpectedMoveTo,  ///< Drawing before the first move.
    };

    Kind kind;
    std::size_t offset; ///< Byte offset in the attribute where reading stopped.
};

/// Reads SVG path data (every command of SVG 1.1, arcs and quadratics turned into cubics).
/// @param data the `d` attribute
std::expected<domain::Path, PathDataError> parse_path_data(std::string_view data);

} // namespace borba::draw::infra
