#include "borba/draw/ui/panels.hpp"

#include <QCheckBox>
#include <QColorDialog>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QVBoxLayout>
#include <array>
#include <cmath>
#include <ranges>

#include "borba/draw/ui/messages.hpp"
#include "borba/draw/ui/theme.hpp"

namespace borba::draw::ui {

namespace {

constexpr int OBJECT_PAGE = 0;
constexpr int PAGE_PAGE = 1;
constexpr int LENGTH_DECIMALS = 2;
constexpr double MAX_COORDINATE_MM = 100'000.0;
constexpr double MAX_ROTATION_DEGREES = 360.0;
constexpr int PERCENT = 100;
constexpr double PERCENT_SCALE = 100.0;
constexpr int SWATCH_BUTTON_WIDTH = 64;
constexpr auto ROLE = "role";
constexpr auto SECTION_ROLE = "section";
constexpr auto FIELD_ROLE = "field";
constexpr int LAYER_ID_ROLE = Qt::UserRole;

QLabel* section(const QString& title, QWidget* parent) {
    auto* label = new QLabel{title.toUpper(), parent};
    label->setProperty(ROLE, QString::fromLatin1(SECTION_ROLE));
    return label;
}

QLabel* field(const QString& title, QWidget* parent) {
    auto* label = new QLabel{title.toUpper(), parent};
    label->setProperty(ROLE, QString::fromLatin1(FIELD_ROLE));
    return label;
}

QDoubleSpinBox* length_box(QWidget* parent, double minimum = -MAX_COORDINATE_MM) {
    auto* box = new QDoubleSpinBox{parent};
    box->setRange(minimum, MAX_COORDINATE_MM);
    box->setDecimals(LENGTH_DECIMALS);
    box->setSuffix(QStringLiteral(" mm"));
    box->setKeyboardTracking(false);
    return box;
}

QPushButton* secondary_button(const QString& text, QWidget* parent) {
    auto* button = new QPushButton{text, parent};
    button->setProperty("secondary", true);
    return button;
}

void show_color(QPushButton* button, const std::optional<domain::Color>& color) {
    const QString hex = color ? QString::fromStdString(color->to_hex()) : QStringLiteral("—");
    const QString background = color ? theme::qt(*color).name() : QStringLiteral("transparent");
    const bool light =
        color && static_cast<double>(theme::qt(*color).lightnessF()) > domain::HALFWAY;
    const QString text =
        light ? theme::qt(domain::brand::MIDNIGHT).name() : theme::qt(domain::brand::WHITE).name();
    button->setText(hex);
    button->setStyleSheet(
        QStringLiteral("QPushButton { background: %1; color: %2; border: 1px solid %3; }")
            .arg(background, text, theme::qt(domain::brand::MUTED).name()));
}

QString kind_name(domain::ShapeKind kind) {
    switch (kind) {
    case domain::ShapeKind::Rectangle:
        return QCoreApplication::translate("Panels", "Rectangle");
    case domain::ShapeKind::Ellipse:
        return QCoreApplication::translate("Panels", "Ellipse");
    case domain::ShapeKind::Polygon:
        return QCoreApplication::translate("Panels", "Polygon");
    case domain::ShapeKind::Path:
        return QCoreApplication::translate("Panels", "Curve");
    case domain::ShapeKind::Text:
        return QCoreApplication::translate("Panels", "Text");
    case domain::ShapeKind::Group:
        return QCoreApplication::translate("Panels", "Group");
    }
    return {};
}

} // namespace

PropertiesPanel::PropertiesPanel(DocumentController& controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller)
    , pages_(new QStackedWidget{this}) {
    pages_->insertWidget(OBJECT_PAGE, build_object_page());
    pages_->insertWidget(PAGE_PAGE, build_page_page());
    auto* layout = new QVBoxLayout{this};
    layout->addWidget(pages_);
    layout->addStretch();
    connect(&controller_, &DocumentController::changed, this, &PropertiesPanel::refresh);
    refresh();
}

QWidget* PropertiesPanel::build_object_page() {
    auto* page = new QWidget{this};
    auto* layout = new QVBoxLayout{page};
    layout->setContentsMargins(0, 0, 0, 0);

    summary_ = section(QString{}, page);
    layout->addWidget(summary_);

    auto* geometry = new QGridLayout;
    x_ = length_box(page);
    y_ = length_box(page);
    width_ = length_box(page, 0.0);
    height_ = length_box(page, 0.0);
    const std::array<std::pair<QString, QDoubleSpinBox*>, 4> rows{{
        {QStringLiteral("X"), x_},
        {QStringLiteral("Y"), y_},
        {tr("W"), width_},
        {tr("H"), height_},
    }};
    int row = 0;
    for (const auto& [label, box] : rows) {
        geometry->addWidget(field(label, page), row, 0);
        geometry->addWidget(box, row, 1);
        ++row;
    }
    layout->addLayout(geometry);
    proportional_ = new QCheckBox{tr("Keep proportions"), page};
    proportional_->setChecked(true);
    layout->addWidget(proportional_);
    for (const auto& [label, box] : rows) {
        connect(box, &QDoubleSpinBox::editingFinished, this, &PropertiesPanel::apply_geometry);
    }

    auto* rotate_row = new QHBoxLayout;
    rotation_ = new QDoubleSpinBox{page};
    rotation_->setRange(-MAX_ROTATION_DEGREES, MAX_ROTATION_DEGREES);
    rotation_->setSuffix(QStringLiteral("°"));
    auto* rotate = secondary_button(tr("Rotate"), page);
    rotate_row->addWidget(rotation_);
    rotate_row->addWidget(rotate);
    layout->addLayout(rotate_row);
    connect(rotate, &QPushButton::clicked, this, [this] {
        const auto bounds = controller_.editor().selection_bounds();
        if (!bounds) {
            return;
        }
        const auto turn = domain::Transform::rotation(
            domain::Angle::from_degrees(rotation_->value()), bounds->center());
        controller_.apply(
            controller_.editor().transform_selection(turn, application::EditAction::Transform));
    });

    layout->addWidget(section(tr("Fill"), page));
    auto* fill_row = new QHBoxLayout;
    fill_ = new QPushButton{page};
    fill_->setMinimumWidth(SWATCH_BUTTON_WIDTH);
    auto* no_fill = secondary_button(tr("None"), page);
    fill_row->addWidget(fill_);
    fill_row->addWidget(no_fill);
    layout->addLayout(fill_row);
    connect(fill_, &QPushButton::clicked, this, [this] { pick_color(false); });
    connect(no_fill, &QPushButton::clicked, this, [this] {
        controller_.apply(controller_.editor().set_fill(std::nullopt));
    });

    layout->addWidget(section(tr("Outline"), page));
    auto* stroke_row = new QHBoxLayout;
    stroke_ = new QPushButton{page};
    stroke_->setMinimumWidth(SWATCH_BUTTON_WIDTH);
    auto* no_stroke = secondary_button(tr("None"), page);
    stroke_row->addWidget(stroke_);
    stroke_row->addWidget(no_stroke);
    layout->addLayout(stroke_row);
    stroke_width_ = length_box(page, 0.0);
    stroke_width_->setMaximum(domain::MAX_STROKE_WIDTH_MM);
    auto* width_form = new QFormLayout;
    width_form->addRow(field(tr("Width"), page), stroke_width_);
    opacity_ = new QSpinBox{page};
    opacity_->setRange(0, PERCENT);
    opacity_->setSuffix(QStringLiteral(" %"));
    opacity_->setKeyboardTracking(false);
    width_form->addRow(field(tr("Opacity"), page), opacity_);
    layout->addLayout(width_form);
    connect(stroke_, &QPushButton::clicked, this, [this] { pick_color(true); });
    connect(no_stroke, &QPushButton::clicked, this, [this] {
        controller_.apply(controller_.editor().set_stroke_color(std::nullopt));
    });
    connect(stroke_width_, &QDoubleSpinBox::editingFinished, this, [this] {
        controller_.apply(controller_.editor().set_stroke_width(stroke_width_->value()));
    });
    connect(opacity_, &QSpinBox::valueChanged, this, [this](int value) {
        const auto opacity = domain::Opacity::of(static_cast<double>(value) / PERCENT_SCALE);
        if (opacity) {
            controller_.apply(controller_.editor().set_opacity(*opacity));
        }
    });

    rectangle_box_ = new QWidget{page};
    auto* rectangle_form = new QFormLayout{rectangle_box_};
    rectangle_form->setContentsMargins(0, 0, 0, 0);
    corner_radius_ = length_box(rectangle_box_, 0.0);
    rectangle_form->addRow(field(tr("Corners"), rectangle_box_), corner_radius_);
    layout->addWidget(rectangle_box_);
    connect(corner_radius_, &QDoubleSpinBox::editingFinished, this, [this] {
        controller_.apply(controller_.editor().set_corner_radius(corner_radius_->value()));
    });

    polygon_box_ = new QWidget{page};
    auto* polygon_form = new QFormLayout{polygon_box_};
    polygon_form->setContentsMargins(0, 0, 0, 0);
    sides_ = new QSpinBox{polygon_box_};
    sides_->setRange(domain::PolygonSides::MIN, domain::PolygonSides::MAX);
    sides_->setKeyboardTracking(false);
    polygon_form->addRow(field(tr("Sides"), polygon_box_), sides_);
    layout->addWidget(polygon_box_);
    connect(sides_, &QSpinBox::valueChanged, this, [this](int count) {
        const auto sides = domain::PolygonSides::of(count);
        if (sides) {
            controller_.defaults().sides = *sides;
            controller_.apply(controller_.editor().set_polygon_sides(*sides));
        }
    });

    text_box_ = new QWidget{page};
    auto* text_layout = new QVBoxLayout{text_box_};
    text_layout->setContentsMargins(0, 0, 0, 0);
    text_layout->addWidget(section(tr("Text"), text_box_));
    font_family_ = new QFontComboBox{text_box_};
    font_size_ = new QDoubleSpinBox{text_box_};
    font_size_->setRange(application::MIN_FONT_SIZE_PT, application::MAX_FONT_SIZE_PT);
    font_size_->setSuffix(QStringLiteral(" pt"));
    font_size_->setKeyboardTracking(false);
    bold_ = new QCheckBox{tr("Bold"), text_box_};
    italic_ = new QCheckBox{tr("Italic"), text_box_};
    auto* flags = new QHBoxLayout;
    flags->addWidget(font_size_);
    flags->addWidget(bold_);
    flags->addWidget(italic_);
    text_layout->addWidget(font_family_);
    text_layout->addLayout(flags);
    layout->addWidget(text_box_);
    const auto apply_font = [this] {
        auto& editor = controller_.editor();
        if (editor.selection().size() != 1) {
            return;
        }
        const domain::ShapeId id = editor.selection().ids().front();
        const auto shape = editor.document().find(id);
        const auto* text =
            shape ? std::get_if<domain::TextGeometry>(&shape->get().geometry) : nullptr;
        if (text == nullptr) {
            return;
        }
        const domain::Font font{
            font_family_->currentFont().family().toStdString(),
            font_size_->value(),
            bold_->isChecked() ? domain::FontWeight::Bold : domain::FontWeight::Regular,
            italic_->isChecked() ? domain::FontSlant::Italic : domain::FontSlant::Upright};
        controller_.defaults().font = font;
        controller_.apply(editor.set_text(id, text->content, font));
    };
    connect(font_family_, &QFontComboBox::currentFontChanged, this, apply_font);
    connect(font_size_, &QDoubleSpinBox::valueChanged, this, apply_font);
    connect(bold_, &QCheckBox::toggled, this, apply_font);
    connect(italic_, &QCheckBox::toggled, this, apply_font);
    return page;
}

QWidget* PropertiesPanel::build_page_page() {
    auto* page = new QWidget{this};
    auto* layout = new QVBoxLayout{page};
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(section(tr("Page"), page));
    page_width_ = length_box(page, domain::PageSize::MIN_MM);
    page_height_ = length_box(page, domain::PageSize::MIN_MM);
    auto* form = new QFormLayout;
    form->addRow(field(tr("Width"), page), page_width_);
    form->addRow(field(tr("Height"), page), page_height_);
    layout->addLayout(form);
    auto* hint = new QLabel{tr("Select an object to see its properties."), page};
    hint->setWordWrap(true);
    hint->setProperty(ROLE, QString::fromLatin1(FIELD_ROLE));
    layout->addWidget(hint);
    connect(page_width_, &QDoubleSpinBox::editingFinished, this, &PropertiesPanel::apply_page);
    connect(page_height_, &QDoubleSpinBox::editingFinished, this, &PropertiesPanel::apply_page);
    return page;
}

void PropertiesPanel::refresh() {
    const auto& editor = controller_.editor();
    const auto& document = editor.document();
    if (editor.selection().empty()) {
        const QSignalBlocker block_width{page_width_};
        const QSignalBlocker block_height{page_height_};
        page_width_->setValue(document.page().width());
        page_height_->setValue(document.page().height());
        pages_->setCurrentIndex(PAGE_PAGE);
        return;
    }
    pages_->setCurrentIndex(OBJECT_PAGE);
    const std::vector<domain::Shape> shapes = editor.selected_shapes();
    const domain::Shape& front = shapes.back();
    summary_->setText(
        shapes.size() == 1 ? kind_name(domain::kind_of(front.geometry)).toUpper()
                           : tr("%n objects", nullptr, static_cast<int>(shapes.size())).toUpper());
    if (const auto bounds = editor.selection_bounds()) {
        const QSignalBlocker block_x{x_};
        const QSignalBlocker block_y{y_};
        const QSignalBlocker block_width{width_};
        const QSignalBlocker block_height{height_};
        x_->setValue(bounds->min.x);
        y_->setValue(bounds->min.y);
        width_->setValue(bounds->width());
        height_->setValue(bounds->height());
    }
    show_color(fill_, front.style.fill);
    show_color(
        stroke_, front.style.stroke ? std::optional{front.style.stroke->color} : std::nullopt);
    {
        const QSignalBlocker block_width{stroke_width_};
        const QSignalBlocker block_opacity{opacity_};
        stroke_width_->setValue(front.style.stroke ? front.style.stroke->width : 0.0);
        opacity_->setValue(
            static_cast<int>(std::lround(front.style.opacity.value() * PERCENT_SCALE)));
    }
    const auto any_of_kind = [&](domain::ShapeKind kind) {
        return std::ranges::any_of(shapes, [kind](const domain::Shape& shape) {
            return domain::kind_of(shape.geometry) == kind;
        });
    };
    rectangle_box_->setVisible(any_of_kind(domain::ShapeKind::Rectangle));
    polygon_box_->setVisible(any_of_kind(domain::ShapeKind::Polygon));
    for (const domain::Shape& shape : shapes) {
        if (const auto* rectangle = std::get_if<domain::RectangleGeometry>(&shape.geometry)) {
            const QSignalBlocker block{corner_radius_};
            corner_radius_->setValue(rectangle->corner_radius);
        }
        if (const auto* polygon = std::get_if<domain::PolygonGeometry>(&shape.geometry)) {
            const QSignalBlocker block{sides_};
            sides_->setValue(polygon->sides.count());
        }
    }
    const auto* text =
        shapes.size() == 1 ? std::get_if<domain::TextGeometry>(&front.geometry) : nullptr;
    text_box_->setVisible(text != nullptr);
    if (text != nullptr) {
        const QSignalBlocker block_family{font_family_};
        const QSignalBlocker block_size{font_size_};
        const QSignalBlocker block_bold{bold_};
        const QSignalBlocker block_italic{italic_};
        font_family_->setCurrentFont(QFont{QString::fromStdString(text->font.family)});
        font_size_->setValue(text->font.size_pt);
        bold_->setChecked(text->font.weight == domain::FontWeight::Bold);
        italic_->setChecked(text->font.slant == domain::FontSlant::Italic);
    }
}

void PropertiesPanel::apply_geometry() {
    auto& editor = controller_.editor();
    const auto bounds = editor.selection_bounds();
    if (!bounds) {
        return;
    }
    double new_width = width_->value();
    double new_height = height_->value();
    const bool width_changed = std::abs(new_width - bounds->width()) > domain::LENGTH_EPSILON;
    const bool height_changed = std::abs(new_height - bounds->height()) > domain::LENGTH_EPSILON;
    if (proportional_->isChecked() && bounds->width() > domain::LENGTH_EPSILON &&
        bounds->height() > domain::LENGTH_EPSILON) {
        if (width_changed) {
            new_height = bounds->height() * new_width / bounds->width();
        } else if (height_changed) {
            new_width = bounds->width() * new_height / bounds->height();
        }
    }
    const double scale_x =
        bounds->width() > domain::LENGTH_EPSILON && new_width > domain::LENGTH_EPSILON
            ? new_width / bounds->width()
            : 1.0;
    const double scale_y =
        bounds->height() > domain::LENGTH_EPSILON && new_height > domain::LENGTH_EPSILON
            ? new_height / bounds->height()
            : 1.0;
    const domain::Point target{x_->value(), y_->value()};
    const auto transform = domain::Transform::scaling({scale_x, scale_y}, bounds->min)
                               .then(domain::Transform::translation(target - bounds->min));
    if (transform.is_identity()) {
        return;
    }
    controller_.apply(editor.transform_selection(transform, application::EditAction::Transform));
}

void PropertiesPanel::apply_page() {
    const auto page = domain::PageSize::of(page_width_->value(), page_height_->value());
    if (!page) {
        controller_.report(page.error());
        return;
    }
    if (*page == controller_.document().page()) {
        return;
    }
    controller_.apply(controller_.editor().set_page(*page));
}

void PropertiesPanel::pick_color(bool outline) {
    const QColor picked = QColorDialog::getColor(
        Qt::black,
        this,
        outline ? tr("Outline colour") : tr("Fill colour"),
        QColorDialog::ShowAlphaChannel);
    if (!picked.isValid()) {
        return;
    }
    const auto color = domain::Color::rgba(
        static_cast<std::uint8_t>(picked.red()),
        static_cast<std::uint8_t>(picked.green()),
        static_cast<std::uint8_t>(picked.blue()),
        static_cast<std::uint8_t>(picked.alpha()));
    auto& editor = controller_.editor();
    controller_.apply(outline ? editor.set_stroke_color(color) : editor.set_fill(color));
}

LayersPanel::LayersPanel(DocumentController& controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller)
    , list_(new QListWidget{this}) {
    list_->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    auto* add = secondary_button(QStringLiteral("+"), this);
    add->setToolTip(tr("New layer"));
    auto* remove = secondary_button(QStringLiteral("−"), this);
    remove->setToolTip(tr("Delete layer and its objects"));
    auto* up = secondary_button(QStringLiteral("↑"), this);
    up->setToolTip(tr("Move layer up"));
    auto* down = secondary_button(QStringLiteral("↓"), this);
    down->setToolTip(tr("Move layer down"));
    lock_ = secondary_button(tr("Lock"), this);
    lock_->setCheckable(true);
    auto* move_here = secondary_button(tr("Move selection here"), this);

    auto* buttons = new QHBoxLayout;
    for (QPushButton* button : {add, remove, up, down, lock_}) {
        buttons->addWidget(button);
    }
    auto* layout = new QVBoxLayout{this};
    layout->addWidget(list_);
    layout->addLayout(buttons);
    layout->addWidget(move_here);

    connect(add, &QPushButton::clicked, this, [this] {
        const auto count = static_cast<int>(controller_.document().layers().size()) + 1;
        controller_.apply(
            controller_.editor().add_layer(messages::layer_name(count).toStdString()));
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        if (const auto layer = current_layer()) {
            controller_.apply(controller_.editor().remove_layer(*layer));
        }
    });
    connect(up, &QPushButton::clicked, this, [this] {
        if (const auto layer = current_layer()) {
            controller_.apply(controller_.editor().reorder_layer(*layer, domain::ZOrder::Raise));
        }
    });
    connect(down, &QPushButton::clicked, this, [this] {
        if (const auto layer = current_layer()) {
            controller_.apply(controller_.editor().reorder_layer(*layer, domain::ZOrder::Lower));
        }
    });
    connect(lock_, &QPushButton::clicked, this, [this](bool locked) {
        if (const auto layer = current_layer()) {
            controller_.apply(controller_.editor().set_layer_lock(
                *layer, locked ? domain::Lock::Locked : domain::Lock::Unlocked));
        }
    });
    connect(move_here, &QPushButton::clicked, this, [this] {
        if (const auto layer = current_layer()) {
            controller_.apply(controller_.editor().move_selection_to_layer(*layer));
        }
    });
    connect(list_, &QListWidget::currentRowChanged, this, [this](int /*row*/) {
        if (refreshing_) {
            return;
        }
        if (const auto layer = current_layer()) {
            if (*layer != controller_.document().active_layer()) {
                controller_.apply(controller_.editor().activate_layer(*layer));
            }
        }
    });
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        if (refreshing_) {
            return;
        }
        const domain::LayerId layer{item->data(LAYER_ID_ROLE).toULongLong()};
        const auto visibility = item->checkState() == Qt::Checked ? domain::Visibility::Visible
                                                                  : domain::Visibility::Hidden;
        auto& editor = controller_.editor();
        for (const domain::Layer& candidate : editor.document().layers()) {
            if (candidate.id != layer) {
                continue;
            }
            if (candidate.visibility != visibility) {
                controller_.apply(editor.set_layer_visibility(layer, visibility));
            } else if (
                item->text().toStdString() != candidate.name && !item->text().trimmed().isEmpty()) {
                controller_.apply(editor.rename_layer(layer, item->text().trimmed().toStdString()));
            }
            return;
        }
    });
    connect(&controller_, &DocumentController::changed, this, &LayersPanel::refresh);
    refresh();
}

void LayersPanel::refresh() {
    refreshing_ = true;
    list_->clear();
    const auto& document = controller_.document();
    const auto layers = document.layers();
    for (const domain::Layer& layer : std::views::reverse(layers)) {
        auto* item = new QListWidgetItem{QString::fromStdString(layer.name), list_};
        item->setData(LAYER_ID_ROLE, QVariant::fromValue<qulonglong>(layer.id.value));
        item->setFlags(item->flags() | Qt::ItemIsUserCheckable | Qt::ItemIsEditable);
        item->setCheckState(
            layer.visibility == domain::Visibility::Visible ? Qt::Checked : Qt::Unchecked);
        QFont font = item->font();
        font.setBold(layer.id == document.active_layer());
        font.setItalic(layer.lock == domain::Lock::Locked);
        item->setFont(font);
        if (layer.lock == domain::Lock::Locked) {
            item->setForeground(theme::qt(domain::brand::GREY));
            item->setToolTip(tr("Locked"));
        }
        if (layer.id == document.active_layer()) {
            list_->setCurrentItem(item);
            lock_->setChecked(layer.lock == domain::Lock::Locked);
        }
    }
    refreshing_ = false;
}

std::optional<domain::LayerId> LayersPanel::current_layer() const {
    const QListWidgetItem* item = list_->currentItem();
    if (item == nullptr) {
        return std::nullopt;
    }
    return domain::LayerId{item->data(LAYER_ID_ROLE).toULongLong()};
}

} // namespace borba::draw::ui
