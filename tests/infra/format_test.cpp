#include <QTemporaryDir>
#include <array>
#include <memory>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/infra/document_format.hpp"

#include "support/shapes.hpp"

using namespace borba::draw;
using infra::FileError;

namespace {

domain::Document sample() {
    domain::Document document = domain::Document::create(domain::PageSize::a4(), "Fundo");
    domain::Shape rect = testing::rectangle({1.25, 2.5}, {30, 40});
    rect.name = "caixa";
    rect.transform = domain::Transform::rotation(domain::Angle::from_degrees(12.5), {3, 4});
    rect.style.opacity = *domain::Opacity::of(0.4);
    REQUIRE(document.insert(document.with_fresh_ids(rect)));

    domain::Shape text{
        {},
        {},
        domain::TextGeometry{
            {5, 5},
            "Olá\nBORBA.",
            {"Inter", 18, domain::FontWeight::Bold, domain::FontSlant::Italic},
            {20, 12},
            {domain::TextAlignment::Center, 120.0, 1.5},
            domain::Path{
                {domain::SubPath{{0, 0}, {domain::LineSegment{{50, 0}}}, domain::Closure::Open}}}},
        {},
        {},
        {},
        {}};
    text.style.stroke.reset();
    text.style.fill = domain::brand::MIDNIGHT;
    REQUIRE(document.insert(document.with_fresh_ids(text)));

    domain::Shape curve;
    curve.geometry = domain::PathGeometry{domain::Path{{domain::SubPath{
        {0, 0},
        {domain::CubicSegment{{1, 2}, {3, 4}, {5, 6}}, domain::LineSegment{{7, 8}}},
        domain::Closure::Closed}}}};
    curve.visibility = domain::Visibility::Hidden;
    domain::Shape polygon;
    polygon.geometry = domain::PolygonGeometry{{{0, 0}, {9, 9}}, *domain::PolygonSides::of(7)};
    domain::Shape ellipse;
    ellipse.geometry = domain::EllipseGeometry{{{1, 1}, {2, 3}}};
    domain::Shape group;
    group.geometry =
        domain::GroupGeometry{{curve, polygon, ellipse}, domain::ClipMode::None, std::nullopt};
    REQUIRE(document.insert(document.with_fresh_ids(group)));

    domain::Shape faded;
    faded.geometry = domain::RectangleGeometry{{{0, 0}, {10, 10}}, 2.0};
    faded.style.fill = domain::Gradient{
        domain::GradientKind::Radial,
        {0.25, 0.5},
        {1.0, 1.0},
        {{0.0, domain::brand::WHITE}, {0.4, domain::brand::GREY}, {1.0, domain::brand::BLACK}}};
    faded.style.stroke = domain::Stroke{
        domain::brand::ELECTRIC_BLUE,
        0.5,
        domain::LineJoin::Round,
        domain::LineCap::Square,
        domain::DashStyle::DashDot,
        domain::Marker::Arrow,
        domain::Marker::Circle};
    domain::Shape picture;
    auto pixels = std::make_shared<domain::ImageData>();
    pixels->encoded = {0x89, 0x50, 0x4E, 0x47, 0x00, 0xFF};
    pixels->width = 3;
    pixels->height = 2;
    picture.geometry = domain::ImageGeometry{{{1, 1}, {4, 3}}, pixels};
    domain::Shape measure;
    measure.geometry = domain::DimensionGeometry{{0, 0}, {100, 0}, -8.5};
    domain::Shape clipped;
    clipped.geometry =
        domain::GroupGeometry{{faded, picture}, domain::ClipMode::FirstChildClips, std::nullopt};
    REQUIRE(document.insert(document.with_fresh_ids(clipped)));
    REQUIRE(document.insert(document.with_fresh_ids(measure)));
    document.save_style({"Destaque", faded.style});
    document.add_sheet("Verso", "Base");
    REQUIRE(document.insert(document.with_fresh_ids(testing::rectangle({5, 5}, {6, 6}))));
    const domain::SymbolId symbol =
        document.add_symbol("Rebite", {testing::rectangle({0, 0}, {2, 2})});
    domain::Shape instance;
    instance.geometry =
        domain::GroupGeometry{{testing::rectangle({0, 0}, {2, 2})}, domain::ClipMode::None, symbol};
    instance.transform = domain::Transform::translation({30, 40});
    REQUIRE(document.insert(document.with_fresh_ids(instance)));
    REQUIRE(document.add_symbol_sheet(symbol, "Símbolo: Rebite", "Base"));
    REQUIRE(document.activate_sheet(0));

    document.add_layer("Frente");
    REQUIRE(document.set_layer_lock(document.active_layer(), domain::Lock::Locked));
    document.add_guide({domain::Orientation::Horizontal, 42.125});
    return document;
}

} // namespace

TEST_CASE("a document survives a round trip through the file format exactly", "[format]") {
    const domain::Document original = sample();
    const auto decoded = infra::decode(infra::encode(original));
    REQUIRE(decoded.has_value());
    REQUIRE(*decoded == original);
}

TEST_CASE("files are saved and loaded from disk", "[format]") {
    const QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("desenho.bdraw"));
    REQUIRE(infra::save_document(sample(), path));
    const auto loaded = infra::load_document(path);
    REQUIRE(loaded.has_value());
    REQUIRE(*loaded == sample());
    REQUIRE(
        infra::load_document(directory.filePath(QStringLiteral("nada.bdraw"))).error() ==
        FileError::CannotRead);
}

TEST_CASE("foreign and broken files are refused with a reason", "[format]") {
    REQUIRE(infra::decode("not json").error() == FileError::NotJson);
    REQUIRE(infra::decode(R"({"format":"other","version":1})").error() == FileError::NotBorbaDraw);
    REQUIRE(
        infra::decode(R"({"format":"borbadraw","version":99})").error() ==
        FileError::UnsupportedVersion);
    REQUIRE(
        infra::decode(R"({"format":"borbadraw","version":1,"page":{"width":"x"}})").error() ==
        FileError::Malformed);
    const QByteArray no_layers =
        R"({"format":"borbadraw","version":1,"page":{"width":10,"height":10},"guides":[],"layers":[],"activeLayer":1})";
    REQUIRE(infra::decode(no_layers).error() == FileError::InvalidDocument);
}

TEST_CASE("shapes survive a round trip through the clipboard format", "[format]") {
    const domain::Document document = sample();
    const auto layers = document.layers();
    const std::vector<domain::Shape> shapes = layers.front().shapes.to_vector();
    const auto decoded = infra::decode_shapes(infra::encode_shapes(shapes));
    REQUIRE(decoded.has_value());
    REQUIRE(*decoded == shapes);
    REQUIRE(infra::decode_shapes(infra::encode(document)).error() == FileError::NotBorbaDraw);
}

TEST_CASE("version 1 files still open as a single page", "[format]") {
    const QByteArray version_one = R"({
        "format": "borbadraw", "version": 1, "page": {"width": 210, "height": 297},
        "activeLayer": 1, "guides": [],
        "layers": [{"id": 1, "name": "Layer 1", "visibility": "visible", "lock": "unlocked", "shapes": [
            {"id": 2, "name": "", "kind": "rectangle", "transform": [1, 0, 0, 1, 0, 0],
             "style": {"fill": "#0074D9", "stroke": {"color": "#000000", "width": 0.35, "join": "miter", "cap": "butt"},
                       "opacity": 1},
             "visibility": "visible", "lock": "unlocked", "bounds": [0, 0, 10, 10], "cornerRadius": 0}]}]})";
    const auto document = infra::decode(version_one);
    REQUIRE(document.has_value());
    REQUIRE(document->sheets().size() == 1);
    const auto layers = document->layers();
    const auto& shape = layers.front().shapes.front();
    REQUIRE(domain::solid_color(shape.style.fill) == domain::brand::ELECTRIC_BLUE);
    REQUIRE(shape.style.stroke->dash == domain::DashStyle::Solid);
}

TEST_CASE("pasted instances of a symbol come back as plain groups", "[format]") {
    domain::Shape instance;
    instance.geometry = domain::GroupGeometry{
        {testing::rectangle({0, 0}, {2, 2})}, domain::ClipMode::None, domain::SymbolId{7}};
    const std::array shapes{instance};
    const auto pasted = infra::decode_shapes(infra::encode_shapes(shapes));
    REQUIRE(pasted);
    REQUIRE(pasted->size() == 1);
    const auto& group = std::get<domain::GroupGeometry>(pasted->front().geometry);
    REQUIRE_FALSE(group.symbol);
    REQUIRE(group.children.size() == 1);
}

TEST_CASE("outlines are saved as compact text that reads back exactly", "[format]") {
    domain::Document document = domain::Document::create(*domain::PageSize::of(100, 100), "Cut");
    constexpr double AWKWARD = 0.1 + 0.2;
    constexpr double TINY = 1e-300;
    constexpr double NEGATIVE = -123456.789012345;
    domain::Shape shape;
    shape.geometry = domain::PathGeometry{domain::Path{{domain::SubPath{
        {AWKWARD, TINY},
        {domain::LineSegment{{NEGATIVE, 1.0 / 3.0}},
         domain::CubicSegment{{1, 2}, {3.5, -4.25}, {AWKWARD, NEGATIVE}}},
        domain::Closure::Closed}}}};
    REQUIRE(document.insert(document.with_fresh_ids(std::move(shape))));
    const QByteArray bytes = infra::encode(document);
    REQUIRE(bytes.contains("\"L "));
    REQUIRE_FALSE(bytes.contains('\n')); // Compact: large drawings stay small.
    const auto decoded = infra::decode(bytes);
    REQUIRE(decoded);
    REQUIRE(decoded->layers().front().shapes == document.layers().front().shapes);
}

TEST_CASE("broken outline text is refused", "[format]") {
    domain::Document document = domain::Document::create(*domain::PageSize::of(100, 100), "Cut");
    domain::Shape shape;
    shape.geometry = domain::PathGeometry{domain::Path{
        {domain::SubPath{{0, 0}, {domain::LineSegment{{7, 9}}}, domain::Closure::Open}}}};
    REQUIRE(document.insert(document.with_fresh_ids(std::move(shape))));
    const QByteArray bytes = infra::encode(document);
    const QByteArray written = "\"L 7 9\"";
    REQUIRE(bytes.contains(written));
    const auto with_segments = [&](const char* segments) {
        return QByteArray{bytes}.replace(written, QByteArray{"\""} + segments + "\"");
    };
    REQUIRE(infra::decode(with_segments("L 1 2 C 1 2 3 4 5 6")));
    REQUIRE(infra::decode(with_segments("")));
    REQUIRE_FALSE(infra::decode(with_segments("L 1")));
    REQUIRE_FALSE(infra::decode(with_segments("Q 1 2")));
    REQUIRE_FALSE(infra::decode(with_segments("L 1 nan")));
}
