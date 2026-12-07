#include <QAction>
#include <QApplication>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"

#include "support/shapes.hpp"

using namespace borba::draw;

namespace {

constexpr int WAIT_MS = 10'000;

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

std::size_t saved_shapes(const QString& path) {
    const auto saved = infra::load_document(path);
    REQUIRE(saved);
    return saved->layers().front().shapes.size();
}

} // namespace

TEST_CASE("Ctrl+S saves in the background and the drawing counts as saved", "[ui][save]") {
    const QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const QString path = folder.filePath(QStringLiteral("drawing.bdraw"));
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(window);
    auto& controller = canvas.controller();
    controller.set_file_path(path);
    REQUIRE(controller.editor().add(testing::rectangle({10, 10}, {40, 30})));
    controller.touch();
    QAction* save = action_named(window, "&Save");
    REQUIRE(save != nullptr);

    save->trigger();
    REQUIRE(QTest::qWaitFor([&controller] { return !controller.editor().modified(); }, WAIT_MS));
    REQUIRE(saved_shapes(path) == 1);
}

TEST_CASE("an edit made while saving keeps the drawing unsaved", "[ui][save]") {
    const QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const QString path = folder.filePath(QStringLiteral("drawing.bdraw"));
    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(window);
    auto& controller = canvas.controller();
    controller.set_file_path(path);
    REQUIRE(controller.editor().add(testing::rectangle({10, 10}, {40, 30})));
    controller.touch();
    QAction* save = action_named(window, "&Save");
    REQUIRE(save != nullptr);

    save->trigger();
    // Before the save lands: another shape.
    REQUIRE(controller.editor().add(testing::rectangle({50, 10}, {80, 30})));
    controller.touch();
    REQUIRE(QTest::qWaitFor([&path] { return QFile::exists(path); }, WAIT_MS));
    QTest::qWait(1);
    QApplication::processEvents();

    // The file holds the drawing as it was when saving began; the later edit is not on disk.
    REQUIRE(saved_shapes(path) == 1);
    REQUIRE(controller.editor().modified());
    controller.editor().mark_saved();
}
