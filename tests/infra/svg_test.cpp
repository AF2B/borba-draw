#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/infra/svg_import.hpp"
#include "borba/draw/infra/svg_path_data.hpp"

using namespace borba::draw;
using Catch::Matchers::WithinAbs;
using infra::PathDataError;

namespace {

constexpr double TOLERANCE = 1e-6;

} // namespace

TEST_CASE("path data reads absolute and relative commands", "[svg][path-data]") {
    const auto path = infra::parse_path_data("M10,10 l5 0 h5 V20 z m1-1 L2,2");
    REQUIRE(path.has_value());
    REQUIRE(path->subpaths.size() == 2);
    const auto& first = path->subpaths.front();
    REQUIRE(first.closure == domain::Closure::Closed);
    REQUIRE(domain::end_of(first.segments.at(1)) == domain::Point{20, 10});
    REQUIRE(domain::end_of(first.segments.at(2)) == domain::Point{20, 20});
    REQUIRE(path->subpaths.at(1).start == domain::Point{11, 9});
}

TEST_CASE("implicit repetitions after a move are lines", "[svg][path-data]") {
    const auto path = infra::parse_path_data("M0 0 10 0 10 10");
    REQUIRE(path->subpaths.front().segments.size() == 2);
}

TEST_CASE("smooth and quadratic curves become cubics", "[svg][path-data]") {
    const auto path =
        infra::parse_path_data("M0 0 C0 10 10 10 10 0 S20 -10 20 0 Q25 10 30 0 T40 0");
    REQUIRE(path.has_value());
    const auto& segments = path->subpaths.front().segments;
    REQUIRE(segments.size() == 4);
    const auto& smooth = std::get<domain::CubicSegment>(segments.at(1));
    REQUIRE(smooth.control1 == domain::Point{10, -10});
}

TEST_CASE("arcs become cubics that end exactly at the arc end", "[svg][path-data]") {
    const auto path = infra::parse_path_data("M0 0 A10 10 0 0 1 20 0");
    REQUIRE(path.has_value());
    const auto& segments = path->subpaths.front().segments;
    REQUIRE(segments.size() == 2);
    REQUIRE(domain::end_of(segments.back()) == domain::Point{20, 0});
    const auto box = domain::bounds(*path);
    REQUIRE_THAT(box->min.y, WithinAbs(-10, 0.01));
}

TEST_CASE("compact arc flags are read", "[svg][path-data]") {
    REQUIRE(infra::parse_path_data("M0 0a5 5 0 1120 0").has_value());
}

TEST_CASE("broken path data reports where it stopped", "[svg][path-data]") {
    REQUIRE(infra::parse_path_data("L1 1").error().kind == PathDataError::Kind::ExpectedMoveTo);
    REQUIRE(infra::parse_path_data("M1 1 L2").error().kind == PathDataError::Kind::ExpectedNumber);
    REQUIRE(infra::parse_path_data("M1 1 X").error().kind == PathDataError::Kind::ExpectedCommand);
}

TEST_CASE("an SVG file becomes shapes in millimetres", "[svg][import]") {
    const QByteArray svg = R"svg(<?xml version="1.0"?>
<svg xmlns="http://www.w3.org/2000/svg" width="100mm" height="50mm" viewBox="0 0 200 100">
  <title>ignored</title>
  <defs><linearGradient id="g"/></defs>
  <rect x="10" y="20" width="40" height="30" fill="#0074D9" stroke="none"/>
  <g transform="translate(100 0)" style="fill:red;stroke:#000;stroke-width:2">
    <circle cx="10" cy="10" r="10"/>
    <polygon points="0,0 10,0 10,10"/>
  </g>
  <path d="M0 0 L10 10" display="none"/>
  <text x="0" y="90" font-size="20" font-weight="bold">Olá</text>
</svg>)svg";
    const auto shapes = infra::import_svg(svg);
    REQUIRE(shapes.has_value());
    REQUIRE(shapes->size() == 3);

    const domain::Shape& rect = shapes->at(0);
    REQUIRE(domain::solid_color(rect.style.fill) == domain::brand::ELECTRIC_BLUE);
    REQUIRE_FALSE(rect.style.stroke.has_value());
    const auto box = domain::bounds(rect);
    REQUIRE_THAT(box->min.x, WithinAbs(5, TOLERANCE));
    REQUIRE_THAT(box->max.y, WithinAbs(25, TOLERANCE));

    const domain::Shape& group = shapes->at(1);
    const auto& children = std::get<domain::GroupGeometry>(group.geometry).children;
    REQUIRE(children.size() == 2);
    REQUIRE(domain::solid_color(children.front().style.fill) == domain::Color::rgb(0xFF, 0, 0));
    REQUIRE(children.front().style.stroke->width == 2.0);
    REQUIRE_THAT(domain::bounds(group)->min.x, WithinAbs(50, TOLERANCE));

    const auto& text = std::get<domain::TextGeometry>(shapes->at(2).geometry);
    REQUIRE(text.content == "Olá");
    REQUIRE(text.font.weight == domain::FontWeight::Bold);
}

TEST_CASE("files that are not SVG are refused", "[svg][import]") {
    REQUIRE(infra::import_svg("<html/>").error() == infra::FileError::NotSvg);
    REQUIRE(infra::import_svg("<svg><rect></svg>").error() == infra::FileError::InvalidSvg);
}

TEST_CASE("CSS classes, use and symbols are followed", "[svg][import]") {
    const QByteArray svg = R"svg(<svg xmlns="http://www.w3.org/2000/svg"
     xmlns:xlink="http://www.w3.org/1999/xlink" viewBox="0 0 100 100" width="100mm" height="100mm">
  <style>/* brand */ .blue { fill: #0074D9 } #big { stroke: #000 }</style>
  <defs>
    <rect id="tile" class="blue" width="10" height="10"/>
    <symbol id="pair"><circle r="2"/><circle cx="5" r="2"/></symbol>
  </defs>
  <use xlink:href="#tile" x="20" y="30"/>
  <use href="#pair" x="50" y="50"/>
  <rect id="big" class="blue" width="5" height="5"/>
</svg>)svg";
    const auto shapes = infra::import_svg(svg);
    REQUIRE(shapes.has_value());
    REQUIRE(shapes->size() == 3);
    REQUIRE(domain::solid_color(shapes->at(0).style.fill) == domain::brand::ELECTRIC_BLUE);
    REQUIRE_THAT(domain::bounds(shapes->at(0))->min.x, WithinAbs(20, TOLERANCE));
    REQUIRE(std::get<domain::GroupGeometry>(shapes->at(1).geometry).children.size() == 2);
    REQUIRE(shapes->at(2).style.stroke.has_value());
}

TEST_CASE("gradients, clip paths and tspans are read", "[svg][import]") {
    const QByteArray svg = R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">
  <defs>
    <linearGradient id="fade"><stop offset="0" stop-color="#000"/><stop offset="100%"
      stop-color="#fff"/></linearGradient>
    <radialGradient id="glow" xlink:href="#fade" xmlns:xlink="http://www.w3.org/1999/xlink"/>
    <clipPath id="round"><circle cx="50" cy="50" r="20"/></clipPath>
  </defs>
  <rect width="100" height="10" fill="url(#fade)"/>
  <rect width="100" height="10" fill="url(#glow)"/>
  <rect width="100" height="100" fill="red" clip-path="url(#round)"/>
  <text x="5" y="90"><tspan x="5">first</tspan><tspan x="5" dy="10">second</tspan></text>
</svg>)svg";
    const auto shapes = infra::import_svg(svg);
    REQUIRE(shapes.has_value());
    REQUIRE(shapes->size() == 4);
    const auto& linear = std::get<domain::Gradient>(*shapes->at(0).style.fill);
    REQUIRE(linear.kind == domain::GradientKind::Linear);
    REQUIRE(linear.stops.back().color == domain::brand::WHITE);
    const auto& radial = std::get<domain::Gradient>(*shapes->at(1).style.fill);
    REQUIRE(radial.kind == domain::GradientKind::Radial);
    REQUIRE(radial.stops.size() == 2);
    const auto& clip = std::get<domain::GroupGeometry>(shapes->at(2).geometry);
    REQUIRE(clip.clip == domain::ClipMode::FirstChildClips);
    REQUIRE(domain::kind_of(clip.children.front().geometry) == domain::ShapeKind::Ellipse);
    REQUIRE(std::get<domain::TextGeometry>(shapes->at(3).geometry).content == "first\nsecond");
}
