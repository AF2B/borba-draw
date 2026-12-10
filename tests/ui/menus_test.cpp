#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QImage>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QTableWidget>
#include <QTest>
#include <QTimer>
#include <map>
#include <set>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/ui/main_window.hpp"

using namespace borba::draw;

namespace {

/// The longest a dialog the test opens is given to show.
constexpr int DIALOG_WAIT_MS = 5'000;
constexpr int DIALOG_POLL_MS = 20;
constexpr int PICTURE_SIDE = 8;

/// The letter an entry answers to after Alt, lower case, if it has one.
std::optional<QChar> mnemonic_of(const QString& text) {
    for (qsizetype index = 0; index + 1 < text.size(); ++index) {
        if (text.at(index) != u'&') {
            continue;
        }
        if (text.at(index + 1) == u'&') {
            ++index; // "&&" is a literal ampersand.
            continue;
        }
        return text.at(index + 1).toLower();
    }
    return std::nullopt;
}

/// Entries of one menu, or of the menu bar, that answer to the same letter, as readable lines.
QStringList clashes_in(const QList<QAction*>& actions, const QString& where) {
    std::map<QChar, QStringList> by_letter;
    for (const QAction* action : actions) {
        if (const auto letter = mnemonic_of(action->text())) {
            by_letter[*letter] << action->text();
        }
    }
    QStringList clashes;
    for (const auto& [letter, texts] : by_letter) {
        if (texts.size() > 1) {
            clashes << QStringLiteral("%1 '%2': %3").arg(where, letter, texts.join(u'|'));
        }
    }
    return clashes;
}

QStringList clashes_under(const QMenu& menu, const QString& where) {
    QStringList clashes = clashes_in(menu.actions(), where);
    for (const QAction* action : menu.actions()) {
        if (action->menu() != nullptr) {
            clashes << clashes_under(
                *action->menu(), where + QStringLiteral(" > ") + action->text());
        }
    }
    return clashes;
}

/// Each key combination of a cell of the shortcut table, written as Qt writes it.
std::set<QString> keys_in(const QString& cell) {
    std::set<QString> keys;
    for (const QString& part : cell.split(u'/')) {
        const QKeySequence key = QKeySequence::fromString(part.trimmed());
        if (!key.isEmpty()) {
            keys.insert(key.toString());
        }
    }
    return keys;
}

/// The key combinations the keyboard shortcuts window lists, read from it while it is open.
std::set<QString> listed_keys(ui::MainWindow& window, QAction& open) {
    std::set<QString> keys;
    bool read = false;
    QTimer reader;
    QObject::connect(&reader, &QTimer::timeout, [&] {
        for (QWidget* widget : QApplication::topLevelWidgets()) {
            auto* table = widget->isVisible() ? widget->findChild<QTableWidget*>() : nullptr;
            if (table == nullptr || widget == &window) {
                continue;
            }
            for (int row = 0; row < table->rowCount(); ++row) {
                keys.merge(keys_in(table->item(row, 0)->text()));
            }
            read = true;
            widget->close();
        }
    });
    reader.start(DIALOG_POLL_MS);
    open.trigger();
    REQUIRE(QTest::qWaitFor([&read] { return read; }, DIALOG_WAIT_MS));
    return keys;
}

QAction* action_with_shortcut(ui::MainWindow& window, const QKeySequence& key) {
    for (QAction* action : window.findChildren<QAction*>()) {
        if (action->shortcut() == key) {
            return action;
        }
    }
    return nullptr;
}

} // namespace

TEST_CASE("no two entries of a menu answer to the same letter", "[ui][menus]") {
    ui::MainWindow window;
    QStringList clashes = clashes_in(window.menuBar()->actions(), QStringLiteral("menu bar"));
    for (const QAction* top : window.menuBar()->actions()) {
        if (top->menu() != nullptr) {
            clashes << clashes_under(*top->menu(), top->text());
        }
    }
    INFO(clashes.join(u'\n').toStdString());
    REQUIRE(clashes.isEmpty());
}

TEST_CASE("the keyboard shortcuts window lists every shortcut", "[ui][menus]") {
    ui::MainWindow window;
    window.show();
    QAction* open = action_with_shortcut(window, QKeySequence{QKeySequence::HelpContents});
    REQUIRE(open != nullptr);
    const std::set<QString> listed = listed_keys(window, *open);
    QStringList missing;
    for (const QAction* action : window.findChildren<QAction*>()) {
        const QString key = action->shortcut().toString();
        if (!key.isEmpty() && !listed.contains(key)) {
            missing << QStringLiteral("%1 (%2)").arg(key, action->text());
        }
    }
    INFO(missing.join(u'\n').toStdString());
    REQUIRE(missing.isEmpty());
}

TEST_CASE("Fit Selection is off with nothing selected", "[ui][menus]") {
    ui::MainWindow window;
    QAction* fit =
        action_with_shortcut(window, QKeySequence::fromString(QStringLiteral("Shift+F2")));
    REQUIRE(fit != nullptr);
    REQUIRE_FALSE(fit->isEnabled());
}

TEST_CASE("Paste is on only while the clipboard holds something to place", "[ui][menus]") {
    ui::MainWindow window;
    QAction* paste = action_with_shortcut(window, QKeySequence{QKeySequence::Paste});
    REQUIRE(paste != nullptr);

    QApplication::clipboard()->setText(QStringLiteral("plain words"));
    REQUIRE(QTest::qWaitFor([paste] { return !paste->isEnabled(); }, DIALOG_WAIT_MS));

    QImage picture{PICTURE_SIDE, PICTURE_SIDE, QImage::Format_ARGB32};
    picture.fill(Qt::red);
    QApplication::clipboard()->setImage(picture);
    REQUIRE(QTest::qWaitFor([paste] { return paste->isEnabled(); }, DIALOG_WAIT_MS));
    QApplication::clipboard()->clear();
}

TEST_CASE("pasting a damaged SVG says so", "[ui][menus]") {
    ui::MainWindow window;
    QAction* paste = action_with_shortcut(window, QKeySequence{QKeySequence::Paste});
    REQUIRE(paste != nullptr);
    QApplication::clipboard()->setText(QStringLiteral("<svg><path d=\"M 0"));
    REQUIRE(QTest::qWaitFor([paste] { return paste->isEnabled(); }, DIALOG_WAIT_MS));
    auto* label = window.findChild<QLabel*>(QString::fromLatin1(ui::MESSAGE_LABEL_NAME));
    REQUIRE(label != nullptr);
    label->clear();
    paste->trigger();
    REQUIRE_FALSE(label->text().isEmpty());
    QApplication::clipboard()->clear();
}
