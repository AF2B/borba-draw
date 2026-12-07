#include <QFile>
#include <QImage>
#include <QPainter>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/domain/trace.hpp"
#include "borba/draw/infra/dxf.hpp"
#include "borba/draw/infra/exporter.hpp"
#include "borba/draw/infra/images.hpp"
#include "borba/draw/infra/qt_engines.hpp"
#include "borba/draw/infra/renderer.hpp"

#include "support/pictures.hpp"
#include "support/shapes.hpp"

using namespace borba::draw;
using Catch::Matchers::WithinAbs;

TEST_CASE("DXF export and import keep the geometry, y flipped back", "[dxf]") {
    domain::Document document = domain::Document::create(*domain::PageSize::of(100, 100), "Cut");
    REQUIRE(document.insert(document.with_fresh_ids(testing::rectangle({10, 20}, {30, 50}))));
    const QByteArray dxf = infra::encode_dxf(document);
    REQUIRE(dxf.contains("POLYLINE"));
    REQUIRE(dxf.contains("Cut"));
    const auto shapes = infra::decode_dxf(dxf);
    REQUIRE(shapes.has_value());
    REQUIRE(shapes->size() == 1);
    const auto box = domain::bounds(shapes->front());
    REQUIRE_THAT(box->width(), WithinAbs(20, 1e-6));
    REQUIRE_THAT(box->height(), WithinAbs(30, 1e-6));
}

TEST_CASE("DXF circles, lines and arcs are read", "[dxf]") {
    const QByteArray dxf = "0\nSECTION\n2\nENTITIES\n"
                           "0\nCIRCLE\n8\n0\n10\n0\n20\n0\n40\n5\n"
                           "0\nLINE\n8\n0\n10\n0\n20\n0\n11\n20\n21\n0\n"
                           "0\nARC\n8\n0\n10\n0\n20\n0\n40\n5\n50\n0\n51\n90\n"
                           "0\nENDSEC\n0\nEOF\n";
    const auto shapes = infra::decode_dxf(dxf);
    REQUIRE(shapes.has_value());
    REQUIRE(shapes->size() == 3);
    REQUIRE(domain::kind_of(shapes->front().geometry) == domain::ShapeKind::Ellipse);
    REQUIRE(infra::decode_dxf("garbage").error() == infra::FileError::Malformed);
}

TEST_CASE("DXF bulges, ellipses, splines, blocks and hatches are read", "[dxf]") {
    const QByteArray dxf =
        "0\nSECTION\n2\nBLOCKS\n"
        "0\nBLOCK\n2\nBOLT\n10\n0\n20\n0\n"
        "0\nCIRCLE\n10\n0\n20\n0\n40\n1\n"
        "0\nENDBLK\n"
        "0\nENDSEC\n"
        "0\nSECTION\n2\nENTITIES\n"
        // A half-moon: a straight segment and a semicircle (bulge 1).
        "0\nLWPOLYLINE\n90\n2\n70\n1\n10\n0\n20\n0\n42\n1\n10\n10\n20\n0\n"
        "0\nELLIPSE\n10\n50\n20\n0\n11\n10\n21\n0\n40\n0.5\n41\n0\n42\n6.283185\n"
        "0\nSPLINE\n71\n3\n40\n0\n40\n0\n40\n0\n40\n0\n40\n1\n40\n1\n40\n1\n40\n1\n"
        "10\n0\n20\n20\n10\n10\n20\n30\n10\n20\n20\n30\n10\n30\n20\n20\n"
        "0\nINSERT\n2\nBOLT\n10\n100\n20\n0\n41\n2\n42\n2\n"
        "0\nHATCH\n91\n1\n92\n2\n72\n0\n73\n1\n93\n3\n10\n0\n20\n-10\n10\n10\n20\n-10\n"
        "10\n5\n20\n-20\n97\n0\n"
        "0\nENDSEC\n0\nEOF\n";
    const auto shapes = infra::decode_dxf(dxf);
    REQUIRE(shapes.has_value());
    REQUIRE(shapes->size() == 5);
    const auto moon = domain::bounds(shapes->at(0));
    REQUIRE_THAT(moon->width(), WithinAbs(10, 1e-6));
    REQUIRE_THAT(moon->height(), WithinAbs(5, 0.05));
    REQUIRE_THAT(domain::bounds(shapes->at(1))->width(), WithinAbs(20, 0.05));
    REQUIRE_THAT(domain::bounds(shapes->at(2))->height(), WithinAbs(7.5, 0.1));
    REQUIRE(domain::kind_of(shapes->at(3).geometry) == domain::ShapeKind::Group);
    REQUIRE_THAT(domain::bounds(shapes->at(3))->width(), WithinAbs(4, 1e-6));
    REQUIRE(domain::solid_color(shapes->at(4).style.fill) == domain::brand::BLACK);
}

TEST_CASE("print PDFs have one page per sheet and room for bleed and marks", "[pdf]") {
    domain::Document document = domain::Document::create(*domain::PageSize::of(50, 50), "L");
    document.add_sheet("Back", "L");
    const QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("print.pdf"));
    const infra::PrintOptions options{3.0, infra::CropMarks::Corners, infra::PdfColors::Cmyk};
    REQUIRE(infra::export_pdf(document, path, options));
    QFile file{path};
    REQUIRE(file.open(QIODevice::ReadOnly));
    const QByteArray pdf = file.readAll();
    REQUIRE(pdf.count("/Type /Page\n") + pdf.count("/Type /Page ") + pdf.count("/Type/Page") >= 2);
}

TEST_CASE("images load at their physical size and trace into ink outlines", "[images]") {
    const QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("dot.png"));
    QImage image{20, 10, QImage::Format_ARGB32};
    image.fill(Qt::white);
    for (int y = 2; y < 8; ++y) {
        for (int x = 2; x < 8; ++x) {
            image.setPixelColor(x, y, Qt::black);
        }
    }
    image.setDotsPerMeterX(3780);
    image.setDotsPerMeterY(3780);
    REQUIRE(image.save(path));
    const auto shape = infra::load_image(path);
    REQUIRE(shape.has_value());
    const auto& geometry = std::get<domain::ImageGeometry>(shape->geometry);
    REQUIRE_THAT(geometry.bounds.width(), WithinAbs(20 * 25.4 / 96.0, 0.01));
    const domain::Bitmap bitmap = infra::bitmap_of(geometry.data, infra::DEFAULT_TRACE_THRESHOLD);
    const domain::Path traced = domain::trace(bitmap, 1.0, 0.5);
    REQUIRE(traced.subpaths.size() == 1);
    REQUIRE(domain::bounds(traced)->min == domain::Point{2, 2});
    REQUIRE(
        infra::load_image(directory.filePath(QStringLiteral("none.png"))).error() ==
        infra::FileError::CannotRead);
}

TEST_CASE("strokes become filled areas and dashes have patterns", "[stroke]") {
    const infra::QtPathAlgebra algebra;
    const domain::Path line{
        {domain::SubPath{{0, 0}, {domain::LineSegment{{10, 0}}}, domain::Closure::Open}}};
    domain::Stroke pen;
    pen.width = 2.0;
    const auto area = domain::bounds(algebra.stroked(line, pen));
    REQUIRE(area.has_value());
    REQUIRE_THAT(area->height(), WithinAbs(2.0, 1e-6));
    REQUIRE(infra::dash_pattern(domain::DashStyle::Solid).isEmpty());
    REQUIRE(infra::dash_pattern(domain::DashStyle::DashDot).size() == 4);
}

TEST_CASE("texts can be aligned and set along a path", "[text]") {
    domain::TextGeometry text{{0, 0}, "ab\nabcdef", {"Inter", 12, {}, {}}, {}, {}, std::nullopt};
    text.layout.alignment = domain::TextAlignment::Right;
    const QRectF right = infra::text_path(text).boundingRect();
    text.layout.alignment = domain::TextAlignment::Left;
    const QRectF left = infra::text_path(text).boundingRect();
    REQUIRE_THAT(right.right(), WithinAbs(left.right(), 0.5));
    text.along = domain::Path{
        {domain::SubPath{{0, 50}, {domain::LineSegment{{200, 50}}}, domain::Closure::Open}}};
    REQUIRE(infra::text_path(text).boundingRect().center().y() < 51.0);
    REQUIRE(infra::dimension_label({{0, 0}, {30, 40}, 5}) == QStringLiteral("50.0 mm"));
}

TEST_CASE("life-size printing writes one PDF page per sheet", "[pdf]") {
    domain::Document document = domain::Document::create(*domain::PageSize::of(400, 300), "L");
    const QTemporaryDir directory;
    const QString path = directory.filePath(QStringLiteral("tiles.pdf"));
    const auto written = infra::export_tiled_pdf(
        document, path, {{0, 0}, {400, 300}}, infra::TileOptions{{210, 297}, 8, 10});
    REQUIRE(written.has_value());
    REQUIRE(*written == 4);
    QFile file{path};
    REQUIRE(file.open(QIODevice::ReadOnly));
    REQUIRE(file.size() > 0);
}

TEST_CASE("a piece inside a group can be left out of painting", "[render]") {
    domain::Document document = domain::Document::create(*domain::PageSize::of(100, 100), "Cut");
    domain::Shape group;
    group.geometry = domain::GroupGeometry{
        .children = {testing::rectangle({0, 0}, {40, 40}), testing::rectangle({60, 0}, {100, 40})},
        .clip = domain::ClipMode::None,
        .symbol = std::nullopt};
    group = document.with_fresh_ids(std::move(group));
    const domain::ShapeId hidden =
        std::get<domain::GroupGeometry>(group.geometry).children.back().id;
    REQUIRE(document.insert(group));

    constexpr int SIDE = 100;
    constexpr domain::Point KEPT{20, 20};
    constexpr domain::Point LEFT_OUT{80, 20};
    const auto paint = [&](bool wireframe) {
        QImage image{SIDE, SIDE, QImage::Format_ARGB32_Premultiplied};
        image.fill(Qt::white);
        QPainter painter{&image};
        const auto include = [hidden](const domain::Shape& shape, const QTransform& /*device*/) {
            return shape.id != hidden;
        };
        wireframe ? infra::paint_wireframe(painter, document, include)
                  : infra::paint_layers(painter, document, include);
        return image;
    };
    const QImage filled = paint(false);
    REQUIRE(filled.pixelColor(static_cast<int>(KEPT.x), static_cast<int>(KEPT.y)) != Qt::white);
    REQUIRE(
        filled.pixelColor(static_cast<int>(LEFT_OUT.x), static_cast<int>(LEFT_OUT.y)) == Qt::white);
    const QImage lines = paint(true);
    REQUIRE(lines.pixelColor(40, 20) != Qt::white);
    REQUIRE(lines.pixelColor(60, 20) == Qt::white);
}

TEST_CASE("painting in strips on several threads matches painting at once", "[render]") {
    domain::Document document = domain::Document::create(*domain::PageSize::of(100, 100), "Cut");
    constexpr int SHAPES = 40;
    for (int index = 0; index < SHAPES; ++index) {
        const double offset = 2.0 * index;
        domain::Shape shape = testing::rectangle({offset, offset / 2}, {offset + 15, offset + 9});
        shape.transform = domain::Transform::rotation(domain::Angle::from_degrees(index), {50, 50});
        REQUIRE(document.insert(document.with_fresh_ids(std::move(shape))));
    }
    constexpr int SIDE = 333; // Not a multiple of the strip count.
    constexpr double SCALE = 3.0;
    constexpr int THREADS = 4;
    const auto paint = [&](int threads) {
        QImage image{SIDE, SIDE, QImage::Format_ARGB32_Premultiplied};
        image.fill(Qt::transparent);
        infra::paint_in_strips(image, threads, [&](QPainter& painter, const QRegion& /*strip*/) {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.scale(SCALE, SCALE);
            infra::paint_layers(painter, document);
        });
        return image;
    };
    REQUIRE(testing::alike(paint(THREADS), paint(1)));
    REQUIRE(infra::painting_threads() >= 1);
}
