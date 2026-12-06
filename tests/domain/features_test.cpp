#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/domain/arrange.hpp"
#include "borba/draw/domain/document.hpp"
#include "borba/draw/domain/excerpt.hpp"
#include "borba/draw/domain/trace.hpp"
#include "borba/draw/domain/usage.hpp"

#include "support/shapes.hpp"

using namespace borba::draw::domain;
using borba::draw::testing::rectangle;
using Catch::Matchers::WithinAbs;

namespace {

constexpr double TOLERANCE = 1e-6;

Path cubic_path() {
    return Path{{SubPath{{0, 0}, {CubicSegment{{0, 10}, {10, 10}, {10, 0}}}, Closure::Open}}};
}

Path three_node_curve() {
    return Path{{SubPath{
        {0, 0},
        {CubicSegment{{0, 5}, {5, 10}, {10, 10}}, CubicSegment{{15, 10}, {20, 5}, {20, 0}}},
        Closure::Open}}};
}

} // namespace

TEST_CASE("a node inserted into a cubic keeps the curve's shape", "[nodes]") {
    const auto location = nearest_location(cubic_path(), {5, 7.5});
    REQUIRE(location.has_value());
    REQUIRE_THAT(location->t, WithinAbs(0.5, 1e-3));
    const auto split = with_node_inserted(cubic_path(), *location);
    REQUIRE(split.has_value());
    REQUIRE(split->subpaths.front().segments.size() == 2);
    REQUIRE_THAT(node_position(*split, {0, 1})->y, WithinAbs(7.5, 1e-3));
    REQUIRE(bounds(*split) == bounds(cubic_path()));
}

TEST_CASE("segments turn into lines and back into curves", "[nodes]") {
    const auto straight = with_segment_shape(cubic_path(), {0, 1}, SegmentShape::Line);
    REQUIRE(std::holds_alternative<LineSegment>(straight->subpaths.front().segments.front()));
    const auto curved = with_segment_shape(*straight, {0, 1}, SegmentShape::Curve);
    REQUIRE(std::holds_alternative<CubicSegment>(curved->subpaths.front().segments.front()));
    REQUIRE(
        with_segment_shape(cubic_path(), {0, 0}, SegmentShape::Line).error() ==
        PathError::NodeNotFound);
}

TEST_CASE("node kinds are read from the handles and can be set", "[nodes]") {
    const Path curve = three_node_curve();
    REQUIRE(node_kind(curve, {0, 1}) == NodeKind::Symmetric);
    const Path cusp = with_handle_moved(curve, {{0, 1}, HandleSide::Outgoing}, {10, 20});
    REQUIRE(node_kind(cusp, {0, 1}) == NodeKind::Cusp);
    const Path smooth = with_node_kind(cusp, {0, 1}, NodeKind::Smooth);
    REQUIRE(node_kind(smooth, {0, 1}) != NodeKind::Cusp);
    REQUIRE(
        node_kind(with_node_kind(cusp, {0, 1}, NodeKind::Symmetric), {0, 1}) ==
        NodeKind::Symmetric);
}

TEST_CASE("dragging a handle of a symmetric node mirrors the other one", "[nodes]") {
    const Path dragged =
        with_handle_dragged(three_node_curve(), {{0, 1}, HandleSide::Outgoing}, {18, 12});
    const auto incoming = handle_position(dragged, {{0, 1}, HandleSide::Incoming});
    REQUIRE_THAT(incoming->x, WithinAbs(2, TOLERANCE));
    REQUIRE_THAT(incoming->y, WithinAbs(8, TOLERANCE));
}

TEST_CASE("grid arrays leave the original cell out", "[arrays]") {
    const auto offsets = grid_array(2, 3, {10, 20});
    REQUIRE(offsets.size() == 5);
    REQUIRE(offsets.front() == Vector{10, 0});
    REQUIRE(offsets.back() == Vector{20, 20});
}

TEST_CASE("a full-turn circular array spreads items evenly", "[arrays]") {
    const auto maps = circular_array(4, {0, 0}, Angle::from_degrees(360));
    REQUIRE(maps.size() == 3);
    const Point turned = maps.front().apply(Point{10, 0});
    REQUIRE_THAT(turned.x, WithinAbs(0, TOLERANCE));
    REQUIRE_THAT(turned.y, WithinAbs(10, TOLERANCE));
    REQUIRE(circular_array(1, {}, Angle::from_degrees(90)).empty());
}

TEST_CASE("tracing a bitmap outlines ink and keeps holes empty", "[trace]") {
    constexpr int SIDE = 5;
    Bitmap ring{SIDE, SIDE, std::vector<std::uint8_t>(SIDE * SIDE, 1)};
    ring.ink[(2 * SIDE) + 2] = 0;
    const Path outline = trace(ring, 2.0, 0.1);
    REQUIRE(outline.subpaths.size() == 2);
    REQUIRE(encloses(outline, {1, 1}));
    REQUIRE_FALSE(encloses(outline, {5, 5}));
    REQUIRE_THAT(bounds(outline)->max.x, WithinAbs(10, TOLERANCE));
}

TEST_CASE("an empty bitmap traces to nothing", "[trace]") {
    REQUIRE(trace(Bitmap{3, 3, std::vector<std::uint8_t>(9, 0)}, 1.0, 0.5).empty());
}

TEST_CASE("pages each have their own layers and share ids", "[pages]") {
    Document document = Document::create(PageSize::a4(), "L");
    Shape first = document.with_fresh_ids(rectangle({0, 0}, {1, 1}));
    REQUIRE(document.insert(first));
    REQUIRE(document.add_sheet("Back", "L2") == 1);
    REQUIRE(document.layers().front().shapes.empty());
    REQUIRE(document.insert(first).error() == DocumentError::DuplicateId);
    REQUIRE(document.remove_sheet(5).error() == DocumentError::SheetNotFound);
    REQUIRE(document.remove_sheet(1));
    REQUIRE(document.sheets().size() == 1);
    REQUIRE(document.remove_sheet(0).error() == DocumentError::LastSheet);
}

TEST_CASE("saved styles are replaced by name", "[styles]") {
    Document document = Document::create(PageSize::a4(), "L");
    document.save_style({"Title", Style{}});
    Style blue;
    blue.fill = brand::ELECTRIC_BLUE;
    document.save_style({"Title", blue});
    REQUIRE(document.styles().size() == 1);
    REQUIRE(document.styles().front().style == blue);
    REQUIRE(document.remove_style(3).error() == DocumentError::StyleNotFound);
}

TEST_CASE("an excerpt holds only the chosen shapes, moved to the page origin", "[excerpt]") {
    Document document = Document::create(PageSize::a4(), "L");
    Shape kept = document.with_fresh_ids(rectangle({50, 60}, {70, 90}));
    REQUIRE(document.insert(kept));
    REQUIRE(document.insert(document.with_fresh_ids(rectangle({0, 0}, {5, 5}))));
    const std::array ids{kept.id};
    const auto excerpt = excerpt_of_shapes(document, ids, 2.0);
    REQUIRE(excerpt.has_value());
    REQUIRE(excerpt->layers().front().shapes.size() == 1);
    REQUIRE_THAT(excerpt->page().width(), WithinAbs(24, TOLERANCE));
    REQUIRE(bounds(excerpt->layers().front().shapes.front())->min == Point{2, 2});
}

TEST_CASE("gradients need ordered stops between 0 and 1", "[paint]") {
    Gradient gradient;
    REQUIRE(valid(gradient));
    gradient.stops = {{0.6, brand::BLACK}, {0.2, brand::WHITE}};
    REQUIRE_FALSE(valid(gradient));
    gradient.stops = {{0.0, brand::BLACK}};
    REQUIRE_FALSE(valid(gradient));
    REQUIRE(representative(Paint{Gradient{}}) == brand::MIDNIGHT);
    REQUIRE_FALSE(solid_color(Paint{Gradient{}}).has_value());
}

TEST_CASE("a PowerClip is as big as its container", "[powerclip]") {
    Shape inside = rectangle({0, 0}, {100, 100});
    Shape frame = rectangle({10, 10}, {20, 20});
    Shape clip;
    clip.geometry = GroupGeometry{{frame, inside}, ClipMode::FirstChildClips, std::nullopt};
    REQUIRE(bounds(clip)->max == Point{20, 20});
    REQUIRE_FALSE(hits(clip, {50, 50}, 0.1));
}

TEST_CASE("the document palette lists each colour once, up to a limit", "[usage]") {
    Document document = Document::create(PageSize::a4(), "L");
    Shape blue = rectangle({0, 0}, {1, 1});
    REQUIRE(document.insert(document.with_fresh_ids(blue)));
    REQUIRE(document.insert(document.with_fresh_ids(blue)));
    const auto colors = colors_used(document, 10);
    REQUIRE(colors.size() == 2);
    REQUIRE(colors.front() == brand::ELECTRIC_BLUE);
    REQUIRE(colors_used(document, 1).size() == 1);
}
