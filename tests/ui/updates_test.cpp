#include <QAction>
#include <QApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/update_checker.hpp"

#include "support/shapes.hpp"

using namespace borba::draw;

namespace {

constexpr int WAIT_MS = 10'000;
constexpr int RUNNING_MAJOR = 4;
const QByteArray PACKAGE_BYTES{"synthetic installer bytes"};

/// A folder serving a release announcement and its package as local files.
struct FakeRelease {
    QTemporaryDir folder;
    QUrl endpoint;

    /// @param tag the tag announced
    /// @param digest the SHA-256 announced for the package
    FakeRelease(const QString& tag, const QByteArray& digest) {
        REQUIRE(folder.isValid());
        QFile package{folder.filePath(QStringLiteral("BorbaDraw-9.0.0-x64.msi"))};
        REQUIRE(package.open(QIODevice::WriteOnly));
        package.write(PACKAGE_BYTES);
        package.close();
        const QString json =
            QStringLiteral(
                R"({"tag_name": "%1", "html_url": "https://example.test/%1", "assets": [)"
                R"({"name": "BorbaDraw-9.0.0-x64.msi", "browser_download_url": "%2",)"
                R"( "digest": "sha256:%3"}]})")
                .arg(
                    tag,
                    QUrl::fromLocalFile(package.fileName()).toString(),
                    QString::fromLatin1(digest));
        QFile announcement{folder.filePath(QStringLiteral("latest.json"))};
        REQUIRE(announcement.open(QIODevice::WriteOnly));
        announcement.write(json.toUtf8());
        endpoint = QUrl::fromLocalFile(announcement.fileName());
    }
};

QByteArray digest_of(const QByteArray& bytes) {
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex();
}

/// Settings, name and version of their own for one test: windows of the suites running
/// alongside would otherwise take what an update kept.
class UpdatedApplication {
public:
    /// @param version the version the application runs as
    explicit UpdatedApplication(const QString& version)
        : name_(QApplication::applicationName())
        , version_(QApplication::applicationVersion()) {
        QApplication::setApplicationName(
            name_ + QStringLiteral("-updated-") + QString::number(QApplication::applicationPid()));
        QApplication::setApplicationVersion(version);
        QSettings{}.setValue(QStringLiteral("updates/automatic"), false);
    }
    UpdatedApplication(const UpdatedApplication&) = delete;
    UpdatedApplication& operator=(const UpdatedApplication&) = delete;
    UpdatedApplication(UpdatedApplication&&) = delete;
    UpdatedApplication& operator=(UpdatedApplication&&) = delete;
    ~UpdatedApplication() {
        QSettings{}.clear();
        QApplication::setApplicationName(name_);
        QApplication::setApplicationVersion(version_);
    }

private:
    QString name_;
    QString version_;
};

/// The text of the window's status bar message.
QString message_of(ui::MainWindow& window) {
    auto* label = window.findChild<QLabel*>(QString::fromLatin1(ui::MESSAGE_LABEL_NAME));
    REQUIRE(label != nullptr);
    return label->text();
}

/// Help > Check for Updates, as a person picks it.
void check_by_hand(ui::MainWindow& window) {
    for (QAction* action : window.findChildren<QAction*>()) {
        if (action->text() == ui::MainWindow::tr("Check for &Updates")) {
            action->trigger();
            return;
        }
    }
    FAIL("Help > Check for Updates is missing");
}

/// The box answering a check asked for by hand, once it shows.
QMessageBox* answer_of(ui::MainWindow& window) {
    QMessageBox* box = nullptr;
    const bool shown = QTest::qWaitFor(
        [&] {
            box = window.findChild<QMessageBox*>(QString::fromLatin1(ui::UPDATE_ANSWER_NAME));
            return box != nullptr && box->isVisible();
        },
        WAIT_MS);
    REQUIRE(shown);
    return box;
}

ui::Canvas& canvas_of(ui::MainWindow& window) {
    auto* canvas = window.findChild<ui::Canvas*>();
    REQUIRE(canvas != nullptr);
    return *canvas;
}

} // namespace

TEST_CASE("a newer release is found and its package downloaded and checked", "[ui][updates]") {
    const FakeRelease release{QStringLiteral("v9"), digest_of(PACKAGE_BYTES)};
    ui::UpdateChecker checker{infra::InstallKind::WindowsInstaller, RUNNING_MAJOR};
    checker.set_endpoint(release.endpoint);

    QSignalSpy found{&checker, &ui::UpdateChecker::found};
    checker.check();
    REQUIRE(found.wait(WAIT_MS));
    REQUIRE(checker.available());
    REQUIRE(checker.available()->tag == QStringLiteral("v9"));

    QSignalSpy downloaded{&checker, &ui::UpdateChecker::downloaded};
    QSignalSpy progress{&checker, &ui::UpdateChecker::download_progress};
    checker.download();
    REQUIRE(downloaded.wait(WAIT_MS));
    // How far it got shows while it comes, and ends whole.
    REQUIRE_FALSE(progress.isEmpty());
    REQUIRE(progress.back().front().toInt() == 100);
    QFile package{downloaded.front().front().toString()};
    REQUIRE(package.open(QIODevice::ReadOnly));
    REQUIRE(package.readAll() == PACKAGE_BYTES);
    package.close();
    package.remove();
}

TEST_CASE("a damaged download is never handed over", "[ui][updates]") {
    const FakeRelease release{QStringLiteral("v9"), digest_of("other bytes")};
    ui::UpdateChecker checker{infra::InstallKind::WindowsInstaller, RUNNING_MAJOR};
    checker.set_endpoint(release.endpoint);
    QSignalSpy found{&checker, &ui::UpdateChecker::found};
    checker.check();
    REQUIRE(found.wait(WAIT_MS));

    QSignalSpy downloaded{&checker, &ui::UpdateChecker::downloaded};
    QSignalSpy failed{&checker, &ui::UpdateChecker::failed};
    checker.download();
    REQUIRE(failed.wait(WAIT_MS));
    REQUIRE(downloaded.isEmpty());
}

TEST_CASE("the running release is up to date", "[ui][updates]") {
    const FakeRelease release{QStringLiteral("v4"), digest_of(PACKAGE_BYTES)};
    ui::UpdateChecker checker{infra::InstallKind::WindowsInstaller, RUNNING_MAJOR};
    checker.set_endpoint(release.endpoint);
    QSignalSpy up_to_date{&checker, &ui::UpdateChecker::up_to_date};
    checker.check();
    REQUIRE(up_to_date.wait(WAIT_MS));
    REQUIRE_FALSE(checker.available());
}

TEST_CASE("the update button stays hidden until a release is found", "[ui][updates]") {
    ui::MainWindow window;
    auto* button = window.findChild<QPushButton*>(QString::fromLatin1(ui::UPDATE_BUTTON_NAME));
    REQUIRE(button != nullptr);
    REQUIRE(button->isHidden());
}

TEST_CASE("a drawing kept by an update opens again as it was", "[ui][updates]") {
    // Settings of their own: windows of the suites running alongside would take the drawing.
    const QString suite_name = QApplication::applicationName();
    QApplication::setApplicationName(
        suite_name + QStringLiteral("-update-") + QString::number(QApplication::applicationPid()));
    const QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const QString kept = folder.filePath(QStringLiteral("kept.bdraw"));
    domain::Document drawing = domain::Document::create(domain::PageSize::a4(), "Layer");
    REQUIRE(drawing.insert(drawing.with_fresh_ids(testing::rectangle({10, 10}, {40, 30}))));
    REQUIRE(infra::save_document(drawing, kept));
    const QString original = folder.filePath(QStringLiteral("original.bdraw"));
    {
        QSettings settings;
        settings.setValue(QStringLiteral("update/resumeFile"), kept);
        settings.setValue(QStringLiteral("update/resumePath"), original);
        settings.setValue(QStringLiteral("update/resumeModified"), true);
    }

    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(window);
    REQUIRE(
        QTest::qWaitFor([&canvas] { return canvas.controller().editor().modified(); }, WAIT_MS));
    REQUIRE(canvas.controller().file_path() == original);
    REQUIRE(canvas.controller().document().layers().front().shapes.size() == 1);
    // The copy is gone and the next start opens nothing.
    REQUIRE_FALSE(QFile::exists(kept));
    REQUIRE_FALSE(QSettings{}.contains(QStringLiteral("update/resumeFile")));
    canvas.controller().editor().mark_saved();
    QSettings{}.clear();
    QApplication::setApplicationName(suite_name);
}

TEST_CASE("a check that finds the running release hides the update button", "[ui][updates]") {
    const UpdatedApplication application{QStringLiteral("4.0.0")};
    ui::MainWindow window;
    auto* button = window.findChild<QPushButton*>(QString::fromLatin1(ui::UPDATE_BUTTON_NAME));
    auto* checker = window.findChild<ui::UpdateChecker*>();
    REQUIRE(button != nullptr);
    REQUIRE(checker != nullptr);

    const FakeRelease newer{QStringLiteral("v9"), digest_of(PACKAGE_BYTES)};
    checker->set_endpoint(newer.endpoint);
    QSignalSpy found{checker, &ui::UpdateChecker::found};
    checker->check();
    REQUIRE(found.wait(WAIT_MS));
    REQUIRE_FALSE(button->isHidden());
    REQUIRE(button->toolTip().contains(QStringLiteral("4.0.0")));

    const FakeRelease same{QStringLiteral("v4"), digest_of(PACKAGE_BYTES)};
    checker->set_endpoint(same.endpoint);
    QSignalSpy up_to_date{checker, &ui::UpdateChecker::up_to_date};
    checker->check();
    REQUIRE(up_to_date.wait(WAIT_MS));
    REQUIRE(button->isHidden());
}

TEST_CASE("an update that did not take over is not announced as installed", "[ui][updates]") {
    const UpdatedApplication application{QStringLiteral("4.0.0")};
    {
        QSettings settings;
        settings.setValue(QStringLiteral("update/resumePath"), QString{});
        settings.setValue(QStringLiteral("update/targetMajor"), RUNNING_MAJOR + 1);
    }
    ui::MainWindow window;
    REQUIRE(
        QTest::qWaitFor(
            [&window] {
                return message_of(window) == ui::MainWindow::tr(
                                                 "The update to v%1 did not finish: this is still "
                                                 "BorbaDraw %2. Try again, or install it from the "
                                                 "release page.")
                                                 .arg(RUNNING_MAJOR + 1)
                                                 .arg(QStringLiteral("4.0.0"));
            },
            WAIT_MS));
    REQUIRE(message_of(window).contains(QStringLiteral("4.0.0")));
    REQUIRE_FALSE(QSettings{}.contains(QStringLiteral("update/targetMajor")));
}

TEST_CASE("an update that took over names the version now running", "[ui][updates]") {
    const UpdatedApplication application{QStringLiteral("4.0.0")};
    {
        QSettings settings;
        settings.setValue(QStringLiteral("update/resumePath"), QString{});
        settings.setValue(QStringLiteral("update/targetMajor"), RUNNING_MAJOR);
    }
    ui::MainWindow window;
    REQUIRE(
        QTest::qWaitFor(
            [&window] {
                return message_of(window) == ui::MainWindow::tr("BorbaDraw %1 is installed.")
                                                 .arg(QStringLiteral("4.0.0"));
            },
            WAIT_MS));
}

TEST_CASE("a check by hand says so when there is nothing to install", "[ui][updates]") {
    const UpdatedApplication application{QStringLiteral("4.0.0")};
    ui::MainWindow window;
    window.show();
    auto* checker = window.findChild<ui::UpdateChecker*>();
    REQUIRE(checker != nullptr);
    const FakeRelease same{QStringLiteral("v4"), digest_of(PACKAGE_BYTES)};
    checker->set_endpoint(same.endpoint);
    check_by_hand(window);
    QMessageBox* answer = answer_of(window);
    REQUIRE(answer->text().contains(
        ui::MainWindow::tr("BorbaDraw %1 is up to date.").arg(QStringLiteral("4.0.0"))));
    REQUIRE(answer->text().contains(ui::MainWindow::tr("There is no newer version to install.")));
    REQUIRE(answer->icon() == QMessageBox::Information);
    answer->close();
}

TEST_CASE("a check by hand offers to install the release it finds", "[ui][updates]") {
    const UpdatedApplication application{QStringLiteral("4.0.0")};
    ui::MainWindow window;
    window.show();
    auto* checker = window.findChild<ui::UpdateChecker*>();
    REQUIRE(checker != nullptr);
    const FakeRelease newer{QStringLiteral("v9"), digest_of(PACKAGE_BYTES)};
    checker->set_endpoint(newer.endpoint);
    check_by_hand(window);
    QMessageBox* answer = answer_of(window);
    REQUIRE(answer->text().contains(QStringLiteral("v9")));
    REQUIRE(answer->buttons().size() == 2);
    answer->close();
}

TEST_CASE("a check by hand that cannot reach the server says so", "[ui][updates]") {
    const UpdatedApplication application{QStringLiteral("4.0.0")};
    ui::MainWindow window;
    window.show();
    auto* checker = window.findChild<ui::UpdateChecker*>();
    REQUIRE(checker != nullptr);
    const QTemporaryDir nowhere;
    REQUIRE(nowhere.isValid());
    checker->set_endpoint(QUrl::fromLocalFile(nowhere.filePath(QStringLiteral("missing.json"))));
    check_by_hand(window);
    QMessageBox* answer = answer_of(window);
    REQUIRE(answer->icon() == QMessageBox::Warning);
    answer->close();
}

TEST_CASE("an update cancelled in the Windows installer says so", "[ui][updates]") {
    const UpdatedApplication application{QStringLiteral("4.0.0")};
    {
        QSettings settings;
        settings.setValue(QStringLiteral("update/resumePath"), QString{});
        settings.setValue(QStringLiteral("update/targetMajor"), RUNNING_MAJOR + 1);
    }
    // What the waiter leaves once the installer is done: msiexec's "cancelled".
    const QDir folder{
        QDir{QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)}.filePath(
            QStringLiteral("update"))};
    REQUIRE(folder.mkpath(QStringLiteral(".")));
    const QString result = folder.filePath(QStringLiteral("installer-result.txt"));
    {
        QFile file{result};
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write("1602\r\n");
    }
    ui::MainWindow window;
    REQUIRE(
        QTest::qWaitFor(
            [&window] {
                return message_of(window) ==
                       ui::MainWindow::tr(
                           "The update to v%1 was cancelled: this is still BorbaDraw %2.")
                           .arg(RUNNING_MAJOR + 1)
                           .arg(QStringLiteral("4.0.0"));
            },
            WAIT_MS));
    REQUIRE_FALSE(QFile::exists(result));
}

TEST_CASE("an update the Windows installer failed points at its log", "[ui][updates]") {
    const UpdatedApplication application{QStringLiteral("4.0.0")};
    {
        QSettings settings;
        settings.setValue(QStringLiteral("update/resumePath"), QString{});
        settings.setValue(QStringLiteral("update/targetMajor"), RUNNING_MAJOR + 1);
    }
    QDir folder{QDir{QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)}.filePath(
        QStringLiteral("update"))};
    REQUIRE(folder.mkpath(QStringLiteral(".")));
    {
        QFile file{folder.filePath(QStringLiteral("installer-result.txt"))};
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write("1603");
    }
    ui::MainWindow window;
    REQUIRE(
        QTest::qWaitFor(
            [&window] {
                const QString message = message_of(window);
                return message.contains(QStringLiteral("1603")) &&
                       message.contains(QStringLiteral("install.log"));
            },
            WAIT_MS));
    REQUIRE(folder.removeRecursively());
}
