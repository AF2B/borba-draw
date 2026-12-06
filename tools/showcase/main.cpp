// Builds the README showcase with the real BorbaDraw engine: every shape goes through the same
// editor commands the interface uses (PowerClip, arrays, boolean shaping, contours, text on a
// path, dimensions), then the drawing is saved as .bdraw and rendered to PNG.
//
// Usage: borbadraw_showcase <fonts folder> <output .bdraw> <output .png>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QString>
#include <array>
#include <cstdio>
#include <numbers>
#include <optional>
#include <string>
#include <vector>

#include "borba/draw/application/editor.hpp"
#include "borba/draw/domain/arrange.hpp"
#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/infra/exporter.hpp"
#include "borba/draw/infra/qt_engines.hpp"

namespace {

using namespace borba::draw;
using domain::Point;
using domain::Rect;
using domain::Shape;
using domain::ShapeId;
namespace brand = domain::brand;

constexpr int EXPECTED_ARGUMENTS = 4;
constexpr int RENDER_DPI = 110;
constexpr double PAGE_WIDTH_MM = 420.0;
constexpr double PAGE_HEIGHT_MM = 297.0;
constexpr Point HERO_CENTER{300.0, 146.0};
constexpr double HERO_RADIUS = 78.0;
constexpr double RAY_INNER = 88.0;
constexpr double RAY_OUTER = 112.0;
constexpr double RAY_WIDTH = 2.2;
constexpr int RAY_COUNT = 48;
constexpr double TEXT_PATH_RADIUS = 122.0;
constexpr double GRID_STEP_MM = 20.0;
constexpr double HAIRLINE_MM = 0.18;
constexpr double LINE_MM = 0.6;
constexpr double DIMENSION_OFFSET_MM = 12.0;
constexpr double CONTOUR_MM = 3.0;
constexpr double SWATCH_MM = 11.0;
constexpr double SWATCH_STEP_MM = 14.0;
constexpr auto SANS = "Inter";
constexpr auto MONO = "JetBrains Mono";
constexpr std::array FONT_FILES{"Inter.ttf", "Inter-Italic.ttf", "JetBrainsMono.ttf"};

/// Runs editor commands and remembers the first one that failed.
class Builder {
public:
    Builder(const domain::PathAlgebra& algebra, const domain::TextEngine& text)
        : editor_(
              algebra,
              text,
              domain::Document::create(
                  *domain::PageSize::of(PAGE_WIDTH_MM, PAGE_HEIGHT_MM), "Showcase")) {}

    application::Editor& editor() {
        return editor_;
    }

    [[nodiscard]] bool failed() const {
        return failed_step_.has_value();
    }

    [[nodiscard]] const std::string& failed_step() const {
        return *failed_step_;
    }

    template <class Value>
    void check(const application::EditResult<Value>& result, const char* step) {
        if (!result && !failed_step_) {
            failed_step_ = step;
        }
    }

    ShapeId add(Shape shape, const char* step) {
        const auto added = editor_.add(std::move(shape));
        check(added, step);
        return added.value_or(ShapeId{});
    }

    /// The selection after the last command, as a list.
    std::vector<ShapeId> selected() const {
        return {editor_.selection().ids().begin(), editor_.selection().ids().end()};
    }

private:
    application::Editor editor_;
    std::optional<std::string> failed_step_;
};

domain::Style filled(domain::Paint paint) {
    domain::Style style;
    style.fill = std::move(paint);
    style.stroke.reset();
    return style;
}

domain::Style outlined(domain::Color color, double width) {
    domain::Style style;
    style.fill.reset();
    style.stroke = domain::Stroke{color, width, domain::LineJoin::Round, domain::LineCap::Round};
    return style;
}

Shape shape_of(domain::Geometry geometry, domain::Style style) {
    return Shape{{}, {}, std::move(geometry), {}, std::move(style), {}, {}};
}

Rect circle(Point center, double radius) {
    return {center - domain::Vector{radius, radius}, center + domain::Vector{radius, radius}};
}

Shape text_shape(
    Point origin,
    const char* content,
    const char* family,
    double size,
    domain::FontWeight weight,
    domain::Color color) {
    return shape_of(
        domain::TextGeometry{origin, content, {family, size, weight, {}}, {}, {}, std::nullopt},
        filled(color));
}

domain::Path line(Point from, Point to) {
    return domain::Path{{domain::SubPath{from, {domain::LineSegment{to}}, domain::Closure::Open}}};
}

domain::Path wave(double top, double amplitude) {
    const double left = HERO_CENTER.x - HERO_RADIUS - 10.0;
    const double right = HERO_CENTER.x + HERO_RADIUS + 10.0;
    const double third = (right - left) / 3.0;
    return domain::Path{{domain::SubPath{
        {left, top},
        {domain::CubicSegment{
            {left + third, top - amplitude},
            {left + (2.0 * third), top + amplitude},
            {right, top}}},
        domain::Closure::Open}}};
}

void background(Builder& builder) {
    domain::Gradient night;
    night.kind = domain::GradientKind::Radial;
    night.start = {0.72, 0.48};
    night.end = {1.25, 1.1};
    night.stops = {{0.0, brand::POPOVER}, {0.55, brand::MIDNIGHT}, {1.0, brand::BLACK}};
    Shape sky = shape_of(
        domain::RectangleGeometry{{{}, {PAGE_WIDTH_MM, PAGE_HEIGHT_MM}}, 0.0}, filled(night));
    builder.add(std::move(sky), "background");

    domain::Style grid = outlined(brand::MUTED, HAIRLINE_MM);
    grid.opacity = *domain::Opacity::of(0.7);
    builder.add(
        shape_of(
            domain::PathGeometry{line({GRID_STEP_MM, 0.0}, {GRID_STEP_MM, PAGE_HEIGHT_MM})}, grid),
        "grid column");
    std::vector<domain::Transform> columns;
    for (const domain::Vector offset : domain::grid_array(
             1, static_cast<int>(PAGE_WIDTH_MM / GRID_STEP_MM) - 1, {GRID_STEP_MM, 0.0})) {
        columns.push_back(domain::Transform::translation(offset));
    }
    builder.check(builder.editor().array_selection(columns), "grid columns");
    builder.add(
        shape_of(
            domain::PathGeometry{line({0.0, GRID_STEP_MM}, {PAGE_WIDTH_MM, GRID_STEP_MM})}, grid),
        "grid row");
    std::vector<domain::Transform> rows;
    for (const domain::Vector offset : domain::grid_array(
             static_cast<int>(PAGE_HEIGHT_MM / GRID_STEP_MM) - 1, 1, {0.0, GRID_STEP_MM})) {
        rows.push_back(domain::Transform::translation(offset));
    }
    builder.check(builder.editor().array_selection(rows), "grid rows");
}

void sunburst(Builder& builder) {
    domain::Gradient beam;
    beam.start = {domain::HALFWAY, 1.0};
    beam.end = {domain::HALFWAY, 0.0};
    beam.stops = {{0.0, brand::ELECTRIC_BLUE.with_alpha(0)}, {1.0, brand::ELECTRIC_BLUE}};
    const Rect ray{
        {HERO_CENTER.x - (RAY_WIDTH * domain::HALFWAY), HERO_CENTER.y - RAY_OUTER},
        {HERO_CENTER.x + (RAY_WIDTH * domain::HALFWAY), HERO_CENTER.y - RAY_INNER}};
    builder.add(
        shape_of(domain::RectangleGeometry{ray, RAY_WIDTH * domain::HALFWAY}, filled(beam)), "ray");
    builder.check(
        builder.editor().array_selection(
            domain::circular_array(RAY_COUNT, HERO_CENTER, domain::Angle::from_degrees(360.0))),
        "sunburst");
}

void powerclip_hero(Builder& builder) {
    domain::Gradient sea;
    sea.start = {0.0, 0.0};
    sea.end = {1.0, 1.0};
    sea.stops = {{0.0, brand::ELECTRIC_BLUE}, {0.6, brand::POPOVER}, {1.0, brand::MIDNIGHT}};
    std::vector<ShapeId> contents;
    contents.push_back(builder.add(
        shape_of(
            domain::RectangleGeometry{circle(HERO_CENTER, HERO_RADIUS + 10.0), 0.0}, filled(sea)),
        "hero fill"));
    for (int index = 0; index < 9; ++index) {
        const double top = HERO_CENTER.y - 60.0 + (index * 15.0);
        domain::Style stroke = outlined(brand::WHITE, index % 3 == 0 ? LINE_MM : HAIRLINE_MM * 2.0);
        stroke.opacity = *domain::Opacity::of(0.35 + (0.07 * index));
        contents.push_back(builder.add(
            shape_of(domain::PathGeometry{wave(top, 18.0 + (index * 2.0))}, stroke), "hero wave"));
    }
    contents.push_back(builder.add(
        text_shape(
            {HERO_CENTER.x - 40.0, HERO_CENTER.y - 42.0},
            "B",
            SANS,
            220.0,
            domain::FontWeight::Bold,
            brand::WHITE.with_alpha(40)),
        "hero letter"));
    contents.push_back(builder.add(
        shape_of(
            domain::EllipseGeometry{circle(HERO_CENTER, HERO_RADIUS)}, filled(brand::MIDNIGHT)),
        "hero frame"));
    builder.editor().select(contents);
    builder.check(builder.editor().powerclip_selection(), "PowerClip");
    builder.add(
        shape_of(
            domain::EllipseGeometry{circle(HERO_CENTER, HERO_RADIUS)},
            outlined(brand::WHITE, LINE_MM)),
        "hero ring");
}

/// The upper half of a circle, left to right, so that text set on it reads upright.
domain::Path upper_arc(Point center, double radius) {
    constexpr double kappa = 0.5522847498307936;
    const double handle = radius * kappa;
    const Point left{center.x - radius, center.y};
    const Point top{center.x, center.y - radius};
    const Point right{center.x + radius, center.y};
    return domain::Path{{domain::SubPath{
        left,
        {domain::CubicSegment{{left.x, left.y - handle}, {top.x - handle, top.y}, top},
         domain::CubicSegment{{top.x + handle, top.y}, {right.x, right.y - handle}, right}},
        domain::Closure::Open}}};
}

void text_on_circle(Builder& builder) {
    builder.add(
        shape_of(
            domain::EllipseGeometry{circle(HERO_CENTER, TEXT_PATH_RADIUS - 4.0)},
            outlined(brand::MUTED, HAIRLINE_MM)),
        "text ring");
    domain::Style invisible;
    invisible.fill.reset();
    invisible.stroke.reset();
    const ShapeId track = builder.add(
        shape_of(domain::PathGeometry{upper_arc(HERO_CENTER, TEXT_PATH_RADIUS)}, invisible),
        "text track");
    domain::Shape label = text_shape(
        {},
        "VECTOR  ·  PRECISION  ·  GRADIENTS  ·  POWERCLIP  ·  TEXT ON PATH  ·  PRINT  ·  DXF  ·  "
        "TRACE",
        MONO,
        10.0,
        domain::FontWeight::Regular,
        brand::GREY);
    const ShapeId text = builder.add(std::move(label), "circular text");
    builder.check(builder.editor().fit_text_to_path(text, track), "text on path");
}

void dimension(Builder& builder) {
    domain::Style style = outlined(brand::GREY, HAIRLINE_MM * 1.5);
    builder.add(
        shape_of(
            domain::DimensionGeometry{
                {HERO_CENTER.x - HERO_RADIUS, HERO_CENTER.y + HERO_RADIUS},
                {HERO_CENTER.x + HERO_RADIUS, HERO_CENTER.y + HERO_RADIUS},
                DIMENSION_OFFSET_MM},
            style),
        "dimension");
}

void title(Builder& builder) {
    builder.add(
        text_shape(
            {28.0, 30.0},
            "BORBADRAW  3.0  ·  VECTOR ILLUSTRATION",
            MONO,
            11.0,
            domain::FontWeight::Regular,
            brand::ELECTRIC_BLUE),
        "kicker");
    builder.add(
        text_shape(
            {26.0, 42.0},
            "Vector,\nprecisely.",
            SANS,
            62.0,
            domain::FontWeight::Bold,
            brand::WHITE),
        "headline");
    domain::Shape body = text_shape(
        {28.0, 104.0},
        "Pages, gradients and PowerClip.\nText typed on the canvas or set on any path.\nKnife, "
        "eraser, contours and boolean shaping.\nBitmap tracing, print PDF with bleed and "
        "CMYK,\nDXF for plotters and lasers.",
        SANS,
        12.0,
        domain::FontWeight::Regular,
        brand::GREY);
    const ShapeId text = builder.add(std::move(body), "body");
    builder.check(
        builder.editor().set_text_layout(text, {domain::TextAlignment::Left, 100.0, 1.45}),
        "body spacing");
}

ShapeId pair(Builder& builder, Point at, domain::BooleanOperation operation, bool circles) {
    const Shape first =
        circles ? shape_of(domain::EllipseGeometry{circle(at, 16.0)}, filled(brand::WHITE))
                : shape_of(
                      domain::RectangleGeometry{
                          {at - domain::Vector{16.0, 16.0}, at + domain::Vector{16.0, 16.0}}, 3.0},
                      filled(brand::WHITE));
    const ShapeId back = builder.add(first, "shaping back");
    const ShapeId front = builder.add(
        shape_of(
            domain::EllipseGeometry{circle(at + domain::Vector{14.0, -12.0}, 15.0)},
            filled(brand::WHITE)),
        "shaping front");
    builder.editor().select({back, front});
    builder.check(builder.editor().combine_selection(operation), "shaping");
    return back;
}

void label(Builder& builder, Point at, const char* text) {
    builder.add(text_shape(at, text, MONO, 7.5, domain::FontWeight::Regular, brand::GREY), "label");
}

void shaping_row(Builder& builder) {
    const double row = 202.0;
    const ShapeId weld = pair(builder, {50.0, row}, domain::BooleanOperation::Union, false);
    builder.check(builder.editor().set_fill(brand::ELECTRIC_BLUE), "weld colour");
    builder.check(builder.editor().offset_selection(CONTOUR_MM), "contour");
    builder.check(builder.editor().set_fill(std::nullopt), "contour fill");
    builder.check(builder.editor().set_stroke_color(brand::ELECTRIC_BLUE), "contour stroke");
    builder.check(builder.editor().set_stroke_dash(domain::DashStyle::Dot), "contour dots");
    static_cast<void>(weld);
    pair(builder, {104.0, row}, domain::BooleanOperation::Subtract, false);
    builder.check(builder.editor().set_fill(brand::WHITE), "trim colour");
    pair(builder, {158.0, row}, domain::BooleanOperation::Intersect, true);
    builder.check(builder.editor().set_fill(brand::STATUS_OK), "intersect colour");
    label(builder, {34.0, row + 26.0}, "WELD + CONTOUR");
    label(builder, {96.0, row + 26.0}, "TRIM");
    label(builder, {150.0, row + 26.0}, "INTERSECT");
}

void swoosh(Builder& builder) {
    domain::Style style = outlined(brand::ELECTRIC_BLUE, LINE_MM);
    style.stroke->dash = domain::DashStyle::Dash;
    style.stroke->end_marker = domain::Marker::Arrow;
    style.stroke->start_marker = domain::Marker::Circle;
    const domain::Path path{{domain::SubPath{
        {28.0, 252.0},
        {domain::CubicSegment{{120.0, 232.0}, {200.0, 282.0}, {300.0, 256.0}},
         domain::CubicSegment{{340.0, 246.0}, {370.0, 262.0}, {392.0, 248.0}}},
        domain::Closure::Open}}};
    builder.add(shape_of(domain::PathGeometry{path}, style), "swoosh");
}

void palette(Builder& builder) {
    double x = 228.0;
    for (const auto& swatch : brand::SWATCHES) {
        domain::Style style = filled(swatch.color);
        style.stroke = domain::Stroke{brand::MUTED, HAIRLINE_MM, {}, {}};
        builder.add(
            shape_of(
                domain::RectangleGeometry{{{x, 268.0}, {x + SWATCH_MM, 268.0 + SWATCH_MM}}, 0.0},
                style),
            "swatch");
        x += SWATCH_STEP_MM;
    }
    label(builder, {228.0, 282.5}, "BORBA PALETTE");
}

void signature(Builder& builder, const domain::TextEngine& text) {
    const domain::Font font{SANS, 22.0, domain::FontWeight::Bold, {}};
    const domain::Size word = text.measure("BORBA", font, {});
    builder.add(
        text_shape({28.0, 264.0}, "BORBA", SANS, 22.0, domain::FontWeight::Bold, brand::WHITE),
        "wordmark");
    builder.add(
        text_shape(
            {28.0 + word.width, 264.0},
            ".",
            SANS,
            22.0,
            domain::FontWeight::Bold,
            brand::ELECTRIC_BLUE),
        "wordmark dot");
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication application{argc, argv};
    if (argc != EXPECTED_ARGUMENTS) {
        std::fputs(
            "usage: borbadraw_showcase <fonts folder> <output.bdraw> <output.png>\n", stderr);
        return 2;
    }
    const QString fonts = QString::fromLocal8Bit(argv[1]);
    for (const char* file : FONT_FILES) {
        QFontDatabase::addApplicationFont(fonts + QLatin1Char('/') + QString::fromLatin1(file));
    }
    const infra::QtPathAlgebra algebra;
    const infra::QtTextEngine text;
    Builder builder{algebra, text};
    background(builder);
    sunburst(builder);
    powerclip_hero(builder);
    text_on_circle(builder);
    dimension(builder);
    title(builder);
    shaping_row(builder);
    swoosh(builder);
    palette(builder);
    signature(builder, text);
    builder.editor().clear_selection();
    if (builder.failed()) {
        std::fprintf(stderr, "showcase: step failed: %s\n", builder.failed_step().c_str());
        return 1;
    }
    const domain::Document& document = builder.editor().document();
    if (!infra::save_document(document, QString::fromLocal8Bit(argv[2]))) {
        std::fputs("showcase: cannot write the drawing\n", stderr);
        return 1;
    }
    if (!infra::export_png(
            document,
            QString::fromLocal8Bit(argv[3]),
            infra::Dpi::clamped(RENDER_DPI),
            infra::Background::Paper)) {
        std::fputs("showcase: cannot write the image\n", stderr);
        return 1;
    }
    return 0;
}
