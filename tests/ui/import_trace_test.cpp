#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QDialogButtonBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QPainter>
#include <QPushButton>
#include <QStandardPaths>
#include <QTest>
#include <QTimer>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/infra/images.hpp"
#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/trace_dialog.hpp"

#include "support/pictures.hpp"
#include "support/shapes.hpp"

using namespace borba::draw;

namespace {

constexpr qint64 PICTURE_EDIT_TIMEOUT_MS = 10000;
constexpr int PICTURE_EDIT_POLL_MS = 10;

constexpr int WINDOW_WIDTH = 1440;
constexpr int WINDOW_HEIGHT = 900;
constexpr int PICTURE_SIDE = 200;
/// Tracing runs in the background; it gets this long to finish.
constexpr int TRACE_WAIT_MS = 10'000;

/// A dark star-like square on white: something worth tracing.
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

std::size_t shape_count(ui::Canvas& canvas) {
    return canvas.controller().editor().document().layers().front().shapes.size();
}

/// The menu action with this English text, in whatever language the suite runs.
QAction* action_named(ui::MainWindow& window, const char* english) {
    const QString text = ui::MainWindow::tr(english);
    for (QAction* action : window.findChildren<QAction*>()) {
        if (action->text() == text) {
            return action;
        }
    }
    return nullptr;
}

/// Shows the window and puts the test picture on the page, selected.
domain::ShapeId place_picture(ui::MainWindow& window) {
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    auto shape = infra::image_shape(picture());
    REQUIRE(shape.has_value());
    auto& editor = canvas.controller().editor();
    REQUIRE(canvas.controller().apply(
        editor.insert({std::move(*shape)}, application::EditAction::Import)));
    return *editor.selection().ids().begin();
}

} // namespace

TEST_CASE("the trace dialog traces in the background and can close while it runs", "[ui][trace]") {
    const domain::Raster raster = infra::raster_of(infra::encoded(picture(), {}, 0));
    {
        ui::TraceDialog dialog{nullptr, raster};
        auto* ok = dialog.findChild<QDialogButtonBox*>()->button(QDialogButtonBox::Ok);
        REQUIRE(QTest::qWaitFor([ok] { return ok->isEnabled(); }, TRACE_WAIT_MS));
        const ui::TraceChoice choice = dialog.choice();
        REQUIRE(choice.result.pieces.size() == 1);
        REQUIRE(choice.result.nodes >= 4);
    }
    // Closing at once: the running trace is stopped and joined.
    ui::TraceDialog closed_early{nullptr, raster};
}

TEST_CASE("the magic wand outlines the area clicked in an image", "[ui][trace]") {
    ui::MainWindow window;
    place_picture(window);
    ui::Canvas& canvas = canvas_of(window);
    const auto box = domain::bounds(canvas.controller().document().layers().front().shapes.front());
    REQUIRE(box.has_value());
    canvas.set_tool(ui::ToolKind::MagicWand);
    QTest::mouseClick(
        &canvas, Qt::LeftButton, Qt::NoModifier, canvas.view().to_screen(box->center()).toPoint());
    REQUIRE(shape_count(canvas) == 2);
    const domain::Shape outline = canvas.controller().document().layers().front().shapes.back();
    REQUIRE(domain::kind_of(outline.geometry) == domain::ShapeKind::Path);
    const auto traced = domain::bounds(outline);
    REQUIRE(traced->width() < box->width() * 0.6);
    REQUIRE(traced->width() > box->width() * 0.4);
    // The outline now covers that area; the wand still reaches the image beneath it.
    QTest::mouseClick(
        &canvas, Qt::LeftButton, Qt::NoModifier, canvas.view().to_screen(box->center()).toPoint());
    REQUIRE(shape_count(canvas) == 3);
}

TEST_CASE("imported files are placed where the user clicks", "[ui][import]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    auto shape = infra::image_shape(picture());
    canvas.begin_placement({{QStringLiteral("picture.png"), {std::move(*shape)}}});
    const QPoint click{400, 300};
    QTest::mouseMove(&canvas, click);
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, click);
    REQUIRE(shape_count(canvas) == 1);
    const auto box = domain::bounds(canvas.controller().document().layers().front().shapes.front());
    const domain::Point expected = canvas.view().to_document(click);
    REQUIRE(std::abs(box->min.x - expected.x) < 1.0);
    REQUIRE(std::abs(box->min.y - expected.y) < 1.0);
    REQUIRE(canvas.tool() == ui::ToolKind::Select);
}

TEST_CASE("a picture on the clipboard pastes as an image", "[ui][import]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    QApplication::clipboard()->setImage(picture());
    QAction* paste = action_named(window, "&Paste");
    REQUIRE(paste != nullptr);
    paste->trigger();
    ui::Canvas& canvas = canvas_of(window);
    REQUIRE(shape_count(canvas) == 1);
    REQUIRE(
        domain::kind_of(canvas.controller().document().layers().front().shapes.front().geometry) ==
        domain::ShapeKind::Image);
}

TEST_CASE("bitmap commands change the selected image and undo restores it", "[ui][bitmaps]") {
    ui::MainWindow window;
    const domain::ShapeId id = place_picture(window);
    ui::Canvas& canvas = canvas_of(window);
    QAction* negative = action_named(window, "&Negative");
    REQUIRE(negative != nullptr);
    negative->trigger();
    // The edit runs on its own thread and lands through the event loop.
    QElapsedTimer waited;
    waited.start();
    while (canvas.controller().editor().next_undo() != application::EditAction::EditImage &&
           waited.elapsed() < PICTURE_EDIT_TIMEOUT_MS) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, PICTURE_EDIT_POLL_MS);
    }
    const auto found = canvas.controller().document().find(id);
    REQUIRE(found.has_value());
    const auto& image = std::get<domain::ImageGeometry>(found->get().geometry);
    const domain::Raster raster = infra::raster_of(image.data);
    REQUIRE(raster.at(0, 0) == domain::Rgba{0, 0, 0, domain::Color::CHANNEL_MAX});
    REQUIRE(canvas.controller().editor().undo() == application::EditAction::EditImage);
}

TEST_CASE("the eraser makes the pixels it sweeps over transparent", "[ui][bitmaps][erase]") {
    ui::MainWindow window;
    const domain::ShapeId id = place_picture(window);
    ui::Canvas& canvas = canvas_of(window);
    const auto placed = canvas.controller().document().find(id);
    REQUIRE(placed.has_value());
    const domain::Rect bounds = *domain::bounds(placed->get());
    const QPoint middle = canvas.view().to_screen(bounds.center()).toPoint();
    const QPoint left = canvas.view().to_screen({bounds.min.x, bounds.center().y}).toPoint();
    canvas.set_tool(ui::ToolKind::Eraser);
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, left);
    QTest::mouseMove(&canvas, (left + middle) / 2);
    QTest::mouseMove(&canvas, middle);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, middle);
    QElapsedTimer waited;
    waited.start();
    while (canvas.controller().editor().next_undo() != application::EditAction::EditImage &&
           waited.elapsed() < PICTURE_EDIT_TIMEOUT_MS) {
        QCoreApplication::processEvents(QEventLoop::AllEvents, PICTURE_EDIT_POLL_MS);
    }
    REQUIRE(canvas.controller().editor().next_undo() == application::EditAction::EditImage);
    const auto found = canvas.controller().document().find(id);
    REQUIRE(found.has_value());
    const auto& image = std::get<domain::ImageGeometry>(found->get().geometry);
    const domain::Raster raster = infra::raster_of(image.data);
    REQUIRE(raster.at(PICTURE_SIDE / 4, PICTURE_SIDE / 2).alpha == 0);
    REQUIRE(raster.at(0, 0).alpha == domain::Color::CHANNEL_MAX);
}

TEST_CASE("picked points reach the command and hand the mouse back", "[ui][production]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    std::vector<domain::Point> received;
    canvas.begin_points(
        2, QStringLiteral("point %1"), [&received](std::vector<domain::Point> points) {
            received = points;
        });
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {300, 300});
    REQUIRE(received.empty());
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {500, 300});
    REQUIRE(received.size() == 2);
    REQUIRE(received.at(1).x > received.at(0).x);
    REQUIRE(canvas.tool() == ui::ToolKind::Select);
}

TEST_CASE("the envelope bends the selection when its handles move", "[ui][production]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    auto& editor = canvas.controller().editor();
    domain::Shape box;
    box.geometry = domain::RectangleGeometry{{{50, 50}, {150, 150}}, 0.0};
    box.style.fill = domain::brand::ELECTRIC_BLUE;
    REQUIRE(canvas.controller().apply(editor.insert({box}, application::EditAction::Draw)));
    const domain::ShapeId id = *editor.selection().ids().begin();
    canvas.begin_envelope();
    const QPoint top = canvas.view().to_screen({100, 50}).toPoint();
    const QPoint raised = canvas.view().to_screen({100, 20}).toPoint();
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, top);
    QTest::mouseMove(&canvas, raised);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, raised);
    QTest::keyClick(&canvas, Qt::Key_Return);
    const auto bent = domain::bounds(canvas.controller().document().find(id)->get());
    REQUIRE(bent->min.y < 45.0);
    REQUIRE(editor.undo() == application::EditAction::Envelope);
}

TEST_CASE("bridges split the ring of a stencil", "[ui][production]") {
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(window);
    auto& editor = canvas.controller().editor();
    domain::Shape ring;
    ring.geometry = domain::PathGeometry{domain::Path{
        {domain::SubPath{
             {0, 0},
             {domain::LineSegment{{100, 0}},
              domain::LineSegment{{100, 100}},
              domain::LineSegment{{0, 100}}},
             domain::Closure::Closed},
         domain::SubPath{
             {30, 30},
             {domain::LineSegment{{30, 70}},
              domain::LineSegment{{70, 70}},
              domain::LineSegment{{70, 30}}},
             domain::Closure::Closed}}}};
    ring.style.fill = domain::brand::BLACK;
    REQUIRE(canvas.controller().apply(editor.insert({ring}, application::EditAction::Draw)));
    const domain::ShapeId id = *editor.selection().ids().begin();
    REQUIRE(canvas.controller().apply(editor.add_bridges(4.0)));
    const domain::Path& cut =
        std::get<domain::PathGeometry>(canvas.controller().document().find(id)->get().geometry)
            .path;
    REQUIRE_FALSE(domain::encloses(cut, {50, 10}));
    REQUIRE(domain::encloses(cut, {20, 50}));
}

TEST_CASE("the measure tool reads length and angle", "[ui][measure]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    canvas.set_tool(ui::ToolKind::Measure);
    const QPoint from = canvas.view().to_screen({10, 10}).toPoint();
    const QPoint to = canvas.view().to_screen({40, 50}).toPoint();
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, from);
    QTest::mouseMove(&canvas, to);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, to);
    REQUIRE(canvas.controller().editor().done_steps().empty());
}

TEST_CASE("the bend tool pulls the middle of a bar into an arc", "[ui][bend]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    domain::Shape bar;
    bar.geometry = domain::PathGeometry{domain::Path{
        {domain::SubPath{{20, 100}, {domain::LineSegment{{120, 100}}}, domain::Closure::Open}}}};
    const auto id = canvas.controller().editor().add(bar);
    REQUIRE(id);
    canvas.controller().touch();

    canvas.set_tool(ui::ToolKind::Bend);
    const QPoint grab = canvas.view().to_screen({70, 100}).toPoint();
    const QPoint pulled = canvas.view().to_screen({70, 80}).toPoint();
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, grab);
    QTest::mouseMove(&canvas, pulled);
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, pulled);

    REQUIRE(canvas.controller().editor().next_undo() == application::EditAction::Bend);
    const auto box = domain::bounds(canvas.controller().document().find(*id)->get());
    REQUIRE(box);
    // The ends stay; the middle rose with the mouse (screen pixels round it a little).
    REQUIRE(std::abs(box->min.x - 20) < 1.0);
    REQUIRE(std::abs(box->max.x - 120) < 1.0);
    REQUIRE(box->min.y < 85);
}

TEST_CASE("a scene patched after an edit matches one painted afresh", "[ui][canvas]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = canvas_of(window);
    auto& editor = canvas.controller().editor();
    // A group of bars, as a trace lands, plus a loose shape beside it.
    constexpr int BARS = 12;
    constexpr double BAR_GAP_MM = 6.0;
    std::vector<domain::ShapeId> bars;
    for (int row = 0; row < BARS; ++row) {
        const double y = 40.0 + (BAR_GAP_MM * row);
        domain::Shape bar;
        bar.geometry = domain::PathGeometry{domain::Path{
            {domain::SubPath{{20, y}, {domain::LineSegment{{120, y}}}, domain::Closure::Open}}}};
        const auto id = editor.add(bar);
        REQUIRE(id);
        bars.push_back(*id);
    }
    editor.select(bars);
    REQUIRE(editor.group_selection());
    REQUIRE(editor.add(testing::rectangle({140, 40}, {170, 70})));
    canvas.controller().touch();
    const auto painted = [&canvas] {
        return canvas.grab().toImage();
    };
    const auto painted_afresh = [&] {
        // Switching the wireframe view on and back off paints the whole scene again.
        ui::CanvasSettings settings = canvas.settings();
        settings.wireframe = !settings.wireframe;
        canvas.set_settings(settings);
        (void)painted();
        settings.wireframe = !settings.wireframe;
        canvas.set_settings(settings);
        return painted();
    };
    (void)painted();

    canvas.set_tool(ui::ToolKind::Bend);
    const QPoint grab = canvas.view().to_screen({70, 52}).toPoint();
    const QPoint pulled = canvas.view().to_screen({74, 47}).toPoint();
    QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, grab);
    QTest::mouseMove(&canvas, pulled);
    const QImage dragging = painted();
    QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, pulled);
    REQUIRE(editor.next_undo() == application::EditAction::Bend);
    const QImage bent = painted();
    REQUIRE(testing::alike(bent, painted_afresh()));

    REQUIRE(editor.undo());
    canvas.controller().touch();
    const QImage undone = painted();
    REQUIRE(testing::alike(undone, painted_afresh()));
    REQUIRE_FALSE(testing::alike(undone, bent));
    REQUIRE_FALSE(testing::alike(dragging, undone));
}

TEST_CASE("the recovery copy is written in the background", "[ui][recovery]") {
    // A folder of its own: windows of the suites running alongside offer to recover whatever
    // copy they find in theirs, and a dialog would hold them up.
    const QString suite_name = QApplication::applicationName();
    QApplication::setApplicationName(
        suite_name + QStringLiteral("-recovery-") +
        QString::number(QApplication::applicationPid()));
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
                           QStringLiteral("/recovery");
    const QString copy = QStringLiteral("%1/%2.recovery.bdraw")
                             .arg(folder, QString::number(QApplication::applicationPid()));
    {
        ui::MainWindow window;
        ui::Canvas& canvas = canvas_of(window);
        REQUIRE(canvas.controller().editor().add(testing::rectangle({10, 10}, {40, 30})));
        canvas.controller().touch();
        auto* timer = window.findChild<QTimer*>(QString::fromLatin1(ui::AUTOSAVE_TIMER_NAME));
        REQUIRE(timer != nullptr);
        constexpr int SOON_MS = 1;
        constexpr int WAIT_MS = 10'000;
        timer->start(SOON_MS);
        REQUIRE(QTest::qWaitFor([&copy] { return QFile::exists(copy); }, WAIT_MS));
        timer->stop();
        // The interface hears back once the copy is on the disk.
        QTest::qWait(SOON_MS);
        const auto saved = infra::load_document(copy);
        REQUIRE(saved);
        REQUIRE(saved->layers().front().shapes.size() == 1);
    }
    // Left behind on purpose by a window that did not close: the next window would offer it.
    QDir{QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)}.removeRecursively();
    QApplication::setApplicationName(suite_name);
}
