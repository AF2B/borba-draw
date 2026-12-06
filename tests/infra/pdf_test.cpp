#include <QFile>
#include <QTemporaryDir>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/infra/exporter.hpp"
#include "borba/draw/infra/pdf_import.hpp"

#include "support/shapes.hpp"

using namespace borba::draw;
using Catch::Matchers::WithinAbs;
using infra::FileError;

namespace {

constexpr double TOLERANCE_MM = 0.01;

/// A 100 × 100 mm page: a blue rectangle, a red stroked curve, a form drawn twice as big and
/// some text; the page itself sits in an object stream and one stream lies about its length.
const QByteArray HAND_MADE = R"pdf(%PDF-1.4
1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj
2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 283.4646 283.4646] >> endobj
4 0 obj << /Length 0 >> stream
q 0 0 1 rg 28.3465 28.3465 56.693 28.3465 re f Q
1 0 0 RG 2.83465 w 28.3465 141.732 m 85.0394 141.732 l
85.0394 198.425 85.0394 198.425 28.3465 198.425 c S
/Fm1 Do
BT /F1 12 Tf (ignored) Tj ET
endstream endobj
5 0 obj << /Type /XObject /Subtype /Form /BBox [0 0 10 10] /Matrix [2 0 0 2 141.732 0]
/Length 19 >> stream
0 g 0 0 10 10 re f
endstream endobj
6 0 obj << /Type /ObjStm /N 1 /First 4 >> stream
3 0 << /Type /Page /Parent 2 0 R /Contents 4 0 R /Resources << /XObject << /Fm1 5 0 R >> >> >>
endstream endobj
trailer << /Root 1 0 R >>
%%EOF
)pdf";

const domain::Shape& child(const std::vector<domain::Shape>& shapes, std::size_t index) {
    return std::get<domain::GroupGeometry>(shapes.front().geometry).children.at(index);
}

void require_box(const domain::Shape& shape, domain::Point min, domain::Point max) {
    const auto box = domain::bounds(shape);
    REQUIRE(box);
    REQUIRE_THAT(box->min.x, WithinAbs(min.x, TOLERANCE_MM));
    REQUIRE_THAT(box->min.y, WithinAbs(min.y, TOLERANCE_MM));
    REQUIRE_THAT(box->max.x, WithinAbs(max.x, TOLERANCE_MM));
    REQUIRE_THAT(box->max.y, WithinAbs(max.y, TOLERANCE_MM));
}

} // namespace

TEST_CASE("a PDF page becomes shapes in millimetres, y going down", "[pdf]") {
    const auto shapes = infra::import_pdf(HAND_MADE);
    REQUIRE(shapes);
    REQUIRE(shapes->size() == 1);
    REQUIRE(std::get<domain::GroupGeometry>(shapes->front().geometry).children.size() == 3);

    const domain::Shape& filled = child(*shapes, 0);
    require_box(filled, {10, 80}, {30, 90});
    REQUIRE(filled.style.fill == domain::Paint{domain::Color::rgb(0, 0, 255)});
    REQUIRE_FALSE(filled.style.stroke);

    const domain::Shape& curve = child(*shapes, 1);
    require_box(curve, {10, 30}, {30, 50});
    REQUIRE_FALSE(curve.style.fill);
    REQUIRE(curve.style.stroke);
    REQUIRE(curve.style.stroke->color == domain::Color::rgb(255, 0, 0));
    REQUIRE_THAT(curve.style.stroke->width, WithinAbs(1.0, TOLERANCE_MM));

    // 10 units scaled twice: 20 points, about 7.06 mm, at the bottom of the page.
    const double side = 20.0 * 25.4 / 72.0;
    require_box(child(*shapes, 2), {50, 100 - side}, {50 + side, 100});
}

TEST_CASE("what a PDF cannot give is a clear error", "[pdf]") {
    REQUIRE(infra::import_pdf("hello").error() == FileError::NotPdf);
    REQUIRE(
        infra::import_pdf("%!PS-Adobe-3.0 EPSF-3.0\n%%BoundingBox: 0 0 10 10\n").error() ==
        FileError::PostScript);
    QByteArray locked = HAND_MADE;
    locked.replace("trailer << /Root 1 0 R >>", "trailer << /Root 1 0 R /Encrypt 9 0 R >>");
    REQUIRE(infra::import_pdf(locked).error() == FileError::EncryptedPdf);
    REQUIRE(
        infra::import_pdf("%PDF-1.7\n1 0 obj << /Type /Catalog >> endobj\n").error() ==
        FileError::EmptyPdf);
    REQUIRE(
        infra::import_pdf_file(QStringLiteral("/nowhere/missing.pdf")).error() ==
        FileError::CannotRead);
}

TEST_CASE("a PDF printed by BorbaDraw reads back where it was drawn", "[pdf]") {
    domain::Document document = domain::Document::create(domain::PageSize::a4(), "L");
    domain::Shape box = testing::rectangle({10, 20}, {60, 40});
    box.style.fill = domain::Paint{domain::brand::ELECTRIC_BLUE};
    box.style.stroke.reset();
    REQUIRE(document.insert(document.with_fresh_ids(box)));
    QTemporaryDir folder;
    const QString path = folder.filePath(QStringLiteral("printed.pdf"));
    REQUIRE(infra::export_pdf(document, path));

    const auto shapes = infra::import_pdf_file(path);
    REQUIRE(shapes);
    REQUIRE(shapes->size() == 1);
    require_box(shapes->front(), {10, 20}, {60, 40});
    REQUIRE(shapes->front().style.fill == domain::Paint{domain::brand::ELECTRIC_BLUE});
}

#ifndef Q_OS_WIN
TEST_CASE("CorelDRAW files go through Inkscape when it is there", "[pdf]") {
    QTemporaryDir folder;
    const QString drawing = folder.filePath(QStringLiteral("star.cdr"));
    QFile cdr{drawing};
    REQUIRE(cdr.open(QIODevice::WriteOnly));
    cdr.write("RIFF fake CorelDRAW drawing");
    cdr.close();

    const QByteArray saved_path = qgetenv("PATH");
    qputenv("PATH", folder.path().toLocal8Bit());
    REQUIRE(infra::import_with_inkscape(drawing).error() == FileError::ConverterMissing);

    // A stand-in for Inkscape: writes a square wherever --export-filename points.
    const QString program = folder.filePath(QStringLiteral("inkscape"));
    QFile script{program};
    REQUIRE(script.open(QIODevice::WriteOnly));
    script.write(
        "#!/bin/sh\n"
        "for argument in \"$@\"; do case \"$argument\" in --export-filename=*)\n"
        "printf '<svg xmlns=\"http://www.w3.org/2000/svg\" width=\"20mm\" height=\"20mm\" "
        "viewBox=\"0 0 20 20\"><rect x=\"5\" y=\"5\" width=\"10\" height=\"10\"/></svg>' "
        "> \"${argument#--export-filename=}\";; esac; done\n");
    script.close();
    script.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    REQUIRE(infra::inkscape_program() == program);

    const auto shapes = infra::import_with_inkscape(drawing);
    qputenv("PATH", saved_path);
    REQUIRE(shapes);
    REQUIRE_FALSE(shapes->empty());
    const auto box = domain::bounds(shapes->front());
    REQUIRE(box);
    REQUIRE_THAT(box->width(), WithinAbs(10, TOLERANCE_MM));
}
#endif
