#include <QApplication>
#include <QMenuBar>
#include <QTest>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/wordmark.hpp"

using namespace borba::draw;

namespace {

/// Where a screenshot of the window goes, when the variable is set.
constexpr auto SCREENSHOT_VARIABLE = "BORBADRAW_SCREENSHOT";
constexpr int WINDOW_WIDTH = 1440;
constexpr int WINDOW_HEIGHT = 900;

ui::Canvas& canvas_of(ui::MainWindow& window) {
    auto* canvas = window.findChild<ui::Canvas*>();
    REQUIRE(canvas != nullptr);
    return *canvas;
}

void drag(ui::Canvas& canvas, QPoint from, QPoint to) {
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(&canvas, (from + to) / 2);
    QTest::mouseMove(&canvas, to);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, to);
}

} // namespace

TEST_CASE("the BORBA logo sits in the top-left corner of the header", "[ui][brand]") {
    ui::MainWindow window;
    window.setWindowTitle(QStringLiteral("Any title at all"));
    QWidget* corner = window.menuBar()->cornerWidget(Qt::TopLeftCorner);
    REQUIRE(corner != nullptr);
    REQUIRE(corner->objectName() == QString::fromLatin1(ui::WORDMARK_OBJECT_NAME));
    const auto* logo = qobject_cast<ui::Wordmark*>(corner);
    REQUIRE(logo != nullptr);
    REQUIRE(ui::Wordmark::plain_text() == QStringLiteral("BORBA."));
    REQUIRE(logo->text().contains(ui::theme::qt(domain::brand::ELECTRIC_BLUE).name()));
}

TEST_CASE("drawing on the canvas adds a shape that undo removes", "[ui][canvas]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    auto& editor = canvas.controller().editor();

    canvas.set_tool(ui::ToolKind::Rectangle);
    drag(canvas, {200, 200}, {400, 320});
    REQUIRE(editor.document().layers().front().shapes.size() == 1);
    REQUIRE(editor.selection().size() == 1);

    canvas.set_tool(ui::ToolKind::Select);
    const auto before = editor.selection_bounds();
    drag(canvas, {300, 260}, {350, 300});
    REQUIRE(editor.selection_bounds()->min.x > before->min.x);

    REQUIRE(editor.undo() == application::EditAction::Move);
    REQUIRE(editor.undo() == application::EditAction::Draw);
    REQUIRE(editor.document().layers().front().shapes.empty());
}

TEST_CASE("the pen tool draws a closed Bézier shape", "[ui][canvas]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Pen);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {200, 200});
    drag(canvas, {400, 200}, {450, 260});
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {300, 400});
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {200, 200});
    const auto layers = canvas.controller().document().layers();
    const auto& shapes = layers.front().shapes;
    REQUIRE(shapes.size() == 1);
    const auto& path = std::get<domain::PathGeometry>(shapes.front().geometry).path;
    REQUIRE(path.subpaths.front().closure == domain::Closure::Closed);
    REQUIRE(std::holds_alternative<domain::CubicSegment>(path.subpaths.front().segments.front()));
}

TEST_CASE("a screenshot of a sample drawing can be taken", "[ui][screenshot]") {
    const QByteArray target = qgetenv(SCREENSHOT_VARIABLE);
    if (target.isEmpty()) {
        SUCCEED("no screenshot requested");
        return;
    }
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    auto& controller = canvas.controller();
    controller.defaults().style.fill = domain::brand::ELECTRIC_BLUE;
    canvas.set_tool(ui::ToolKind::Rectangle);
    drag(canvas, {420, 180}, {640, 330});
    controller.defaults().style.fill = domain::brand::MIDNIGHT;
    canvas.set_tool(ui::ToolKind::Ellipse);
    drag(canvas, {560, 280}, {760, 460});
    controller.defaults().style.fill = domain::brand::STATUS_OK;
    canvas.set_tool(ui::ToolKind::Polygon);
    drag(canvas, {450, 420}, {580, 560});
    canvas.set_tool(ui::ToolKind::Select);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {660, 370});
    QApplication::processEvents();
    REQUIRE(window.grab().save(QString::fromLocal8Bit(target)));
}
