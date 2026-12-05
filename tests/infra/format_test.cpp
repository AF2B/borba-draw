#include <QTemporaryDir>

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

    domain::Shape text;
    text.geometry = domain::TextGeometry{
        {5, 5},
        "Olá\nBORBA.",
        {"Inter", 18, domain::FontWeight::Bold, domain::FontSlant::Italic},
        {20, 12}};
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
    group.geometry = domain::GroupGeometry{{curve, polygon, ellipse}};
    REQUIRE(document.insert(document.with_fresh_ids(group)));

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
    const auto& shapes = layers.front().shapes;
    const auto decoded = infra::decode_shapes(infra::encode_shapes(shapes));
    REQUIRE(decoded.has_value());
    REQUIRE(*decoded == shapes);
    REQUIRE(infra::decode_shapes(infra::encode(document)).error() == FileError::NotBorbaDraw);
}
