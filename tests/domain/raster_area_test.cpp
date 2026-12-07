#include <array>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/domain/raster.hpp"

using namespace borba::draw::domain;

namespace {

constexpr int SIDE = 10;
constexpr Rgba INK{0, 0, 0, 255};

Raster solid() {
    return Raster{SIDE, SIDE, std::vector<Rgba>(static_cast<std::size_t>(SIDE * SIDE), INK)};
}

} // namespace

TEST_CASE("pixels outside an outline turn transparent", "[raster]") {
    // The left half of the picture, as a rectangle.
    constexpr std::array<Point, 4> left_half{{{0, 0}, {5, 0}, {5, 10}, {0, 10}}};
    const Raster kept = cleared_outside(solid(), left_half);
    REQUIRE(kept.at(0, 0) == INK);
    REQUIRE(kept.at(4, 9) == INK);
    REQUIRE(kept.at(5, 0) == Rgba{});
    REQUIRE(kept.at(9, 9) == Rgba{});

    // A triangle: its corner pixels are out, its middle in.
    constexpr std::array<Point, 3> triangle{{{0, 0}, {10, 0}, {0, 10}}};
    const Raster corner = cleared_outside(solid(), triangle);
    REQUIRE(corner.at(1, 1) == INK);
    REQUIRE(corner.at(8, 8) == Rgba{});
}

TEST_CASE("an outline of fewer than three points clears everything", "[raster]") {
    constexpr std::array<Point, 2> line{{{0, 0}, {10, 10}}};
    const Raster cleared = cleared_outside(solid(), line);
    for (const Rgba pixel : cleared.pixels) {
        REQUIRE(pixel == Rgba{});
    }
}
