#pragma once

#include <array>
#include <cstdint>

#include "borba/draw/domain/path.hpp"

/// Parametric parts of ironwork and metal art, drawn in millimetres around the origin.
namespace borba::draw::domain {

/// The kinds of part the generator draws.
enum class PartKind : std::uint8_t {
    Star,       ///< A star with straight sides, with an optional centre hole.
    Gear,       ///< A spur gear with trapezoid teeth and a bore.
    Spiral,     ///< A flat spiral of bar, as a line to stroke.
    Grille,     ///< A frame with vertical bars, as one filled shape.
    SpearPoint, ///< A railing spear tip.
    Scroll,     ///< An S-shaped scroll of two volutes, as a line to stroke.
};

/// Every part kind, in the order offered.
inline constexpr std::array PART_KINDS{
    PartKind::Star,
    PartKind::Gear,
    PartKind::Spiral,
    PartKind::Grille,
    PartKind::SpearPoint,
    PartKind::Scroll,
};

/// The dimensions of a part; each kind reads the fields it needs.
struct PartSettings {
    PartKind kind = PartKind::Star;
    int count = 0;       ///< Star points, gear teeth or grille bars.
    double width = 0.0;  ///< Outer diameter (star, gear, spiral) or overall width.
    double height = 0.0; ///< Overall height (grille, spear point, scroll).
    double ratio = 0.0;  ///< Inner radius over outer (star) or tooth depth over radius (gear).
    double hole = 0.0;   ///< Centre hole diameter (star, gear); 0 for none.
    double bar = 0.0;    ///< Bar width (grille, spiral, scroll) or frame width.
    double turns = 0.0;  ///< Turns of a spiral or of each scroll volute.
};

/// Sensible starting dimensions for a kind of part.
/// @param kind the part
PartSettings default_part(PartKind kind);

/// How a generated part is painted.
enum class PartPaint : std::uint8_t {
    Filled,  ///< A filled outline, ready to cut.
    Stroked, ///< A line drawn `bar` wide (spirals and scrolls bent from bar stock).
};

/// A generated part.
struct Part {
    Path path;
    PartPaint paint = PartPaint::Filled;
    double stroke_width = 0.0;
};

/// Draws a part centred on the origin.
/// @param settings the kind and its dimensions
Part generate_part(const PartSettings& settings);

} // namespace borba::draw::domain
