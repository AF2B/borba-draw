// Times what a large, finely cut drawing costs: the shapes of a traced ornament with its
// hatching. `make bench` runs it on the release build; the numbers guide performance work.
//
// Usage: borbadraw_bench [scale]   (scale 1 is about 9 000 shapes and 300 000 nodes)
#include <QElapsedTimer>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QRegion>
#include <cmath>
#include <cstdio>
#include <fstream>
#include <functional>
#include <numbers>
#include <optional>
#include <random>
#include <string>

#include "borba/draw/application/editor.hpp"
#include "borba/draw/application/scene_changes.hpp"
#include "borba/draw/application/shape_index.hpp"
#include "borba/draw/domain/reshape.hpp"
#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/infra/qt_engines.hpp"
#include "borba/draw/infra/qt_geometry.hpp"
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
constexpr double BEND_REACH_MM = 20.0;
constexpr int HISTORY_ROUNDS = 40;
constexpr domain::Vector BEND_PULL{5.0, 3.0};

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

/// Resident memory of this process in megabytes, where the system tells it (Linux).
std::optional<double> resident_mb() {
    std::ifstream statm{"/proc/self/statm"};
    long pages = 0;
    long resident = 0;
    if (!(statm >> pages >> resident)) {
        return std::nullopt;
    }
    constexpr double PAGE_BYTES = 4096.0;
    constexpr double MEGABYTE = 1024.0 * 1024.0;
    return static_cast<double>(resident) * PAGE_BYTES / MEGABYTE;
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
    const int threads = infra::painting_threads();
    const std::string strips_label =
        "paint, whole page, strips on " + std::to_string(threads) + " threads";
    const application::ShapeIndex strip_index{document};
    report(strips_label.c_str(), 3, [&] {
        infra::paint_in_strips(screen, threads, [&](QPainter& painter, const QRegion& strip) {
            painter.setRenderHint(QPainter::Antialiasing);
            painter.scale(fit, fit);
            infra::paint_layers(
                painter, document, [&](const domain::Shape& shape, const QTransform& to_device) {
                    const auto* measure = strip_index.measure_of(shape);
                    return measure == nullptr ||
                           strip.intersects(
                               to_device.mapRect(infra::to_qt(measure->bounds)).toAlignedRect());
                });
        });
    });
    constexpr double FAR_SCALE = 0.25;
    report("paint, zoomed far out (shapes under a pixel)", 3, [&] {
        QPainter painter{&screen};
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(FAR_SCALE, FAR_SCALE);
        infra::paint_layers(painter, document);
    });
    std::vector<QPainterPath> converted;
    report("paths converted for Qt (part of each paint)", 3, [&] {
        converted.clear();
        for (const domain::Shape& shape : document.layers().front().shapes) {
            converted.push_back(infra::to_qt(std::get<domain::PathGeometry>(shape.geometry).path));
        }
    });
    report("fill of converted paths (the rest of a paint)", 3, [&] {
        QPainter painter{&screen};
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(fit, fit);
        painter.setPen(Qt::NoPen);
        painter.setBrush(Qt::black);
        for (const QPainterPath& path : converted) {
            painter.drawPath(path);
        }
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
        const QRectF visible{QPointF{}, QSizeF{SCREEN_WIDTH, SCREEN_HEIGHT}};
        const auto& index = indexed.index();
        infra::paint_layers(
            painter,
            indexed.document(),
            [&](const domain::Shape& shape, const QTransform& to_device) {
                const auto* measure = index.measure_of(shape);
                return measure == nullptr ||
                       to_device.mapRect(infra::to_qt(measure->bounds)).intersects(visible);
            });
    });
    indexed.select_all();
    // Painted with the handles and asked by every hover of the pick tool.
    report("selection box, everything selected", 10, [&] { (void)indexed.selection_bounds(); });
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

    // A traced ornament lands as one group: bending it reshapes the group on every mouse move.
    application::Editor traced{algebra, text, document};
    traced.select_all();
    (void)traced.group_selection();
    const domain::Point grab{PAGE_MM / 2.0, PAGE_MM / 2.0};
    const auto bend = [grab](const domain::Path& path) {
        return domain::bent(path, grab, BEND_PULL, BEND_REACH_MM);
    };
    application::LocalReshape bending;
    report("bend press on a traced group (prepare)", 3, [&] {
        bending = traced.prepare_local_reshape(grab, BEND_REACH_MM);
    });
    std::vector<domain::Shape> bent_preview;
    report("bend preview of a traced group (one move)", 3, [&] {
        bent_preview = application::Editor::reshaped_leaves(bending, bend);
    });
    report("paint the bent preview, whole page in view", 3, [&] {
        QPainter painter{&screen};
        painter.setRenderHint(QPainter::Antialiasing);
        painter.scale(fit, fit);
        for (const domain::Shape& shape : bent_preview) {
            infra::paint_shape(painter, shape);
        }
    });
    report("bend a traced group (release + history)", 3, [&] {
        (void)traced.apply_local_reshape(bending, bend, application::EditAction::Bend);
        (void)traced.undo();
    });

    // After the bend lands: what the canvas does to bring its picture of the drawing up to date.
    const domain::Document unbent = traced.document();
    (void)traced.index();
    (void)traced.apply_local_reshape(bending, bend, application::EditAction::Bend);
    const application::ShapeIndex unbent_index{unbent};
    report("shape index after the bend (reuses the rest)", 3, [&] {
        const application::ShapeIndex index{traced.document(), unbent_index};
        (void)index;
    });
    std::optional<std::vector<application::PaintedArea>> areas;
    report("areas the bend changed", 3, [&] {
        areas = application::repainted_areas(unbent, {}, traced.document(), {});
    });
    report("repaint only those areas, whole page in view", 3, [&] {
        QRegion damaged;
        const QTransform to_screen = QTransform::fromScale(fit, fit);
        for (const application::PaintedArea& area :
             areas.value_or(std::vector<application::PaintedArea>{})) {
            damaged += to_screen.mapRect(infra::to_qt(area.bounds.inflated(area.reach + 1.0)))
                           .toAlignedRect();
        }
        QPainter painter{&screen};
        painter.setClipRegion(damaged);
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setTransform(to_screen);
        const auto& index = traced.index();
        infra::paint_layers(
            painter,
            traced.document(),
            [&](const domain::Shape& shape, const QTransform& to_device) {
                const auto* measure = index.measure_of(shape);
                return measure == nullptr ||
                       damaged.intersects(
                           to_device.mapRect(infra::to_qt(measure->bounds)).toAlignedRect());
            });
    });
    (void)traced.undo();
    if (const auto before = resident_mb()) {
        for (int round = 0; round < HISTORY_ROUNDS; ++round) {
            (void)traced.apply_local_reshape(
                traced.prepare_local_reshape(grab, BEND_REACH_MM),
                bend,
                application::EditAction::Bend);
        }
        std::printf(
            "%-44s %9.2f MB\n",
            "memory per undo step (traced group bent)",
            (resident_mb().value_or(*before) - *before) / HISTORY_ROUNDS);
    }
    QByteArray bytes;
    report("save (.bdraw)", 1, [&] { bytes = infra::encode(document); });
    report("open (.bdraw)", 1, [&] { (void)infra::decode(bytes); });
    constexpr double MEGABYTE = 1024.0 * 1024.0;
    std::printf(
        "%-44s %9.2f MB\n", "file size (.bdraw)", static_cast<double>(bytes.size()) / MEGABYTE);
    return 0;
}
