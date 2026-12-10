#include "borba/draw/ui/theme.hpp"

#include <QFontDatabase>
#include <QPalette>
#include <QProxyStyle>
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
/// Depth of the button that shows the tools a short window has no room for: as deep as a
/// tool button, where Fusion draws a thin strip that is easy to miss.
constexpr int TOOLBAR_EXTENSION_PX = 28;

/// The base style, with a toolbar overflow button that can be seen and hit.
class BrandStyle final : public QProxyStyle {
public:
    using QProxyStyle::QProxyStyle;

    int pixelMetric(
        PixelMetric metric, const QStyleOption* option, const QWidget* widget) const override {
        if (metric == PM_ToolBarExtensionExtent) {
            return TOOLBAR_EXTENSION_PX;
        }
        return QProxyStyle::pixelMetric(metric, option, widget);
    }
};

QString hex(domain::Color color) {
    return QString::fromStdString(color.to_hex());
}

/// The brand colours each role takes in a mode.
struct Colors {
    domain::Color background;
    domain::Color foreground;
    domain::Color surface;
    domain::Color border;
};

/// The mode chosen at start-up; set once by `install`.
Mode& current_mode() {
    static Mode mode = Mode::Dark;
    return mode;
}

Colors colors_of(Mode mode) {
    switch (mode) {
    case Mode::Dark:
        return {
            domain::brand::MIDNIGHT,
            domain::brand::WHITE,
            domain::brand::POPOVER,
            domain::brand::MUTED};
    case Mode::Light:
        return {
            domain::brand::WHITE,
            domain::brand::MIDNIGHT,
            domain::brand::WHITE,
            domain::brand::GREY};
    }
    return {
        domain::brand::MIDNIGHT,
        domain::brand::WHITE,
        domain::brand::POPOVER,
        domain::brand::MUTED};
}

QPalette brand_palette(Mode mode) {
    const Colors colors = colors_of(mode);
    QPalette palette;
    palette.setColor(QPalette::Window, qt(colors.background));
    palette.setColor(QPalette::WindowText, qt(colors.foreground));
    palette.setColor(QPalette::Base, qt(colors.surface));
    palette.setColor(QPalette::AlternateBase, qt(colors.background));
    palette.setColor(QPalette::Text, qt(colors.foreground));
    palette.setColor(QPalette::PlaceholderText, qt(domain::brand::GREY));
    palette.setColor(QPalette::Button, qt(colors.background));
    palette.setColor(QPalette::ButtonText, qt(colors.foreground));
    palette.setColor(QPalette::Highlight, qt(domain::brand::ELECTRIC_BLUE));
    palette.setColor(QPalette::HighlightedText, qt(domain::brand::WHITE));
    palette.setColor(QPalette::ToolTipBase, qt(colors.surface));
    palette.setColor(QPalette::ToolTipText, qt(colors.foreground));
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

QString style_sheet(Mode mode) {
    const Colors colors = colors_of(mode);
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
QToolButton:checked { background: %4; border: 1px solid %4; color: #FFFFFF; }
QToolButton#qt_toolbar_ext_button { background: %4; border: 1px solid %4; }
QToolButton#qt_toolbar_ext_button:hover { border: 1px solid %2; }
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
        hex(colors.background),
        hex(colors.foreground),
        hex(domain::brand::GREY),
        hex(domain::brand::ELECTRIC_BLUE),
        hex(colors.border),
        hex(colors.surface),
        hex(domain::brand::DESTRUCTIVE),
        QString::fromLatin1(MONO_FAMILY));
}

Mode mode() {
    return current_mode();
}

domain::Color ink() {
    return colors_of(current_mode()).foreground;
}

domain::Color desk() {
    switch (current_mode()) {
    case Mode::Dark:
        return domain::brand::MIDNIGHT;
    case Mode::Light:
        return domain::brand::GREY;
    }
    return domain::brand::MIDNIGHT;
}

void install(QApplication& application, Mode mode) {
    current_mode() = mode;
    for (const char* resource : FONT_RESOURCES) {
        QFontDatabase::addApplicationFont(QString::fromLatin1(resource));
    }
    // The style is a child of the application, and owns its base.
    auto* style = new BrandStyle{QStyleFactory::create(QString::fromLatin1(BASE_STYLE))};
    style->setParent(&application);
    QApplication::setStyle(style);
    QApplication::setPalette(brand_palette(mode));
    QFont font{QString::fromLatin1(SANS_FAMILY)};
    font.setPointSize(UI_POINT_SIZE);
    QApplication::setFont(font);
    application.setStyleSheet(style_sheet(mode));
}

} // namespace borba::draw::ui::theme
