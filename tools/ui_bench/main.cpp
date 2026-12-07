// Times what the interface costs on a large, finely cut drawing: the canvas of the real window
// panned, zoomed with the wheel, a shape dragged with snapping, a guide dragged, the mouse over
// a selection of everything. `make bench` runs it after the engine benchmark.
//
// Usage: borbadraw_ui_bench [scale]   (scale 1 is about 9 000 shapes and 300 000 nodes)
#include <QAction>
#include <QApplication>
#include <QElapsedTimer>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QSettings>
#include <QTemporaryDir>
#include <QTest>
#include <QWheelEvent>
#include <cmath>
#include <cstdio>
#include <functional>
#include <numbers>
#include <string>

#include "borba/draw/infra/images.hpp"
#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/theme.hpp"

#include "../bench/ornament.hpp"

using namespace borba::draw;

namespace {

constexpr int WINDOW_WIDTH = 1600;
constexpr int WINDOW_HEIGHT = 1000;
constexpr int FRAMES = 20;
constexpr double PAN_STEP_PX = 20.0;
constexpr double DRAG_STEP_PX = 3.0;
constexpr int WHEEL_NOTCH = 120;
constexpr double GUIDE_MM = 300.0;
constexpr double GUIDE_GRAB_MM = 5.0;
constexpr int PHOTO_WIDTH = 4000;
constexpr int PHOTO_HEIGHT = 3000;
constexpr double HALF_PIXEL = 0.5;
constexpr int LEAF_NODES = 20000;
constexpr double LABEL_MM = 100.0;
constexpr int SAVE_WAIT_MS = 30'000;
constexpr double LABEL_POINTS = 48.0;
constexpr double LEAF_RADIUS_MM = 250.0;
constexpr double LEAF_LOBES = 14.0;
constexpr double LEAF_LOBE_DEPTH = 0.15;

void report(const char* what, int repeats, const std::function<void()>& work) {
    QElapsedTimer timer;
    timer.start();
    for (int round = 0; round < repeats; ++round) {
        work();
    }
    std::printf(
        "%-44s %9.2f ms\n", what, static_cast<double>(timer.nsecsElapsed()) / 1e6 / repeats);
}

/// A smooth, lobed outline of `nodes` curves, as tracing an acanthus leaf gives: no curve
/// crosses another.
domain::Path smooth_leaf(domain::Point centre, double radius, int nodes) {
    const auto at = [&](double turn) {
        const double angle = 2.0 * std::numbers::pi * turn;
        const double reach = radius * (1.0 + (LEAF_LOBE_DEPTH * std::sin(LEAF_LOBES * angle)));
        return domain::Point{
            centre.x + (reach * std::cos(angle)), centre.y + (reach * std::sin(angle))};
    };
    domain::SubPath outline{at(0.0), {}, domain::Closure::Closed};
    const double step = 1.0 / nodes;
    for (int node = 1; node <= nodes; ++node) {
        const double from = static_cast<double>(node - 1) * step;
        outline.segments.emplace_back(
            domain::CubicSegment{
                at(from + (step / 3.0)), at(from + (2.0 * step / 3.0)), at(from + step)});
    }
    return domain::Path{{outline}};
}

void send_mouse(QWidget& widget, QEvent::Type type, QPointF at, Qt::MouseButtons held) {
    const Qt::MouseButton button = type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton;
    QMouseEvent event{type, at, widget.mapToGlobal(at), button, held, Qt::NoModifier};
    QApplication::sendEvent(&widget, &event);
}

void send_wheel(QWidget& widget, QPointF at, int delta) {
    QWheelEvent event{
        at,
        widget.mapToGlobal(at),
        QPoint{},
        QPoint{0, delta},
        Qt::NoButton,
        Qt::NoModifier,
        Qt::NoScrollPhase,
        false};
    QApplication::sendEvent(&widget, &event);
}

} // namespace

int main(int argc, char** argv) {
    QApplication application{argc, argv};
    QApplication::setOrganizationName(QStringLiteral("BORBA-bench"));
    QApplication::setApplicationName(QStringLiteral("BorbaDraw-ui-bench"));
    QSettings{}.setValue(QStringLiteral("updates/automatic"), false);
    ui::theme::install(application);
    const int scale = argc > 1 ? std::max(1, std::stoi(argv[1])) : 1;

    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    if (!QTest::qWaitForWindowExposed(&window)) {
        std::fputs("the window did not show\n", stderr);
        return 1;
    }
    auto* canvas = window.findChild<ui::Canvas*>();
    if (canvas == nullptr) {
        return 1;
    }
    auto& controller = canvas->controller();
    controller.open(bench::ornament(scale), {});
    canvas->fit_page();
    canvas->repaint();
    std::printf(
        "%zu shapes on a %dx%d canvas\n",
        controller.document().layers().front().shapes.size(),
        canvas->width(),
        canvas->height());

    report("canvas paint, nothing changed", FRAMES, [&] { canvas->repaint(); });
    report("pan by 20 pixels, then paint", FRAMES, [&] {
        canvas->set_view(canvas->view().panned({PAN_STEP_PX, 0.0}));
        canvas->repaint();
    });
    const QPointF centre{canvas->width() / 2.0, canvas->height() / 2.0};
    int notch = WHEEL_NOTCH;
    report("wheel zoom step, then paint", FRAMES, [&] {
        send_wheel(*canvas, centre, notch);
        notch = -notch;
        canvas->repaint();
    });
    canvas->fit_page();
    canvas->repaint();

    // A shape dragged with the pick tool: snapping to every other shape and smart guides.
    const domain::Shape& first = controller.document().layers().front().shapes.front();
    const auto box = domain::bounds(first);
    if (!box) {
        return 1;
    }
    QPointF mouse = canvas->view().to_screen(box->center());
    send_mouse(*canvas, QEvent::MouseButtonPress, mouse, Qt::LeftButton);
    report("drag one shape with snapping (one move)", FRAMES, [&] {
        mouse += QPointF{DRAG_STEP_PX, DRAG_STEP_PX};
        send_mouse(*canvas, QEvent::MouseMove, mouse, Qt::LeftButton);
        canvas->repaint();
    });
    report("  of which the move, snapping included", FRAMES, [&] {
        mouse += QPointF{DRAG_STEP_PX, DRAG_STEP_PX};
        send_mouse(*canvas, QEvent::MouseMove, mouse, Qt::LeftButton);
    });
    report("  of which the canvas paint", FRAMES, [&] { canvas->repaint(); });
    send_mouse(*canvas, QEvent::MouseButtonRelease, mouse, Qt::NoButton);
    (void)controller.editor().undo();
    controller.touch();

    // A guide dragged across the drawing.
    (void)controller.apply(
        controller.editor().add_guide(domain::Guide{domain::Orientation::Vertical, GUIDE_MM}));
    canvas->repaint();
    // Grabbed where no shape lies, so the press takes the guide and not a shape.
    QPointF on_guide = canvas->view().to_screen({GUIDE_MM, GUIDE_GRAB_MM});
    controller.editor().select({});
    send_mouse(*canvas, QEvent::MouseButtonPress, on_guide, Qt::LeftButton);
    report("drag a guide (one move)", FRAMES, [&] {
        on_guide += QPointF{DRAG_STEP_PX, 0.0};
        send_mouse(*canvas, QEvent::MouseMove, on_guide, Qt::LeftButton);
        canvas->repaint();
    });
    send_mouse(*canvas, QEvent::MouseButtonRelease, on_guide, Qt::NoButton);

    // A 12-megapixel photograph on the page, as a piece is photographed before tracing.
    QImage photo{PHOTO_WIDTH, PHOTO_HEIGHT, QImage::Format_RGB32};
    QPainter{&photo}.fillRect(photo.rect(), QLinearGradient{0, 0, PHOTO_WIDTH, PHOTO_HEIGHT});
    if (auto shape = infra::image_shape(photo)) {
        (void)controller.apply(
            controller.editor().insert({std::move(*shape)}, application::EditAction::Import));
    }
    controller.editor().select({});
    canvas->fit_page();
    canvas->repaint();
    // A pan by half a pixel cannot slide the scene: it is painted from nothing.
    double half_pixel = HALF_PIXEL;
    report("paint everything afresh, with a 12 MP photo", FRAMES / 4, [&] {
        canvas->set_view(canvas->view().panned({half_pixel, 0.0}));
        half_pixel = -half_pixel;
        canvas->repaint();
    });

    // The shape tool on one traced leaf of thousands of nodes.
    domain::Shape leaf;
    leaf.geometry = domain::PathGeometry{
        smooth_leaf({bench::PAGE_MM / 2.0, bench::PAGE_MM / 2.0}, LEAF_RADIUS_MM, LEAF_NODES)};
    leaf.style.fill = domain::Paint{domain::brand::BLACK};
    const auto leaf_id = controller.editor().add(leaf);
    controller.touch();
    if (!leaf_id) {
        return 1;
    }
    controller.editor().select({*leaf_id});
    canvas->set_tool(ui::ToolKind::Node);
    canvas->fit_page();
    canvas->repaint();
    report("shape tool on a 20 000-node leaf, one paint", FRAMES / 4, [&] { canvas->repaint(); });
    const auto& leaf_path =
        std::get<domain::PathGeometry>(controller.document().find(*leaf_id)->get().geometry).path;
    QPointF node = canvas->view().to_screen(leaf_path.subpaths.front().start);
    send_mouse(*canvas, QEvent::MouseButtonPress, node, Qt::LeftButton);
    report("drag one of its nodes (one move)", FRAMES / 4, [&] {
        node += QPointF{DRAG_STEP_PX, 0.0};
        send_mouse(*canvas, QEvent::MouseMove, node, Qt::LeftButton);
        canvas->repaint();
    });
    report("  of which the move", FRAMES / 4, [&] {
        node += QPointF{DRAG_STEP_PX, 0.0};
        send_mouse(*canvas, QEvent::MouseMove, node, Qt::LeftButton);
    });
    report("  of which the canvas paint", FRAMES / 4, [&] { canvas->repaint(); });
    send_mouse(*canvas, QEvent::MouseButtonRelease, node, Qt::NoButton);
    canvas->set_tool(ui::ToolKind::Select);

    // Typing into a text that sits on the drawing.
    domain::Shape label;
    label.geometry = domain::TextGeometry{
        {LABEL_MM, LABEL_MM},
        "BORBA",
        domain::Font{"Inter", LABEL_POINTS, domain::FontWeight::Bold, domain::FontSlant::Upright},
        {},
        domain::TextLayout{},
        std::nullopt};
    label.style.fill = domain::Paint{domain::brand::BLACK};
    const auto label_id = controller.editor().add(label);
    controller.touch();
    if (!label_id) {
        return 1;
    }
    canvas->repaint();
    canvas->edit_text(*label_id, {LABEL_MM, LABEL_MM});
    canvas->repaint();
    report("typing into a text on the drawing (one key)", FRAMES / 4, [&] {
        QTest::keyClick(QApplication::focusWidget(), Qt::Key_A);
        canvas->repaint();
    });
    canvas->commit_text();

    // Ctrl+S on the drawing: how long the window is held.
    {
        QTemporaryDir folder;
        controller.set_file_path(folder.filePath(QStringLiteral("bench.bdraw")));
        QAction* save = nullptr;
        for (QAction* action : window.findChildren<QAction*>()) {
            if (action->shortcut() == QKeySequence::Save) {
                save = action;
            }
        }
        if (save != nullptr && folder.isValid()) {
            // Each save lands before the next edit, as when someone saves now and then.
            double held_ms = 0.0;
            constexpr int SAVES = 3;
            for (int round = 0; round < SAVES; ++round) {
                (void)controller.editor().add(leaf);
                controller.touch();
                QElapsedTimer held;
                held.start();
                save->trigger();
                held_ms += static_cast<double>(held.nsecsElapsed()) / 1e6;
                (void)QTest::qWaitFor(
                    [&controller] { return !controller.editor().modified(); }, SAVE_WAIT_MS);
            }
            std::printf("%-44s %9.2f ms\n", "Ctrl+S, the window held for", held_ms / SAVES);
        }
    }

    // The mouse moving over a selection of everything.
    controller.editor().select_all();
    controller.touch();
    canvas->repaint();
    QPointF hover = centre;
    report("hover over everything selected (one move)", FRAMES, [&] {
        hover += QPointF{DRAG_STEP_PX, 0.0};
        send_mouse(*canvas, QEvent::MouseMove, hover, Qt::NoButton);
        canvas->repaint();
    });
    return 0;
}
