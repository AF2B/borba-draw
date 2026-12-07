#include "borba/draw/ui/panels.hpp"

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFontComboBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QStackedWidget>
#include <QTabBar>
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
/// Rows of the fill type list.
constexpr int FLAT_FILL_INDEX = 0;
constexpr int LINEAR_FILL_INDEX = 1;
constexpr int RADIAL_FILL_INDEX = 2;
/// Letter spacing limits, in percent, and line spacing limits, as a factor.
constexpr double MIN_LETTER_SPACING = 50.0;
constexpr double MAX_LETTER_SPACING = 400.0;
constexpr double MIN_LINE_SPACING = 0.5;
constexpr double MAX_LINE_SPACING = 5.0;
constexpr double LINE_SPACING_STEP = 0.1;
constexpr int STYLE_CHIP_PX = 14;
constexpr int FIRST_LAYER_NUMBER = 1;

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
    case domain::ShapeKind::Image:
        return QCoreApplication::translate("Panels", "Image");
    case domain::ShapeKind::Dimension:
        return QCoreApplication::translate("Panels", "Dimension");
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
    build_gradient_row(page, layout);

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
    build_stroke_options(page, layout);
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
    build_text_layout(text_layout);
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

void PropertiesPanel::build_gradient_row(QWidget* page, QVBoxLayout* layout) {
    gradient_kind_ = new QComboBox{page};
    gradient_kind_->addItems({tr("Flat colour"), tr("Linear gradient"), tr("Radial gradient")});
    gradient_from_ = new QPushButton{page};
    gradient_to_ = new QPushButton{page};
    show_color(gradient_from_, gradient_from_color_);
    show_color(gradient_to_, gradient_to_color_);
    gradient_angle_ = new QDoubleSpinBox{page};
    gradient_angle_->setRange(-MAX_ROTATION_DEGREES, MAX_ROTATION_DEGREES);
    gradient_angle_->setSuffix(QStringLiteral("°"));
    gradient_angle_->setKeyboardTracking(false);
    auto* colors = new QHBoxLayout;
    colors->addWidget(gradient_from_);
    colors->addWidget(gradient_to_);
    colors->addWidget(gradient_angle_);
    layout->addWidget(gradient_kind_);
    layout->addLayout(colors);
    const auto pick = [this](domain::Color& target, QPushButton* button) {
        const QColor picked = QColorDialog::getColor(
            theme::qt(target), this, tr("Gradient colour"), QColorDialog::ShowAlphaChannel);
        if (!picked.isValid()) {
            return;
        }
        target = domain::Color::rgba(
            static_cast<std::uint8_t>(picked.red()),
            static_cast<std::uint8_t>(picked.green()),
            static_cast<std::uint8_t>(picked.blue()),
            static_cast<std::uint8_t>(picked.alpha()));
        show_color(button, target);
        apply_gradient();
    };
    connect(gradient_from_, &QPushButton::clicked, this, [this, pick] {
        pick(gradient_from_color_, gradient_from_);
    });
    connect(gradient_to_, &QPushButton::clicked, this, [this, pick] {
        pick(gradient_to_color_, gradient_to_);
    });
    connect(gradient_kind_, &QComboBox::activated, this, [this] { apply_gradient(); });
    connect(gradient_angle_, &QDoubleSpinBox::valueChanged, this, [this] {
        if (gradient_kind_->currentIndex() != FLAT_FILL_INDEX) {
            apply_gradient();
        }
    });
}

void PropertiesPanel::build_stroke_options(QWidget* page, QVBoxLayout* layout) {
    dash_ = new QComboBox{page};
    dash_->addItems({tr("Solid"), tr("Dashed"), tr("Dotted"), tr("Dash-dot")});
    start_marker_ = new QComboBox{page};
    end_marker_ = new QComboBox{page};
    for (QComboBox* marker : {start_marker_, end_marker_}) {
        marker->addItems({tr("No end"), tr("Arrow"), tr("Dot")});
    }
    auto* form = new QFormLayout;
    form->addRow(field(tr("Dashes"), page), dash_);
    form->addRow(field(tr("Start"), page), start_marker_);
    form->addRow(field(tr("End"), page), end_marker_);
    layout->addLayout(form);
    connect(dash_, &QComboBox::activated, this, [this](int index) {
        controller_.apply(
            controller_.editor().set_stroke_dash(static_cast<domain::DashStyle>(index)));
    });
    connect(start_marker_, &QComboBox::activated, this, [this] { apply_markers(); });
    connect(end_marker_, &QComboBox::activated, this, [this] { apply_markers(); });
}

void PropertiesPanel::build_text_layout(QVBoxLayout* layout) {
    alignment_ = new QComboBox{text_box_};
    alignment_->addItems({tr("Align left"), tr("Centre"), tr("Align right")});
    letter_spacing_ = new QDoubleSpinBox{text_box_};
    letter_spacing_->setRange(MIN_LETTER_SPACING, MAX_LETTER_SPACING);
    letter_spacing_->setSuffix(QStringLiteral(" %"));
    letter_spacing_->setKeyboardTracking(false);
    line_spacing_ = new QDoubleSpinBox{text_box_};
    line_spacing_->setRange(MIN_LINE_SPACING, MAX_LINE_SPACING);
    line_spacing_->setSingleStep(LINE_SPACING_STEP);
    line_spacing_->setSuffix(QStringLiteral(" ×"));
    line_spacing_->setKeyboardTracking(false);
    auto* form = new QFormLayout;
    form->addRow(field(tr("Align"), text_box_), alignment_);
    form->addRow(field(tr("Letters"), text_box_), letter_spacing_);
    form->addRow(field(tr("Lines"), text_box_), line_spacing_);
    layout->addLayout(form);
    connect(alignment_, &QComboBox::activated, this, [this] { apply_text_layout(); });
    connect(letter_spacing_, &QDoubleSpinBox::valueChanged, this, [this] { apply_text_layout(); });
    connect(line_spacing_, &QDoubleSpinBox::valueChanged, this, [this] { apply_text_layout(); });
}

void PropertiesPanel::apply_gradient() {
    const int kind = gradient_kind_->currentIndex();
    if (kind == FLAT_FILL_INDEX) {
        controller_.apply(controller_.editor().set_fill(gradient_from_color_));
        return;
    }
    domain::Gradient gradient;
    gradient.stops = {{0.0, gradient_from_color_}, {1.0, gradient_to_color_}};
    const domain::Point center{domain::HALFWAY, domain::HALFWAY};
    if (kind == LINEAR_FILL_INDEX) {
        const double angle = domain::Angle::from_degrees(gradient_angle_->value()).radians;
        const domain::Vector half{
            std::cos(angle) * domain::HALFWAY, std::sin(angle) * domain::HALFWAY};
        gradient.kind = domain::GradientKind::Linear;
        gradient.start = center - half;
        gradient.end = center + half;
    } else {
        gradient.kind = domain::GradientKind::Radial;
        gradient.start = center;
        gradient.end = {1.0, domain::HALFWAY};
    }
    controller_.apply(controller_.editor().set_fill_gradient(gradient));
}

void PropertiesPanel::apply_markers() {
    controller_.apply(controller_.editor().set_markers(
        static_cast<domain::Marker>(start_marker_->currentIndex()),
        static_cast<domain::Marker>(end_marker_->currentIndex())));
}

void PropertiesPanel::apply_text_layout() {
    auto& editor = controller_.editor();
    if (editor.selection().size() != 1) {
        return;
    }
    const domain::TextLayout layout{
        static_cast<domain::TextAlignment>(alignment_->currentIndex()),
        letter_spacing_->value(),
        line_spacing_->value()};
    controller_.apply(editor.set_text_layout(editor.selection().ids().front(), layout));
}

void PropertiesPanel::refresh_paint(const domain::Shape& front) {
    const QSignalBlocker block_kind{gradient_kind_};
    const QSignalBlocker block_dash{dash_};
    const QSignalBlocker block_start{start_marker_};
    const QSignalBlocker block_end{end_marker_};
    const auto* gradient =
        front.style.fill ? std::get_if<domain::Gradient>(&*front.style.fill) : nullptr;
    if (gradient == nullptr) {
        gradient_kind_->setCurrentIndex(FLAT_FILL_INDEX);
    } else {
        gradient_kind_->setCurrentIndex(
            gradient->kind == domain::GradientKind::Linear ? LINEAR_FILL_INDEX : RADIAL_FILL_INDEX);
        if (gradient->stops.size() >= domain::MIN_GRADIENT_STOPS) {
            gradient_from_color_ = gradient->stops.front().color;
            gradient_to_color_ = gradient->stops.back().color;
            show_color(gradient_from_, gradient_from_color_);
            show_color(gradient_to_, gradient_to_color_);
        }
    }
    const domain::Stroke stroke = front.style.stroke.value_or(domain::Stroke{});
    dash_->setCurrentIndex(static_cast<int>(stroke.dash));
    start_marker_->setCurrentIndex(static_cast<int>(stroke.start_marker));
    end_marker_->setCurrentIndex(static_cast<int>(stroke.end_marker));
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
    show_color(
        fill_,
        front.style.fill ? std::optional{domain::representative(*front.style.fill)} : std::nullopt);
    refresh_paint(front);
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
        const QSignalBlocker block_alignment{alignment_};
        const QSignalBlocker block_letters{letter_spacing_};
        const QSignalBlocker block_lines{line_spacing_};
        alignment_->setCurrentIndex(static_cast<int>(text->layout.alignment));
        letter_spacing_->setValue(text->layout.letter_spacing);
        line_spacing_->setValue(text->layout.line_spacing);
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
    connect(&controller_, &DocumentController::changed, this, [this] {
        if (controller_.document_changed_since(shown_generation_)) {
            refresh();
        }
    });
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

HistoryPanel::HistoryPanel(DocumentController& controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller)
    , list_(new QListWidget{this}) {
    auto* layout = new QVBoxLayout{this};
    layout->setContentsMargins({});
    layout->addWidget(list_);
    connect(list_, &QListWidget::currentRowChanged, this, &HistoryPanel::go_to);
    connect(&controller_, &DocumentController::changed, this, [this] {
        if (controller_.document_changed_since(shown_generation_)) {
            refresh();
        }
    });
    refresh();
}

void HistoryPanel::refresh() {
    refreshing_ = true;
    list_->clear();
    const auto& editor = controller_.editor();
    list_->addItem(tr("Start"));
    for (const application::EditAction action : editor.done_steps()) {
        list_->addItem(messages::describe(action));
    }
    const int current = list_->count() - 1;
    for (const application::EditAction action : editor.undone_steps()) {
        auto* item = new QListWidgetItem{messages::describe(action), list_};
        item->setForeground(theme::qt(domain::brand::GREY));
    }
    list_->setCurrentRow(current);
    refreshing_ = false;
}

void HistoryPanel::go_to(int row) {
    if (refreshing_ || row < 0) {
        return;
    }
    auto& editor = controller_.editor();
    int current = static_cast<int>(editor.done_steps().size());
    while (current > row && editor.undo()) {
        --current;
    }
    while (current < row && editor.redo()) {
        ++current;
    }
    controller_.touch();
}

StylesPanel::StylesPanel(DocumentController& controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller)
    , list_(new QListWidget{this}) {
    auto* save = secondary_button(tr("Save"), this);
    save->setToolTip(tr("Save the paint of the selected object as a style"));
    auto* apply = secondary_button(tr("Apply"), this);
    auto* remove = secondary_button(QStringLiteral("−"), this);
    remove->setToolTip(tr("Delete the style"));
    auto* buttons = new QHBoxLayout;
    for (QPushButton* button : {save, apply, remove}) {
        buttons->addWidget(button);
    }
    auto* layout = new QVBoxLayout{this};
    layout->addWidget(list_);
    layout->addLayout(buttons);
    const auto apply_current = [this] {
        if (list_->currentRow() >= 0) {
            controller_.apply(controller_.editor().apply_saved_style(
                static_cast<std::size_t>(list_->currentRow())));
        }
    };
    connect(save, &QPushButton::clicked, this, [this] {
        bool accepted = false;
        const QString name = QInputDialog::getText(
            this, tr("Save Style"), tr("Name"), QLineEdit::Normal, {}, &accepted);
        if (accepted && !name.trimmed().isEmpty()) {
            controller_.apply(controller_.editor().save_style(name.trimmed().toStdString()));
        }
    });
    connect(apply, &QPushButton::clicked, this, apply_current);
    connect(list_, &QListWidget::itemDoubleClicked, this, apply_current);
    connect(remove, &QPushButton::clicked, this, [this] {
        if (list_->currentRow() >= 0) {
            controller_.apply(
                controller_.editor().remove_style(static_cast<std::size_t>(list_->currentRow())));
        }
    });
    connect(&controller_, &DocumentController::changed, this, [this] {
        if (controller_.document_changed_since(shown_generation_)) {
            refresh();
        }
    });
    refresh();
}

void StylesPanel::refresh() {
    const int row = list_->currentRow();
    list_->clear();
    for (const domain::NamedStyle& style : controller_.document().styles()) {
        auto* item = new QListWidgetItem{QString::fromStdString(style.name), list_};
        QPixmap chip{STYLE_CHIP_PX, STYLE_CHIP_PX};
        chip.fill(
            style.style.fill ? theme::qt(domain::representative(*style.style.fill))
                             : Qt::transparent);
        item->setIcon(QIcon{chip});
    }
    list_->setCurrentRow(std::min(row, list_->count() - 1));
}

PagesBar::PagesBar(DocumentController& controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller)
    , tabs_(new QTabBar{this}) {
    tabs_->setObjectName(QStringLiteral("pages"));
    tabs_->setExpanding(false);
    tabs_->setDrawBase(false);
    auto* add = secondary_button(QStringLiteral("+"), this);
    add->setToolTip(tr("New page"));
    auto* remove = secondary_button(QStringLiteral("−"), this);
    remove->setToolTip(tr("Delete the page and its objects"));
    auto* layout = new QHBoxLayout{this};
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(tabs_);
    layout->addStretch();
    layout->addWidget(add);
    layout->addWidget(remove);
    connect(tabs_, &QTabBar::currentChanged, this, [this](int index) {
        if (!refreshing_ && index >= 0) {
            controller_.apply(controller_.editor().activate_sheet(static_cast<std::size_t>(index)));
        }
    });
    connect(tabs_, &QTabBar::tabBarDoubleClicked, this, [this](int index) {
        if (index < 0) {
            return;
        }
        bool accepted = false;
        const QString name = QInputDialog::getText(
            this,
            tr("Rename Page"),
            tr("Name"),
            QLineEdit::Normal,
            tabs_->tabText(index),
            &accepted);
        if (accepted) {
            controller_.apply(controller_.editor().rename_sheet(
                static_cast<std::size_t>(index), name.trimmed().toStdString()));
        }
    });
    connect(add, &QPushButton::clicked, this, [this] {
        controller_.apply(controller_.editor().add_sheet(
            {}, messages::layer_name(FIRST_LAYER_NUMBER).toStdString()));
    });
    connect(remove, &QPushButton::clicked, this, [this] {
        controller_.apply(controller_.editor().remove_sheet(controller_.document().active_sheet()));
    });
    connect(&controller_, &DocumentController::changed, this, [this] {
        if (controller_.document_changed_since(shown_generation_)) {
            refresh();
        }
    });
    refresh();
}

QString PagesBar::title_of(const domain::Sheet& sheet, std::size_t index) {
    if (!sheet.name.empty()) {
        return QString::fromStdString(sheet.name);
    }
    return tr("Page %1").arg(index + 1);
}

void PagesBar::refresh() {
    refreshing_ = true;
    const auto sheets = controller_.document().sheets();
    while (tabs_->count() > static_cast<int>(sheets.size())) {
        tabs_->removeTab(tabs_->count() - 1);
    }
    for (std::size_t index = 0; index < sheets.size(); ++index) {
        const QString title = title_of(sheets[index], index);
        if (static_cast<int>(index) < tabs_->count()) {
            tabs_->setTabText(static_cast<int>(index), title);
        } else {
            tabs_->addTab(title);
        }
    }
    tabs_->setCurrentIndex(static_cast<int>(controller_.document().active_sheet()));
    refreshing_ = false;
}

} // namespace borba::draw::ui
