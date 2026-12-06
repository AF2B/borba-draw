#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "borba/draw/domain/path.hpp"

/// Making parts from the drawing: what a cut costs, the machine program that cuts it, how
/// parts share a sheet, the bridges that hold islands and the clean-up a cutting table likes.
/// Lengths are millimetres on the page (y down) unless a name says otherwise.
namespace borba::draw::domain {

// --- Production sheet --------------------------------------------------------------------

/// What a part is cut from.
enum class MaterialKind : std::uint8_t {
    CarbonSteel,
    StainlessSteel,
    Aluminium,
    Brass,
    Copper,
    Mdf,
    Acrylic,
};

/// Every material, in the order offered.
inline constexpr std::array MATERIALS{
    MaterialKind::CarbonSteel,
    MaterialKind::StainlessSteel,
    MaterialKind::Aluminium,
    MaterialKind::Brass,
    MaterialKind::Copper,
    MaterialKind::Mdf,
    MaterialKind::Acrylic,
};

/// Density of a material, in grams per cubic centimetre (typical handbook values).
/// @param material the material
double density_of(MaterialKind material);

/// The measurements of a set of outlines that production cares about.
struct ProductionFigures {
    double cut_length = 0.0;    ///< Length of every outline, holes included.
    double area = 0.0;          ///< Filled area (non-zero rule), in square millimetres.
    std::size_t pierces = 0;    ///< Outlines started: each one pierces the material once.
    std::optional<Rect> bounds; ///< Box around everything.
};

/// Cut length, area, pierces and size of filled outlines.
/// @param outlines the parts, in page millimetres
ProductionFigures production_figures(std::span<const Path> outlines);

/// What a cut part costs to make.
struct CostInputs {
    MaterialKind material = MaterialKind::CarbonSteel;
    double thickness = 0.0;       ///< Sheet thickness, in millimetres.
    double price_per_kg = 0.0;    ///< Price of the material.
    double price_per_metre = 0.0; ///< Price of one metre of cut.
};

/// Weight and cost of a part.
struct CostEstimate {
    double weight_kg = 0.0;
    double material_cost = 0.0;
    double cutting_cost = 0.0;
    double total = 0.0;
};

/// Weight from area, thickness and density; cost from weight and cut length.
/// @param figures the part's measurements
/// @param inputs material, thickness and prices
CostEstimate estimate(const ProductionFigures& figures, const CostInputs& inputs);

// --- G-code ------------------------------------------------------------------------------

/// How the cutting machine is driven.
struct GcodeOptions {
    double feed = 0.0;          ///< Cutting speed, in millimetres per minute.
    double pierce_delay = 0.0;  ///< Seconds the tool waits after starting, before moving.
    double lead_in = 0.0;       ///< Length of the run-in from the scrap side; 0 for none.
    std::string tool_on;        ///< Line that starts the tool (M3 for most plasma tables).
    std::string tool_off;       ///< Line that stops it (M5).
    double arc_tolerance = 0.0; ///< Curves within this of a circle become G2/G3 arcs.
};

/// A G-code program (millimetres, absolute) that cuts every outline: holes before the outline
/// around them, nearest outline next, each started from a lead-in on its scrap side. The
/// machine origin is the bottom-left corner of `area`, y pointing up.
/// @param outlines the parts, in page millimetres
/// @param area the sheet or box whose bottom-left corner is the machine origin
/// @param options speeds, lead-ins and tool commands
std::string gcode(std::span<const Path> outlines, const Rect& area, const GcodeOptions& options);

/// A circular arc a cubic segment follows.
struct CircularArc {
    Point center;
    double radius = 0.0;
};

/// The circle a cubic segment follows within `tolerance`, or nothing when it is not circular.
/// @param start where the segment starts
/// @param segment the cubic
/// @param tolerance largest distance from the circle allowed
std::optional<CircularArc> circle_of(Point start, const CubicSegment& segment, double tolerance);

// --- Nesting -----------------------------------------------------------------------------

/// Where one part goes on the sheet.
struct NestPlacement {
    std::size_t item = 0; ///< Index of the part in the input.
    Point corner;         ///< Top-left corner of its box on the sheet, from the sheet's corner.
    bool turned = false;  ///< Turned a quarter turn to fit.
};

/// How parts were laid on a sheet.
struct NestResult {
    std::vector<NestPlacement> placed;
    std::vector<std::size_t> left_out; ///< Parts that did not fit.
    double usage = 0.0;                ///< Share of the sheet the parts' boxes cover, 0 to 1.
};

/// Lays parts on a sheet in shelves, tallest first (first fit decreasing), `gap` apart.
/// @param boxes the size of each part's box
/// @param sheet the sheet size
/// @param gap space kept between parts and from the edges
/// @param may_turn whether parts may be turned a quarter turn
NestResult nest(std::span<const Size> boxes, Size sheet, double gap, bool may_turn);

// --- Life-size printing ---------------------------------------------------------------

/// The pieces of paper a large drawing is printed on at its real size: rectangles of
/// `printable` size, overlapping by `overlap`, row by row from the top-left, covering `area`.
/// @param area what is printed, in page millimetres
/// @param printable the printable part of one sheet of paper
/// @param overlap how much neighbouring sheets share, for gluing
std::vector<Rect> tiles(const Rect& area, Size printable, double overlap);

// --- Bridges and clean-up ----------------------------------------------------------------

/// Bars that keep the islands of a stencil attached: one vertical bar of `width` across each
/// hole of the outline, running over the whole outline, so the island inside the hole stays
/// joined to the sheet above and below it.
/// @param outline a filled outline with holes
/// @param width bar width
std::vector<Rect> bridge_bars(const Path& outline, double width);

/// The outline simplified for a cutting table: nearly straight curves become lines, runs of
/// nearly collinear lines become one line and segments shorter than `tolerance` go away.
/// @param path the outline
/// @param tolerance how far the result may stray from the original
Path cleaned_for_cutting(const Path& path, double tolerance);

} // namespace borba::draw::domain
