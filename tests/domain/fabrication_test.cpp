#include <cmath>
#include <numbers>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/domain/fabrication.hpp"
#include "borba/draw/domain/parts.hpp"
#include "borba/draw/domain/trace.hpp"
#include "borba/draw/domain/warp.hpp"

using namespace borba::draw::domain;
using Catch::Matchers::WithinAbs;

namespace {

constexpr double TOLERANCE = 1e-6;
constexpr double KAPPA = 0.5522847498307936;

SubPath box(Point corner, Size size, bool reversed) {
    const Point a = corner;
    const Point b{corner.x + size.width, corner.y};
    const Point c{corner.x + size.width, corner.y + size.height};
    const Point d{corner.x, corner.y + size.height};
    return reversed ? SubPath{a, {LineSegment{d}, LineSegment{c}, LineSegment{b}}, Closure::Closed}
                    : SubPath{a, {LineSegment{b}, LineSegment{c}, LineSegment{d}}, Closure::Closed};
}

/// A plate 100 × 50 with a 20 × 10 window cut out of it.
Path plate_with_window() {
    return Path{{box({0, 0}, {100, 50}, false), box({40, 20}, {20, 10}, true)}};
}

/// A quarter circle of radius 10 from (10, 0) to (0, 10), as one cubic.
CubicSegment quarter() {
    return {{10, 10 * KAPPA}, {10 * KAPPA, 10}, {0, 10}};
}

} // namespace

TEST_CASE("production figures add every outline and subtract holes", "[fabrication]") {
    const std::array outlines{plate_with_window()};
    const ProductionFigures figures = production_figures(outlines);
    REQUIRE_THAT(figures.cut_length, WithinAbs(300 + 60, TOLERANCE));
    REQUIRE_THAT(figures.area, WithinAbs(5000 - 200, TOLERANCE));
    REQUIRE(figures.pierces == 2);
    const CostEstimate cost = estimate(figures, {MaterialKind::CarbonSteel, 2.0, 10.0, 5.0});
    // 4800 mm² × 2 mm = 9.6 cm³ of steel at 7.85 g/cm³.
    REQUIRE_THAT(cost.weight_kg, WithinAbs(0.07536, 1e-9));
    REQUIRE_THAT(cost.cutting_cost, WithinAbs(1.8, 1e-9));
    REQUIRE_THAT(cost.total, WithinAbs(cost.material_cost + cost.cutting_cost, TOLERANCE));
}

TEST_CASE("circular cubics are recognised as arcs", "[fabrication]") {
    const auto arc = circle_of({10, 0}, quarter(), 0.05);
    REQUIRE(arc.has_value());
    REQUIRE_THAT(arc->radius, WithinAbs(10, 0.01));
    REQUIRE_THAT(arc->center.x, WithinAbs(0, 0.01));
    REQUIRE_FALSE(circle_of({0, 0}, {{0, 10}, {30, 10}, {30, 0}}, 0.05).has_value());
}

TEST_CASE("G-code cuts holes first, from lead-ins, with arcs", "[fabrication]") {
    Path plate = plate_with_window();
    plate.subpaths.push_back(SubPath{{80, 10}, {quarter()}, Closure::Open});
    const std::array outlines{plate};
    const GcodeOptions options{1500.0, 0.5, 3.0, "M3", "M5", 0.05};
    const std::string program = gcode(outlines, {{0, 0}, {100, 50}}, options);
    REQUIRE(program.starts_with("(BorbaDraw"));
    REQUIRE(program.find("G21") != std::string::npos);
    REQUIRE(program.find("G4 P0.500") != std::string::npos);
    REQUIRE((program.find("G3") != std::string::npos || program.find("G2") != std::string::npos));
    // The window (x 40..60) is cut before the plate's outline starts at the origin corner.
    const auto window = program.find("X40.000 Y30.000");
    const auto plate_corner = program.find("X0.000 Y50.000 F");
    REQUIRE(window != std::string::npos);
    REQUIRE(plate_corner != std::string::npos);
    REQUIRE(window < plate_corner);
    REQUIRE(program.ends_with("M30\n"));
}

TEST_CASE("nesting lays parts in shelves and reports what does not fit", "[fabrication]") {
    const std::array boxes{Size{40, 30}, Size{40, 30}, Size{90, 20}, Size{500, 500}};
    const NestResult result = nest(boxes, {100, 100}, 5.0, true);
    REQUIRE(result.placed.size() == 3);
    REQUIRE(result.left_out == std::vector<std::size_t>{3});
    for (const NestPlacement& placement : result.placed) {
        REQUIRE(placement.corner.x >= 5.0);
        REQUIRE(placement.corner.y >= 5.0);
    }
    REQUIRE(result.usage > 0.3);
    const std::array tall{Size{10, 60}};
    REQUIRE(nest(tall, {100, 40}, 0.0, true).placed.front().turned);
    REQUIRE(nest(tall, {100, 40}, 0.0, false).placed.empty());
}

TEST_CASE("bridges cross each hole from top to bottom", "[fabrication]") {
    const std::vector<Rect> bars = bridge_bars(plate_with_window(), 4.0);
    REQUIRE(bars.size() == 1);
    REQUIRE_THAT(bars.front().center().x, WithinAbs(50, TOLERANCE));
    REQUIRE(bars.front().min.y < 0.0);
    REQUIRE(bars.front().max.y > 50.0);
    REQUIRE(bridge_bars(Path{{box({0, 0}, {10, 10}, false)}}, 4.0).empty());
}

TEST_CASE("clean-up turns flat curves into lines and merges straight runs", "[fabrication]") {
    const Path messy{{SubPath{
        {0, 0},
        {LineSegment{{10, 0.01}},
         LineSegment{{20, 0}},
         CubicSegment{{25, 0}, {35, 0.02}, {40, 0}},
         LineSegment{{40.001, 0}},
         LineSegment{{40, 10}}},
        Closure::Open}}};
    const Path clean = cleaned_for_cutting(messy, 0.05);
    REQUIRE(clean.subpaths.front().segments.size() == 2);
    REQUIRE(end_of(clean.subpaths.front().segments.front()) == Point{40, 0});
}

TEST_CASE("parts are generated with their features", "[parts]") {
    PartSettings star = default_part(PartKind::Star);
    star.hole = 20.0;
    const Part star_part = generate_part(star);
    REQUIRE(star_part.path.subpaths.size() == 2);
    REQUIRE(star_part.path.subpaths.front().segments.size() == 9);
    REQUIRE_FALSE(encloses(star_part.path, {0, 0}));
    REQUIRE_THAT(bounds(star_part.path)->min.y, WithinAbs(-100, TOLERANCE));

    const Part gear = generate_part(default_part(PartKind::Gear));
    REQUIRE(node_count(Path{{gear.path.subpaths.front()}}) == 24 * 4);
    REQUIRE(gear.path.subpaths.size() == 2);

    const PartSettings grille_settings = default_part(PartKind::Grille);
    const Part grille = generate_part(grille_settings);
    REQUIRE(grille.path.subpaths.size() == static_cast<std::size_t>(grille_settings.count) + 2);

    const Part spiral = generate_part(default_part(PartKind::Spiral));
    REQUIRE(spiral.paint == PartPaint::Stroked);
    REQUIRE(spiral.path.subpaths.front().closure == Closure::Open);
    for (const PartKind kind : PART_KINDS) {
        REQUIRE_FALSE(generate_part(default_part(kind)).path.empty());
    }
}

TEST_CASE("two points with a known distance set the real scale", "[warp]") {
    const auto scale = calibration({10, 10}, {20, 10}, 50.0);
    REQUIRE(scale.has_value());
    REQUIRE(scale->apply(Point{10, 10}) == Point{10, 10});
    REQUIRE_THAT(scale->apply(Point{20, 10}).x, WithinAbs(60, TOLERANCE));
    REQUIRE_FALSE(calibration({1, 1}, {1, 1}, 10.0).has_value());
}

TEST_CASE("perspective maps corners onto corners and straightens pictures", "[warp]") {
    const Quad skewed{Point{10, 5}, Point{90, 15}, Point{80, 95}, Point{5, 80}};
    const Quad square{Point{0, 0}, Point{100, 0}, Point{100, 100}, Point{0, 100}};
    const auto map = homography(skewed, square);
    REQUIRE(map.has_value());
    for (std::size_t corner = 0; corner < 4; ++corner) {
        REQUIRE_THAT(map->apply(skewed[corner]).x, WithinAbs(square[corner].x, 1e-6));
        REQUIRE_THAT(map->apply(skewed[corner]).y, WithinAbs(square[corner].y, 1e-6));
    }
    const Raster red{4, 4, std::vector<Rgba>(16, Rgba{200, 0, 0, 255})};
    const Raster flat =
        straightened(red, {Point{0, 0}, Point{4, 0}, Point{4, 4}, Point{0, 4}}, 8, 6);
    REQUIRE(flat.width == 8);
    REQUIRE(flat.height == 6);
    REQUIRE(flat.at(4, 3).red == 200);
}

TEST_CASE("an untouched envelope keeps the outline and a moved one bends it", "[warp]") {
    const Path square{{box({0, 0}, {100, 100}, false)}};
    const Rect frame{{0, 0}, {100, 100}};
    const Path same = enveloped(square, frame, Envelope::of(frame));
    REQUIRE_THAT(bounds(same)->max.x, WithinAbs(100, 1e-6));
    Envelope pulled = Envelope::of(frame);
    pulled.middles[0] = {50, -40};
    const Path arched = enveloped(square, frame, pulled);
    REQUIRE(bounds(arched)->min.y < -15.0);
    REQUIRE_THAT(bounds(arched)->max.y, WithinAbs(100, 1e-6));
}

TEST_CASE("blends step evenly between two shapes", "[warp]") {
    const Path small{{box({0, 0}, {10, 10}, false)}};
    const Path large{{box({100, 0}, {50, 50}, false)}};
    const std::vector<Path> steps = blended(small, large, 3);
    REQUIRE(steps.size() == 3);
    const auto middle = bounds(steps[1]);
    REQUIRE_THAT(middle->width(), WithinAbs(30, 0.5));
    REQUIRE_THAT(middle->min.x, WithinAbs(50, 0.5));
}

TEST_CASE("life-size tiles cover the area with overlap", "[fabrication]") {
    const std::vector<Rect> sheets = tiles({{0, 0}, {500, 300}}, {190, 280}, 10);
    REQUIRE(sheets.size() == 3 * 2);
    REQUIRE_THAT(sheets.at(1).min.x, WithinAbs(180, 1e-9));
    REQUIRE(sheets.back().max.x >= 500);
    REQUIRE(sheets.back().max.y >= 300);
    REQUIRE(tiles({{0, 0}, {10, 10}}, {190, 280}, 10).size() == 1);
    REQUIRE(tiles({{0, 0}, {10, 10}}, {10, 10}, 20).empty());
}
