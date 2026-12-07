#include <QApplication>
#include <QRect>
#include <QSettings>
#include <QTest>
#include <array>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/window_placement.hpp"

using namespace borba::draw;

namespace {

constexpr QRect SCREEN{0, 0, 1366, 728};
constexpr QRect SECOND_SCREEN{1366, 0, 1920, 1040};
constexpr QSize LEFT_SIZE{640, 480};
// How far the frame the system draws around a window may push its inside past a screen edge.
constexpr int FRAME_SLACK = 8;

/// Settings of their own while it lives: windows of the suites running alongside save theirs.
struct OwnSettings {
    QString suite_name = QApplication::applicationName();

    OwnSettings() {
        QApplication::setApplicationName(
            suite_name + QStringLiteral("-placement-") +
            QString::number(QApplication::applicationPid()));
        QSettings{}.clear();
    }
    OwnSettings(const OwnSettings&) = delete;
    OwnSettings(OwnSettings&&) = delete;
    OwnSettings& operator=(const OwnSettings&) = delete;
    OwnSettings& operator=(OwnSettings&&) = delete;
    ~OwnSettings() {
        QSettings{}.clear();
        QApplication::setApplicationName(suite_name);
    }
};

/// Leaves a window at `area` and closes it, which keeps its place for the next start.
void leave_window_at(const QRect& area) {
    ui::MainWindow window;
    window.show();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    window.setGeometry(area);
    REQUIRE(window.close());
}

/// Whether the window shows whole on one of the screens, give or take its frame.
bool shows_whole(const ui::MainWindow& window) {
    QList<QRect> areas = ui::available_areas();
    for (QRect& area : areas) {
        area.adjust(-FRAME_SLACK, -FRAME_SLACK, FRAME_SLACK, FRAME_SLACK);
    }
    return window.isMaximized() || ui::fits_a_screen(window.geometry(), areas);
}

} // namespace

TEST_CASE("a window fits a screen only when it lies whole on one", "[ui][placement]") {
    const std::array screens{SCREEN, SECOND_SCREEN};
    REQUIRE(ui::fits_a_screen({100, 100, 800, 500}, screens));
    REQUIRE(ui::fits_a_screen({1500, 40, 1200, 900}, screens));
    REQUIRE(ui::fits_a_screen(SCREEN, screens));
    // Taller than the screen, as a window sized by its panels on a small laptop.
    REQUIRE_FALSE(ui::fits_a_screen({0, 0, 1400, 900}, screens));
    // Left on a monitor that is no longer connected.
    REQUIRE_FALSE(ui::fits_a_screen({4000, 100, 800, 600}, screens));
    // Across the seam between two screens.
    REQUIRE_FALSE(ui::fits_a_screen({1000, 100, 800, 600}, screens));
    REQUIRE_FALSE(ui::fits_a_screen({100, 100, 800, 500}, {}));
}

TEST_CASE("the first start opens the window maximized", "[ui][placement]") {
    const OwnSettings settings;
    ui::MainWindow window;
    window.show_placed();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    REQUIRE(window.isMaximized());
}

TEST_CASE("the window opens where it was left", "[ui][placement]") {
    const OwnSettings settings;
    const QRect area = ui::available_areas().value(0);
    REQUIRE(area.width() > LEFT_SIZE.width());
    REQUIRE(area.height() > LEFT_SIZE.height());
    const QRect left_at{area.topLeft() + QPoint{40, 40}, LEFT_SIZE};
    leave_window_at(left_at);

    ui::MainWindow window;
    window.show_placed();
    REQUIRE(QTest::qWaitForWindowExposed(&window));
    REQUIRE_FALSE(window.isMaximized());
    REQUIRE(window.geometry().size() == left_at.size());
    REQUIRE(shows_whole(window));
}

TEST_CASE("a window left where no screen shows it whole opens on a screen", "[ui][placement]") {
    const OwnSettings settings;
    const QRect area = ui::available_areas().value(0);
    const std::array lost{
        QRect{area.topLeft(), area.size() * 3},
        QRect{area.bottomRight() + QPoint{2000, 2000}, LEFT_SIZE}};
    for (const QRect& left_at : lost) {
        leave_window_at(left_at);
        ui::MainWindow window;
        window.show_placed();
        REQUIRE(QTest::qWaitForWindowExposed(&window));
        REQUIRE(shows_whole(window));
        REQUIRE(window.close());
    }
}
