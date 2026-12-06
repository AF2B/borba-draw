#include <QFileInfo>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/infra/exporter.hpp"
#include "borba/draw/infra/qt_engines.hpp"
#include "borba/draw/infra/qt_geometry.hpp"

#include "support/shapes.hpp"

using namespace borba::draw;
using Catch::Matchers::WithinAbs;

namespace {

domain::Path square(domain::Point min, double side) {
    const domain::Rect box{min, min + domain::Vector{side, side}};
    const auto corners = box.corners();
    return domain::Path{{domain::SubPath{
        corners[0],
        {domain::LineSegment{corners[1]},
         domain::LineSegment{corners[2]},
         domain::LineSegment{corners[3]}},
        domain::Closure::Closed}}};
}

} // namespace

TEST_CASE("paths survive a round trip through Qt", "[qt]") {
    const domain::Path original{{domain::SubPath{
        {0, 0},
        {domain::CubicSegment{{1, 2}, {3, 4}, {5, 6}}, domain::LineSegment{{0, 0}}},
        domain::Closure::Closed}}};
    const domain::Path back = infra::from_qt(infra::to_qt(original));
    REQUIRE(back.subpaths.size() == 1);
    REQUIRE(back.subpaths.front().closure == domain::Closure::Closed);
    REQUIRE(
        std::get<domain::CubicSegment>(back.subpaths.front().segments.front()) ==
        std::get<domain::CubicSegment>(original.subpaths.front().segments.front()));
}

TEST_CASE("boolean operations combine areas", "[qt][boolean]") {
    const infra::QtPathAlgebra algebra;
    const domain::Path left = square({0, 0}, 10);
    const domain::Path right = square({5, 0}, 10);
    const auto united =
        domain::bounds(algebra.combine(left, right, domain::BooleanOperation::Union));
    REQUIRE_THAT(united->max.x, WithinAbs(15, 1e-9));
    const auto common =
        domain::bounds(algebra.combine(left, right, domain::BooleanOperation::Intersect));
    REQUIRE_THAT(common->min.x, WithinAbs(5, 1e-9));
    REQUIRE_THAT(common->max.x, WithinAbs(10, 1e-9));
    const auto rest =
        domain::bounds(algebra.combine(left, right, domain::BooleanOperation::Subtract));
    REQUIRE_THAT(rest->max.x, WithinAbs(5, 1e-9));
    REQUIRE(
        algebra.combine(left, square({50, 50}, 1), domain::BooleanOperation::Intersect).empty());
}

TEST_CASE("text size grows with the font size and the number of lines", "[qt][text]") {
    const infra::QtTextEngine engine;
    const domain::Font small{"Inter", 10, {}, {}};
    const domain::Font large{"Inter", 20, {}, {}};
    const domain::Size one = engine.measure("BORBA", small, {});
    REQUIRE(one.width > 0.0);
    REQUIRE_THAT(
        engine.measure("BORBA", large, {}).width, WithinAbs(one.width * 2, one.width * 0.05));
    REQUIRE_THAT(engine.measure("BORBA\nBORBA", small, {}).height, WithinAbs(one.height * 2, 1e-9));
    const domain::TextGeometry text{{10, 10}, "B", small, one, {}, std::nullopt};
    REQUIRE_FALSE(engine.outline(text).empty());
}

TEST_CASE("the page exports to SVG, PNG and PDF", "[export]") {
    domain::Document document = domain::Document::create(*domain::PageSize::of(40, 20), "L");
    REQUIRE(document.insert(document.with_fresh_ids(testing::rectangle({0, 0}, {20, 20}))));
    const QTemporaryDir directory;
    const QString svg = directory.filePath(QStringLiteral("page.svg"));
    const QString png = directory.filePath(QStringLiteral("page.png"));
    const QString pdf = directory.filePath(QStringLiteral("page.pdf"));
    REQUIRE(infra::export_svg(document, svg));
    REQUIRE(infra::export_png(document, png, infra::Dpi::clamped(254), infra::Background::Paper));
    REQUIRE(infra::export_pdf(document, pdf));
    REQUIRE(QFileInfo{svg}.size() > 0);
    REQUIRE(QFileInfo{pdf}.size() > 0);
    const QImage image{png};
    REQUIRE(image.width() == 400);
    REQUIRE(image.height() == 200);
    REQUIRE(image.pixelColor(100, 100) == infra::to_qt(domain::brand::ELECTRIC_BLUE));
    REQUIRE(image.pixelColor(300, 100) == infra::to_qt(domain::brand::WHITE));
}

TEST_CASE("transparent exports leave empty paper clear", "[export]") {
    const domain::Document document = domain::Document::create(*domain::PageSize::of(10, 10), "L");
    const QImage image =
        infra::render_page(document, infra::Dpi::clamped(96), infra::Background::Transparent);
    REQUIRE(image.pixelColor(5, 5).alpha() == 0);
    REQUIRE(infra::Dpi::clamped(1).value() == infra::Dpi::MIN);
}
