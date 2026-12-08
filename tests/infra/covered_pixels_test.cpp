#include <cstddef>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/infra/images.hpp"

using namespace borba::draw;

namespace {

constexpr int SIDE = 10;

/// A white picture of SIDE × SIDE pixels spread over as many millimetres.
domain::Shape white_picture() {
    domain::Raster raster{SIDE, SIDE, {}};
    raster.pixels.assign(
        static_cast<std::size_t>(SIDE) * SIDE,
        domain::Rgba{
            domain::Color::CHANNEL_MAX,
            domain::Color::CHANNEL_MAX,
            domain::Color::CHANNEL_MAX,
            domain::Color::CHANNEL_MAX});
    domain::Shape shape;
    shape.geometry = domain::ImageGeometry{{{0, 0}, {SIDE, SIDE}}, infra::encoded(raster)};
    return shape;
}

domain::Path box(domain::Point min, domain::Point max) {
    return domain::Path{{domain::SubPath{
        min,
        {domain::LineSegment{{max.x, min.y}},
         domain::LineSegment{max},
         domain::LineSegment{{min.x, max.y}}},
        domain::Closure::Closed}}};
}

} // namespace

TEST_CASE("an area covers the pixels whose centres it holds", "[infra][images][erase]") {
    const domain::Shape shape = white_picture();
    const auto& image = std::get<domain::ImageGeometry>(shape.geometry);
    const domain::Bitmap left_half = infra::covered_pixels(shape, image, box({0, 0}, {5, SIDE}));
    REQUIRE(left_half.width == SIDE);
    REQUIRE(left_half.height == SIDE);
    REQUIRE(left_half.ink_count() == static_cast<std::size_t>(SIDE * SIDE / 2));
    REQUIRE(left_half.inked(0, 0));
    REQUIRE_FALSE(left_half.inked(SIDE - 1, 0));
}

TEST_CASE("an area follows a moved picture", "[infra][images][erase]") {
    domain::Shape shape = white_picture();
    shape.transform = domain::Transform::translation({100, 0});
    const auto& image = std::get<domain::ImageGeometry>(shape.geometry);
    REQUIRE(infra::covered_pixels(shape, image, box({0, 0}, {5, SIDE})).ink_count() == 0);
    REQUIRE(
        infra::covered_pixels(shape, image, box({100, 0}, {105, SIDE})).ink_count() ==
        static_cast<std::size_t>(SIDE * SIDE / 2));
}
