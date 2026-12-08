#include <cmath>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/domain/path.hpp"
#include "borba/draw/domain/shape.hpp"

using namespace borba::draw::domain;
using Catch::Matchers::WithinAbs;

namespace {

constexpr double TOLERANCE = 1e-6;

Path square(double side) {
    return Path{{SubPath{
        {0, 0},
        {LineSegment{{side, 0}}, LineSegment{{side, side}}, LineSegment{{0, side}}},
        Closure::Closed}}};
}

Path curve() {
    return Path{{SubPath{
        {0, 0}, {CubicSegment{{0, 10}, {10, 10}, {10, 0}}, LineSegment{{20, 0}}}, Closure::Open}}};
}

} // namespace

TEST_CASE("bounds follow the curve, not its control points", "[path]") {
    const auto box = bounds(curve());
    REQUIRE(box.has_value());
    REQUIRE_THAT(box->max.y, WithinAbs(7.5, 0.05));
    REQUIRE_THAT(box->max.x, WithinAbs(20, TOLERANCE));
}

TEST_CASE("a closed outline encloses its inside only", "[path]") {
    REQUIRE(encloses(square(10), {5, 5}));
    REQUIRE_FALSE(encloses(square(10), {15, 5}));
}

TEST_CASE("distance to an outline includes the closing segment", "[path]") {
    REQUIRE_THAT(distance_to_outline(square(10), {-2, 5}), WithinAbs(2, TOLERANCE));
}

TEST_CASE("moving a node carries its handles", "[path][nodes]") {
    const Path moved = with_node_moved(curve(), {0, 1}, {0, 5});
    REQUIRE(node_position(moved, {0, 1}) == Point{10, 5});
    REQUIRE(handle_position(moved, {{0, 1}, HandleSide::Incoming}) == Point{10, 15});
}

TEST_CASE("a straight side has no handle", "[path][nodes]") {
    REQUIRE_FALSE(handle_position(curve(), {{0, 1}, HandleSide::Outgoing}).has_value());
    REQUIRE(handle_position(curve(), {{0, 0}, HandleSide::Outgoing}) == Point{0, 10});
}

TEST_CASE("removing a middle node merges its two segments", "[path][nodes]") {
    const auto removed = without_node(curve(), {0, 1});
    REQUIRE(removed.has_value());
    REQUIRE(removed->subpaths.front().segments.size() == 1);
    REQUIRE(end_of(removed->subpaths.front().segments.front()) == Point{20, 0});
}

TEST_CASE("removing the last nodes of the only sub-path is refused", "[path][nodes]") {
    const Path line{{SubPath{{0, 0}, {LineSegment{{1, 1}}}, Closure::Open}}};
    REQUIRE(without_node(line, {0, 0}).error() == PathError::PathWouldBeEmpty);
    REQUIRE(without_node(line, {3, 0}).error() == PathError::NodeNotFound);
}

TEST_CASE("the repeated closing node is listed once and moves with the start", "[path][nodes]") {
    Path closed = square(10);
    closed.subpaths.front().segments.emplace_back(LineSegment{{0, 0}});
    REQUIRE(nodes(closed).size() == 4);
    const Path moved = with_node_moved(closed, {0, 0}, {1, 1});
    REQUIRE(end_of(moved.subpaths.front().segments.back()) == Point{1, 1});
}

TEST_CASE("an ellipse outline passes through its four extreme points", "[shape]") {
    const auto outline = primitive_outline(EllipseGeometry{{{0, 0}, {20, 10}}});
    REQUIRE(outline.has_value());
    const auto box = bounds(*outline);
    REQUIRE_THAT(box->min.x, WithinAbs(0, TOLERANCE));
    REQUIRE_THAT(box->max.y, WithinAbs(10, TOLERANCE));
}

TEST_CASE("polygon sides are limited", "[shape]") {
    REQUIRE(PolygonSides::of(2).error() == PolygonError::TooFewSides);
    REQUIRE(PolygonSides::of(PolygonSides::MAX + 1).error() == PolygonError::TooManySides);
    REQUIRE(PolygonSides::of(6)->count() == 6);
}

TEST_CASE("opacity stays between transparent and opaque", "[shape]") {
    REQUIRE_FALSE(Opacity::of(1.5).has_value());
    REQUIRE_FALSE(Opacity::of(-0.1).has_value());
    REQUIRE(Opacity::of(0.25)->value() == 0.25);
}

TEST_CASE("a filled shape is hit inside, an unfilled one only near its outline", "[shape]") {
    Shape shape;
    shape.geometry = RectangleGeometry{{{0, 0}, {10, 10}}, 0};
    shape.style.fill = brand::BLACK;
    REQUIRE(hits(shape, {5, 5}, 0.5));
    shape.style.fill.reset();
    REQUIRE_FALSE(hits(shape, {5, 5}, 0.5));
    REQUIRE(hits(shape, {10.3, 5}, 0.5));
}

TEST_CASE("hit testing follows the shape transform", "[shape]") {
    Shape shape;
    shape.geometry = RectangleGeometry{{{0, 0}, {10, 10}}, 0};
    shape.style.fill = brand::BLACK;
    shape.transform = Transform::translation({100, 0});
    REQUIRE(hits(shape, {105, 5}, 0.1));
    REQUIRE_FALSE(hits(shape, {5, 5}, 0.1));
    REQUIRE(bounds(shape)->min == Point{100, 0});
}

TEST_CASE("group bounds include the group transform", "[shape]") {
    Shape child;
    child.geometry = RectangleGeometry{{{0, 0}, {10, 10}}, 0};
    Shape group;
    group.geometry = GroupGeometry{{child}, ClipMode::None, std::nullopt};
    group.transform = Transform::scaling({2, 2}, {});
    REQUIRE(bounds(group)->max == Point{20, 20});
}

TEST_CASE("a held segment bends so the held point follows the pull", "[path][drag]") {
    const Path line{{SubPath{{0, 0}, {LineSegment{{30, 0}}}, Closure::Open}}};
    for (const double t : {0.2, 0.5, 0.8}) {
        const PathLocation held{0, 0, t, 0.0};
        const Vector pull{0, 10};
        const auto bent = with_segment_dragged(line, held, pull);
        REQUIRE(bent);
        const auto* curve = std::get_if<CubicSegment>(&bent->subpaths.front().segments.front());
        REQUIRE(curve != nullptr);
        const Point moved = cubic_point({0, 0}, *curve, t);
        REQUIRE(std::abs(moved.x - (30.0 * t)) < 1e-9);
        REQUIRE(std::abs(moved.y - 10.0) < 1e-9);
        REQUIRE(curve->to == Point{30, 0});
        REQUIRE(bent->subpaths.front().start == Point{0, 0});
    }
    REQUIRE_FALSE(with_segment_dragged(line, PathLocation{0, 4, 0.5, 0.0}, {0, 1}));
}
