#include "borba/draw/ui/production_dialogs.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSpinBox>
#include <QVBoxLayout>
#include <algorithm>
#include <array>

#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/ui/theme.hpp"

namespace borba::draw::ui {

namespace {

constexpr int LENGTH_DECIMALS = 2;
constexpr int MONEY_DECIMALS = 2;
constexpr int WEIGHT_DECIMALS = 3;
constexpr double MAX_THICKNESS_MM = 200.0;
constexpr double MAX_PRICE = 1'000'000.0;
constexpr double MAX_FEED = 100'000.0;
/// Controllers refuse or stall on a zero feed.
constexpr double MIN_FEED = 1.0;
constexpr double MAX_SECONDS = 60.0;
constexpr double MAX_LENGTH_MM = 10'000.0;
constexpr double MAX_KERF_MM = 20.0;
constexpr int MAX_COUNT = 200;
constexpr double MAX_RATIO = 0.95;
constexpr double MIN_RATIO = 0.02;
constexpr double MAX_TURNS = 20.0;
constexpr double SQUARE_MM_PER_SQUARE_METRE = 1'000'000.0;
constexpr double MM_PER_METRE = 1000.0;
constexpr QSize PREVIEW_SIZE{260, 260};
constexpr int PREVIEW_MARGIN = 12;
constexpr double HALF = 0.5;
constexpr double BOTH_SIDES = 2.0;

// Remembered values and their first defaults.
constexpr auto THICKNESS_KEY = "production/thickness";
constexpr auto MATERIAL_KEY = "production/material";
constexpr auto PRICE_KG_KEY = "production/price-per-kg";
constexpr auto PRICE_METRE_KEY = "production/price-per-metre";
constexpr double DEFAULT_THICKNESS = 3.0;
constexpr double DEFAULT_PRICE_KG = 12.0;
constexpr double DEFAULT_PRICE_METRE = 4.0;
constexpr auto QR_SIZE_KEY = "qr/size";
constexpr auto QR_CORRECTION_KEY = "qr/correction";
constexpr double DEFAULT_QR_SIZE = 40.0;
constexpr double MIN_QR_SIZE = 5.0;
constexpr int QR_TEXT_WIDTH = 320;
constexpr std::array QR_LEVELS{
    domain::QrCorrection::Low,
    domain::QrCorrection::Medium,
    domain::QrCorrection::Quartile,
    domain::QrCorrection::High,
};
constexpr auto FEED_KEY = "gcode/feed";
constexpr auto PIERCE_KEY = "gcode/pierce-delay";
constexpr auto LEAD_IN_KEY = "gcode/lead-in";
constexpr auto KERF_KEY = "gcode/kerf";
constexpr auto TOOL_ON_KEY = "gcode/tool-on";
constexpr auto TOOL_OFF_KEY = "gcode/tool-off";
constexpr auto ORIGIN_KEY = "gcode/origin-page";
constexpr double DEFAULT_FEED = 2000.0;
constexpr double DEFAULT_PIERCE = 0.5;
constexpr double DEFAULT_LEAD_IN = 3.0;
constexpr double DEFAULT_KERF = 1.5;
constexpr auto DEFAULT_TOOL_ON = "M3";
constexpr auto DEFAULT_TOOL_OFF = "M5";
/// Curves within this many millimetres of a circle are cut as arcs.
constexpr double ARC_TOLERANCE_MM = 0.02;
constexpr auto SHEET_WIDTH_KEY = "nest/sheet-width";
constexpr auto SHEET_HEIGHT_KEY = "nest/sheet-height";
constexpr auto GAP_KEY = "nest/gap";
constexpr auto TURN_KEY = "nest/turn";
constexpr double DEFAULT_SHEET_WIDTH = 1000.0;
constexpr double DEFAULT_SHEET_HEIGHT = 2000.0;
constexpr double DEFAULT_GAP = 5.0;

QString text(const char* source) {
    return QCoreApplication::translate("ProductionDialogs", source);
}

QDoubleSpinBox* number(QWidget* parent, double maximum, double value, const QString& suffix) {
    auto* box = new QDoubleSpinBox{parent};
    box->setRange(0.0, maximum);
    box->setDecimals(LENGTH_DECIMALS);
    box->setValue(value);
    box->setSuffix(suffix);
    return box;
}

QDialogButtonBox* ok_cancel(QDialog& dialog) {
    auto* buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    return buttons;
}

QString material_name(domain::MaterialKind material) {
    switch (material) {
    case domain::MaterialKind::CarbonSteel:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Carbon steel"));
    case domain::MaterialKind::StainlessSteel:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Stainless steel"));
    case domain::MaterialKind::Aluminium:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Aluminium"));
    case domain::MaterialKind::Brass:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Brass"));
    case domain::MaterialKind::Copper:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Copper"));
    case domain::MaterialKind::Mdf:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "MDF"));
    case domain::MaterialKind::Acrylic:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Acrylic"));
    }
    return {};
}

QString part_name(domain::PartKind kind) {
    switch (kind) {
    case domain::PartKind::Star:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Star"));
    case domain::PartKind::Gear:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Gear"));
    case domain::PartKind::Spiral:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Spiral"));
    case domain::PartKind::Grille:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Grille"));
    case domain::PartKind::SpearPoint:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Spear point"));
    case domain::PartKind::Scroll:
        return text(QT_TRANSLATE_NOOP("ProductionDialogs", "Scroll (S)"));
    }
    return {};
}

/// A generated part drawn to fit the widget.
class PartPreview final : public QWidget {
public:
    explicit PartPreview(QWidget* parent)
        : QWidget(parent) {
        setMinimumSize(PREVIEW_SIZE);
    }

    void set_part(domain::Part part) {
        part_ = std::move(part);
        update();
    }

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter{this};
        painter.setRenderHint(QPainter::Antialiasing);
        painter.fillRect(rect(), infra::to_qt(domain::brand::WHITE));
        const auto box = domain::bounds(part_.path);
        if (!box || box->width() <= 0.0 || box->height() <= 0.0) {
            return;
        }
        const double room = std::min(width(), height()) - (BOTH_SIDES * PREVIEW_MARGIN);
        const double scale =
            room / std::max(box->width() + part_.stroke_width, box->height() + part_.stroke_width);
        painter.translate(width() * HALF, height() * HALF);
        painter.scale(scale, scale);
        painter.translate(-box->center().x, -box->center().y);
        const QPainterPath path = infra::to_qt(part_.path);
        const QColor ink = infra::to_qt(domain::brand::MIDNIGHT);
        switch (part_.paint) {
        case domain::PartPaint::Filled:
            painter.fillPath(path, ink);
            break;
        case domain::PartPaint::Stroked:
            painter.strokePath(
                path, QPen{ink, part_.stroke_width, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin});
            break;
        }
    }

private:
    domain::Part part_;
};

} // namespace

void ProductionSheetDialog::show(QWidget* parent, const domain::ProductionFigures& figures) {
    QDialog dialog{parent};
    dialog.setWindowTitle(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Production Sheet")));
    QSettings settings;
    auto* material = new QComboBox{&dialog};
    for (const domain::MaterialKind kind : domain::MATERIALS) {
        material->addItem(material_name(kind));
    }
    material->setCurrentIndex(settings.value(QString::fromLatin1(MATERIAL_KEY), 0).toInt());
    const QString mm = QStringLiteral(" mm");
    auto* thickness = number(
        &dialog,
        MAX_THICKNESS_MM,
        settings.value(QString::fromLatin1(THICKNESS_KEY), DEFAULT_THICKNESS).toDouble(),
        mm);
    auto* price_kg = number(
        &dialog,
        MAX_PRICE,
        settings.value(QString::fromLatin1(PRICE_KG_KEY), DEFAULT_PRICE_KG).toDouble(),
        text(QT_TRANSLATE_NOOP("ProductionDialogs", " per kg")));
    auto* price_metre = number(
        &dialog,
        MAX_PRICE,
        settings.value(QString::fromLatin1(PRICE_METRE_KEY), DEFAULT_PRICE_METRE).toDouble(),
        text(QT_TRANSLATE_NOOP("ProductionDialogs", " per metre")));
    auto* summary = new QLabel{&dialog};
    summary->setTextInteractionFlags(Qt::TextSelectableByMouse);
    const QLocale locale;
    const auto refresh = [&] {
        const domain::CostInputs inputs{
            domain::MATERIALS.at(static_cast<std::size_t>(material->currentIndex())),
            thickness->value(),
            price_kg->value(),
            price_metre->value()};
        const domain::CostEstimate cost = domain::estimate(figures, inputs);
        const QString size = figures.bounds
                                 ? QStringLiteral("%1 × %2 mm")
                                       .arg(
                                           locale.toString(figures.bounds->width(), 'f', 1),
                                           locale.toString(figures.bounds->height(), 'f', 1))
                                 : QStringLiteral("—");
        summary->setText(
            text(QT_TRANSLATE_NOOP(
                     "ProductionDialogs",
                     "Size: %1\nCut length: %2 m\nArea: %3 m²\nPierces: %4\nWeight: %5 kg\n"
                     "Material: %6\nCutting: %7\nTotal: %8"))
                .arg(
                    size,
                    locale.toString(figures.cut_length / MM_PER_METRE, 'f', WEIGHT_DECIMALS),
                    locale.toString(
                        figures.area / SQUARE_MM_PER_SQUARE_METRE, 'f', WEIGHT_DECIMALS),
                    locale.toString(static_cast<qulonglong>(figures.pierces)),
                    locale.toString(cost.weight_kg, 'f', WEIGHT_DECIMALS),
                    locale.toString(cost.material_cost, 'f', MONEY_DECIMALS),
                    locale.toString(cost.cutting_cost, 'f', MONEY_DECIMALS),
                    locale.toString(cost.total, 'f', MONEY_DECIMALS)));
    };
    QObject::connect(material, &QComboBox::currentIndexChanged, &dialog, refresh);
    for (const QDoubleSpinBox* box : {thickness, price_kg, price_metre}) {
        QObject::connect(box, &QDoubleSpinBox::valueChanged, &dialog, refresh);
    }
    refresh();
    auto* form = new QFormLayout;
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Material")), material);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Thickness")), thickness);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Material price")), price_kg);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Cutting price")), price_metre);
    auto* buttons = new QDialogButtonBox{QDialogButtonBox::Close, &dialog};
    const QPushButton* copy = buttons->addButton(
        text(QT_TRANSLATE_NOOP("ProductionDialogs", "Copy")), QDialogButtonBox::ActionRole);
    QObject::connect(copy, &QPushButton::clicked, &dialog, [summary] {
        QApplication::clipboard()->setText(summary->text());
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(summary);
    layout->addWidget(buttons);
    dialog.exec();
    settings.setValue(QString::fromLatin1(MATERIAL_KEY), material->currentIndex());
    settings.setValue(QString::fromLatin1(THICKNESS_KEY), thickness->value());
    settings.setValue(QString::fromLatin1(PRICE_KG_KEY), price_kg->value());
    settings.setValue(QString::fromLatin1(PRICE_METRE_KEY), price_metre->value());
}

std::optional<GcodeChoice> GcodeDialog::ask(QWidget* parent) {
    QDialog dialog{parent};
    dialog.setWindowTitle(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Export G-code")));
    QSettings settings;
    const QString mm = QStringLiteral(" mm");
    const auto remembered = [&settings](const char* key, double fallback) {
        return settings.value(QString::fromLatin1(key), fallback).toDouble();
    };
    auto* feed =
        number(&dialog, MAX_FEED, remembered(FEED_KEY, DEFAULT_FEED), QStringLiteral(" mm/min"));
    feed->setDecimals(0);
    feed->setMinimum(MIN_FEED);
    auto* pierce =
        number(&dialog, MAX_SECONDS, remembered(PIERCE_KEY, DEFAULT_PIERCE), QStringLiteral(" s"));
    auto* lead_in = number(&dialog, MAX_LENGTH_MM, remembered(LEAD_IN_KEY, DEFAULT_LEAD_IN), mm);
    auto* kerf = number(&dialog, MAX_KERF_MM, remembered(KERF_KEY, DEFAULT_KERF), mm);
    auto* tool_on = new QLineEdit{
        settings.value(QString::fromLatin1(TOOL_ON_KEY), QString::fromLatin1(DEFAULT_TOOL_ON))
            .toString(),
        &dialog};
    auto* tool_off = new QLineEdit{
        settings.value(QString::fromLatin1(TOOL_OFF_KEY), QString::fromLatin1(DEFAULT_TOOL_OFF))
            .toString(),
        &dialog};
    auto* origin = new QComboBox{&dialog};
    origin->addItem(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Bottom-left of the parts")));
    origin->addItem(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Bottom-left of the page")));
    origin->setCurrentIndex(
        settings.value(QString::fromLatin1(ORIGIN_KEY), false).toBool() ? 1 : 0);
    auto* form = new QFormLayout;
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Cutting speed")), feed);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Pierce delay")), pierce);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Lead-in")), lead_in);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Kerf (cut width)")), kerf);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Tool on")), tool_on);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Tool off")), tool_off);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Machine origin")), origin);
    auto* note = new QLabel{
        text(QT_TRANSLATE_NOOP(
            "ProductionDialogs",
            "Holes are cut before the part around them; circular curves become G2/G3 arcs.")),
        &dialog};
    note->setWordWrap(true);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(note);
    layout->addWidget(ok_cancel(dialog));
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    settings.setValue(QString::fromLatin1(FEED_KEY), feed->value());
    settings.setValue(QString::fromLatin1(PIERCE_KEY), pierce->value());
    settings.setValue(QString::fromLatin1(LEAD_IN_KEY), lead_in->value());
    settings.setValue(QString::fromLatin1(KERF_KEY), kerf->value());
    settings.setValue(QString::fromLatin1(TOOL_ON_KEY), tool_on->text());
    settings.setValue(QString::fromLatin1(TOOL_OFF_KEY), tool_off->text());
    settings.setValue(QString::fromLatin1(ORIGIN_KEY), origin->currentIndex() == 1);
    return GcodeChoice{
        domain::GcodeOptions{
            feed->value(),
            pierce->value(),
            lead_in->value(),
            tool_on->text().trimmed().toStdString(),
            tool_off->text().trimmed().toStdString(),
            ARC_TOLERANCE_MM},
        kerf->value(),
        origin->currentIndex() == 1 ? MachineOrigin::Page : MachineOrigin::Parts};
}

std::optional<NestChoice> NestDialog::ask(QWidget* parent) {
    QDialog dialog{parent};
    dialog.setWindowTitle(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Nest on a Sheet")));
    QSettings settings;
    const QString mm = QStringLiteral(" mm");
    const auto remembered = [&settings](const char* key, double fallback) {
        return settings.value(QString::fromLatin1(key), fallback).toDouble();
    };
    auto* width =
        number(&dialog, MAX_LENGTH_MM, remembered(SHEET_WIDTH_KEY, DEFAULT_SHEET_WIDTH), mm);
    auto* height =
        number(&dialog, MAX_LENGTH_MM, remembered(SHEET_HEIGHT_KEY, DEFAULT_SHEET_HEIGHT), mm);
    auto* gap = number(&dialog, MAX_LENGTH_MM, remembered(GAP_KEY, DEFAULT_GAP), mm);
    auto* turn = new QCheckBox{
        text(QT_TRANSLATE_NOOP("ProductionDialogs", "Turn parts a quarter turn when it helps")),
        &dialog};
    turn->setChecked(settings.value(QString::fromLatin1(TURN_KEY), true).toBool());
    auto* outline = new QCheckBox{
        text(QT_TRANSLATE_NOOP("ProductionDialogs", "Draw the sheet's outline")), &dialog};
    outline->setChecked(true);
    auto* form = new QFormLayout;
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Sheet width")), width);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Sheet height")), height);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Gap between parts")), gap);
    form->addRow(QString{}, turn);
    form->addRow(QString{}, outline);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(ok_cancel(dialog));
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    settings.setValue(QString::fromLatin1(SHEET_WIDTH_KEY), width->value());
    settings.setValue(QString::fromLatin1(SHEET_HEIGHT_KEY), height->value());
    settings.setValue(QString::fromLatin1(GAP_KEY), gap->value());
    settings.setValue(QString::fromLatin1(TURN_KEY), turn->isChecked());
    return NestChoice{
        {width->value(), height->value()}, gap->value(), turn->isChecked(), outline->isChecked()};
}

std::optional<domain::PartSettings> PartDialog::ask(QWidget* parent) {
    QDialog dialog{parent};
    dialog.setWindowTitle(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Generate Part")));
    const QString mm = QStringLiteral(" mm");
    auto* kind = new QComboBox{&dialog};
    for (const domain::PartKind part : domain::PART_KINDS) {
        kind->addItem(part_name(part));
    }
    auto* count = new QSpinBox{&dialog};
    count->setRange(1, MAX_COUNT);
    auto* width = number(&dialog, MAX_LENGTH_MM, 0.0, mm);
    auto* height = number(&dialog, MAX_LENGTH_MM, 0.0, mm);
    auto* ratio = number(&dialog, MAX_RATIO, 0.0, QString{});
    ratio->setMinimum(MIN_RATIO);
    auto* hole = number(&dialog, MAX_LENGTH_MM, 0.0, mm);
    auto* bar = number(&dialog, MAX_LENGTH_MM, 0.0, mm);
    auto* turns = number(&dialog, MAX_TURNS, 0.0, QString{});
    auto* preview = new PartPreview{&dialog};
    auto* form = new QFormLayout;
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Part")), kind);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Points, teeth or bars")), count);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Width or diameter")), width);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Height")), height);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Inner share or tooth depth")), ratio);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Centre hole")), hole);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Bar width")), bar);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Turns")), turns);
    const auto current = [&] {
        return domain::PartSettings{
            domain::PART_KINDS.at(static_cast<std::size_t>(kind->currentIndex())),
            count->value(),
            width->value(),
            height->value(),
            ratio->value(),
            hole->value(),
            bar->value(),
            turns->value()};
    };
    bool loading = false;
    const auto show_rows = [&](domain::PartKind part) {
        const bool counted = part == domain::PartKind::Star || part == domain::PartKind::Gear ||
                             part == domain::PartKind::Grille;
        const bool tall = part == domain::PartKind::Grille ||
                          part == domain::PartKind::SpearPoint || part == domain::PartKind::Scroll;
        const bool round = part == domain::PartKind::Star || part == domain::PartKind::Gear;
        const bool barred = part == domain::PartKind::Grille || part == domain::PartKind::Spiral ||
                            part == domain::PartKind::Scroll;
        const bool turning = part == domain::PartKind::Spiral || part == domain::PartKind::Scroll;
        form->setRowVisible(count, counted);
        form->setRowVisible(height, tall);
        form->setRowVisible(ratio, round);
        form->setRowVisible(hole, round);
        form->setRowVisible(bar, barred);
        form->setRowVisible(turns, turning);
    };
    const auto load = [&](int index) {
        loading = true;
        const domain::PartSettings defaults =
            domain::default_part(domain::PART_KINDS.at(static_cast<std::size_t>(index)));
        count->setValue(defaults.count);
        width->setValue(defaults.width);
        height->setValue(defaults.height);
        ratio->setValue(defaults.ratio);
        hole->setValue(defaults.hole);
        bar->setValue(defaults.bar);
        turns->setValue(defaults.turns);
        loading = false;
        show_rows(defaults.kind);
        preview->set_part(domain::generate_part(current()));
    };
    const auto redraw = [&] {
        if (!loading) {
            preview->set_part(domain::generate_part(current()));
        }
    };
    QObject::connect(kind, &QComboBox::currentIndexChanged, &dialog, load);
    QObject::connect(count, &QSpinBox::valueChanged, &dialog, redraw);
    for (const QDoubleSpinBox* box : {width, height, ratio, hole, bar, turns}) {
        QObject::connect(box, &QDoubleSpinBox::valueChanged, &dialog, redraw);
    }
    load(0);
    auto* side = new QVBoxLayout;
    side->addLayout(form);
    side->addStretch();
    side->addWidget(ok_cancel(dialog));
    auto* layout = new QHBoxLayout{&dialog};
    layout->addWidget(preview, 1);
    layout->addLayout(side);
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return current();
}

std::optional<QrChoice> QrDialog::ask(QWidget* parent) {
    QDialog dialog{parent};
    dialog.setWindowTitle(text(QT_TRANSLATE_NOOP("ProductionDialogs", "QR Code")));
    QSettings settings;
    auto* message = new QLineEdit{&dialog};
    message->setMinimumWidth(QR_TEXT_WIDTH);
    message->setPlaceholderText(QStringLiteral("https://"));
    auto* correction = new QComboBox{&dialog};
    correction->addItems(
        {text(QT_TRANSLATE_NOOP("ProductionDialogs", "Low (7 %)")),
         text(QT_TRANSLATE_NOOP("ProductionDialogs", "Medium (15 %)")),
         text(QT_TRANSLATE_NOOP("ProductionDialogs", "Quartile (25 %)")),
         text(QT_TRANSLATE_NOOP("ProductionDialogs", "High (30 %)"))});
    correction->setCurrentIndex(
        std::clamp(
            settings.value(QString::fromLatin1(QR_CORRECTION_KEY), 1).toInt(),
            0,
            static_cast<int>(QR_LEVELS.size()) - 1));
    auto* size = number(
        &dialog,
        MAX_LENGTH_MM,
        settings.value(QString::fromLatin1(QR_SIZE_KEY), DEFAULT_QR_SIZE).toDouble(),
        QStringLiteral(" mm"));
    size->setMinimum(MIN_QR_SIZE);
    auto* summary = new QLabel{&dialog};
    const auto level = [&] {
        return QR_LEVELS.at(static_cast<std::size_t>(std::max(correction->currentIndex(), 0)));
    };
    auto* buttons = ok_cancel(dialog);
    const auto describe = [&] {
        const auto code = domain::qr_encode(message->text().toStdString(), level());
        if (!code) {
            summary->setText(
                text(QT_TRANSLATE_NOOP("ProductionDialogs", "Too long for a QR code.")));
            return;
        }
        summary->setText(text(QT_TRANSLATE_NOOP("ProductionDialogs", "%1 × %1 modules of %2 mm"))
                             .arg(code->size)
                             .arg(size->value() / code->size, 0, 'f', LENGTH_DECIMALS));
    };
    QObject::connect(message, &QLineEdit::textChanged, &dialog, describe);
    QObject::connect(correction, &QComboBox::currentIndexChanged, &dialog, describe);
    QObject::connect(size, &QDoubleSpinBox::valueChanged, &dialog, describe);
    describe();
    auto* form = new QFormLayout{&dialog};
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Text or address")), message);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Damage it survives")), correction);
    form->addRow(text(QT_TRANSLATE_NOOP("ProductionDialogs", "Size")), size);
    form->addRow(QString{}, summary);
    form->addRow(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    settings.setValue(QString::fromLatin1(QR_SIZE_KEY), size->value());
    settings.setValue(QString::fromLatin1(QR_CORRECTION_KEY), correction->currentIndex());
    return QrChoice{message->text().toStdString(), level(), size->value()};
}

} // namespace borba::draw::ui
