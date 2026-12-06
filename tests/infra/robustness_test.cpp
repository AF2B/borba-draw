// Hostile and damaged input: every reader and algorithm must refuse or cope, never crash.
// Mutations are deterministic (fixed seeds), so a failure always reproduces.
#include <random>
#include <stop_token>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/domain/curve_fit.hpp"
#include "borba/draw/domain/fabrication.hpp"
#include "borba/draw/domain/vectorize.hpp"
#include "borba/draw/domain/warp.hpp"
#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/infra/dxf.hpp"
#include "borba/draw/infra/pdf_import.hpp"
#include "borba/draw/infra/svg_import.hpp"
#include "borba/draw/infra/svg_path_data.hpp"

using namespace borba::draw;

namespace {

constexpr int MUTANTS = 400;
constexpr std::uint32_t SEED = 20261206;

const QByteArray SVG_SAMPLE = R"svg(<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 100 100">
<style>.a{fill:#f00}</style><defs><linearGradient id="g"><stop offset="0"/><stop offset="1"
stop-color="#fff"/></linearGradient><clipPath id="c"><circle r="5"/></clipPath>
<symbol id="s"><rect width="2" height="2"/></symbol></defs>
<g transform="rotate(30 5 5) scale(2)" clip-path="url(#c)"><use href="#s" x="3"/>
<path class="a" d="M0 0 C10 10 20 0 30 10 A5 5 0 1 1 40 40 Q 50 50 60 40 T 80 80 Z"/>
<text x="1" y="9"><tspan x="1">a</tspan><tspan dy="2">b</tspan></text></g>
<polygon points="1,1 9,1 5,9" fill="url(#g)"/></svg>)svg";

const QByteArray DXF_SAMPLE =
    "0\nSECTION\n2\nBLOCKS\n0\nBLOCK\n2\nB\n10\n0\n20\n0\n0\nCIRCLE\n10\n0\n20\n0\n40\n1\n"
    "0\nENDBLK\n0\nENDSEC\n0\nSECTION\n2\nENTITIES\n"
    "0\nLWPOLYLINE\n70\n1\n10\n0\n20\n0\n42\n1\n10\n10\n20\n0\n"
    "0\nSPLINE\n71\n3\n40\n0\n40\n0\n40\n0\n40\n0\n40\n1\n40\n1\n40\n1\n40\n1\n"
    "10\n0\n20\n0\n10\n1\n20\n1\n10\n2\n20\n1\n10\n3\n20\n0\n"
    "0\nELLIPSE\n10\n5\n20\n5\n11\n3\n21\n0\n40\n0.5\n"
    "0\nINSERT\n2\nB\n10\n9\n20\n9\n41\n2\n42\n2\n50\n45\n"
    "0\nHATCH\n91\n1\n92\n1\n93\n2\n72\n1\n10\n0\n20\n0\n11\n5\n21\n5\n72\n2\n10\n5\n20\n5\n40\n2\n"
    "50\n0\n51\n180\n73\n0\n97\n0\n"
    "0\nENDSEC\n0\nEOF\n";

const QByteArray PDF_SAMPLE = R"pdf(%PDF-1.5
1 0 obj << /Type /Catalog /Pages 2 0 R >> endobj
2 0 obj << /Type /Pages /Kids [3 0 R] /Count 1 /MediaBox [0 0 200 200] >> endobj
3 0 obj << /Type /Page /Parent 2 0 R /Contents [4 0 R 4 0 R] /Resources << /XObject << /F 5 0 R
/I 6 0 R >> /ColorSpace << /C [/Indexed /DeviceRGB 1 <FF000000FF00>] /S [/Separation /Cut
/DeviceCMYK 7 0 R] >> >> >> endobj
4 0 obj << /Length 98 /Filter /ASCIIHexDecode >> stream
712030203020726720313020313020353020353020726520662051202f4620446f
202f4920446f20
endstream endobj
5 0 obj << /Subtype /Form /Matrix [1 0 0 1 5 5] /Resources << /XObject << /F 5 0 R >> >>
/Length 40 >> stream
/C cs 1 sc 0 0 m 9 9 l 0 9 9 0 5 5 c h B /F Do /S CS 0.5 SCN 2 w s
endstream endobj
6 0 obj << /Subtype /Image /Width 2 /Height 1 /ColorSpace /DeviceRGB /BitsPerComponent 8
/Length 6 >> stream
)pdf"
                              "\xFF\x01\x01\x01\xFF\x01"
                              R"pdf(
endstream endobj
trailer << /Root 1 0 R >>
)pdf";

/// The sample with a few bytes flipped, dropped, duplicated or cut off.
QByteArray mutant(const QByteArray& sample, std::mt19937& random) {
    QByteArray bytes = sample;
    std::uniform_int_distribution<int> kind{0, 4};
    std::uniform_int_distribution<int> edits{1, 8};
    for (int edit = edits(random); edit > 0 && !bytes.isEmpty(); --edit) {
        std::uniform_int_distribution<qsizetype> at{0, bytes.size() - 1};
        const qsizetype where = at(random);
        switch (kind(random)) {
        case 0:
            bytes[where] = static_cast<char>(random());
            break;
        case 1:
            bytes.remove(where, std::min<qsizetype>(16, bytes.size() - where));
            break;
        case 2:
            bytes.insert(where, bytes.mid(where, 12));
            break;
        case 3:
            bytes.truncate(where);
            break;
        default:
            bytes.insert(where, "-1e308");
            break;
        }
    }
    return bytes;
}

} // namespace

TEST_CASE(
    "damaged SVG, DXF, PDF, path data and documents never crash the readers", "[robustness]") {
    REQUIRE(infra::import_pdf(PDF_SAMPLE).has_value());
    std::mt19937 random{SEED};
    for (int index = 0; index < MUTANTS; ++index) {
        (void)infra::import_svg(mutant(SVG_SAMPLE, random));
        (void)infra::decode_dxf(mutant(DXF_SAMPLE, random));
        (void)infra::import_pdf(mutant(PDF_SAMPLE, random));
        (void)infra::parse_path_data(
            mutant("M0 0 L10 -5e3 c1 2 3 4 5 6 a 1 2 3 1 0 9 9 z m.5.5h1v1", random).toStdString());
    }
    SUCCEED();
}

TEST_CASE("damaged documents never crash the reader", "[robustness]") {
    std::mt19937 random{SEED + 1};
    domain::Document document = domain::Document::create(domain::PageSize::a4(), "L");
    domain::Shape box;
    box.geometry = domain::RectangleGeometry{{{1, 1}, {9, 9}}, 2.0};
    box.style.fill = domain::Gradient{};
    (void)document.insert(document.with_fresh_ids(box));
    domain::Shape text;
    text.geometry =
        domain::TextGeometry{{1, 1}, "abc\ndef", {"Inter", 12, {}, {}}, {}, {}, std::nullopt};
    (void)document.insert(document.with_fresh_ids(text));
    const QByteArray sample = infra::encode(document);
    REQUIRE(infra::decode(sample).has_value());
    for (int index = 0; index < MUTANTS; ++index) {
        (void)infra::decode(mutant(sample, random));
        (void)infra::decode_shapes(mutant(sample, random));
    }
    SUCCEED();
}

TEST_CASE("algorithms cope with degenerate and random input", "[robustness]") {
    std::mt19937 random{SEED + 2};
    std::uniform_real_distribution<double> coordinate{-50.0, 50.0};
    std::uniform_int_distribution<int> small{0, 12};
    for (int round = 0; round < MUTANTS / 4; ++round) {
        std::vector<domain::Point> points(static_cast<std::size_t>(small(random)));
        for (domain::Point& point : points) {
            point = {coordinate(random), coordinate(random)};
        }
        // Repeated points are the classic trap of curve fitting.
        if (!points.empty()) {
            points.push_back(points.back());
        }
        (void)domain::fit_curve(points, std::nullopt, std::nullopt, 0.1);
        (void)domain::fit_curve(points, domain::Vector{}, domain::Vector{}, 0.0);

        domain::Path path;
        if (points.size() >= 2) {
            domain::SubPath subpath{points.front(), {}, domain::Closure::Closed};
            for (std::size_t index = 1; index < points.size(); ++index) {
                subpath.segments.emplace_back(domain::LineSegment{points[index]});
            }
            path.subpaths.push_back(subpath);
        }
        const std::array outlines{path};
        (void)domain::production_figures(outlines);
        (void)domain::gcode(
            outlines, {{0, 0}, {0, 0}}, domain::GcodeOptions{100, 0, 5, "M3", "M5", 0.1});
        (void)domain::bridge_bars(path, 0.0);
        (void)domain::cleaned_for_cutting(path, 0.0);
        (void)domain::enveloped(path, {{0, 0}, {0, 0}}, domain::Envelope::of({{0, 0}, {0, 0}}));
        (void)domain::blended(path, domain::Path{}, 3);
        (void)domain::blended(path, path, 2);

        std::vector<domain::Size> boxes;
        for (int item = small(random); item > 0; --item) {
            boxes.push_back({std::abs(coordinate(random)), std::abs(coordinate(random))});
        }
        (void)domain::nest(boxes, {0, 0}, 0, true);
        (void)domain::nest(boxes, {100, 100}, -5, true);

        const domain::Quad flat{
            points.empty() ? domain::Point{} : points.front(),
            domain::Point{},
            domain::Point{},
            domain::Point{}};
        (void)domain::homography(flat, flat);
    }
    const domain::Raster tiny{1, 1, {domain::Rgba{0, 0, 0, 255}}};
    const domain::Raster empty{};
    for (const domain::TracePreset preset : domain::TRACE_PRESETS) {
        (void)domain::vectorize(tiny, domain::preset_settings(preset), {});
        (void)domain::vectorize(empty, domain::preset_settings(preset), {});
    }
    (void)domain::straightened(
        tiny, {domain::Point{}, domain::Point{}, domain::Point{}, domain::Point{}}, 3, 3);
    (void)domain::straightened(
        empty,
        {domain::Point{0, 0}, domain::Point{1, 0}, domain::Point{1, 1}, domain::Point{0, 1}},
        0,
        0);
    (void)domain::region_at(tiny, 5, 5, 50);
    (void)domain::median_filtered(tiny, 3);
    (void)domain::downscaled(tiny, 0);
    SUCCEED();
}
