// Every menu command, with every kind of selection: none may crash. Dialogs are dismissed as
// soon as they open.
#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPointer>
#include <QTest>
#include <QTimer>
#include <random>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/infra/images.hpp"
#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"

using namespace borba::draw;

namespace {

constexpr int WINDOW_WIDTH = 1440;
constexpr int WINDOW_HEIGHT = 900;
constexpr int DISMISS_EVERY_MS = 20;
constexpr int GESTURES_PER_TOOL = 60;
constexpr std::uint32_t SEED = 7;

/// Commands that end the session or wait on the user outside a dialog.
bool skipped(const QAction* action) {
    const QString text = action->text();
    return action->menu() != nullptr || action->isSeparator() ||
           text == ui::MainWindow::tr("&Quit");
}

void dismiss_dialogs() {
    for (QWidget* widget : QApplication::topLevelWidgets()) {
        if (auto* dialog = qobject_cast<QDialog*>(widget);
            dialog != nullptr && dialog->isVisible()) {
            dialog->reject();
        }
    }
}

/// Puts a rectangle, an ellipse, a text, a group and an image on the page.
void fill_page(ui::Canvas& canvas) {
    auto& controller = canvas.controller();
    auto& editor = controller.editor();
    domain::Shape box;
    box.geometry = domain::RectangleGeometry{{{10, 10}, {60, 40}}, 3.0};
    box.style.fill = domain::brand::ELECTRIC_BLUE;
    domain::Shape round;
    round.geometry = domain::EllipseGeometry{{{30, 30}, {90, 80}}};
    round.style.fill = domain::brand::DESTRUCTIVE;
    domain::Shape text;
    text.geometry =
        domain::TextGeometry{{20, 100}, "BORBA", {"Inter", 24, {}, {}}, {}, {}, std::nullopt};
    text.style.fill = domain::brand::BLACK;
    text.style.stroke.reset();
    QImage picture{80, 60, QImage::Format_RGB32};
    picture.fill(Qt::white);
    QPainter painter{&picture};
    painter.fillRect(QRect{20, 15, 40, 30}, Qt::black);
    painter.end();
    auto image = infra::image_shape(picture);
    REQUIRE(image.has_value());
    REQUIRE(
        controller.apply(editor.insert({box, round, text, *image}, application::EditAction::Draw)));
    editor.select_all();
}

} // namespace

TEST_CASE("every menu command survives every kind of selection", "[ui][monkey]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = *window.findChild<ui::Canvas*>();
    auto& editor = canvas.controller().editor();
    QTimer dismisser;
    QObject::connect(&dismisser, &QTimer::timeout, &dismisser, dismiss_dialogs);
    dismisser.start(DISMISS_EVERY_MS);

    // Every command the window owns: menus, toolbox, palette swatches and shortcuts.
    // Actions are watched: some (the recent files) are rebuilt while the test runs.
    std::vector<QPointer<QAction>> actions;
    for (QAction* action : window.findChildren<QAction*>()) {
        if (!skipped(action)) {
            actions.emplace_back(action);
        }
    }
    REQUIRE(actions.size() > 50);

    const std::array<std::function<void()>, 5> selections{
        [&] { editor.clear_selection(); },
        [&] { editor.select_all(); },
        [&] {
            const auto shapes = editor.document().layers().front().shapes;
            if (!shapes.empty()) {
                editor.select({shapes.back().id});
            }
        },
        [&] {
            const auto shapes = editor.document().layers().front().shapes;
            if (shapes.size() >= 2) {
                editor.select({shapes.front().id, shapes.at(1).id});
            }
        },
        [&] {
            editor.select_all();
            (void)editor.group_selection();
        },
    };
    for (const auto& select : selections) {
        editor.mark_saved();
        fill_page(canvas);
        for (const QPointer<QAction>& action : actions) {
            if (action.isNull()) {
                continue;
            }
            editor.mark_saved();
            if (editor.document().layers().empty() ||
                editor.document().layers().front().shapes.empty()) {
                fill_page(canvas);
            }
            select();
            canvas.controller().touch();
            if (!action.isNull() && action->isEnabled()) {
                action->trigger();
                QApplication::processEvents();
            }
            canvas.set_tool(ui::ToolKind::Select);
        }
    }
    dismisser.stop();
    SUCCEED();
}

TEST_CASE("every tool survives random clicks, drags and keys", "[ui][monkey]") {
    ui::MainWindow window;
    window.resize(WINDOW_WIDTH, WINDOW_HEIGHT);
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    ui::Canvas& canvas = *window.findChild<ui::Canvas*>();
    QTimer dismisser;
    QObject::connect(&dismisser, &QTimer::timeout, &dismisser, dismiss_dialogs);
    dismisser.start(DISMISS_EVERY_MS);
    fill_page(canvas);
    canvas.fit_page();
    std::mt19937 random{SEED};
    std::uniform_int_distribution<int> across{0, canvas.width() - 1};
    std::uniform_int_distribution<int> down{0, canvas.height() - 1};
    std::uniform_int_distribution<int> gesture{0, 5};
    constexpr std::array KEYS{
        Qt::Key_Return,
        Qt::Key_Escape,
        Qt::Key_Delete,
        Qt::Key_Left,
        Qt::Key_BracketLeft,
        Qt::Key_BracketRight,
        Qt::Key_Backspace};
    std::uniform_int_distribution<std::size_t> key{0, KEYS.size() - 1};
    for (const ui::ToolKind tool : ui::ALL_TOOLS) {
        for (int round = 0; round < GESTURES_PER_TOOL; ++round) {
            canvas.controller().editor().mark_saved();
            if (canvas.controller().document().layers().front().shapes.empty()) {
                fill_page(canvas);
            }
            canvas.set_tool(tool);
            const QPoint from{across(random), down(random)};
            const QPoint to{across(random), down(random)};
            switch (gesture(random)) {
            case 0:
                QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, from);
                break;
            case 1:
                QTest::mousePress(&canvas, Qt::LeftButton, Qt::NoModifier, from);
                QTest::mouseMove(&canvas, (from + to) / 2);
                QTest::mouseMove(&canvas, to);
                QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::NoModifier, to);
                break;
            case 2:
                QTest::mouseDClick(&canvas, Qt::LeftButton, Qt::NoModifier, from);
                break;
            case 3:
                QTest::mouseClick(&canvas, Qt::RightButton, Qt::NoModifier, from);
                break;
            case 4:
                QTest::mousePress(&canvas, Qt::LeftButton, Qt::ShiftModifier, from);
                QTest::mouseMove(&canvas, to);
                QTest::mouseRelease(&canvas, Qt::LeftButton, Qt::ShiftModifier, to);
                break;
            default:
                QTest::keyClick(&canvas, KEYS.at(key(random)));
                break;
            }
            QApplication::processEvents();
        }
    }
    // The one-off tools: placement, points, envelope.
    canvas.controller().editor().select_all();
    canvas.begin_envelope();
    QTest::mouseClick(&canvas, Qt::LeftButton, Qt::NoModifier, {300, 300});
    QTest::keyClick(&canvas, Qt::Key_Return);
    canvas.begin_points(3, QStringLiteral("%1"), [](std::vector<domain::Point>) {});
    QTest::keyClick(&canvas, Qt::Key_Escape);
    canvas.begin_placement({});
    dismisser.stop();
    SUCCEED();
}
