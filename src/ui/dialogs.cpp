#include "borba/draw/ui/dialogs.hpp"

#include <QAction>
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
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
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
constexpr double DEFAULT_BLEED_MM = 3.0;
constexpr int MAX_ARRAY_ITEMS = 500;
constexpr int DEFAULT_ARRAY_ITEMS = 3;
constexpr int DEFAULT_CIRCLE_ITEMS = 8;
constexpr double FULL_TURN_DEGREES = 360.0;
constexpr int PALETTE_WIDTH = 520;
constexpr int PALETTE_HEIGHT = 420;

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

/// A row of the shortcut table: the keys and what they do. Both are translated: some keys
/// have names ("Space", "Arrows").
struct ShortcutRow {
    const char* keys;
    const char* action;
};

constexpr std::array SHORTCUTS{
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "V"), QT_TRANSLATE_NOOP("Dialogs", "Pick tool")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "N / F10"),
        QT_TRANSLATE_NOOP("Dialogs", "Shape tool (nodes)")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "R / F6"), QT_TRANSLATE_NOOP("Dialogs", "Rectangle")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "E / F7"), QT_TRANSLATE_NOOP("Dialogs", "Ellipse")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "Y"), QT_TRANSLATE_NOOP("Dialogs", "Polygon")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "L"), QT_TRANSLATE_NOOP("Dialogs", "2-point line")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "B"), QT_TRANSLATE_NOOP("Dialogs", "Bézier pen")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "P / F5"), QT_TRANSLATE_NOOP("Dialogs", "Freehand")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "T / F8"), QT_TRANSLATE_NOOP("Dialogs", "Text")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "D"), QT_TRANSLATE_NOOP("Dialogs", "Dimension")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "I"), QT_TRANSLATE_NOOP("Dialogs", "Eyedropper")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "K"), QT_TRANSLATE_NOOP("Dialogs", "Knife")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "X"), QT_TRANSLATE_NOOP("Dialogs", "Eraser")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "[ / ]"),
        QT_TRANSLATE_NOOP("Dialogs", "Eraser smaller / bigger")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "G"), QT_TRANSLATE_NOOP("Dialogs", "Bend")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "M"), QT_TRANSLATE_NOOP("Dialogs", "Measure")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "W"), QT_TRANSLATE_NOOP("Dialogs", "Magic wand")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "H"), QT_TRANSLATE_NOOP("Dialogs", "Pan")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "Z"), QT_TRANSLATE_NOOP("Dialogs", "Zoom")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Space"),
        QT_TRANSLATE_NOOP("Dialogs", "Hold to pan with any tool")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl / Shift"),
        QT_TRANSLATE_NOOP("Dialogs", "Hold while dragging to keep it straight")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+N / Ctrl+O"),
        QT_TRANSLATE_NOOP("Dialogs", "New / open")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+S / Ctrl+Shift+S"),
        QT_TRANSLATE_NOOP("Dialogs", "Save / save as")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "Ctrl+I"), QT_TRANSLATE_NOOP("Dialogs", "Import")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "Ctrl+E"), QT_TRANSLATE_NOOP("Dialogs", "Export PNG")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "Ctrl+P"), QT_TRANSLATE_NOOP("Dialogs", "Print PDF")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+Z / Ctrl+Shift+Z / Ctrl+Y"),
        QT_TRANSLATE_NOOP("Dialogs", "Undo / redo / redo")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+C / Ctrl+X / Ctrl+V"),
        QT_TRANSLATE_NOOP("Dialogs", "Copy / cut / paste")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "Ctrl+D"), QT_TRANSLATE_NOOP("Dialogs", "Duplicate")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "Ctrl+A"), QT_TRANSLATE_NOOP("Dialogs", "Select all")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "Del"), QT_TRANSLATE_NOOP("Dialogs", "Delete")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+G / Ctrl+U"),
        QT_TRANSLATE_NOOP("Dialogs", "Group / ungroup")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+L / Ctrl+Shift+K"),
        QT_TRANSLATE_NOOP("Dialogs", "Combine / break apart")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+Q"), QT_TRANSLATE_NOOP("Dialogs", "Convert to curves")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+Shift+Q"),
        QT_TRANSLATE_NOOP("Dialogs", "Outline to object")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+F3"), QT_TRANSLATE_NOOP("Dialogs", "Convert to symbol")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+K"), QT_TRANSLATE_NOOP("Dialogs", "Command palette")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+Shift+T / Ctrl+Alt+T / Ctrl+Alt+L"),
        QT_TRANSLATE_NOOP("Dialogs", "Trace bitmap / trace an area / trace a free area")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+Alt+PgUp / Ctrl+Alt+PgDown"),
        QT_TRANSLATE_NOOP("Dialogs", "Previous / next page")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl+PgUp / Ctrl+PgDown"),
        QT_TRANSLATE_NOOP("Dialogs", "Forward / back one")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Shift+PgUp / Shift+PgDown"),
        QT_TRANSLATE_NOOP("Dialogs", "To front / to back")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Arrows (Shift)"),
        QT_TRANSLATE_NOOP("Dialogs", "Nudge 1 mm (10 mm)")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Ctrl++ / Ctrl+- / Ctrl+1"),
        QT_TRANSLATE_NOOP("Dialogs", "Zoom in / out / actual size")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Wheel / Shift / Ctrl"),
        QT_TRANSLATE_NOOP("Dialogs", "Zoom / scroll sideways / scroll")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Shift+F4 / Shift+F2"),
        QT_TRANSLATE_NOOP("Dialogs", "Fit page / fit selection")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Shift+F9"), QT_TRANSLATE_NOOP("Dialogs", "Wireframe")},
    ShortcutRow{QT_TRANSLATE_NOOP("Dialogs", "F1"), QT_TRANSLATE_NOOP("Dialogs", "This list")},
    ShortcutRow{
        QT_TRANSLATE_NOOP("Dialogs", "Left / right click a colour"),
        QT_TRANSLATE_NOOP("Dialogs", "Fill / outline")},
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
        QStringLiteral("BorbaDraw %1").arg(QString::fromLatin1(BORBADRAW_VERSION)), &dialog};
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
        table->setItem(index, 0, new QTableWidgetItem{tr_dialog(SHORTCUTS.at(row).keys)});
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

std::optional<infra::PrintOptions> PrintDialog::ask(QWidget* parent) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("Dialogs", "Print PDF"));
    auto* bleed = new QDoubleSpinBox{&dialog};
    bleed->setRange(0.0, infra::MAX_BLEED_MM);
    bleed->setValue(DEFAULT_BLEED_MM);
    bleed->setSuffix(QStringLiteral(" mm"));
    auto* marks = new QCheckBox{QCoreApplication::translate("Dialogs", "Crop marks"), &dialog};
    marks->setChecked(true);
    auto* cmyk = new QCheckBox{
        QCoreApplication::translate("Dialogs", "CMYK colours (for print shops)"), &dialog};
    auto* form = new QFormLayout;
    form->addRow(QCoreApplication::translate("Dialogs", "Bleed"), bleed);
    form->addRow(QString{}, marks);
    form->addRow(QString{}, cmyk);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(ok_cancel(dialog));
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return infra::PrintOptions{
        bleed->value(),
        marks->isChecked() ? infra::CropMarks::Corners : infra::CropMarks::None,
        cmyk->isChecked() ? infra::PdfColors::Cmyk : infra::PdfColors::Rgb};
}

std::optional<GridArray> GridArrayDialog::ask(QWidget* parent, domain::Size cell) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("Dialogs", "Grid Array"));
    auto* rows = new QSpinBox{&dialog};
    auto* columns = new QSpinBox{&dialog};
    for (QSpinBox* box : {rows, columns}) {
        box->setRange(1, MAX_ARRAY_ITEMS);
        box->setValue(DEFAULT_ARRAY_ITEMS);
    }
    auto* across = millimetres(&dialog, std::max(cell.width, domain::PageSize::MIN_MM));
    auto* down = millimetres(&dialog, std::max(cell.height, domain::PageSize::MIN_MM));
    auto* form = new QFormLayout;
    form->addRow(QCoreApplication::translate("Dialogs", "Rows"), rows);
    form->addRow(QCoreApplication::translate("Dialogs", "Columns"), columns);
    form->addRow(QCoreApplication::translate("Dialogs", "Horizontal step"), across);
    form->addRow(QCoreApplication::translate("Dialogs", "Vertical step"), down);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(ok_cancel(dialog));
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return GridArray{rows->value(), columns->value(), {across->value(), down->value()}};
}

std::optional<CircularArray> CircularArrayDialog::ask(QWidget* parent) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("Dialogs", "Circular Array"));
    auto* count = new QSpinBox{&dialog};
    count->setRange(2, MAX_ARRAY_ITEMS);
    count->setValue(DEFAULT_CIRCLE_ITEMS);
    auto* sweep = new QDoubleSpinBox{&dialog};
    sweep->setRange(-FULL_TURN_DEGREES, FULL_TURN_DEGREES);
    sweep->setValue(FULL_TURN_DEGREES);
    sweep->setSuffix(QStringLiteral("°"));
    auto* form = new QFormLayout;
    form->addRow(QCoreApplication::translate("Dialogs", "Items"), count);
    form->addRow(QCoreApplication::translate("Dialogs", "Angle"), sweep);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(ok_cancel(dialog));
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return CircularArray{count->value(), sweep->value()};
}

void CommandPalette::run(QWidget* parent, const QList<QAction*>& actions) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("Dialogs", "Commands"));
    dialog.resize(PALETTE_WIDTH, PALETTE_HEIGHT);
    auto* filter = new QLineEdit{&dialog};
    filter->setPlaceholderText(QCoreApplication::translate("Dialogs", "Type a command…"));
    auto* list = new QListWidget{&dialog};
    const auto plain = [](const QAction* action) {
        return action->text().remove(QLatin1Char('&'));
    };
    const auto fill = [&](const QString& text) {
        list->clear();
        for (QAction* action : actions) {
            if (!action->isEnabled() || action->isSeparator() || action->menu() != nullptr ||
                !plain(action).contains(text, Qt::CaseInsensitive)) {
                continue;
            }
            auto* item = new QListWidgetItem{plain(action), list};
            item->setData(Qt::UserRole, QVariant::fromValue(static_cast<QObject*>(action)));
            const QString keys = action->shortcut().toString(QKeySequence::NativeText);
            if (!keys.isEmpty()) {
                item->setText(QStringLiteral("%1    %2").arg(plain(action), keys));
            }
        }
        list->setCurrentRow(0);
    };
    fill({});
    QAction* chosen = nullptr;
    const auto accept = [&] {
        if (const QListWidgetItem* item = list->currentItem()) {
            chosen = qobject_cast<QAction*>(item->data(Qt::UserRole).value<QObject*>());
            dialog.accept();
        }
    };
    QObject::connect(filter, &QLineEdit::textChanged, &dialog, fill);
    QObject::connect(filter, &QLineEdit::returnPressed, &dialog, accept);
    QObject::connect(list, &QListWidget::itemActivated, &dialog, accept);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addWidget(filter);
    layout->addWidget(list);
    filter->setFocus();
    if (dialog.exec() == QDialog::Accepted && chosen != nullptr) {
        chosen->trigger();
    }
}

} // namespace borba::draw::ui
