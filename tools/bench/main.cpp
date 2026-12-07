// Times what a large, finely cut drawing costs: the shapes of a traced ornament with its
// hatching. `make bench` runs it on the release build; the numbers guide performance work.
//
// Usage: borbadraw_bench [scale]   (scale 1 is about 9 000 shapes and 300 000 nodes)
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <random>
#include <string>

#include "borba/draw/application/editor.hpp"
#include "borba/draw/application/shape_index.hpp"
#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/infra/qt_engines.hpp"
#include "borba/draw/infra/renderer.hpp"

using namespace borba::draw;

namespace {

constexpr int LEAVES = 400;
constexpr int LEAF_SEGMENTS = 80;
constexpr int HATCHES = 8000;
constexpr int HATCH_SEGMENTS = 8;
constexpr double PAGE_MM = 600.0;
constexpr int SCREEN_WIDTH = 1600;
constexpr int SCREEN_HEIGHT = 1000;
constexpr double ZOOMED_SCALE = 40.0;
constexpr int CLICKS = 200;
constexpr std::uint32_t SEED = 42;
constexpr double PICK_TOLERANCE_MM = 0.5;

/// A wobbly closed outline of `segments` curves around `centre`.
domain::Path blob(domain::Point centre, double radius, int segments, std::mt19937& random) {
    std::uniform_real_distribution<double> wobble{0.7, 1.3};
    const auto at = [&](int index, double factor) {
        const double angle = 2.0 * std::numbers::pi * index / segments;
        return domain::Point{
            centre.x + (radius * factor * std::cos(angle)),
            centre.y + (radius * factor * std::sin(angle))};
    };
    domain::SubPath outline{at(0, 1.0), {}, domain::Closure::Closed};
    for (int index = 1; index <= segments; ++index) {
        outline.segments.emplace_back(
            domain::CubicSegment{
                at(index - 1, wobble(random)), at(index, wobble(random)), at(index, 1.0)});
    }
    return domain::Path{{outline}};
}

domain::Document ornament(int scale) {
    domain::Document document =
        domain::Document::create(*domain::PageSize::of(PAGE_MM, PAGE_MM), "Layer 1");
    std::mt19937 random{SEED};
    std::uniform_real_distribution<double> place{20.0, PAGE_MM - 20.0};
    const auto add = [&](domain::Path path) {
        domain::Shape shape;
        shape.geometry = domain::PathGeometry{std::move(path)};
        shape.style.fill = domain::Paint{domain::brand::BLACK};
        shape.style.stroke.reset();
        (void)document.insert(document.with_fresh_ids(std::move(shape)));
    };
    for (int leaf = 0; leaf < LEAVES * scale; ++leaf) {
        add(blob({place(random), place(random)}, 15.0, LEAF_SEGMENTS, random));
    }
    for (int hatch = 0; hatch < HATCHES * scale; ++hatch) {
        add(blob({place(random), place(random)}, 1.0, HATCH_SEGMENTS, random));
    }
    return document;
}

void report(const char* what, int repeats, const std::function<void()>& work) {
    QElapsedTimer timer;
    timer.start();
    for (int round = 0; round < repeats; ++round) {
        work();
    }
    std::printf(
        "%-44s %9.2f ms\n", what, static_cast<double>(timer.nsecsElapsed()) / 1e6 / repeats);
}

} // namespace

int main(int argc, char** argv) {
    QGuiApplication application{argc, argv};
    const int scale = argc > 1 ? std::max(1, std::stoi(argv[1])) : 1;
    QElapsedTimer timer;
    timer.start();
    const domain::Document document = ornament(scale);
    std::size_t shapes = document.layers().front().shapes.size();
    std::printf("%zu shapes, built in %lld ms\n", shapes, timer.elapsed());

    QImage screen{SCREEN_WIDTH, SCREEN_HEIGHT, QImage::Format_ARGB32_Premultiplied};
    const double fit = SCREEN_HEIGHT / PAGE_MM;
    report("copy of the document (drag preview)", 10, [&] {
        const domain::Document copy = document;
        (void)copy;
    });
    report("paint, whole page in view", 3, [&] {
        QPainter painter{&screen};
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(fit, fit);
        infra::paint_layers(painter, document);
    });
    report("paint, zoomed in on a corner", 3, [&] {
        QPainter painter{&screen};
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(ZOOMED_SCALE, ZOOMED_SCALE);
        infra::paint_layers(painter, document);
    });
    report("bounds of every shape (snap, smart guides)", 3, [&] {
        for (const domain::Shape& shape : document.layers().front().shapes) {
            (void)domain::bounds(shape);
        }
    });
    std::mt19937 random{SEED};
    std::uniform_real_distribution<double> click{0.0, PAGE_MM};
    report("click on the drawing (shape_at)", CLICKS, [&] {
        (void)document.shape_at({click(random), click(random)}, PICK_TOLERANCE_MM);
    });
    const infra::QtPathAlgebra algebra;
    const infra::QtTextEngine engine;
    application::Editor indexed{algebra, engine, document};
    report("shape index, built once per edit", 3, [&] {
        const application::ShapeIndex index{indexed.document()};
        (void)index;
    });
    (void)indexed.index();
    report("click through the shape index", CLICKS, [&] {
        (void)indexed.index().shape_at({click(random), click(random)}, PICK_TOLERANCE_MM);
    });
    report("paint zoomed, shapes out of sight skipped", 3, [&] {
        QPainter painter{&screen};
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(ZOOMED_SCALE, ZOOMED_SCALE);
        const domain::Rect visible{
            {0, 0}, {SCREEN_WIDTH / ZOOMED_SCALE, SCREEN_HEIGHT / ZOOMED_SCALE}};
        const auto& index = indexed.index();
        infra::paint_layers(painter, indexed.document(), [&](const domain::Shape& shape) {
            const auto* entry = index.find(shape.id);
            return entry == nullptr || visible.intersects(entry->bounds);
        });
    });
    indexed.select_all();
    report("drag preview of everything (selected shapes)", 3, [&] {
        (void)indexed.selected_shapes();
    });
    const infra::QtTextEngine text;
    application::Editor editor{algebra, text, document};
    editor.select({document.layers().front().shapes.front().id});
    report("move one shape (edit + history)", 10, [&] {
        (void)editor.transform_selection(
            domain::Transform::translation({1, 0}), application::EditAction::Move);
    });
    report("undo", 10, [&] { (void)editor.undo(); });
    QByteArray bytes;
    report("save (.bdraw)", 1, [&] { bytes = infra::encode(document); });
    report("open (.bdraw)", 1, [&] { (void)infra::decode(bytes); });
    return 0;
}
