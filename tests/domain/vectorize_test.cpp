#include <cmath>
#include <numbers>
#include <stop_token>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/domain/curve_fit.hpp"
#include "borba/draw/domain/raster.hpp"
#include "borba/draw/domain/trace.hpp"
#include "borba/draw/domain/vectorize.hpp"

using namespace borba::draw::domain;
using Catch::Matchers::WithinAbs;

namespace {

constexpr Rgba WHITE{255, 255, 255, 255};
constexpr Rgba STEEL{110, 115, 120, 255};
constexpr Rgba RED{220, 30, 30, 255};
constexpr Rgba BLUE{20, 60, 200, 255};
constexpr int SIDE = 120;
constexpr double STAR_OUTER = 50.0;
constexpr double STAR_INNER = 20.0;
constexpr int STAR_TIPS = 5;

/// Whether a point lies inside a polygon (even-odd).
bool inside(const std::vector<Point>& polygon, Point point) {
    bool in = false;
    for (std::size_t index = 0, previous = polygon.size() - 1; index < polygon.size();
         previous = index++) {
        const Point a = polygon[index];
        const Point b = polygon[previous];
        if ((a.y > point.y) != (b.y > point.y) &&
            point.x < ((b.x - a.x) * (point.y - a.y) / (b.y - a.y)) + a.x) {
            in = !in;
        }
    }
    return in;
}

std::vector<Point> star(Point centre) {
    std::vector<Point> corners;
    for (int index = 0; index < 2 * STAR_TIPS; ++index) {
        const double radius = index % 2 == 0 ? STAR_OUTER : STAR_INNER;
        const double angle = (std::numbers::pi * index / STAR_TIPS) - (std::numbers::pi / 2);
        corners.push_back(
            {centre.x + (radius * std::cos(angle)), centre.y + (radius * std::sin(angle))});
    }
    return corners;
}

/// A picture of a shape on a backdrop; `shade` lets the backdrop darken towards the bottom,
/// like a photo lit from above, and `grain` adds a fixed noise pattern.
Raster picture(const std::vector<Point>& shape, Rgba ink, bool shade, bool grain) {
    Raster raster{SIDE, SIDE, std::vector<Rgba>(SIDE * SIDE)};
    for (int y = 0; y < SIDE; ++y) {
        for (int x = 0; x < SIDE; ++x) {
            Rgba pixel = WHITE;
            if (shade) {
                const auto dim = static_cast<std::uint8_t>(255 - (y / 4));
                pixel = {dim, dim, static_cast<std::uint8_t>(dim - 5), 255};
            }
            if (inside(shape, {x + 0.5, y + 0.5})) {
                pixel = ink;
            }
            if (grain && ((x * 7) + (y * 13)) % 11 == 0) {
                pixel.red = static_cast<std::uint8_t>(pixel.red ^ 8U);
            }
            raster.pixels[static_cast<std::size_t>((y * SIDE) + x)] = pixel;
        }
    }
    return raster;
}

Bitmap disk(int side, double radius) {
    Bitmap bitmap = Bitmap::blank(side, side);
    const double centre = side / 2.0;
    for (int y = 0; y < side; ++y) {
        for (int x = 0; x < side; ++x) {
            bitmap.set(x, y, std::hypot(x + 0.5 - centre, y + 0.5 - centre) <= radius);
        }
    }
    return bitmap;
}

std::size_t curves_in(const Path& path) {
    std::size_t count = 0;
    for (const SubPath& subpath : path.subpaths) {
        for (const Segment& segment : subpath.segments) {
            count += std::holds_alternative<CubicSegment>(segment) ? 1U : 0U;
        }
    }
    return count;
}

} // namespace

TEST_CASE("Otsu splits a two-tone picture between its tones", "[raster]") {
    Raster raster{4, 1, {Rgba{20, 20, 20, 255}, Rgba{20, 20, 20, 255}, WHITE, WHITE}};
    const int threshold = otsu_threshold(raster);
    REQUIRE(threshold > 20);
    REQUIRE(threshold <= 255);
    REQUIRE(tone_mask(raster, threshold, InkTone::Dark).ink_count() == 2);
}

TEST_CASE("the backdrop is found from the border and spares the subject", "[raster]") {
    const Raster raster = picture(star({60, 60}), STEEL, true, true);
    const Bitmap backdrop = background_mask(raster, 15, 0);
    REQUIRE(backdrop.inked(0, 0));
    REQUIRE(backdrop.inked(SIDE - 1, SIDE - 1));
    REQUIRE_FALSE(backdrop.inked(60, 60));
}

TEST_CASE("the magic wand takes the connected region of similar colour", "[raster]") {
    const Raster raster = picture(star({60, 60}), RED, false, false);
    const Bitmap region = region_at(raster, 60, 60, 10);
    REQUIRE(region.inked(60, 60));
    REQUIRE_FALSE(region.inked(2, 2));
    REQUIRE(region_at(raster, -1, 5, 10).ink_count() == 0);
}

TEST_CASE("despeckling drops small specks and fills small holes", "[raster]") {
    Bitmap mask = disk(40, 15);
    mask.set(1, 1, true);
    mask.set(20, 20, false);
    const Bitmap clean = despeckled(mask, 4);
    REQUIRE_FALSE(clean.inked(1, 1));
    REQUIRE(clean.inked(20, 20));
    Bitmap ring = disk(40, 15);
    for (int y = 15; y < 25; ++y) {
        for (int x = 15; x < 25; ++x) {
            ring.set(x, y, false);
        }
    }
    REQUIRE(holes_filled(ring).inked(20, 20));
}

TEST_CASE("bitmap commands keep alpha and change tones", "[raster]") {
    const Raster raster{2, 1, {Rgba{10, 200, 30, 128}, WHITE}};
    REQUIRE(greyscale(raster).pixels.front().alpha == 128);
    REQUIRE(negative(raster).pixels.back() == Rgba{0, 0, 0, 255});
    REQUIRE(black_and_white(raster, 128).pixels.back() == WHITE);
    REQUIRE(adjusted(raster, {50, 0}).pixels.front().red > 10);
    REQUIRE(cropped(raster, {1, 0, 5, 5}).width == 1);
    REQUIRE(downscaled(picture(star({60, 60}), RED, false, false), 30).width == 30);
}

TEST_CASE("straight samples fit one line and an arc fits few curves", "[curves]") {
    const std::vector<Point> line{{0, 0}, {1, 1}, {2, 2}, {3, 3}};
    const auto straight = fit_curve(line, std::nullopt, std::nullopt, 0.1);
    REQUIRE(straight.size() == 1);
    REQUIRE(std::holds_alternative<LineSegment>(straight.front()));
    std::vector<Point> arc;
    for (int step = 0; step <= 40; ++step) {
        const double angle = std::numbers::pi * step / 40.0;
        arc.push_back({50.0 * std::cos(angle), 50.0 * std::sin(angle)});
    }
    const auto curves = fit_curve(arc, std::nullopt, std::nullopt, 0.25);
    REQUIRE_FALSE(curves.empty());
    REQUIRE(curves.size() <= 4);
    REQUIRE(end_of(curves.back()) == arc.back());
}

TEST_CASE("a disc traces to a few smooth curves", "[trace]") {
    const auto path = trace_outline(disk(80, 30), {}, {});
    REQUIRE(path.has_value());
    REQUIRE(path->subpaths.size() == 1);
    REQUIRE(node_count(*path) <= 12);
    REQUIRE(curves_in(*path) >= 2);
    const auto box = bounds(*path);
    REQUIRE_THAT(box->width(), WithinAbs(60.0, 1.5));
    REQUIRE(encloses(*path, {40, 40}));
}

TEST_CASE("a star keeps its ten sharp corners", "[trace]") {
    Bitmap bitmap = Bitmap::blank(SIDE, SIDE);
    const std::vector<Point> shape = star({60, 60});
    for (int y = 0; y < SIDE; ++y) {
        for (int x = 0; x < SIDE; ++x) {
            bitmap.set(x, y, inside(shape, {x + 0.5, y + 0.5}));
        }
    }
    const auto path = trace_outline(bitmap, {}, {});
    REQUIRE(path.has_value());
    REQUIRE(path->subpaths.size() == 1);
    const std::size_t nodes = node_count(*path);
    REQUIRE(nodes >= 10);
    REQUIRE(nodes <= 14);
    for (const Point tip : shape) {
        REQUIRE(distance_to_outline(*path, tip) < 2.5);
    }
}

TEST_CASE("holes are kept or filled as asked", "[trace]") {
    Bitmap ring = disk(60, 25);
    for (int y = 0; y < 60; ++y) {
        for (int x = 0; x < 60; ++x) {
            if (std::hypot(x + 0.5 - 30, y + 0.5 - 30) <= 10) {
                ring.set(x, y, false);
            }
        }
    }
    const auto kept = trace_outline(ring, {}, {});
    REQUIRE(kept->subpaths.size() == 2);
    REQUIRE_FALSE(encloses(*kept, {30, 30}));
    OutlineOptions fill;
    fill.holes = HoleRule::Fill;
    const auto filled = trace_outline(ring, fill, {});
    REQUIRE(filled->subpaths.size() == 1);
    REQUIRE(encloses(*filled, {30, 30}));
}

TEST_CASE("a thick bar traces to one centreline as wide as the bar", "[trace]") {
    Bitmap bar = Bitmap::blank(80, 20);
    for (int y = 7; y < 13; ++y) {
        for (int x = 10; x < 70; ++x) {
            bar.set(x, y, true);
        }
    }
    const auto lines = trace_centrelines(bar, {}, {});
    REQUIRE(lines.has_value());
    REQUIRE(lines->path.subpaths.size() == 1);
    REQUIRE(lines->path.subpaths.front().closure == Closure::Open);
    REQUIRE_THAT(lines->stroke_width, WithinAbs(6.0, 2.0));
    const auto box = bounds(lines->path);
    REQUIRE(box->width() > 45.0);
    REQUIRE(box->height() < 3.0);
}

TEST_CASE("a photographed steel star traces to its cutting outline", "[vectorize]") {
    const Raster photo = picture(star({60, 60}), STEEL, true, true);
    const auto result =
        vectorize(photo, preset_settings(TracePreset::CuttingOutline), std::stop_token{});
    REQUIRE(result.has_value());
    REQUIRE(result->pieces.size() == 1);
    const Path& outline = result->pieces.front().path;
    REQUIRE(outline.subpaths.size() == 1);
    REQUIRE(encloses(outline, {60, 60}));
    REQUIRE_FALSE(encloses(outline, {5, 5}));
    REQUIRE_FALSE(encloses(outline, {60, 115}));
    // Noise clean-up wears about one pixel off the edge; at a 36° tip that pulls the point
    // back by 1 / sin(18°), a little over three pixels.
    for (const Point tip : star({60, 60})) {
        REQUIRE(distance_to_outline(outline, tip) < 4.0);
    }
    REQUIRE(result->nodes <= 16);
}

TEST_CASE("colour tracing gives one stacked piece per colour", "[vectorize]") {
    Raster raster = picture(star({60, 60}), RED, false, false);
    for (int y = 50; y < 70; ++y) {
        for (int x = 50; x < 70; ++x) {
            raster.pixels[static_cast<std::size_t>((y * SIDE) + x)] = BLUE;
        }
    }
    TraceSettings settings = preset_settings(TracePreset::Logo);
    settings.colours = 2;
    const auto result = vectorize(raster, settings, std::stop_token{});
    REQUIRE(result.has_value());
    REQUIRE(result->pieces.size() == 2);
    REQUIRE(result->pieces.front().colour == Color::rgb(RED.red, RED.green, RED.blue));
    REQUIRE(encloses(result->pieces.front().path, {60, 60}));
}

TEST_CASE("a stopped trace gives nothing", "[vectorize]") {
    std::stop_source source;
    source.request_stop();
    REQUIRE_FALSE(vectorize(
                      picture(star({60, 60}), RED, false, false),
                      preset_settings(TracePreset::LineArt),
                      source.get_token())
                      .has_value());
}
