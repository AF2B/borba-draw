#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/domain/arrange.hpp"
#include "borba/draw/domain/color.hpp"
#include "borba/draw/domain/geometry.hpp"
#include "borba/draw/domain/snap.hpp"

using namespace borba::draw::domain;
using Catch::Matchers::WithinAbs;

namespace {

constexpr double TOLERANCE = 1e-9;

void require_point(Point actual, Point expected) {
    REQUIRE_THAT(actual.x, WithinAbs(expected.x, TOLERANCE));
    REQUIRE_THAT(actual.y, WithinAbs(expected.y, TOLERANCE));
}

} // namespace

TEST_CASE("a rectangle spanning two corners is normalised", "[geometry]") {
    const Rect rect = Rect::spanning({10, 5}, {2, 8});
    REQUIRE(rect.min == Point{2, 5});
    REQUIRE(rect.max == Point{10, 8});
    REQUIRE(rect.size() == Size{8, 3});
}

TEST_CASE("transforms compose in the order they are applied", "[geometry]") {
    const Transform move = Transform::translation({10, 0});
    const Transform turn = Transform::rotation(Angle::from_degrees(90), {});
    require_point(move.then(turn).apply(Point{0, 0}), {0, 10});
    require_point(turn.then(move).apply(Point{0, 0}), {10, 0});
}

TEST_CASE("scaling keeps its origin in place", "[geometry]") {
    const Transform scale = Transform::scaling({2, 3}, {5, 5});
    require_point(scale.apply(Point{5, 5}), {5, 5});
    require_point(scale.apply(Point{6, 6}), {7, 8});
}

TEST_CASE("an inverse undoes its transform", "[geometry]") {
    const Transform transform = Transform::rotation(Angle::from_degrees(33), {4, 2})
                                    .then(Transform::scaling({2, 0.5}, {1, 1}))
                                    .then(Transform::translation({7, -3}));
    const auto inverse = transform.inverted();
    REQUIRE(inverse.has_value());
    require_point(inverse->apply(transform.apply(Point{12.5, -4})), {12.5, -4});
}

TEST_CASE("a flat transform has no inverse", "[geometry]") {
    REQUIRE_FALSE(Transform::scaling({0, 1}, {}).inverted().has_value());
}

TEST_CASE("distance to a segment clamps to its ends", "[geometry]") {
    REQUIRE_THAT(distance_to_segment({5, 3}, {0, 0}, {10, 0}), WithinAbs(3, TOLERANCE));
    REQUIRE_THAT(distance_to_segment({13, 4}, {0, 0}, {10, 0}), WithinAbs(5, TOLERANCE));
}

TEST_CASE("colours read and write hexadecimal notation", "[color]") {
    REQUIRE(Color::from_hex("#0074D9") == brand::ELECTRIC_BLUE);
    REQUIRE(Color::from_hex("#0074d9") == brand::ELECTRIC_BLUE);
    REQUIRE(Color::from_hex("#00000080")->alpha() == 0x80);
    REQUIRE(brand::MIDNIGHT.to_hex() == "#000510");
    REQUIRE(brand::BLACK.with_alpha(0).to_hex() == "#00000000");
}

TEST_CASE("malformed colours are refused with a reason", "[color]") {
    REQUIRE(Color::from_hex("0074D9").error() == ColorError::MissingHash);
    REQUIRE(Color::from_hex("#0074D").error() == ColorError::InvalidLength);
    REQUIRE(Color::from_hex("#0074DZ").error() == ColorError::InvalidDigit);
}

TEST_CASE("the brand palette holds every BORBA colour once", "[color]") {
    REQUIRE(brand::SWATCHES.size() == 9);
    for (std::size_t left = 0; left < brand::SWATCHES.size(); ++left) {
        for (std::size_t right = left + 1; right < brand::SWATCHES.size(); ++right) {
            REQUIRE(brand::SWATCHES.at(left).color != brand::SWATCHES.at(right).color);
        }
    }
}

TEST_CASE("alignment moves every box onto the shared edge", "[arrange]") {
    const std::array boxes{Rect{{0, 0}, {10, 10}}, Rect{{20, 5}, {25, 30}}};
    const auto left = align_offsets(boxes, Alignment::Left);
    REQUIRE(left[0] == Vector{0, 0});
    REQUIRE(left[1] == Vector{-20, 0});
    const auto bottom = align_offsets(boxes, Alignment::Bottom);
    REQUIRE(bottom[0] == Vector{0, 20});
    REQUIRE(bottom[1] == Vector{0, 0});
}

TEST_CASE("distribution evens out centres and keeps the outermost boxes", "[arrange]") {
    const std::array boxes{Rect{{0, 0}, {2, 2}}, Rect{{100, 0}, {102, 2}}, Rect{{10, 0}, {12, 2}}};
    const auto offsets = distribute_offsets(boxes, Axis::Horizontal);
    REQUIRE(offsets[0] == Vector{0, 0});
    REQUIRE(offsets[1] == Vector{0, 0});
    REQUIRE_THAT(offsets[2].dx, WithinAbs(40, TOLERANCE));
}

TEST_CASE("snapping takes the nearest line within the threshold", "[snap]") {
    const SnapField field{{10, 50}, {}, std::nullopt};
    REQUIRE(snap_point({11, 3}, field, 2).x == 10);
    REQUIRE(snap_point({13, 3}, field, 2).x == 13);
}

TEST_CASE("snapping a box lines up its nearest edge or centre", "[snap]") {
    const SnapField field{{100}, {}, std::nullopt};
    const Vector snapped = snap_offset({{0, 0}, {20, 20}}, {79, 0}, field, 2);
    REQUIRE_THAT(snapped.dx, WithinAbs(80, TOLERANCE));
}

TEST_CASE("the grid snaps to its nearest line", "[snap]") {
    const SnapField field{{}, {}, 5.0};
    require_point(snap_point({11.2, 23.9}, field, 1.5), {10, 25});
}
