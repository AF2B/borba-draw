#include "borba/draw/ui/transform_panel.hpp"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace borba::draw::ui {

namespace {

/// Largest value typed in any field: millimetres, degrees or percent.
constexpr double FIELD_LIMIT = 100'000.0;
constexpr int FIELD_DECIMALS = 2;
/// Most copies made at once.
constexpr int MAX_COPIES = 500;
constexpr double FULL_SCALE = 100.0;
/// The reference points, row by row, as laid out in the 3 × 3 grid.
constexpr std::array REFERENCES{
    domain::Reference::TopLeft,
    domain::Reference::Top,
    domain::Reference::TopRight,
    domain::Reference::Left,
    domain::Reference::Centre,
    domain::Reference::Right,
    domain::Reference::BottomLeft,
    domain::Reference::Bottom,
    domain::Reference::BottomRight,
};
constexpr int GRID_SIDE = 3;
constexpr int CENTRE_INDEX = 4;
/// The kinds in the order of the list.
constexpr std::array KINDS{
    domain::TransformKind::Position,
    domain::TransformKind::Rotate,
    domain::TransformKind::Scale,
    domain::TransformKind::Size,
    domain::TransformKind::Skew,
};

QDoubleSpinBox* field(QWidget* parent) {
    auto* spin = new QDoubleSpinBox{parent};
    spin->setRange(-FIELD_LIMIT, FIELD_LIMIT);
    spin->setDecimals(FIELD_DECIMALS);
    return spin;
}

} // namespace

TransformPanel::TransformPanel(DocumentController& controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller)
    , kind_(new QComboBox{this})
    , first_label_(new QLabel{this})
    , second_label_(new QLabel{this})
    , first_(field(this))
    , second_(field(this))
    , relative_(new QCheckBox{tr("Relative to where it is"), this})
    , reference_(new QButtonGroup{this})
    , copies_(new QSpinBox{this}) {
    kind_->addItems({tr("Position"), tr("Rotate"), tr("Scale and Mirror"), tr("Size"), tr("Skew")});
    relative_->setChecked(true);
    copies_->setRange(0, MAX_COPIES);
    copies_->setToolTip(tr("0 transforms the selection itself"));

    auto* grid = new QGridLayout;
    for (std::size_t index = 0; index < REFERENCES.size(); ++index) {
        auto* point = new QRadioButton{this};
        const auto id = static_cast<int>(index);
        reference_->addButton(point, id);
        grid->addWidget(point, id / GRID_SIDE, id % GRID_SIDE);
    }
    reference_->button(CENTRE_INDEX)->setChecked(true);

    auto* form = new QFormLayout;
    form->addRow(tr("Transformation"), kind_);
    form->addRow(first_label_, first_);
    form->addRow(second_label_, second_);
    form->addRow(QString{}, relative_);
    form->addRow(tr("Reference point"), grid);
    form->addRow(tr("Copies"), copies_);

    auto* apply_button = new QPushButton{tr("Apply"), this};
    auto* layout = new QVBoxLayout{this};
    layout->addLayout(form);
    layout->addWidget(apply_button);
    layout->addStretch();

    connect(kind_, &QComboBox::currentIndexChanged, this, &TransformPanel::kind_changed);
    connect(relative_, &QCheckBox::toggled, this, &TransformPanel::fill_defaults);
    connect(reference_, &QButtonGroup::idClicked, this, [this] {
        // Only a target position depends on the reference point; typed offsets stay.
        if (kind() == domain::TransformKind::Position && !relative_->isChecked()) {
            fill_defaults();
        }
    });
    connect(apply_button, &QPushButton::clicked, this, &TransformPanel::apply);
    connect(&controller_, &DocumentController::changed, this, [this] {
        // Absolute values follow the selection; offsets and angles stay as typed.
        if (kind() == domain::TransformKind::Size ||
            (kind() == domain::TransformKind::Position && !relative_->isChecked())) {
            fill_defaults();
        }
    });
    kind_changed();
}

domain::TransformKind TransformPanel::kind() const {
    const auto index = static_cast<std::size_t>(std::max(kind_->currentIndex(), 0));
    return KINDS.at(std::min(index, KINDS.size() - 1));
}

domain::NumericTransform TransformPanel::request() const {
    const auto reference = static_cast<std::size_t>(std::max(reference_->checkedId(), 0));
    return domain::NumericTransform{
        kind(),
        first_->value(),
        second_->value(),
        relative_->isChecked() ? domain::Placement::Relative : domain::Placement::Absolute,
        REFERENCES.at(std::min(reference, REFERENCES.size() - 1))};
}

void TransformPanel::kind_changed() {
    const domain::TransformKind current = kind();
    const bool position = current == domain::TransformKind::Position;
    relative_->setVisible(position);
    second_->setVisible(current != domain::TransformKind::Rotate);
    second_label_->setVisible(current != domain::TransformKind::Rotate);
    switch (current) {
    case domain::TransformKind::Position:
        first_label_->setText(tr("x (mm)"));
        second_label_->setText(tr("y (mm)"));
        break;
    case domain::TransformKind::Rotate:
        first_label_->setText(tr("Angle (°, counter-clockwise)"));
        break;
    case domain::TransformKind::Scale:
        first_label_->setText(tr("Horizontal (%, negative mirrors)"));
        second_label_->setText(tr("Vertical (%, negative mirrors)"));
        break;
    case domain::TransformKind::Size:
        first_label_->setText(tr("Width (mm)"));
        second_label_->setText(tr("Height (mm)"));
        break;
    case domain::TransformKind::Skew:
        first_label_->setText(tr("Horizontal (°)"));
        second_label_->setText(tr("Vertical (°)"));
        break;
    }
    fill_defaults();
}

void TransformPanel::fill_defaults() {
    const auto bounds = controller_.editor().selection_bounds();
    const domain::NumericTransform current = request();
    switch (current.kind) {
    case domain::TransformKind::Position:
        if (current.placement == domain::Placement::Relative || !bounds) {
            first_->setValue(0.0);
            second_->setValue(0.0);
        } else {
            const domain::Point point = domain::reference_point(*bounds, current.reference);
            first_->setValue(point.x);
            second_->setValue(point.y);
        }
        break;
    case domain::TransformKind::Rotate:
    case domain::TransformKind::Skew:
        first_->setValue(0.0);
        second_->setValue(0.0);
        break;
    case domain::TransformKind::Scale:
        first_->setValue(FULL_SCALE);
        second_->setValue(FULL_SCALE);
        break;
    case domain::TransformKind::Size:
        first_->setValue(bounds ? bounds->width() : 0.0);
        second_->setValue(bounds ? bounds->height() : 0.0);
        break;
    }
}

void TransformPanel::apply() {
    application::Editor& editor = controller_.editor();
    const auto bounds = editor.selection_bounds();
    if (!bounds) {
        controller_.report(application::EditFailure::NothingSelected);
        return;
    }
    const auto map = domain::numeric_map(*bounds, request());
    if (!map) {
        controller_.inform(tr("That would squash the selection flat."));
        return;
    }
    if (copies_->value() == 0) {
        controller_.apply(editor.transform_selection(*map, application::EditAction::Transform));
    } else {
        controller_.apply(editor.array_selection(domain::repeated(*map, copies_->value())));
    }
}

} // namespace borba::draw::ui
