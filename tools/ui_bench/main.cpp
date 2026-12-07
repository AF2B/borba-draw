// Times what the interface costs on a large, finely cut drawing: the canvas of the real window
// panned, zoomed with the wheel, a shape dragged with snapping, a guide dragged, the mouse over
// a selection of everything. `make bench` runs it after the engine benchmark.
//
// Usage: borbadraw_ui_bench [scale]   (scale 1 is about 9 000 shapes and 300 000 nodes)
#include <QApplication>
#include <QElapsedTimer>
#include <QMouseEvent>
#include <QSettings>
#include <QTest>
#include <QWheelEvent>
#include <cstdio>
#include <functional>
#include <string>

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

void report(const char* what, int repeats, const std::function<void()>& work) {
    QElapsedTimer timer;
    timer.start();
    for (int round = 0; round < repeats; ++round) {
        work();
    }
    std::printf(
        "%-44s %9.2f ms\n", what, static_cast<double>(timer.nsecsElapsed()) / 1e6 / repeats);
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
    send_mouse(*canvas, QEvent::MouseButtonRelease, mouse, Qt::NoButton);
    (void)controller.editor().undo();
    controller.touch();

    // A guide dragged across the drawing.
    (void)controller.apply(
        controller.editor().add_guide(domain::Guide{domain::Orientation::Vertical, GUIDE_MM}));
    canvas->repaint();
    QPointF on_guide = canvas->view().to_screen({GUIDE_MM, GUIDE_MM});
    controller.editor().select({});
    send_mouse(*canvas, QEvent::MouseButtonPress, on_guide, Qt::LeftButton);
    report("drag a guide (one move)", FRAMES, [&] {
        on_guide += QPointF{DRAG_STEP_PX, 0.0};
        send_mouse(*canvas, QEvent::MouseMove, on_guide, Qt::LeftButton);
        canvas->repaint();
    });
    send_mouse(*canvas, QEvent::MouseButtonRelease, on_guide, Qt::NoButton);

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
