#include <QAction>
#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>
#include <QTimer>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"

#include "support/shapes.hpp"

using namespace borba::draw;

namespace {

constexpr int WAIT_MS = 10'000;
constexpr int POLL_MS = 20;
constexpr qint64 SECONDS_APART = 60;

/// Settings, folders and name of their own for one test: windows of the suites running
/// alongside would otherwise offer to recover the copies it leaves.
class OwnApplication {
public:
    /// @param purpose a word naming the test, part of the name
    explicit OwnApplication(const QString& purpose)
        : name_(QApplication::applicationName()) {
        QApplication::setApplicationName(
            QStringLiteral("%1-%2-%3")
                .arg(name_, purpose, QString::number(QApplication::applicationPid())));
    }
    OwnApplication(const OwnApplication&) = delete;
    OwnApplication& operator=(const OwnApplication&) = delete;
    OwnApplication(OwnApplication&&) = delete;
    OwnApplication& operator=(OwnApplication&&) = delete;
    ~OwnApplication() {
        QSettings{}.clear();
        QDir{QStandardPaths::writableLocation(QStandardPaths::AppDataLocation)}.removeRecursively();
        QApplication::setApplicationName(name_);
    }

private:
    QString name_;
};

QString message_of(ui::MainWindow& window) {
    const auto* label = window.findChild<QLabel*>(QString::fromLatin1(ui::MESSAGE_LABEL_NAME));
    REQUIRE(label != nullptr);
    return label->text();
}

ui::Canvas& canvas_of(ui::MainWindow& window) {
    auto* canvas = window.findChild<ui::Canvas*>();
    REQUIRE(canvas != nullptr);
    return *canvas;
}

/// A blank drawing whose only layer carries `name`, written to `path` and dated `age` ago.
void write_copy(const QString& path, const QString& name, qint64 age_seconds) {
    const auto document = domain::Document::create(domain::PageSize::a4(), name.toStdString());
    REQUIRE(infra::save_document(document, path));
    QFile file{path};
    REQUIRE(file.open(QIODevice::ReadWrite));
    REQUIRE(file.setFileTime(
        QDateTime::currentDateTime().addSecs(-age_seconds), QFileDevice::FileModificationTime));
}

/// Answers the next question box with its default button, which is "recover" here.
class DefaultAnswer {
public:
    DefaultAnswer() {
        QObject::connect(&timer_, &QTimer::timeout, [this] {
            for (QWidget* widget : QApplication::topLevelWidgets()) {
                auto* box = qobject_cast<QMessageBox*>(widget);
                if (box != nullptr && box->isVisible()) {
                    asked_ = box->text();
                    box->defaultButton()->click();
                }
            }
        });
        timer_.start(POLL_MS);
    }

    [[nodiscard]] const QString& asked() const {
        return asked_;
    }

private:
    QTimer timer_;
    QString asked_;
};

QAction* action_with_shortcut(ui::MainWindow& window, const QString& key) {
    for (QAction* action : window.findChildren<QAction*>()) {
        if (action->shortcut() == QKeySequence::fromString(key)) {
            return action;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("recovery opens the newest copy it can read and keeps the others", "[ui][recovery]") {
    const OwnApplication application{QStringLiteral("recover")};
    const QString folder = QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) +
                           QStringLiteral("/recovery");
    REQUIRE(QDir{}.mkpath(folder));
    const QString damaged = folder + QStringLiteral("/1.recovery.bdraw");
    const QString newest = folder + QStringLiteral("/2.recovery.bdraw");
    const QString oldest = folder + QStringLiteral("/3.recovery.bdraw");
    {
        QFile file{damaged};
        REQUIRE(file.open(QIODevice::WriteOnly));
        file.write("not a drawing");
    }
    write_copy(newest, QStringLiteral("newest"), SECONDS_APART);
    write_copy(oldest, QStringLiteral("oldest"), 2 * SECONDS_APART);

    const DefaultAnswer answer;
    ui::MainWindow window;
    REQUIRE(
        QTest::qWaitFor(
            [&window] { return message_of(window).contains(QStringLiteral(".damaged")); },
            WAIT_MS));

    REQUIRE(answer.asked().contains(QStringLiteral("3")));
    REQUIRE(canvas_of(window).controller().document().layers().front().name == "newest");
    REQUIRE(QFile::exists(damaged + QStringLiteral(".damaged")));
    REQUIRE_FALSE(QFile::exists(damaged));
    REQUIRE_FALSE(QFile::exists(newest));
    // Offered again the next time BorbaDraw starts.
    REQUIRE(QFile::exists(oldest));
}

TEST_CASE("a Save As that cannot write keeps the drawing's name", "[ui][files]") {
    const OwnApplication application{QStringLiteral("save-as")};
    const QTemporaryDir folder;
    REQUIRE(folder.isValid());
    // A folder already has the name: no file can be written there, whoever runs the test
    // (root included) and on every system.
    const QString unreachable = folder.filePath(QStringLiteral("taken.bdraw"));
    REQUIRE(QDir{folder.path()}.mkdir(QStringLiteral("taken.bdraw")));

    ui::MainWindow window;
    ui::Canvas& canvas = canvas_of(window);
    REQUIRE(canvas.controller().editor().add(testing::rectangle({10, 10}, {40, 30})));
    canvas.controller().touch();
    QTimer chooser;
    QObject::connect(&chooser, &QTimer::timeout, [&unreachable] {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            auto* dialog = qobject_cast<QFileDialog*>(widget);
            if (dialog != nullptr && dialog->isVisible()) {
                // Typed in, as a person would: selectFile() falls back to the suggested name
                // when it does not take the path.
                auto* name = dialog->findChild<QLineEdit*>(QStringLiteral("fileNameEdit"));
                REQUIRE(name != nullptr);
                name->setText(unreachable);
                // Straight to "accepted": the dialog would open the folder instead.
                static_cast<QDialog*>(dialog)->done(QDialog::Accepted);
            }
        }
    });
    chooser.start(POLL_MS);
    QAction* save_as = action_with_shortcut(window, QStringLiteral("Ctrl+Shift+S"));
    REQUIRE(save_as != nullptr);
    save_as->trigger();

    const QString failure =
        QCoreApplication::translate("Messages", "The file could not be written.");
    REQUIRE(QTest::qWaitFor([&] { return message_of(window) == failure; }, WAIT_MS));
    REQUIRE(canvas.controller().file_path().isEmpty());
    REQUIRE_FALSE(
        QSettings{}.value(QStringLiteral("recentFiles")).toStringList().contains(unreachable));
    REQUIRE(canvas.controller().editor().modified());
}

TEST_CASE("a recent file that is gone is taken off the list", "[ui][files]") {
    const OwnApplication application{QStringLiteral("recent")};
    const QTemporaryDir folder;
    REQUIRE(folder.isValid());
    const QString gone = folder.filePath(QStringLiteral("gone.bdraw"));
    QSettings{}.setValue(QStringLiteral("recentFiles"), QStringList{gone});

    ui::MainWindow window;
    QMenu* recent = nullptr;
    for (QMenu* menu : window.findChildren<QMenu*>()) {
        if (menu->title() == ui::MainWindow::tr("Open &Recent")) {
            recent = menu;
        }
    }
    REQUIRE(recent != nullptr);
    REQUIRE(recent->actions().size() == 1);
    recent->actions().front()->trigger();

    REQUIRE(message_of(window).contains(QDir::toNativeSeparators(gone)));
    REQUIRE(QSettings{}.value(QStringLiteral("recentFiles")).toStringList().isEmpty());
    REQUIRE_FALSE(recent->isEnabled());
}
