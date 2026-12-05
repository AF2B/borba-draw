#include "borba/draw/ui/canvas.hpp"

#include <QMouseEvent>
#include <QPainter>
#include <QWheelEvent>
#include <cmath>

#include "borba/draw/domain/snap.hpp"
#include "borba/draw/infra/renderer.hpp"
#include "borba/draw/ui/dialogs.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/tools/tools.hpp"

namespace borba::draw::ui {

namespace {

/// Empty pixels kept around the page when it is fitted to the window.
constexpr double FIT_MARGIN_PX = 40.0;
/// A click this close to an outline, in pixels, picks it.
constexpr double PICK_PX = 4.0;
/// Points within this many pixels of a snap line jump onto it.
constexpr double SNAP_PX = 8.0;
/// A guide this close to the mouse, in pixels, can be grabbed.
constexpr double GUIDE_PICK_PX = 4.0;
/// Each wheel notch zooms by this factor.
constexpr double WHEEL_ZOOM_STEP = 1.2;
/// Angle delta of one wheel notch, in eighths of a degree.
constexpr double WHEEL_NOTCH = 120.0;
/// Menu and button zoom steps.
constexpr double BUTTON_ZOOM_STEP = 1.5;
/// Grid lines closer than this on screen are thinned out.
constexpr double MIN_GRID_GAP_PX = 8.0;
constexpr double GRID_THINNING_FACTOR = 2.0;
constexpr int GRID_ALPHA = 70;

std::size_t index_of(ToolKind kind) {
    return static_cast<std::size_t>(kind);
}

void add_box_lines(domain::SnapField& field, const domain::Rect& box) {
    field.xs.insert(field.xs.end(), {box.min.x, box.center().x, box.max.x});
    field.ys.insert(field.ys.end(), {box.min.y, box.center().y, box.max.y});
}

} // namespace

Canvas::Canvas(DocumentController& controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(1, 1);
    for (const ToolKind kind : ALL_TOOLS) {
        tools_.at(index_of(kind)) = make_tool(kind, *this);
    }
    setCursor(active_tool().cursor());
    connect(&controller_, &DocumentController::changed, this, [this] { update(); });
}

Canvas::~Canvas() = default;

void Canvas::set_tool(ToolKind kind) {
    if (kind == active_) {
        return;
    }
    active_tool().cancel();
    clear_preview();
    active_ = kind;
    setCursor(active_tool().cursor());
    controller_.inform(active_tool().hint());
    Q_EMIT tool_changed(kind);
    update();
}

void Canvas::set_settings(const CanvasSettings& settings) {
    settings_ = settings;
    update();
}

void Canvas::fit_page() {
    set_view(ViewTransform::fitting(controller_.document().page().rect(), size(), FIT_MARGIN_PX));
}

void Canvas::fit_selection() {
    if (const auto bounds = controller_.editor().selection_bounds()) {
        zoom_to(*bounds);
    }
}

void Canvas::zoom_in() {
    set_view(view_.zoomed(rect().center(), BUTTON_ZOOM_STEP));
}

void Canvas::zoom_out() {
    set_view(view_.zoomed(rect().center(), 1.0 / BUTTON_ZOOM_STEP));
}

void Canvas::zoom_actual() {
    set_view(view_.zoomed(rect().center(), 1.0 / view_.zoom()));
}

void Canvas::drag_guide(domain::Orientation orientation, QPoint global) {
    const domain::Point point = snapped(view_.to_document(mapFromGlobal(global)), {});
    const double position = orientation == domain::Orientation::Horizontal ? point.y : point.x;
    pending_guide_ = domain::Guide{orientation, position};
    update();
}

void Canvas::drop_guide(QPoint global) {
    if (pending_guide_ && inside(mapFromGlobal(global))) {
        controller_.apply(controller_.editor().add_guide(*pending_guide_));
    }
    pending_guide_.reset();
    update();
}

DocumentController& Canvas::controller() {
    return controller_;
}

const ViewTransform& Canvas::view() const {
    return view_;
}

void Canvas::set_view(const ViewTransform& view) {
    view_ = view;
    update();
    Q_EMIT view_changed();
}

void Canvas::show_preview(domain::Document preview) {
    preview_ = std::move(preview);
    update();
}

void Canvas::clear_preview() {
    preview_.reset();
    update();
}

void Canvas::refresh() {
    update();
}

domain::Point Canvas::snapped(domain::Point point, std::span<const domain::ShapeId> ignored) const {
    return domain::snap_point(point, snap_field(ignored), snap_threshold());
}

domain::Vector Canvas::snapped_offset(
    const domain::Rect& box,
    domain::Vector offset,
    std::span<const domain::ShapeId> ignored) const {
    return domain::snap_offset(box, offset, snap_field(ignored), snap_threshold());
}

double Canvas::pick_tolerance() const {
    return view_.to_document_length(PICK_PX);
}

std::optional<std::size_t> Canvas::guide_at(QPointF screen) const {
    if (!settings_.show_guides) {
        return std::nullopt;
    }
    const auto guides = controller_.document().guides();
    for (std::size_t index = 0; index < guides.size(); ++index) {
        const domain::Guide& guide = guides[index];
        const domain::Point on_line{guide.position, guide.position};
        const QPointF line = view_.to_screen(on_line);
        const double gap = guide.orientation == domain::Orientation::Horizontal
                               ? std::abs(line.y() - screen.y())
                               : std::abs(line.x() - screen.x());
        if (gap <= GUIDE_PICK_PX) {
            return index;
        }
    }
    return std::nullopt;
}

bool Canvas::inside(QPointF screen) const {
    return QRectF{rect()}.contains(screen);
}

std::optional<TextEntry> Canvas::ask_text(const TextEntry& initial) {
    return TextDialog::ask(this, initial);
}

void Canvas::set_cursor(Qt::CursorShape cursor) {
    setCursor(cursor);
}

void Canvas::activate_tool(ToolKind kind) {
    set_tool(kind);
}

void Canvas::zoom_to(const domain::Rect& area) {
    set_view(ViewTransform::fitting(area, size(), FIT_MARGIN_PX));
}

void Canvas::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter{this};
    painter.fillRect(rect(), theme::qt(domain::brand::MIDNIGHT));
    const domain::Document& document = shown();

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(view_.qt());
    infra::paint_paper(painter, document.page());
    painter.restore();

    paint_grid(painter);

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(view_.qt());
    infra::paint_layers(painter, document);
    painter.restore();

    QPen border{theme::qt(domain::brand::MUTED)};
    border.setCosmetic(true);
    painter.setPen(border);
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(
        QRectF{
            view_.to_screen({}),
            view_.to_screen({document.page().width(), document.page().height()})});

    paint_guides(painter);
    active_tool().paint(painter);
}

void Canvas::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (!fitted_ && isVisible()) {
        fit_page();
        fitted_ = true;
    }
    Q_EMIT view_changed();
}

void Canvas::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (!fitted_) {
        fit_page();
        fitted_ = true;
    }
}

void Canvas::mousePressEvent(QMouseEvent* event) {
    setFocus();
    if (event->button() == Qt::MiddleButton || (space_held_ && event->button() == Qt::LeftButton)) {
        pan_from_ = event->position();
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    active_tool().press(pointer(*event));
}

void Canvas::mouseMoveEvent(QMouseEvent* event) {
    cursor_position_ = view_.to_document(event->position());
    Q_EMIT cursor_moved();
    if (pan_from_) {
        set_view(view_.panned(event->position() - *pan_from_));
        pan_from_ = event->position();
        return;
    }
    active_tool().move(pointer(*event));
}

void Canvas::mouseReleaseEvent(QMouseEvent* event) {
    if (pan_from_) {
        pan_from_.reset();
        setCursor(space_held_ ? Qt::OpenHandCursor : active_tool().cursor());
        return;
    }
    active_tool().release(pointer(*event));
}

void Canvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        active_tool().double_click(pointer(*event));
    }
}

void Canvas::wheelEvent(QWheelEvent* event) {
    const QPointF notches = QPointF{event->angleDelta()} / WHEEL_NOTCH;
    if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        set_view(view_.panned({notches.y() * WHEEL_NOTCH, 0.0}));
    } else if (event->modifiers().testFlag(Qt::ControlModifier)) {
        set_view(view_.panned({0.0, notches.y() * WHEEL_NOTCH}));
    } else {
        set_view(view_.zoomed(event->position(), std::pow(WHEEL_ZOOM_STEP, notches.y())));
    }
    event->accept();
}

void Canvas::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        space_held_ = true;
        setCursor(Qt::OpenHandCursor);
        return;
    }
    if (!active_tool().key(*event)) {
        QWidget::keyPressEvent(event);
    }
}

void Canvas::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        space_held_ = false;
        setCursor(active_tool().cursor());
        return;
    }
    QWidget::keyReleaseEvent(event);
}

void Canvas::leaveEvent(QEvent* event) {
    cursor_position_.reset();
    Q_EMIT cursor_moved();
    QWidget::leaveEvent(event);
}

PointerEvent Canvas::pointer(const QMouseEvent& event) const {
    return PointerEvent{
        view_.to_document(event.position()),
        event.position(),
        event.button(),
        event.buttons(),
        event.modifiers()};
}

Tool& Canvas::active_tool() const {
    return *tools_.at(index_of(active_));
}

domain::SnapField Canvas::snap_field(std::span<const domain::ShapeId> ignored) const {
    domain::SnapField field;
    const domain::Document& document = controller_.document();
    if (settings_.snap_to_grid) {
        field.grid_spacing = settings_.grid_spacing;
    }
    if (settings_.snap_to_guides && settings_.show_guides) {
        for (const domain::Guide& guide : document.guides()) {
            auto& lines =
                guide.orientation == domain::Orientation::Horizontal ? field.ys : field.xs;
            lines.push_back(guide.position);
        }
    }
    if (settings_.snap_to_objects) {
        add_box_lines(field, document.page().rect());
        for (const domain::Layer& layer : document.layers()) {
            if (layer.visibility == domain::Visibility::Hidden) {
                continue;
            }
            for (const domain::Shape& shape : layer.shapes) {
                const bool moving = std::ranges::find(ignored, shape.id) != ignored.end();
                const auto box = moving ? std::nullopt : domain::bounds(shape);
                if (box) {
                    add_box_lines(field, *box);
                }
            }
        }
    }
    return field;
}

double Canvas::snap_threshold() const {
    return view_.to_document_length(SNAP_PX);
}

const domain::Document& Canvas::shown() const {
    return preview_ ? *preview_ : controller_.document();
}

void Canvas::paint_grid(QPainter& painter) const {
    if (!settings_.show_grid || settings_.grid_spacing <= 0.0) {
        return;
    }
    double spacing = settings_.grid_spacing;
    while (spacing * view_.scale() < MIN_GRID_GAP_PX) {
        spacing *= GRID_THINNING_FACTOR;
    }
    const domain::Point top_left = view_.to_document(QPointF{0.0, 0.0});
    const domain::Point bottom_right =
        view_.to_document(QPointF{static_cast<double>(width()), static_cast<double>(height())});
    QColor line = theme::qt(domain::brand::GREY);
    line.setAlpha(GRID_ALPHA);
    QPen pen{line};
    pen.setCosmetic(true);
    painter.setPen(pen);
    const auto first_column = static_cast<long>(std::floor(top_left.x / spacing));
    const auto last_column = static_cast<long>(std::ceil(bottom_right.x / spacing));
    for (long column = first_column; column <= last_column; ++column) {
        const double screen_x = view_.to_screen({static_cast<double>(column) * spacing, 0.0}).x();
        painter.drawLine(QPointF{screen_x, 0.0}, QPointF{screen_x, static_cast<double>(height())});
    }
    const auto first_row = static_cast<long>(std::floor(top_left.y / spacing));
    const auto last_row = static_cast<long>(std::ceil(bottom_right.y / spacing));
    for (long row = first_row; row <= last_row; ++row) {
        const double screen_y = view_.to_screen({0.0, static_cast<double>(row) * spacing}).y();
        painter.drawLine(QPointF{0.0, screen_y}, QPointF{static_cast<double>(width()), screen_y});
    }
}

void Canvas::paint_guides(QPainter& painter) const {
    QPen pen{theme::qt(domain::brand::ELECTRIC_BLUE)};
    pen.setCosmetic(true);
    painter.setPen(pen);
    const auto draw = [&](const domain::Guide& guide) {
        const QPointF line = view_.to_screen({guide.position, guide.position});
        switch (guide.orientation) {
        case domain::Orientation::Horizontal:
            painter.drawLine(
                QPointF{0.0, line.y()}, QPointF{static_cast<double>(width()), line.y()});
            break;
        case domain::Orientation::Vertical:
            painter.drawLine(
                QPointF{line.x(), 0.0}, QPointF{line.x(), static_cast<double>(height())});
            break;
        }
    };
    if (settings_.show_guides) {
        for (const domain::Guide& guide : shown().guides()) {
            draw(guide);
        }
    }
    if (pending_guide_) {
        draw(*pending_guide_);
    }
}

} // namespace borba::draw::ui
