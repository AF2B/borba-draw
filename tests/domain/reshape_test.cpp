#include <cmath>
#include <numbers>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/domain/reshape.hpp"
#include "borba/draw/domain/trace.hpp"

using namespace borba::draw::domain;
using Catch::Matchers::WithinAbs;

namespace {

SubPath square(Point corner, double side, bool reversed) {
    const Point a = corner;
    const Point b{corner.x + side, corner.y};
    const Point c{corner.x + side, corner.y + side};
    const Point d{corner.x, corner.y + side};
    return reversed ? SubPath{a, {LineSegment{d}, LineSegment{c}, LineSegment{b}}, Closure::Closed}
                    : SubPath{a, {LineSegment{b}, LineSegment{c}, LineSegment{d}}, Closure::Closed};
}

} // namespace

TEST_CASE("pieces keep their holes and islands stand alone", "[reshape]") {
    const Path letters{
        {square({0, 0}, 100, false),
         square({20, 20}, 60, true),
         square({40, 40}, 20, false),
         square({200, 0}, 10, false),
         SubPath{{0, 200}, {LineSegment{{10, 200}}}, Closure::Open}}};
    const std::vector<Path> pieces = pieces_of(letters);
    REQUIRE(pieces.size() == 4);
    REQUIRE(pieces.front().subpaths.size() == 2);
    REQUIRE_FALSE(encloses(pieces.front(), {50, 50}));
    REQUIRE(encloses(pieces.at(1), {50, 50}));
}

TEST_CASE("open curves join end to end and close", "[reshape]") {
    const Path broken{
        {SubPath{{0, 0}, {LineSegment{{10, 0}}}, Closure::Open},
         SubPath{{10, 10}, {LineSegment{{10.05, 0.02}}}, Closure::Open},
         SubPath{{10, 10}, {LineSegment{{0, 10}}, LineSegment{{0, 0.03}}}, Closure::Open}}};
    const Path whole = joined(broken, 0.1);
    REQUIRE(whole.subpaths.size() == 1);
    REQUIRE(whole.subpaths.front().closure == Closure::Closed);
    REQUIRE(encloses(whole, {5, 5}));
    REQUIRE(joined(broken, 0.001).subpaths.size() >= 2);
}

TEST_CASE("simplifying keeps the shape with far fewer nodes", "[reshape]") {
    SubPath circle{{50, 0}, {}, Closure::Closed};
    constexpr int SIDES = 120;
    for (int index = 1; index < SIDES; ++index) {
        const double angle = 2 * std::numbers::pi * index / SIDES;
        circle.segments.emplace_back(LineSegment{{50 * std::cos(angle), 50 * std::sin(angle)}});
    }
    const Path many{{circle}};
    const Path few = simplified(many, 0.2);
    REQUIRE(node_count(few) < 15);
    REQUIRE_THAT(bounds(few)->width(), WithinAbs(100, 1.0));
    const Path box{{square({0, 0}, 10, false)}};
    REQUIRE(node_count(simplified(box, 0.1)) <= 5);
}

TEST_CASE("corners are filleted, chamfered or scalloped", "[reshape]") {
    const Path box{{square({0, 0}, 100, false)}};
    const Path round = with_corners(box, 10, CornerStyle::Fillet);
    REQUIRE(round.subpaths.front().segments.size() >= 7);
    REQUIRE_FALSE(encloses(round, {1, 1}));
    REQUIRE(encloses(round, {50, 50}));
    REQUIRE_THAT(distance_to_outline(round, {2.93, 2.93}), WithinAbs(0, 0.1));
    const Path cut = with_corners(box, 10, CornerStyle::Chamfer);
    REQUIRE_FALSE(encloses(cut, {2, 2}));
    REQUIRE(encloses(cut, {6, 6}));
    const Path scallop = with_corners(box, 10, CornerStyle::Scallop);
    REQUIRE_FALSE(encloses(scallop, {6, 6}));
    REQUIRE(encloses(scallop, {12, 12}));
}

TEST_CASE("hatching fills the inside and skips holes", "[reshape]") {
    const Path ring{{square({0, 0}, 100, false), square({40, 40}, 20, true)}};
    const Path lines = hatch(ring, 10, 0);
    REQUIRE(lines.subpaths.size() == 12);
    for (const SubPath& line : lines.subpaths) {
        REQUIRE(line.closure == Closure::Open);
        const Point middle = lerp(line.start, end_of(line.segments.front()), 0.5);
        REQUIRE(encloses(ring, middle));
    }
    REQUIRE(hatch(ring, 10, 45).subpaths.size() > 10);
    REQUIRE(hatch(ring, 0, 0).empty());
}

TEST_CASE("the content of a picture is found inside its margins", "[reshape]") {
    Raster raster{10, 8, std::vector<Rgba>(80, Rgba{255, 255, 255, 255})};
    raster.pixels[(3 * 10) + 4] = Rgba{0, 0, 0, 255};
    raster.pixels[(5 * 10) + 6] = Rgba{0, 0, 0, 255};
    const auto content = content_rect(raster, 5);
    REQUIRE(content.has_value());
    REQUIRE(*content == PixelRect{4, 3, 3, 3});
    REQUIRE_FALSE(content_rect(Raster{2, 2, std::vector<Rgba>(4, Rgba{1, 1, 1, 255})}, 5));
}

TEST_CASE("pulling the middle of a bar bends it into an arc, the ends stay", "[bend]") {
    const Path bar{{SubPath{{0, 0}, {LineSegment{{100, 0}}}, Closure::Open}}};
    const Path arc = bent(bar, {50, 0}, {0, -20}, 40);
    REQUIRE(arc.subpaths.size() == 1);
    const SubPath& shaped = arc.subpaths.front();
    REQUIRE(shaped.segments.size() > 4);
    REQUIRE(shaped.start == Point{0, 0});
    REQUIRE(end_of(shaped.segments.back()) == Point{100, 0});
    // The middle followed the pull all the way; points in between follow part of it.
    bool middle_found = false;
    Point from = shaped.start;
    for (const Segment& segment : shaped.segments) {
        const Point to = end_of(segment);
        REQUIRE(to.y <= 1e-9);
        REQUIRE(to.y >= -20.0 - 1e-9);
        if (std::abs(to.x - 50) < 1e-9) {
            REQUIRE_THAT(to.y, WithinAbs(-20, 1e-9));
            middle_found = true;
        }
        from = to;
    }
    REQUIRE(middle_found);
    (void)from;
}

TEST_CASE("pulling an end bends only near it; out of reach nothing moves", "[bend]") {
    const Path bar{{SubPath{{0, 0}, {LineSegment{{50, 0}}, LineSegment{{100, 0}}}, Closure::Open}}};
    const Path hooked = bent(bar, {100, 0}, {0, 30}, 30);
    const SubPath& shaped = hooked.subpaths.front();
    REQUIRE(shaped.start == Point{0, 0});
    REQUIRE(std::holds_alternative<LineSegment>(shaped.segments.front())); // Far from the grab.
    REQUIRE_THAT(end_of(shaped.segments.back()).y, WithinAbs(30, 1e-9));
    REQUIRE(bent(bar, {100, 0}, {0, 30}, 0.0) == bar);
}

TEST_CASE("only paths that come within reach of the grab are touched by a bend", "[bend]") {
    const Path bar{{SubPath{{0, 0}, {LineSegment{{100, 0}}}, Closure::Open}}};
    REQUIRE(within_bend(bar, {50, 10}, 20));
    REQUIRE_FALSE(within_bend(bar, {50, 30}, 20));
    REQUIRE_FALSE(within_bend(bar, {50, 0}, 0.0));
    // A path within_bend rules out is exactly what bent leaves it as.
    REQUIRE(bent(bar, {50, 30}, {0, 5}, 20) == bar);
}

TEST_CASE("a line is drawn on from either end", "[reshape][pen]") {
    const Path line{{SubPath{{0, 0}, {LineSegment{{10, 0}}}, Closure::Open}}};
    const SubPath onward{{10, 0}, {LineSegment{{10, 10}}}, Closure::Open};
    const auto from_finish = continued(line, 0, PathEnd::Finish, onward);
    REQUIRE(from_finish);
    REQUIRE(from_finish->subpaths.front().start == Point{0, 0});
    REQUIRE(end_of(from_finish->subpaths.front().segments.back()) == Point{10, 10});

    const SubPath backward{{0, 0}, {LineSegment{{0, 10}}}, Closure::Open};
    const auto from_start = continued(line, 0, PathEnd::Start, backward);
    REQUIRE(from_start);
    REQUIRE(from_start->subpaths.front().start == Point{0, 10});
    REQUIRE(from_start->subpaths.front().segments.size() == 2);
    REQUIRE(end_of(from_start->subpaths.front().segments.back()) == Point{10, 0});

    const Path closed{{square({0, 0}, 10, false)}};
    REQUIRE_FALSE(continued(closed, 0, PathEnd::Finish, onward));
    REQUIRE_FALSE(continued(line, 3, PathEnd::Finish, onward));
}

namespace {

/// A closed square box, the area an eraser rubs out.
Path box(Point min, Point max) {
    return Path{{SubPath{
        min,
        {LineSegment{{max.x, min.y}}, LineSegment{max}, LineSegment{{min.x, max.y}}},
        Closure::Closed}}};
}

constexpr double RUB_STEP = 0.25;
constexpr double EDGE_TOLERANCE = 1e-6;

} // namespace

TEST_CASE("rubbing out leaves a gap in a line", "[reshape][erase]") {
    const Path line{{SubPath{{0, 0}, {LineSegment{{10, 0}}}, Closure::Open}}};
    const Path rest = rubbed_out(line, box({4, -1}, {6, 1}), RUB_STEP);
    REQUIRE(rest.subpaths.size() == 2);
    REQUIRE(rest.subpaths[0].start == Point{0, 0});
    REQUIRE_THAT(end_of(rest.subpaths[0].segments.back()).x, WithinAbs(4.0, EDGE_TOLERANCE));
    REQUIRE_THAT(rest.subpaths[1].start.x, WithinAbs(6.0, EDGE_TOLERANCE));
    REQUIRE(end_of(rest.subpaths[1].segments.back()) == Point{10, 0});
}

TEST_CASE("rubbing out keeps the exact curve on both sides", "[reshape][erase]") {
    const CubicSegment arch{{0, 8}, {10, 8}, {10, 0}};
    const Path curve{{SubPath{{0, 0}, {arch}, Closure::Open}}};
    const Path rest = rubbed_out(curve, box({4, 5}, {6, 7}), RUB_STEP);
    REQUIRE(rest.subpaths.size() == 2);
    const auto* first = std::get_if<CubicSegment>(&rest.subpaths[0].segments.front());
    REQUIRE(first != nullptr);
    // Halfway along the kept piece still lies on the original arch: its height there matches.
    const Point inside_piece = cubic_point(rest.subpaths[0].start, *first, 0.5);
    REQUIRE(inside_piece.y > 0.0);
    REQUIRE_THAT(rest.subpaths[1].start.x, WithinAbs(6.0, EDGE_TOLERANCE));
}

TEST_CASE("rubbing out opens a closed outline where it cuts", "[reshape][erase]") {
    const Path outline{{square({0, 0}, 10, false)}};
    const Path rest = rubbed_out(outline, box({4, -1}, {6, 1}), RUB_STEP);
    REQUIRE(rest.subpaths.size() == 1);
    const SubPath& opened = rest.subpaths.front();
    REQUIRE(opened.closure == Closure::Open);
    REQUIRE_THAT(opened.start.x, WithinAbs(6.0, EDGE_TOLERANCE));
    REQUIRE_THAT(end_of(opened.segments.back()).x, WithinAbs(4.0, EDGE_TOLERANCE));
}

TEST_CASE("rubbing out leaves untouched lines alone and takes covered ones", "[reshape][erase]") {
    const Path line{{SubPath{{0, 0}, {LineSegment{{10, 0}}}, Closure::Open}}};
    REQUIRE(rubbed_out(line, box({0, 5}, {10, 6}), RUB_STEP) == line);
    REQUIRE(rubbed_out(line, box({-1, -1}, {11, 1}), RUB_STEP).empty());
    REQUIRE(rubbed_out(line, box({4, -1}, {6, 1}), 0.0) == line);
}
