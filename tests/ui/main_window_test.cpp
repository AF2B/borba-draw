#include <QApplication>
#include <QContextMenuEvent>
#include <QMenu>
#include <QMenuBar>
#include <QMouseEvent>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTabBar>
#include <QTest>
#include <QToolButton>
#include <QWheelEvent>
#include <cmath>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/tools/tools.hpp"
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

/// The pointer moved with the left button down and keys held, which QTest cannot send.
void move_holding(ui::Canvas& canvas, QPoint to, Qt::KeyboardModifiers keys) {
    QMouseEvent event{
        QEvent::MouseMove,
        QPointF{to},
        canvas.mapToGlobal(QPointF{to}),
        Qt::NoButton,
        Qt::LeftButton,
        keys};
    QApplication::sendEvent(&canvas, &event);
}

void drag_holding(ui::Canvas& canvas, QPoint from, QPoint to, Qt::KeyboardModifiers keys) {
    QTest::mousePress(&canvas, Qt::LeftButton, keys, from);
    move_holding(canvas, (from + to) / 2, keys);
    move_holding(canvas, to, keys);
    QTest::mouseRelease(&canvas, Qt::LeftButton, keys, to);
}

/// A right click on the canvas, as the system reports it.
void right_click(ui::Canvas& canvas, QPoint at) {
    QContextMenuEvent event{QContextMenuEvent::Mouse, at, canvas.mapToGlobal(at)};
    QApplication::sendEvent(&canvas, &event);
}

/// The texts of the right-click menu that shows, separators left out.
QStringList context_menu_texts(ui::MainWindow& window) {
    auto* menu = window.findChild<QMenu*>(QString::fromLatin1(ui::CONTEXT_MENU_NAME));
    REQUIRE(menu != nullptr);
    QStringList texts;
    for (const QAction* action : menu->actions()) {
        if (!action->isSeparator()) {
            texts << action->text();
        }
    }
    menu->close();
    QApplication::processEvents();
    return texts;
}

ui::MainWindow& shown(ui::MainWindow& window) {
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    return window;
}

/// The bounds of the only shape on the first layer.
domain::Rect lone_shape_bounds(ui::Canvas& canvas) {
    const auto layers = canvas.controller().document().layers();
    REQUIRE(layers.front().shapes.size() == 1);
    const auto box = domain::bounds(layers.front().shapes.front());
    REQUIRE(box);
    return *box;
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

TEST_CASE("the pen tool draws a closed Bezier shape", "[ui][canvas]") {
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

TEST_CASE("a dragged pen handle reaches half the drag", "[ui][canvas][pen]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Pen);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {200, 200});
    const QPoint drag_end{480, 200};
    drag(canvas, {400, 200}, drag_end);
    QTest::keyClick(&canvas, Qt::Key_Return);
    const auto layers = canvas.controller().document().layers();
    const auto& shapes = layers.front().shapes;
    REQUIRE(shapes.size() == 1);
    const auto& path = std::get<domain::PathGeometry>(shapes.front().geometry).path;
    const auto& curve = std::get<domain::CubicSegment>(path.subpaths.front().segments.front());
    const double drag_length =
        domain::distance(canvas.view().to_document(QPointF{drag_end}), curve.to);
    constexpr double HALF = 0.5;
    constexpr double TOLERANCE = 1e-6;
    REQUIRE(
        std::abs(domain::distance(curve.control2, curve.to) - (drag_length * HALF)) < TOLERANCE);
}

TEST_CASE("the pen draws on from the end of an open line", "[ui][canvas][pen]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Pen);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {200, 200});
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {320, 200});
    QTest::keyClick(&canvas, Qt::Key_Return);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {320, 200});
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {420, 300});
    QTest::keyClick(&canvas, Qt::Key_Return);
    const auto layers = canvas.controller().document().layers();
    const auto& shapes = layers.front().shapes;
    REQUIRE(shapes.size() == 1);
    const auto& path = std::get<domain::PathGeometry>(shapes.front().geometry).path;
    REQUIRE(path.subpaths.size() == 1);
    REQUIRE(path.subpaths.front().segments.size() == 2);
    REQUIRE(path.subpaths.front().closure == domain::Closure::Open);
}

TEST_CASE("dragging a straight segment with the shape tool bends it", "[ui][canvas][nodes]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Pen);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {200, 300});
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {400, 300});
    QTest::keyClick(&canvas, Qt::Key_Return);
    canvas.set_tool(ui::ToolKind::Node);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {300, 300});
    drag(canvas, {300, 300}, {300, 220});
    const auto layers = canvas.controller().document().layers();
    const auto& shapes = layers.front().shapes;
    REQUIRE(shapes.size() == 1);
    const auto& path = std::get<domain::PathGeometry>(shapes.front().geometry).path;
    REQUIRE(path.subpaths.front().segments.size() == 1);
    REQUIRE(std::holds_alternative<domain::CubicSegment>(path.subpaths.front().segments.front()));
}

TEST_CASE("the eraser cuts a rectangle in two shapes", "[ui][canvas][erase]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Rectangle);
    drag(canvas, {200, 200}, {400, 300});
    canvas.controller().editor().clear_selection();
    canvas.set_tool(ui::ToolKind::Eraser);
    drag(canvas, {300, 150}, {300, 350});
    const auto layers = canvas.controller().document().layers();
    REQUIRE(layers.front().shapes.size() == 2);
}

TEST_CASE("the bracket keys resize the eraser and the size is kept", "[ui][canvas][erase]") {
    // Settings of its own: the suite also runs in another language alongside.
    const QString suite_name = QApplication::applicationName();
    QApplication::setApplicationName(
        suite_name + QStringLiteral("-eraser-") + QString::number(QApplication::applicationPid()));
    const QString size_key = QStringLiteral("tools/eraserSizePx");
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Eraser);
    QTest::keyClick(&canvas, Qt::Key_BracketRight);
    const double bigger = QSettings{}.value(size_key).toDouble();
    QTest::keyClick(&canvas, Qt::Key_BracketLeft);
    QTest::keyClick(&canvas, Qt::Key_BracketLeft);
    const double smaller = QSettings{}.value(size_key).toDouble();
    REQUIRE(bigger > smaller);
    ui::EraserTool again{canvas};
    REQUIRE(std::abs(again.size_px() - smaller) < 1e-9);
    QSettings{}.clear();
    QApplication::setApplicationName(suite_name);
}

TEST_CASE("an end dragged onto the end of another line joins it", "[ui][canvas][nodes]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Pen);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {200, 300});
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {300, 300});
    QTest::keyClick(&canvas, Qt::Key_Return);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {400, 300});
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {500, 300});
    QTest::keyClick(&canvas, Qt::Key_Return);
    REQUIRE(canvas.controller().document().layers().front().shapes.size() == 2);
    canvas.set_tool(ui::ToolKind::Node);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {250, 300});
    drag(canvas, {300, 300}, {402, 302});
    const auto layers = canvas.controller().document().layers();
    const auto& shapes = layers.front().shapes;
    REQUIRE(shapes.size() == 1);
    const auto& path = std::get<domain::PathGeometry>(shapes.front().geometry).path;
    REQUIRE(path.subpaths.size() == 1);
    REQUIRE(path.subpaths.front().segments.size() == 2);
}

TEST_CASE("an end dragged onto the other end of its line closes it", "[ui][canvas][nodes]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Pen);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {200, 200});
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {350, 200});
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {350, 350});
    QTest::keyClick(&canvas, Qt::Key_Return);
    canvas.set_tool(ui::ToolKind::Node);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {275, 200});
    drag(canvas, {350, 350}, {203, 202});
    const auto layers = canvas.controller().document().layers();
    const auto& shapes = layers.front().shapes;
    REQUIRE(shapes.size() == 1);
    const auto& path = std::get<domain::PathGeometry>(shapes.front().geometry).path;
    REQUIRE(path.subpaths.size() == 1);
    REQUIRE(path.subpaths.front().closure == domain::Closure::Closed);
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
    // The README poster, opened in the window with an object selected.
    window.open_path(QStringLiteral(QT_TESTCASE_SOURCEDIR "/../docs/examples/showcase.bdraw"));
    ui::Canvas& canvas = canvas_of(window);
    canvas.fit_page();
    const auto shapes = canvas.controller().document().layers().front().shapes;
    REQUIRE_FALSE(shapes.empty());
    canvas.set_tool(ui::ToolKind::Select);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {700, 430});
    QApplication::processEvents();
    REQUIRE(window.grab().save(QString::fromLocal8Bit(target)));
}

TEST_CASE("texts are typed directly on the canvas", "[ui][text]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Text);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {300, 300});
    auto* editor = canvas.findChild<QPlainTextEdit*>();
    REQUIRE(editor != nullptr);
    REQUIRE(editor->isVisible());
    QTest::keyClicks(editor, QStringLiteral("BORBA"));
    QTest::keyClick(editor, Qt::Key_Return, Qt::ControlModifier);
    const auto layers = canvas.controller().document().layers();
    REQUIRE(layers.front().shapes.size() == 1);
    REQUIRE(
        std::get<domain::TextGeometry>(layers.front().shapes.front().geometry).content == "BORBA");
    REQUIRE_FALSE(editor->isVisible());
}

TEST_CASE("the knife cuts a filled shape in two", "[ui][knife]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.controller().defaults().style.fill = domain::brand::ELECTRIC_BLUE;
    canvas.set_tool(ui::ToolKind::Rectangle);
    drag(canvas, {300, 200}, {500, 400});
    canvas.controller().editor().clear_selection();
    canvas.set_tool(ui::ToolKind::Knife);
    drag(canvas, {400, 150}, {400, 450});
    REQUIRE(canvas.controller().document().layers().front().shapes.size() == 2);
}

TEST_CASE("pages are added and switched from the controller", "[ui][pages]") {
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(window);
    auto& controller = canvas.controller();
    REQUIRE(controller.apply(controller.editor().add_sheet({}, "Layer")));
    REQUIRE(controller.document().sheets().size() == 2);
    auto* tabs = window.findChild<QTabBar*>(QStringLiteral("pages"));
    REQUIRE(tabs != nullptr);
    REQUIRE(tabs->count() == 2);
    tabs->setCurrentIndex(0);
    REQUIRE(controller.document().active_sheet() == 0);
}

TEST_CASE("Ctrl keeps a 2-point line level", "[ui][canvas][straight]") {
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(shown(window));
    canvas.set_tool(ui::ToolKind::Line);
    drag_holding(canvas, {200, 300}, {420, 312}, Qt::ControlModifier);
    REQUIRE(lone_shape_bounds(canvas).height() < 1e-6);
}

TEST_CASE("Ctrl keeps a moved shape on its line", "[ui][canvas][straight]") {
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(shown(window));
    canvas.set_tool(ui::ToolKind::Rectangle);
    drag(canvas, {200, 200}, {300, 260});
    const domain::Rect before = lone_shape_bounds(canvas);
    canvas.set_tool(ui::ToolKind::Select);
    drag_holding(canvas, {250, 230}, {420, 245}, Qt::ControlModifier);
    const domain::Rect after = lone_shape_bounds(canvas);
    REQUIRE(after.min.x > before.min.x);
    REQUIRE(std::abs(after.min.y - before.min.y) < 1e-6);
}

TEST_CASE("Ctrl keeps a dragged node in line with its neighbour", "[ui][canvas][straight]") {
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(shown(window));
    canvas.set_tool(ui::ToolKind::Pen);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {200, 300});
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {300, 300});
    QTest::keyClick(&canvas, Qt::Key_Return);
    canvas.set_tool(ui::ToolKind::Node);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {250, 300});
    drag_holding(canvas, {300, 300}, {420, 311}, Qt::ControlModifier);
    const domain::Rect box = lone_shape_bounds(canvas);
    REQUIRE(box.width() > 0.0);
    REQUIRE(box.height() < 1e-6);
}

TEST_CASE("a right click on a shape selects it and lists what it can do", "[ui][context]") {
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(shown(window));
    canvas.set_tool(ui::ToolKind::Rectangle);
    drag(canvas, {200, 200}, {300, 260});
    canvas.controller().editor().clear_selection();
    canvas.set_tool(ui::ToolKind::Select);
    // On its outline: a rectangle drawn with no fill is picked by its edge.
    right_click(canvas, {200, 230});
    REQUIRE(canvas.controller().editor().selection().size() == 1);
    const QStringList texts = context_menu_texts(window);
    REQUIRE(texts.contains(ui::MainWindow::tr("Cu&t")));
    REQUIRE(texts.contains(ui::MainWindow::tr("De&lete")));
    REQUIRE(texts.contains(ui::MainWindow::tr("Convert to &Curves")));
    REQUIRE(texts.contains(ui::MainWindow::tr("&Order")));
    REQUIRE_FALSE(texts.contains(ui::MainWindow::tr("&Group")));
    REQUIRE_FALSE(texts.contains(ui::MainWindow::tr("&Ungroup")));
}

TEST_CASE("a right click on a path offers to edit its nodes", "[ui][context]") {
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(shown(window));
    canvas.set_tool(ui::ToolKind::Line);
    drag(canvas, {200, 300}, {400, 300});
    canvas.set_tool(ui::ToolKind::Select);
    right_click(canvas, {300, 300});
    auto* menu = window.findChild<QMenu*>(QString::fromLatin1(ui::CONTEXT_MENU_NAME));
    REQUIRE(menu != nullptr);
    REQUIRE_FALSE(menu->actions().isEmpty());
    menu->actions().front()->trigger();
    menu->close();
    REQUIRE(canvas.tool() == ui::ToolKind::Node);
}

TEST_CASE("a right click on empty space clears the selection", "[ui][context]") {
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(shown(window));
    canvas.set_tool(ui::ToolKind::Rectangle);
    drag(canvas, {200, 200}, {300, 260});
    canvas.set_tool(ui::ToolKind::Select);
    right_click(canvas, {600, 600});
    REQUIRE(canvas.controller().editor().selection().empty());
    const QStringList texts = context_menu_texts(window);
    REQUIRE(texts.contains(ui::MainWindow::tr("&Paste")));
    REQUIRE(texts.contains(ui::MainWindow::tr("Select &All")));
    REQUIRE_FALSE(texts.contains(ui::MainWindow::tr("De&lete")));
}

TEST_CASE("a right click with a drawing tool shows no menu", "[ui][context]") {
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(shown(window));
    canvas.set_tool(ui::ToolKind::Rectangle);
    right_click(canvas, {250, 230});
    REQUIRE(window.findChild<QMenu*>(QString::fromLatin1(ui::CONTEXT_MENU_NAME)) == nullptr);
}

TEST_CASE("the button for tools with no room is as deep as a tool", "[ui][toolbar]") {
    constexpr QSize SHORT_WINDOW{1000, 480};
    constexpr int TOOL_DEPTH_PX = 24;
    ui::MainWindow window;
    window.resize(SHORT_WINDOW);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    auto* more = window.findChild<QToolButton*>(QString::fromLatin1(ui::OVERFLOW_BUTTON_NAME));
    REQUIRE(more != nullptr);
    REQUIRE(more->isVisible());
    REQUIRE(more->height() >= TOOL_DEPTH_PX);
    REQUIRE_FALSE(more->icon().isNull());
    REQUIRE_FALSE(more->toolTip().isEmpty());
}

TEST_CASE("Space let go in another window no longer pans", "[ui][canvas]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Rectangle);

    QTest::keyPress(&canvas, Qt::Key_Space);
    QFocusEvent lost{QEvent::FocusOut, Qt::ActiveWindowFocusReason};
    QApplication::sendEvent(&canvas, &lost);
    drag(canvas, {200, 200}, {400, 320});

    REQUIRE(canvas.controller().document().layers().front().shapes.size() == 1);
}

TEST_CASE("a sideways wheel turn scrolls sideways without zooming", "[ui][canvas]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    const QPointF centre = QRectF{canvas.rect()}.center();
    const double scale = canvas.view().scale();
    const domain::Point before = canvas.view().to_document(centre);

    constexpr int NOTCH = 120;
    QWheelEvent sideways{
        centre,
        canvas.mapToGlobal(centre),
        QPoint{},
        QPoint{NOTCH, 0},
        Qt::NoButton,
        Qt::NoModifier,
        Qt::NoScrollPhase,
        false};
    QApplication::sendEvent(&canvas, &sideways);

    REQUIRE(canvas.view().scale() == scale);
    const domain::Point after = canvas.view().to_document(centre);
    REQUIRE(after.x != before.x);
    REQUIRE(after.y == before.y);
}
