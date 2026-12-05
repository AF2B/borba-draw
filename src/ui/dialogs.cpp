#include "borba/draw/ui/dialogs.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QVBoxLayout>
#include <array>

#include "borba/draw/application/editor.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/wordmark.hpp"

namespace borba::draw::ui {

namespace {

constexpr int TEXT_DIALOG_WIDTH = 460;
constexpr int TEXT_EDIT_HEIGHT = 140;
constexpr int ABOUT_WIDTH = 420;
constexpr int SHORTCUTS_WIDTH = 560;
constexpr int SHORTCUTS_HEIGHT = 520;
constexpr int SIZE_DECIMALS = 2;
constexpr int FONT_DECIMALS = 1;
constexpr auto APPLICATION_VERSION = "1.0.0";

/// A named paper size, portrait, in millimetres.
struct Paper {
    const char* name;
    double width;
    double height;
};

constexpr std::array PAPERS{
    Paper{"A3", 297.0, 420.0},
    Paper{"A4", 210.0, 297.0},
    Paper{"A5", 148.0, 210.0},
    Paper{"Letter", 215.9, 279.4},
    Paper{"Legal", 215.9, 355.6},
};

/// A row of the shortcut table: the keys and what they do.
struct ShortcutRow {
    const char* keys;
    const char* action;
};

constexpr std::array SHORTCUTS{
    ShortcutRow{"V", QT_TRANSLATE_NOOP("Dialogs", "Pick tool")},
    ShortcutRow{"N / F10", QT_TRANSLATE_NOOP("Dialogs", "Shape tool (nodes)")},
    ShortcutRow{"R / F6", QT_TRANSLATE_NOOP("Dialogs", "Rectangle")},
    ShortcutRow{"E / F7", QT_TRANSLATE_NOOP("Dialogs", "Ellipse")},
    ShortcutRow{"Y", QT_TRANSLATE_NOOP("Dialogs", "Polygon")},
    ShortcutRow{"L", QT_TRANSLATE_NOOP("Dialogs", "2-point line")},
    ShortcutRow{"B", QT_TRANSLATE_NOOP("Dialogs", "Bézier pen")},
    ShortcutRow{"P / F5", QT_TRANSLATE_NOOP("Dialogs", "Freehand")},
    ShortcutRow{"T / F8", QT_TRANSLATE_NOOP("Dialogs", "Text")},
    ShortcutRow{"H", QT_TRANSLATE_NOOP("Dialogs", "Pan")},
    ShortcutRow{"Z", QT_TRANSLATE_NOOP("Dialogs", "Zoom")},
    ShortcutRow{"Space", QT_TRANSLATE_NOOP("Dialogs", "Hold to pan with any tool")},
    ShortcutRow{"Ctrl+Z / Ctrl+Shift+Z", QT_TRANSLATE_NOOP("Dialogs", "Undo / redo")},
    ShortcutRow{"Ctrl+C / Ctrl+X / Ctrl+V", QT_TRANSLATE_NOOP("Dialogs", "Copy / cut / paste")},
    ShortcutRow{"Ctrl+D", QT_TRANSLATE_NOOP("Dialogs", "Duplicate")},
    ShortcutRow{"Delete", QT_TRANSLATE_NOOP("Dialogs", "Delete")},
    ShortcutRow{"Ctrl+G / Ctrl+U", QT_TRANSLATE_NOOP("Dialogs", "Group / ungroup")},
    ShortcutRow{"Ctrl+Q", QT_TRANSLATE_NOOP("Dialogs", "Convert to curves")},
    ShortcutRow{"Ctrl+PgUp / Ctrl+PgDown", QT_TRANSLATE_NOOP("Dialogs", "Forward / back one")},
    ShortcutRow{"Shift+PgUp / Shift+PgDown", QT_TRANSLATE_NOOP("Dialogs", "To front / to back")},
    ShortcutRow{"Arrows (Shift)", QT_TRANSLATE_NOOP("Dialogs", "Nudge 1 mm (10 mm)")},
    ShortcutRow{
        "Wheel / Shift / Ctrl", QT_TRANSLATE_NOOP("Dialogs", "Zoom / scroll sideways / scroll")},
    ShortcutRow{"Shift+F4 / Shift+F2", QT_TRANSLATE_NOOP("Dialogs", "Fit page / fit selection")},
    ShortcutRow{"Left / right click a colour", QT_TRANSLATE_NOOP("Dialogs", "Fill / outline")},
};

QString tr_dialog(const char* source) {
    return QCoreApplication::translate("Dialogs", source);
}

QDialogButtonBox* ok_cancel(QDialog& dialog) {
    auto* buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    buttons->button(QDialogButtonBox::Cancel)->setProperty("secondary", true);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return buttons;
}

QDoubleSpinBox* millimetres(QWidget* parent, double value) {
    auto* box = new QDoubleSpinBox{parent};
    box->setRange(domain::PageSize::MIN_MM, domain::PageSize::MAX_MM);
    box->setDecimals(SIZE_DECIMALS);
    box->setSuffix(QStringLiteral(" mm"));
    box->setValue(value);
    return box;
}

} // namespace

std::optional<TextEntry> TextDialog::ask(QWidget* parent, const TextEntry& initial) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("Dialogs", "Text"));
    dialog.setMinimumWidth(TEXT_DIALOG_WIDTH);
    auto* content = new QPlainTextEdit{initial.content, &dialog};
    content->setMinimumHeight(TEXT_EDIT_HEIGHT);
    auto* family = new QFontComboBox{&dialog};
    family->setCurrentFont(QFont{QString::fromStdString(initial.font.family)});
    auto* size = new QDoubleSpinBox{&dialog};
    size->setRange(application::MIN_FONT_SIZE_PT, application::MAX_FONT_SIZE_PT);
    size->setDecimals(FONT_DECIMALS);
    size->setSuffix(QStringLiteral(" pt"));
    size->setValue(initial.font.size_pt);
    auto* bold = new QCheckBox{QCoreApplication::translate("Dialogs", "Bold"), &dialog};
    bold->setChecked(initial.font.weight == domain::FontWeight::Bold);
    auto* italic = new QCheckBox{QCoreApplication::translate("Dialogs", "Italic"), &dialog};
    italic->setChecked(initial.font.slant == domain::FontSlant::Italic);

    auto* style_row = new QHBoxLayout;
    style_row->addWidget(size);
    style_row->addWidget(bold);
    style_row->addWidget(italic);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addWidget(content);
    layout->addWidget(family);
    layout->addLayout(style_row);
    layout->addWidget(ok_cancel(dialog));
    content->setFocus();

    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return TextEntry{
        content->toPlainText(),
        domain::Font{
            family->currentFont().family().toStdString(),
            size->value(),
            bold->isChecked() ? domain::FontWeight::Bold : domain::FontWeight::Regular,
            italic->isChecked() ? domain::FontSlant::Italic : domain::FontSlant::Upright}};
}

std::optional<domain::PageSize> PageSetupDialog::ask(QWidget* parent, domain::PageSize current) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("Dialogs", "Page Setup"));
    auto* presets = new QComboBox{&dialog};
    presets->addItem(QCoreApplication::translate("Dialogs", "Custom"));
    for (const Paper& paper : PAPERS) {
        presets->addItem(QString::fromLatin1(paper.name));
    }
    auto* landscape = new QCheckBox{QCoreApplication::translate("Dialogs", "Landscape"), &dialog};
    auto* width = millimetres(&dialog, current.width());
    auto* height = millimetres(&dialog, current.height());

    const auto apply_preset = [=](int index) {
        if (index <= 0) {
            return;
        }
        const Paper& paper = PAPERS.at(static_cast<std::size_t>(index - 1));
        const bool wide = landscape->isChecked();
        width->setValue(wide ? paper.height : paper.width);
        height->setValue(wide ? paper.width : paper.height);
    };
    QObject::connect(presets, &QComboBox::currentIndexChanged, &dialog, apply_preset);
    QObject::connect(
        landscape, &QCheckBox::toggled, &dialog, [=] { apply_preset(presets->currentIndex()); });

    auto* form = new QFormLayout;
    form->addRow(QCoreApplication::translate("Dialogs", "Paper"), presets);
    form->addRow(QString{}, landscape);
    form->addRow(QCoreApplication::translate("Dialogs", "Width"), width);
    form->addRow(QCoreApplication::translate("Dialogs", "Height"), height);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(ok_cancel(dialog));

    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    const auto page = domain::PageSize::of(width->value(), height->value());
    return page ? std::optional{*page} : std::nullopt;
}

std::optional<PngOptions> PngExportDialog::ask(QWidget* parent) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("Dialogs", "Export PNG"));
    auto* dpi = new QSpinBox{&dialog};
    dpi->setRange(infra::Dpi::MIN, infra::Dpi::MAX);
    dpi->setValue(infra::Dpi::DEFAULT);
    dpi->setSuffix(QStringLiteral(" dpi"));
    auto* transparent =
        new QCheckBox{QCoreApplication::translate("Dialogs", "Transparent background"), &dialog};
    auto* form = new QFormLayout;
    form->addRow(QCoreApplication::translate("Dialogs", "Resolution"), dpi);
    form->addRow(QString{}, transparent);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(ok_cancel(dialog));
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return PngOptions{
        infra::Dpi::clamped(dpi->value()),
        transparent->isChecked() ? infra::Background::Transparent : infra::Background::Paper};
}

void AboutDialog::show(QWidget* parent) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("Dialogs", "About BorbaDraw"));
    dialog.setMinimumWidth(ABOUT_WIDTH);
    auto* logo = new Wordmark{&dialog};
    auto* name = new QLabel{
        QStringLiteral("BorbaDraw %1").arg(QString::fromLatin1(APPLICATION_VERSION)), &dialog};
    name->setProperty("role", QStringLiteral("section"));
    auto* description = new QLabel{
        QCoreApplication::translate(
            "Dialogs",
            "Vector illustration for Arch Linux and Windows.\nQt %1 · C++23 · MIT or Apache-2.0")
            .arg(QString::fromLatin1(qVersion())),
        &dialog};
    description->setProperty("role", QStringLiteral("field"));
    auto* buttons = new QDialogButtonBox{QDialogButtonBox::Close, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addWidget(logo);
    layout->addWidget(name);
    layout->addWidget(description);
    layout->addWidget(buttons);
    dialog.exec();
}

void ShortcutsDialog::show(QWidget* parent) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("Dialogs", "Keyboard Shortcuts"));
    dialog.resize(SHORTCUTS_WIDTH, SHORTCUTS_HEIGHT);
    auto* table = new QTableWidget{static_cast<int>(SHORTCUTS.size()), 2, &dialog};
    table->setHorizontalHeaderLabels(
        {QCoreApplication::translate("Dialogs", "Keys"),
         QCoreApplication::translate("Dialogs", "Action")});
    table->horizontalHeader()->setStretchLastSection(true);
    table->verticalHeader()->hide();
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->setFont(theme::mono_font());
    for (std::size_t row = 0; row < SHORTCUTS.size(); ++row) {
        const auto index = static_cast<int>(row);
        table->setItem(index, 0, new QTableWidgetItem{QString::fromUtf8(SHORTCUTS.at(row).keys)});
        table->setItem(index, 1, new QTableWidgetItem{tr_dialog(SHORTCUTS.at(row).action)});
    }
    table->resizeColumnToContents(0);
    auto* buttons = new QDialogButtonBox{QDialogButtonBox::Close, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addWidget(table);
    layout->addWidget(buttons);
    dialog.exec();
}

} // namespace borba::draw::ui
