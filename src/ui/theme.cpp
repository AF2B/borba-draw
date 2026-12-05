#include "borba/draw/ui/theme.hpp"

#include <QFontDatabase>
#include <QPalette>
#include <QStyleFactory>
#include <array>

namespace borba::draw::ui::theme {

namespace {

constexpr std::array FONT_RESOURCES{
    ":/fonts/Inter.ttf",
    ":/fonts/Inter-Italic.ttf",
    ":/fonts/JetBrainsMono.ttf",
};

/// Qt's own style, the same on every platform; the style sheet does the rest.
constexpr auto BASE_STYLE = "Fusion";
/// Mono labels are tracked wider, as in the design system (`tracking-wider`).
constexpr int MONO_LETTER_SPACING_PERCENT = 110;

QString hex(domain::Color color) {
    return QString::fromStdString(color.to_hex());
}

QPalette brand_palette() {
    QPalette palette;
    palette.setColor(QPalette::Window, qt(domain::brand::MIDNIGHT));
    palette.setColor(QPalette::WindowText, qt(domain::brand::WHITE));
    palette.setColor(QPalette::Base, qt(domain::brand::POPOVER));
    palette.setColor(QPalette::AlternateBase, qt(domain::brand::MIDNIGHT));
    palette.setColor(QPalette::Text, qt(domain::brand::WHITE));
    palette.setColor(QPalette::PlaceholderText, qt(domain::brand::GREY));
    palette.setColor(QPalette::Button, qt(domain::brand::MIDNIGHT));
    palette.setColor(QPalette::ButtonText, qt(domain::brand::WHITE));
    palette.setColor(QPalette::Highlight, qt(domain::brand::ELECTRIC_BLUE));
    palette.setColor(QPalette::HighlightedText, qt(domain::brand::WHITE));
    palette.setColor(QPalette::ToolTipBase, qt(domain::brand::POPOVER));
    palette.setColor(QPalette::ToolTipText, qt(domain::brand::WHITE));
    palette.setColor(QPalette::Link, qt(domain::brand::ELECTRIC_BLUE));
    palette.setColor(QPalette::Disabled, QPalette::Text, qt(domain::brand::GREY));
    palette.setColor(QPalette::Disabled, QPalette::WindowText, qt(domain::brand::GREY));
    palette.setColor(QPalette::Disabled, QPalette::ButtonText, qt(domain::brand::GREY));
    return palette;
}

} // namespace

QColor qt(domain::Color color) {
    return QColor{color.red(), color.green(), color.blue(), color.alpha()};
}

QFont mono_font() {
    QFont font{QString::fromLatin1(MONO_FAMILY)};
    font.setPointSize(LABEL_POINT_SIZE);
    font.setLetterSpacing(QFont::PercentageSpacing, MONO_LETTER_SPACING_PERCENT);
    return font;
}

QString style_sheet() {
    // %1 midnight, %2 white, %3 grey, %4 blue, %5 border, %6 popover, %7 destructive, %8 mono
    const QString sheet = QStringLiteral(R"(
* { border-radius: 0px; }
QMainWindow, QDialog, QDockWidget, QWidget { background: %1; color: %2; }
QMenuBar { background: %1; border-bottom: 1px solid %5; padding: 2px 4px; }
QMenuBar::item { background: transparent; padding: 6px 10px; }
QMenuBar::item:selected { background: %2; color: %1; }
QMenu { background: %6; border: 1px solid %5; padding: 4px 0px; }
QMenu::item { padding: 6px 28px 6px 20px; }
QMenu::item:selected { background: %2; color: %1; }
QMenu::item:disabled { color: %3; }
QMenu::separator { height: 1px; background: %5; margin: 4px 0px; }
QToolBar { background: %1; border: 0px; spacing: 2px; padding: 4px; }
QToolBar#tools { border-right: 1px solid %5; }
QToolBar#palette { border-left: 1px solid %5; }
QToolButton { background: transparent; border: 1px solid transparent; padding: 4px; }
QToolButton:hover { border: 1px solid %2; }
QToolButton:checked { background: %4; border: 1px solid %4; }
QPushButton { background: %2; color: %1; border: 1px solid %2; padding: 6px 14px;
              font-family: "%8"; }
QPushButton:hover { background: %1; color: %2; }
QPushButton:disabled { background: %5; color: %3; border-color: %5; }
QPushButton[secondary="true"] { background: transparent; color: %2; border: 1px solid %5; }
QPushButton[secondary="true"]:hover { background: %2; color: %1; }
QLineEdit, QSpinBox, QDoubleSpinBox, QComboBox, QFontComboBox, QPlainTextEdit {
    background: %6; color: %2; border: 1px solid %5; padding: 4px 6px;
    selection-background-color: %4; }
QLineEdit:focus, QSpinBox:focus, QDoubleSpinBox:focus, QComboBox:focus, QPlainTextEdit:focus {
    border: 1px solid %4; }
QComboBox QAbstractItemView { background: %6; border: 1px solid %5; selection-background-color: %4; }
QCheckBox::indicator { width: 12px; height: 12px; border: 1px solid %3; background: %1; }
QCheckBox::indicator:checked { background: %4; border: 1px solid %4; }
QListWidget { background: %1; border: 1px solid %5; }
QListWidget::item { padding: 6px; border-bottom: 1px solid %5; }
QListWidget::item:selected { background: %4; color: %2; }
QDockWidget { titlebar-close-icon: none; }
QDockWidget::title { background: %1; padding: 8px; border-bottom: 1px solid %5;
                     font-family: "%8"; color: %4; }
QStatusBar { background: %1; border-top: 1px solid %5; color: %3; }
QStatusBar QLabel { font-family: "%8"; color: %3; padding: 0px 8px; }
QToolTip { background: %6; color: %2; border: 1px solid %5; padding: 4px; }
QScrollBar:vertical, QScrollBar:horizontal { background: %1; border: 0px; width: 10px; height: 10px; }
QScrollBar::handle { background: %5; }
QLabel[role="section"] { font-family: "%8"; color: %4; padding-top: 8px; }
QLabel[role="field"] { font-family: "%8"; color: %3; }
QLabel#error { color: %7; }
)");
    return sheet.arg(
        hex(domain::brand::MIDNIGHT),
        hex(domain::brand::WHITE),
        hex(domain::brand::GREY),
        hex(domain::brand::ELECTRIC_BLUE),
        hex(domain::brand::MUTED),
        hex(domain::brand::POPOVER),
        hex(domain::brand::DESTRUCTIVE),
        QString::fromLatin1(MONO_FAMILY));
}

void install(QApplication& application) {
    for (const char* resource : FONT_RESOURCES) {
        QFontDatabase::addApplicationFont(QString::fromLatin1(resource));
    }
    QApplication::setStyle(QStyleFactory::create(QString::fromLatin1(BASE_STYLE)));
    QApplication::setPalette(brand_palette());
    QFont font{QString::fromLatin1(SANS_FAMILY)};
    font.setPointSize(UI_POINT_SIZE);
    QApplication::setFont(font);
    application.setStyleSheet(style_sheet());
}

} // namespace borba::draw::ui::theme
