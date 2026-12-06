#include "borba/draw/ui/trace_dialog.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QVBoxLayout>
#include <array>
#include <chrono>

#include "borba/draw/infra/images.hpp"
#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/ui/theme.hpp"

namespace borba::draw::ui {

namespace {

constexpr QSize PREVIEW_MIN_SIZE{760, 460};
/// Changes this close together restart the tracing once.
constexpr int DEBOUNCE_MS = 250;
constexpr int PREVIEW_MARGIN = 8;
constexpr int PREVIEW_GAP = 12;
/// Opacity of the picture shown under the tracing.
constexpr qreal IMAGE_UNDER_OPACITY = 0.25;
constexpr int MIN_COLOURS = 2;
constexpr int MAX_COLOURS = 64;
constexpr int MAX_MERGE = 50;
constexpr int MAX_NOISE = 3;
constexpr int MAX_SPECKLE = 5000;
constexpr int PERCENT = 100;
constexpr int MIN_CORNER_DEGREES = 60;
constexpr int MAX_CORNER_DEGREES = 175;
/// Accuracy is set in tenths of a pixel.
constexpr int ACCURACY_STEPS_PER_PIXEL = 10;
constexpr int MIN_ACCURACY_STEPS = 2;
constexpr int MAX_ACCURACY_STEPS = 30;
constexpr int MS_PER_SECOND = 1000;
/// Longest sides offered for tracing; 0 keeps the picture's own size.
constexpr std::array DETAIL_SIDES{800, 1200, 1600, 2400, 0};
constexpr std::array MODES{
    domain::TraceMode::Outline, domain::TraceMode::Colours, domain::TraceMode::Centreline};
constexpr std::array SEPARATIONS{
    domain::Separation::Background, domain::Separation::Dark, domain::Separation::Light};

QString text(const char* source) {
    return QCoreApplication::translate("TraceDialog", source);
}

QString preset_name(domain::TracePreset preset) {
    switch (preset) {
    case domain::TracePreset::CuttingOutline:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Cutting outline (photo of a piece)"));
    case domain::TracePreset::Logo:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Logo"));
    case domain::TracePreset::Clipart:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Clipart"));
    case domain::TracePreset::LineArt:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Line art"));
    case domain::TracePreset::Sketch:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Sketch and signature (centreline)"));
    case domain::TracePreset::Photo:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Photo (many colours)"));
    }
    return {};
}

QString mode_name(domain::TraceMode mode) {
    switch (mode) {
    case domain::TraceMode::Outline:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Outline"));
    case domain::TraceMode::Colours:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Colours"));
    case domain::TraceMode::Centreline:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Centreline"));
    }
    return {};
}

QString separation_name(domain::Separation separation) {
    switch (separation) {
    case domain::Separation::Background:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Remove the background"));
    case domain::Separation::Dark:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Dark ink on light paper"));
    case domain::Separation::Light:
        return text(QT_TRANSLATE_NOOP("TraceDialog", "Light ink on dark paper"));
    }
    return {};
}

QSlider* slider(QWidget* parent, int minimum, int maximum) {
    auto* control = new QSlider{Qt::Horizontal, parent};
    control->setRange(minimum, maximum);
    return control;
}

template <typename Item, std::size_t Count>
int index_in(const std::array<Item, Count>& items, Item item) {
    const auto found = std::ranges::find(items, item);
    return found == items.end() ? 0 : static_cast<int>(found - items.begin());
}

/// The rectangle of `size` scaled to fit `frame`, centred.
QRectF fitted(QSizeF size, const QRectF& frame) {
    if (size.isEmpty()) {
        return {};
    }
    const QSizeF scaled = size.scaled(frame.size(), Qt::KeepAspectRatio);
    return {frame.center() - QPointF{scaled.width() / 2, scaled.height() / 2}, scaled};
}

} // namespace

TracePreview::TracePreview(QWidget* parent)
    : QWidget(parent) {
    setMinimumSize(PREVIEW_MIN_SIZE);
}

void TracePreview::set_image(QImage image) {
    image_ = std::move(image);
    update();
}

void TracePreview::set_result(std::optional<domain::TraceResult> result) {
    result_ = std::move(result);
    update();
}

void TracePreview::set_image_under(bool shown) {
    image_under_ = shown;
    update();
}

void TracePreview::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter{this};
    painter.setRenderHint(QPainter::Antialiasing);
    const QRectF area =
        QRectF{rect()}.adjusted(PREVIEW_MARGIN, PREVIEW_MARGIN, -PREVIEW_MARGIN, -PREVIEW_MARGIN);
    const qreal half = (area.width() - PREVIEW_GAP) / 2;
    const QRectF left{area.topLeft(), QSizeF{half, area.height()}};
    const QRectF right{QPointF{left.right() + PREVIEW_GAP, area.top()}, left.size()};
    painter.fillRect(left, infra::to_qt(domain::brand::WHITE));
    painter.fillRect(right, infra::to_qt(domain::brand::WHITE));
    const QRectF picture = fitted(image_.size().toSizeF(), left);
    painter.drawImage(picture, image_);
    const QRectF traced = fitted(image_.size().toSizeF(), right);
    if (image_under_) {
        painter.setOpacity(IMAGE_UNDER_OPACITY);
        painter.drawImage(traced, image_);
        painter.setOpacity(1.0);
    }
    if (!result_ || image_.isNull()) {
        return;
    }
    painter.translate(traced.topLeft());
    painter.scale(
        traced.width() / static_cast<qreal>(image_.width()),
        traced.height() / static_cast<qreal>(image_.height()));
    for (const domain::TracedPiece& piece : result_->pieces) {
        const QPainterPath path = infra::to_qt(piece.path);
        switch (piece.style) {
        case domain::PieceStyle::Filled:
            painter.fillPath(path, infra::to_qt(piece.colour));
            break;
        case domain::PieceStyle::Stroked:
            painter.strokePath(
                path,
                QPen{
                    infra::to_qt(piece.colour),
                    piece.stroke_width,
                    Qt::SolidLine,
                    Qt::RoundCap,
                    Qt::RoundJoin});
            break;
        }
    }
}

std::optional<TraceChoice> TraceDialog::ask(QWidget* parent, domain::Raster raster) {
    TraceDialog dialog{parent, std::move(raster)};
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return dialog.choice();
}

TraceDialog::TraceDialog(QWidget* parent, domain::Raster raster)
    : QDialog(parent)
    , raster_(std::make_shared<const domain::Raster>(std::move(raster)))
    , preview_(new TracePreview{this})
    , form_(new QFormLayout)
    , status_(new QLabel{this})
    , debounce_(new QTimer{this}) {
    setWindowTitle(text(QT_TRANSLATE_NOOP("TraceDialog", "Trace Bitmap")));
    preview_->set_image(infra::image_of(*raster_));
    debounce_->setSingleShot(true);
    debounce_->setInterval(DEBOUNCE_MS);
    connect(debounce_, &QTimer::timeout, this, [this] { retrace(); });

    build_controls(form_);
    auto* buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this};
    accept_ = buttons->button(QDialogButtonBox::Ok);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* side = new QVBoxLayout;
    side->addLayout(form_);
    side->addStretch();
    side->addWidget(status_);
    side->addWidget(buttons);
    auto* layout = new QHBoxLayout{this};
    layout->addWidget(preview_, 1);
    layout->addLayout(side);

    show_preset(domain::TracePreset::CuttingOutline);
}

TraceDialog::~TraceDialog() {
    for (Job& job : jobs_) {
        job.thread.request_stop();
    }
    // Joined here, before the QObject goes: no result can be posted to a dead dialog.
    jobs_.clear();
}

void TraceDialog::build_controls(QFormLayout* form) {
    preset_ = new QComboBox{this};
    for (const domain::TracePreset preset : domain::TRACE_PRESETS) {
        preset_->addItem(preset_name(preset));
    }
    connect(preset_, &QComboBox::activated, this, [this](int index) {
        show_preset(domain::TRACE_PRESETS.at(static_cast<std::size_t>(index)));
    });
    mode_ = new QComboBox{this};
    for (const domain::TraceMode mode : MODES) {
        mode_->addItem(mode_name(mode));
    }
    separation_ = new QComboBox{this};
    for (const domain::Separation separation : SEPARATIONS) {
        separation_->addItem(separation_name(separation));
    }
    automatic_threshold_ = new QCheckBox{text(QT_TRANSLATE_NOOP("TraceDialog", "Automatic")), this};
    threshold_ = slider(this, 0, domain::CHANNEL_LIMIT);
    background_tolerance_ = slider(this, 0, PERCENT);
    colours_ = new QSpinBox{this};
    colours_->setRange(MIN_COLOURS, MAX_COLOURS);
    merge_ = slider(this, 0, MAX_MERGE);
    remove_background_ =
        new QCheckBox{text(QT_TRANSLATE_NOOP("TraceDialog", "Leave the background out")), this};
    noise_ = new QSpinBox{this};
    noise_->setRange(0, MAX_NOISE);
    noise_->setSuffix(text(QT_TRANSLATE_NOOP("TraceDialog", " px")));
    speckle_ = new QSpinBox{this};
    speckle_->setRange(0, MAX_SPECKLE);
    speckle_->setSuffix(text(QT_TRANSLATE_NOOP("TraceDialog", " px²")));
    fill_holes_ = new QCheckBox{
        text(QT_TRANSLATE_NOOP("TraceDialog", "Fill holes (outer outline only)")), this};
    smoothing_ = slider(this, 0, PERCENT);
    corners_ = slider(this, MIN_CORNER_DEGREES, MAX_CORNER_DEGREES);
    accuracy_ = slider(this, MIN_ACCURACY_STEPS, MAX_ACCURACY_STEPS);
    accuracy_->setInvertedAppearance(true);
    detail_ = new QComboBox{this};
    for (const int side : DETAIL_SIDES) {
        detail_->addItem(
            side == 0 ? text(QT_TRANSLATE_NOOP("TraceDialog", "Original size"))
                      : text(QT_TRANSLATE_NOOP("TraceDialog", "%1 px")).arg(side));
    }
    image_under_ = new QCheckBox{
        text(QT_TRANSLATE_NOOP("TraceDialog", "Show the image under the tracing")), this};
    connect(image_under_, &QCheckBox::toggled, preview_, &TracePreview::set_image_under);
    delete_image_ =
        new QCheckBox{text(QT_TRANSLATE_NOOP("TraceDialog", "Delete the original image")), this};
    group_ = new QCheckBox{text(QT_TRANSLATE_NOOP("TraceDialog", "Group the result")), this};
    group_->setChecked(true);

    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Preset")), preset_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Trace as")), mode_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Subject")), separation_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Darkness threshold")), threshold_);
    form->addRow(QString{}, automatic_threshold_);
    form->addRow(
        text(QT_TRANSLATE_NOOP("TraceDialog", "Background tolerance")), background_tolerance_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Colours")), colours_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Merge similar colours")), merge_);
    form->addRow(QString{}, remove_background_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Remove noise")), noise_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Ignore specks under")), speckle_);
    form->addRow(QString{}, fill_holes_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Smoothing")), smoothing_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Corners (sharper than)")), corners_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Fewer nodes")), accuracy_);
    form->addRow(text(QT_TRANSLATE_NOOP("TraceDialog", "Detail")), detail_);
    form->addRow(QString{}, image_under_);
    form->addRow(QString{}, delete_image_);
    form->addRow(QString{}, group_);

    const auto changed = [this] {
        update_rows();
        schedule();
    };
    for (const QComboBox* box : {mode_, separation_, detail_}) {
        connect(box, &QComboBox::currentIndexChanged, this, changed);
    }
    for (const QSlider* control :
         {threshold_, background_tolerance_, merge_, smoothing_, corners_, accuracy_}) {
        connect(control, &QSlider::valueChanged, this, changed);
    }
    for (const QSpinBox* box : {colours_, noise_, speckle_}) {
        connect(box, &QSpinBox::valueChanged, this, changed);
    }
    for (const QCheckBox* box : {automatic_threshold_, remove_background_, fill_holes_}) {
        connect(box, &QCheckBox::toggled, this, changed);
    }
}

void TraceDialog::show_preset(domain::TracePreset preset) {
    preset_->setCurrentIndex(index_in(domain::TRACE_PRESETS, preset));
    show_settings(domain::preset_settings(preset));
    const bool photo_of_a_piece = preset == domain::TracePreset::CuttingOutline;
    image_under_->setChecked(photo_of_a_piece);
}

void TraceDialog::show_settings(const domain::TraceSettings& settings) {
    loading_ = true;
    mode_->setCurrentIndex(index_in(MODES, settings.mode));
    separation_->setCurrentIndex(index_in(SEPARATIONS, settings.separation));
    automatic_threshold_->setChecked(!settings.threshold);
    threshold_->setValue(settings.threshold.value_or(infra::DEFAULT_TRACE_THRESHOLD));
    background_tolerance_->setValue(settings.background_tolerance);
    colours_->setValue(std::max(settings.colours, MIN_COLOURS));
    merge_->setValue(settings.merge_tolerance);
    remove_background_->setChecked(settings.remove_background);
    noise_->setValue(settings.noise_radius);
    speckle_->setValue(static_cast<int>(settings.outline.min_area));
    fill_holes_->setChecked(settings.outline.holes == domain::HoleRule::Fill);
    smoothing_->setValue(static_cast<int>(std::lround(settings.outline.smoothing * PERCENT)));
    corners_->setValue(static_cast<int>(std::lround(settings.outline.corner_angle)));
    accuracy_->setValue(
        static_cast<int>(std::lround(settings.outline.accuracy * ACCURACY_STEPS_PER_PIXEL)));
    detail_->setCurrentIndex(index_in(DETAIL_SIDES, settings.detail));
    loading_ = false;
    update_rows();
    retrace();
}

domain::TraceSettings TraceDialog::settings() const {
    domain::TraceSettings settings;
    settings.mode = MODES.at(static_cast<std::size_t>(mode_->currentIndex()));
    settings.separation = SEPARATIONS.at(static_cast<std::size_t>(separation_->currentIndex()));
    if (!automatic_threshold_->isChecked()) {
        settings.threshold = threshold_->value();
    }
    settings.background_tolerance = background_tolerance_->value();
    settings.colours = colours_->value();
    settings.merge_tolerance = merge_->value();
    settings.remove_background = remove_background_->isChecked();
    settings.noise_radius = noise_->value();
    settings.detail = DETAIL_SIDES.at(static_cast<std::size_t>(detail_->currentIndex()));
    settings.outline.min_area = static_cast<std::size_t>(speckle_->value());
    settings.outline.holes =
        fill_holes_->isChecked() ? domain::HoleRule::Fill : domain::HoleRule::Keep;
    settings.outline.smoothing = static_cast<double>(smoothing_->value()) / PERCENT;
    settings.outline.corner_angle = static_cast<double>(corners_->value());
    settings.outline.accuracy = static_cast<double>(accuracy_->value()) / ACCURACY_STEPS_PER_PIXEL;
    return settings;
}

void TraceDialog::update_rows() {
    const domain::TraceSettings current = settings();
    const bool colours = current.mode == domain::TraceMode::Colours;
    const bool by_tone = !colours && current.separation != domain::Separation::Background;
    const bool backdrop =
        colours ? current.remove_background : current.separation == domain::Separation::Background;
    form_->setRowVisible(separation_, !colours);
    form_->setRowVisible(threshold_, by_tone);
    form_->setRowVisible(automatic_threshold_, by_tone);
    threshold_->setEnabled(!automatic_threshold_->isChecked());
    form_->setRowVisible(background_tolerance_, backdrop);
    form_->setRowVisible(colours_, colours);
    form_->setRowVisible(merge_, colours);
    form_->setRowVisible(remove_background_, colours);
    form_->setRowVisible(fill_holes_, current.mode == domain::TraceMode::Outline);
}

void TraceDialog::schedule() {
    if (!loading_) {
        debounce_->start();
    }
}

void TraceDialog::retrace() {
    debounce_->stop();
    for (Job& job : jobs_) {
        job.thread.request_stop();
    }
    finish_jobs();
    ++generation_;
    result_.reset();
    preview_->set_result(std::nullopt);
    accept_->setEnabled(false);
    status_->setText(text(QT_TRANSLATE_NOOP("TraceDialog", "Tracing…")));
    const auto done = std::make_shared<std::atomic<bool>>(false);
    jobs_.push_back(
        Job{done,
            std::jthread{
                [this, raster = raster_, settings = settings(), generation = generation_, done](
                    const std::stop_token& stop) {
                    const auto start = std::chrono::steady_clock::now();
                    std::optional<domain::TraceResult> result =
                        domain::vectorize(*raster, settings, stop);
                    const std::chrono::duration<double> elapsed =
                        std::chrono::steady_clock::now() - start;
                    done->store(true);
                    if (stop.stop_requested()) {
                        return;
                    }
                    QMetaObject::invokeMethod(
                        this,
                        [this,
                         generation,
                         result = std::move(result),
                         seconds = elapsed.count()] mutable {
                            show_result(generation, std::move(result), seconds);
                        },
                        Qt::QueuedConnection);
                }}});
}

void TraceDialog::finish_jobs() {
    std::erase_if(jobs_, [](const Job& job) { return job.done->load(); });
}

void TraceDialog::show_result(
    std::uint64_t generation, std::optional<domain::TraceResult> result, double seconds) {
    finish_jobs();
    if (generation != generation_ || !result) {
        return;
    }
    status_->setText(text(QT_TRANSLATE_NOOP("TraceDialog", "%1 nodes · %2 objects · %3 ms"))
                         .arg(result->nodes)
                         .arg(result->pieces.size())
                         .arg(static_cast<int>(seconds * MS_PER_SECOND)));
    accept_->setEnabled(!result->pieces.empty());
    if (result->pieces.empty()) {
        status_->setText(
            text(QT_TRANSLATE_NOOP("TraceDialog", "Nothing to trace with these settings.")));
    }
    result_ = std::move(result);
    preview_->set_result(result_);
}

TraceChoice TraceDialog::choice() const {
    return TraceChoice{
        result_.value_or(domain::TraceResult{}),
        delete_image_->isChecked() ? application::AnchorFate::Remove
                                   : application::AnchorFate::Keep,
        group_->isChecked()};
}

} // namespace borba::draw::ui
