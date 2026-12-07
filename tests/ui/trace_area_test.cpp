#include <QApplication>
#include <QDialogButtonBox>
#include <QPainter>
#include <QPushButton>
#include <QTest>
#include <QTimer>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/infra/images.hpp"
#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/trace_dialog.hpp"

using namespace borba::draw;

namespace {

constexpr int WINDOW_WIDTH = 1200;
constexpr int WINDOW_HEIGHT = 800;
constexpr int PICTURE_SIDE = 200;
constexpr int POLL_MS = 50;

/// A white picture with a grey square in its middle half.
QImage picture() {
    QImage image{PICTURE_SIDE, PICTURE_SIDE, QImage::Format_RGB32};
    image.fill(Qt::white);
    QPainter painter{&image};
    painter.fillRect(QRect{50, 50, 100, 100}, QColor{90, 95, 100});
    return image;
}

ui::Canvas& canvas_of(ui::MainWindow& window) {
    auto* canvas = window.findChild<ui::Canvas*>();
    REQUIRE(canvas != nullptr);
    return *canvas;
}

QAction* action_named(ui::MainWindow& window, const char* english) {
    const QString text = ui::MainWindow::tr(english);
    for (QAction* action : window.findChildren<QAction*>()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

/// Accepts the trace dialog once it opens and has traced.
/// @param owner what the polling timer belongs to, so it goes away with it
void accept_trace_dialog_when_ready(QObject& owner) {
    auto* poll = new QTimer{&owner};
    QObject::connect(poll, &QTimer::timeout, poll, [poll] {
        auto* dialog = dynamic_cast<ui::TraceDialog*>(QApplication::activeModalWidget());
        if (dialog == nullptr) {
            return;
        }
        QPushButton* ok = dialog->findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        if (ok->isEnabled()) {
            poll->stop();
            poll->deleteLater();
            ok->click();
        }
    });
    poll->start(POLL_MS);
}

/// Shows the window with the test picture on the page, nothing selected, and its bounds.
domain::Rect place_picture(ui::MainWindow& window) {
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    auto shape = infra::image_shape(picture());
    REQUIRE(shape.has_value());
    auto& editor = canvas.controller().editor();
    REQUIRE(canvas.controller().apply(
        editor.insert({std::move(*shape)}, application::EditAction::Import)));
    editor.select({});
    canvas.fit_page();
    const auto box = domain::bounds(canvas.controller().document().layers().front().shapes.front());
    REQUIRE(box.has_value());
    return *box;
}

domain::Point at(const domain::Rect& box, double across, double down) {
    return {box.min.x + (across * box.width()), box.min.y + (down * box.height())};
}

void drag(ui::Canvas& canvas, const std::vector<domain::Point>& path) {
    const auto screen = [&canvas](domain::Point point) {
        return canvas.view().to_screen(point).toPoint();
    };
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, screen(path.front()));
    for (const domain::Point point : path) {
        QMouseEvent move{
            QEvent::MouseMove,
            QPointF{screen(point)},
            canvas.mapToGlobal(QPointF{screen(point)}),
            Qt::NoButton,
            Qt::LeftButton,
            Qt::NoModifier};
        QApplication::sendEvent(&canvas, &move);
    }
    accept_trace_dialog_when_ready(canvas);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, screen(path.back()));
}

/// The bounds of the shape traced last, on top of the picture.
domain::Rect traced_bounds(ui::Canvas& canvas) {
    const auto& shapes = canvas.controller().document().layers().front().shapes;
    REQUIRE(shapes.size() == 2);
    const auto box = domain::bounds(shapes.back());
    REQUIRE(box.has_value());
    return *box;
}

} // namespace

TEST_CASE("an area dragged over a picture traces only that part of it", "[ui][trace]") {
    ui::MainWindow window;
    const domain::Rect picture_box = place_picture(window);
    ui::Canvas& canvas = canvas_of(window);
    QAction* trace_area = action_named(window, "Trace an &Area");
    REQUIRE(trace_area != nullptr);
    trace_area->trigger();

    // The left half of the square, and white around it.
    drag(canvas, {at(picture_box, 0.1, 0.1), at(picture_box, 0.5, 0.9)});

    const domain::Rect traced = traced_bounds(canvas);
    const double square_side = picture_box.width() / 2.0;
    REQUIRE(traced.width() > square_side * 0.4);
    REQUIRE(traced.width() < square_side * 0.6);
    REQUIRE(traced.max.x <= at(picture_box, 0.52, 0.0).x);
    REQUIRE(traced.min.x >= at(picture_box, 0.23, 0.0).x);
    // The picture stays, for the next area.
    REQUIRE(
        domain::kind_of(canvas.controller().document().layers().front().shapes.front().geometry) ==
        domain::ShapeKind::Image);
}

TEST_CASE("a free area traces only what the lasso holds", "[ui][trace]") {
    ui::MainWindow window;
    const domain::Rect picture_box = place_picture(window);
    ui::Canvas& canvas = canvas_of(window);
    QAction* trace_lasso = action_named(window, "Trace a &Free Area");
    REQUIRE(trace_lasso != nullptr);
    trace_lasso->trigger();

    // A triangle over the top-left corner of the square: the traced piece is no bigger.
    drag(
        canvas,
        {at(picture_box, 0.1, 0.1),
         at(picture_box, 0.3, 0.1),
         at(picture_box, 0.6, 0.1),
         at(picture_box, 0.35, 0.35),
         at(picture_box, 0.1, 0.6)});

    const domain::Rect traced = traced_bounds(canvas);
    REQUIRE(traced.max.x <= at(picture_box, 0.62, 0.0).x);
    REQUIRE(traced.max.y <= at(picture_box, 0.0, 0.62).y);
    REQUIRE(traced.min.x >= at(picture_box, 0.23, 0.0).x);
    REQUIRE(traced.min.y >= at(picture_box, 0.0, 0.23).y);
}
