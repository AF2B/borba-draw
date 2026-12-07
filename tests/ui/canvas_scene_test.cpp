#include <QTest>
#include <array>
#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"

#include "support/pictures.hpp"
#include "support/shapes.hpp"

using namespace borba::draw;

namespace {

constexpr int WINDOW_WIDTH = 1200;
constexpr int WINDOW_HEIGHT = 800;
constexpr int GRID = 8;
constexpr double CELL_MM = 22.0;
constexpr double SIDE_MM = 14.0;

ui::Canvas& canvas_of(ui::MainWindow& window) {
    auto* canvas = window.findChild<ui::Canvas*>();
    REQUIRE(canvas != nullptr);
    return *canvas;
}

/// A window showing a grid of squares and diagonal lines, which cross any seam.
struct Scene {
    ui::MainWindow window;
    ui::Canvas* canvas = nullptr;

    Scene() {
        window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
        window.show();
        REQUIRE(QTest::qWaitForWindowExposed(&window));
        canvas = &canvas_of(window);
        auto& editor = canvas->controller().editor();
        for (int row = 0; row < GRID; ++row) {
            for (int column = 0; column < GRID; ++column) {
                const domain::Point corner{10.0 + (CELL_MM * column), 10.0 + (CELL_MM * row)};
                REQUIRE(editor.add(
                    testing::rectangle(corner, corner + domain::Vector{SIDE_MM, SIDE_MM})));
            }
            domain::Shape line;
            line.geometry = domain::PathGeometry{domain::Path{{domain::SubPath{
                {0.0, 5.0 * row},
                {domain::LineSegment{{200.0, 40.0 + (25.0 * row)}}},
                domain::Closure::Open}}}};
            REQUIRE(editor.add(line));
        }
        editor.select({});
        canvas->controller().touch();
        (void)painted();
    }

    [[nodiscard]] QImage painted() const {
        return canvas->grab().toImage();
    }

    /// The same view painted from nothing: the wireframe switched on and off again.
    [[nodiscard]] QImage painted_afresh() const {
        ui::CanvasSettings settings = canvas->settings();
        settings.wireframe = !settings.wireframe;
        canvas->set_settings(settings);
        (void)painted();
        settings.wireframe = !settings.wireframe;
        canvas->set_settings(settings);
        return painted();
    }
};

} // namespace

TEST_CASE("a panned scene matches one painted afresh", "[ui][canvas]") {
    const Scene scene;
    constexpr std::array<QPointF, 5> pans{
        {{37.0, 0.0}, {0.0, -23.0}, {-120.0, 64.0}, {3.0, 3.0}, {-1.0, 0.0}}};
    for (const QPointF pan : pans) {
        scene.canvas->set_view(scene.canvas->view().panned(pan));
        const QImage slid = scene.painted();
        REQUIRE(testing::alike(slid, scene.painted_afresh()));
    }
}

TEST_CASE("a pan by part of a pixel paints the scene afresh", "[ui][canvas]") {
    const Scene scene;
    scene.canvas->set_view(scene.canvas->view().panned({10.5, 0.25}));
    const QImage panned = scene.painted();
    REQUIRE(testing::alike(panned, scene.painted_afresh()));
}

TEST_CASE(
    "a zoom shows the scaled scene at once and paints it sharp once it settles", "[ui][canvas]") {
    const Scene scene;
    const QImage before = scene.painted();
    constexpr double ZOOM_STEP = 1.2;
    constexpr int SETTLE_WAIT_MS = 400;
    const QPointF anchor{300.0, 200.0};
    scene.canvas->set_view(scene.canvas->view().zoomed(anchor, ZOOM_STEP));
    scene.canvas->set_view(scene.canvas->view().zoomed(anchor, ZOOM_STEP));
    // Right after the wheel: the picture already painted, scaled, not a blank canvas.
    const QImage scaled = scene.painted();
    REQUIRE(scaled != before);
    // Settled: sharp, exactly as painted from nothing at that zoom, with no other repaint asked.
    QTest::qWait(SETTLE_WAIT_MS);
    const QImage settled = scene.painted();
    REQUIRE_FALSE(testing::alike(scaled, settled));
    REQUIRE(testing::alike(settled, scene.painted_afresh()));
}

TEST_CASE("snapping follows the drawing as it changes during a session", "[ui][canvas]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    auto& editor = canvas.controller().editor();
    const auto moving = editor.add(testing::rectangle({10, 10}, {20, 20}));
    const auto target = editor.add(testing::rectangle({50, 10}, {60, 20}));
    REQUIRE(moving);
    REQUIRE(target);
    canvas.controller().touch();
    const domain::Rect box{{10, 10}, {20, 20}};
    const std::array ignored{*moving};
    const double near = canvas.view().to_document_length(2.0);

    // The right edge dragged just short of the target's left edge lands on it.
    const domain::Vector onto_target =
        canvas.snapped_offset(box, domain::Vector{30.0 - near, 0.0}, ignored);
    REQUIRE(std::abs(onto_target.dx - 30.0) < 1e-9);

    // The target moves; the next drag snaps to where it is now, not where it was.
    editor.select({*target});
    REQUIRE(editor.transform_selection(
        domain::Transform::translation({15, 0}), application::EditAction::Move));
    canvas.controller().touch();
    const domain::Vector onto_moved =
        canvas.snapped_offset(box, domain::Vector{45.0 - near, 0.0}, ignored);
    REQUIRE(std::abs(onto_moved.dx - 45.0) < 1e-9);
}
