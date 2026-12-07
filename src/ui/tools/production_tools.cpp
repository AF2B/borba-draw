// Tools that run for one command: picking points (real size, perspective) and the envelope.
#include <QCoreApplication>
#include <QKeyEvent>
#include <QLineF>
#include <QPainter>
#include <QPolygonF>
#include <algorithm>
#include <cmath>
#include <utility>

#include "borba/draw/domain/reshape.hpp"
#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/tools/tools.hpp"

#include "tools/overlay.hpp"

namespace borba::draw::ui {

namespace {

/// Size of a handle drawn on screen, in pixels.
constexpr double HANDLE_PX = 9.0;
/// The lasso keeps a point every this many pixels of mouse travel.
constexpr double LASSO_STEP_PX = 3.0;
/// An area narrower or shorter than this, on screen, was a click: it is dropped.
constexpr double MIN_AREA_PX = 4.0;
constexpr int AREA_TINT_ALPHA = 40;

} // namespace

// ------------------------------------------------------------------ MeasureTool

namespace {

constexpr int MEASURE_DECIMALS = 2;
constexpr int ANGLE_DECIMALS = 1;
constexpr QPointF READING_OFFSET{14.0, -14.0};

/// The end moved onto the nearest 15° direction from the start.
domain::Point constrained(domain::Point start, domain::Point end) {
    const domain::Vector offset = end - start;
    const double angle = overlay::constrained_angle(std::atan2(offset.dy, offset.dx));
    const double reach = domain::length(offset);
    return start + domain::Vector{reach * std::cos(angle), reach * std::sin(angle)};
}

} // namespace

void MeasureTool::press(const PointerEvent& event) {
    if (event.button != Qt::LeftButton) {
        return;
    }
    from_ = host().snapped(event.document, {});
    to_ = *from_;
    dragging_ = true;
}

void MeasureTool::move(const PointerEvent& event) {
    if (!dragging_ || !from_) {
        return;
    }
    const domain::Point end = host().snapped(event.document, {});
    to_ = event.modifiers.testFlag(Qt::ShiftModifier) ? constrained(*from_, end) : end;
    host().controller().inform(reading());
    host().refresh();
}

void MeasureTool::release(const PointerEvent& /*event*/) {
    dragging_ = false;
    if (from_) {
        host().controller().inform(reading());
    }
}

void MeasureTool::paint(QPainter& painter) const {
    if (!from_) {
        return;
    }
    const ViewTransform& view = host().view();
    const QPointF start = view.to_screen(*from_);
    const QPointF end = view.to_screen(to_);
    painter.setPen(overlay::accent_pen());
    painter.drawLine(start, end);
    overlay::square(painter, start, HANDLE_PX, theme::qt(domain::brand::ELECTRIC_BLUE));
    overlay::square(painter, end, HANDLE_PX, theme::qt(domain::brand::ELECTRIC_BLUE));
    painter.setPen(theme::qt(domain::brand::ELECTRIC_BLUE));
    painter.drawText(end + READING_OFFSET, reading());
}

void MeasureTool::cancel() {
    from_.reset();
    dragging_ = false;
}

QString MeasureTool::reading() const {
    if (!from_) {
        return {};
    }
    const domain::Vector span = to_ - *from_;
    // Angles count counter-clockwise from the right, as on paper (the page runs y down).
    const double angle = domain::Angle{std::atan2(-span.dy, span.dx)}.degrees();
    return QCoreApplication::translate("Tools", "%1 mm · Δx %2 · Δy %3 · %4°")
        .arg(domain::length(span), 0, 'f', MEASURE_DECIMALS)
        .arg(span.dx, 0, 'f', MEASURE_DECIMALS)
        .arg(span.dy, 0, 'f', MEASURE_DECIMALS)
        .arg(angle, 0, 'f', ANGLE_DECIMALS);
}

QString MeasureTool::hint() const {
    return QCoreApplication::translate(
        "Tools", "Measure: drag between two points; Shift keeps 15° steps.");
}

Qt::CursorShape MeasureTool::cursor() const {
    return Qt::CrossCursor;
}

// ------------------------------------------------------------------ BendTool

namespace {

constexpr double MIN_BEND_REACH_MM = 1.0;
constexpr double MAX_BEND_REACH_MM = 1000.0;
/// Each `[` or `]` shrinks or grows the reach by this factor.
constexpr double BEND_REACH_STEP = 1.25;
constexpr int REACH_DECIMALS = 1;

} // namespace

application::Reshape BendTool::bend_to(domain::Point to) const {
    const domain::Point grab = grab_.value_or(to);
    const double reach = reach_mm_;
    return [grab, pull = to - grab, reach](const domain::Path& path) {
        return domain::bent(path, grab, pull, reach);
    };
}

void BendTool::press(const PointerEvent& event) {
    if (event.button != Qt::LeftButton) {
        return;
    }
    auto& editor = host().controller().editor();
    const auto hit = editor.index().shape_at(event.document, reach_mm_);
    const bool on_selection =
        hit && std::ranges::find(editor.selection().ids(), *hit) != editor.selection().ids().end();
    if (hit && !on_selection) {
        editor.select({*hit});
        host().controller().touch();
    }
    if (editor.selection().empty()) {
        return;
    }
    grab_ = event.document;
    bending_ = editor.prepare_local_reshape(*grab_, reach_mm_);
    host().set_cursor(Qt::ClosedHandCursor);
}

void BendTool::move(const PointerEvent& event) {
    cursor_ = event.document;
    if (grab_) {
        host().show_shapes_preview(
            application::Editor::reshaped_leaves(bending_, bend_to(event.document)));
    }
    host().refresh();
}

void BendTool::release(const PointerEvent& event) {
    if (!grab_ || event.button != Qt::LeftButton) {
        return;
    }
    const auto reshape = bend_to(event.document);
    const bool moved = domain::distance(*grab_, event.document) > domain::LENGTH_EPSILON;
    const application::LocalReshape bending = std::exchange(bending_, {});
    grab_.reset();
    host().clear_preview();
    host().set_cursor(cursor());
    if (moved && !bending.leaves.empty()) {
        auto& controller = host().controller();
        controller.apply(controller.editor().apply_local_reshape(
            bending, reshape, application::EditAction::Bend));
    }
}

bool BendTool::key(const QKeyEvent& event) {
    if (event.key() == Qt::Key_BracketLeft || event.key() == Qt::Key_BracketRight) {
        const double factor =
            event.key() == Qt::Key_BracketRight ? BEND_REACH_STEP : 1.0 / BEND_REACH_STEP;
        reach_mm_ = std::clamp(reach_mm_ * factor, MIN_BEND_REACH_MM, MAX_BEND_REACH_MM);
        host().controller().inform(
            QCoreApplication::translate("Tools", "Bend reach: %1 mm")
                .arg(reach_mm_, 0, 'f', REACH_DECIMALS));
        host().refresh();
        return true;
    }
    return false;
}

void BendTool::paint(QPainter& painter) const {
    const auto centre = grab_ ? grab_ : cursor_;
    if (!centre) {
        return;
    }
    const ViewTransform& view = host().view();
    const double radius = reach_mm_ * view.scale();
    painter.setPen(overlay::dashed_pen());
    painter.setBrush(Qt::NoBrush);
    painter.drawEllipse(view.to_screen(*centre), radius, radius);
}

void BendTool::cancel() {
    if (grab_) {
        grab_.reset();
        bending_ = {};
        host().clear_preview();
    }
}

QString BendTool::hint() const {
    return QCoreApplication::translate(
               "Tools",
               "Bend: drag a line and it follows like hot iron — from an end it bends the end, "
               "from the middle it makes an arc. [ and ] change the reach (%1 mm).")
        .arg(reach_mm_, 0, 'f', REACH_DECIMALS);
}

Qt::CursorShape BendTool::cursor() const {
    return Qt::OpenHandCursor;
}

// ------------------------------------------------------------------ PickPointsTool

PickPointsTool::PickPointsTool(
    ToolHost& host, std::size_t count, QString prompt, PointsPicked picked)
    : Tool(host)
    , count_(count)
    , prompt_(std::move(prompt))
    , picked_(std::move(picked)) {}

void PickPointsTool::press(const PointerEvent& event) {
    if (event.button != Qt::LeftButton) {
        return;
    }
    points_.push_back(event.document);
    if (points_.size() < count_) {
        host().controller().inform(hint());
        host().refresh();
        return;
    }
    // The callback may open dialogs; the tool is retired first so it is not used meanwhile.
    const PointsPicked picked = std::move(picked_);
    std::vector<domain::Point> points = std::move(points_);
    host().activate_tool(ToolKind::Select);
    if (picked) {
        picked(std::move(points));
    }
}

void PickPointsTool::move(const PointerEvent& event) {
    cursor_ = event.document;
    host().refresh();
}

bool PickPointsTool::key(const QKeyEvent& event) {
    if (event.key() == Qt::Key_Escape) {
        host().activate_tool(ToolKind::Select);
        return true;
    }
    return false;
}

void PickPointsTool::paint(QPainter& painter) const {
    const ViewTransform& view = host().view();
    painter.setPen(overlay::accent_pen());
    for (std::size_t index = 0; index < points_.size(); ++index) {
        const QPointF here = view.to_screen(points_[index]);
        overlay::square(painter, here, HANDLE_PX, theme::qt(domain::brand::ELECTRIC_BLUE));
        const auto next = index + 1 < points_.size() ? std::optional{points_[index + 1]} : cursor_;
        if (next) {
            painter.setPen(overlay::dashed_pen());
            painter.drawLine(here, view.to_screen(*next));
        }
    }
}

QString PickPointsTool::hint() const {
    return prompt_.arg(points_.size() + 1);
}

Qt::CursorShape PickPointsTool::cursor() const {
    return Qt::CrossCursor;
}

// ------------------------------------------------------------------ PickAreaTool

PickAreaTool::PickAreaTool(ToolHost& host, AreaShape shape, QString prompt, PointsPicked picked)
    : Tool(host)
    , shape_(shape)
    , prompt_(std::move(prompt))
    , picked_(std::move(picked)) {}

void PickAreaTool::press(const PointerEvent& event) {
    if (event.button != Qt::LeftButton) {
        return;
    }
    points_ = {event.document, event.document};
    last_screen_ = event.screen;
}

void PickAreaTool::move(const PointerEvent& event) {
    if (points_.empty() || !event.buttons.testFlag(Qt::LeftButton)) {
        return;
    }
    switch (shape_) {
    case AreaShape::Rectangle:
        points_.back() = event.document;
        break;
    case AreaShape::Lasso:
        // A point every few pixels: smooth enough to follow the hand, light enough to trace.
        if (QLineF{last_screen_, event.screen}.length() >= LASSO_STEP_PX) {
            points_.push_back(event.document);
            last_screen_ = event.screen;
        }
        break;
    }
    host().refresh();
}

void PickAreaTool::release(const PointerEvent& event) {
    if (points_.empty() || event.button != Qt::LeftButton) {
        return;
    }
    move(PointerEvent{event.document, event.screen, event.button, Qt::LeftButton, event.modifiers});
    const std::vector<domain::Point> picked = outline();
    const auto box = domain::bounding_rect(picked);
    const double smallest = host().view().to_document_length(MIN_AREA_PX);
    if (!box || box->width() < smallest || box->height() < smallest) {
        points_.clear();
        host().refresh();
        return;
    }
    // The callback opens dialogs; the tool is retired first so it is not used meanwhile.
    const PointsPicked handed = std::move(picked_);
    host().activate_tool(ToolKind::Select);
    if (handed) {
        handed(picked);
    }
}

bool PickAreaTool::key(const QKeyEvent& event) {
    if (event.key() == Qt::Key_Escape) {
        host().activate_tool(ToolKind::Select);
        return true;
    }
    return false;
}

void PickAreaTool::paint(QPainter& painter) const {
    const std::vector<domain::Point> drawn = outline();
    if (drawn.size() < 2) {
        return;
    }
    const ViewTransform& view = host().view();
    QPolygonF on_screen;
    for (const domain::Point point : drawn) {
        on_screen << view.to_screen(point);
    }
    QColor tint = theme::qt(domain::brand::ELECTRIC_BLUE);
    tint.setAlpha(AREA_TINT_ALPHA);
    painter.setPen(overlay::dashed_pen());
    painter.setBrush(tint);
    painter.drawPolygon(on_screen);
}

QString PickAreaTool::hint() const {
    return prompt_;
}

Qt::CursorShape PickAreaTool::cursor() const {
    return Qt::CrossCursor;
}

std::vector<domain::Point> PickAreaTool::outline() const {
    switch (shape_) {
    case AreaShape::Rectangle: {
        if (points_.size() < 2) {
            return {};
        }
        const domain::Point from = points_.front();
        const domain::Point to = points_.back();
        return {from, {to.x, from.y}, to, {from.x, to.y}};
    }
    case AreaShape::Lasso:
        return points_;
    }
    return {};
}

// ------------------------------------------------------------------ EnvelopeTool

EnvelopeTool::EnvelopeTool(ToolHost& host)
    : Tool(host)
    , originals_(host.controller().editor().selected_outlines()) {
    std::vector<domain::Rect> boxes;
    for (const auto& [id, outline] : originals_) {
        if (const auto box = domain::bounds(outline)) {
            boxes.push_back(*box);
        }
    }
    box_ = domain::united(boxes);
    if (box_) {
        envelope_ = domain::Envelope::of(*box_);
    }
}

std::vector<domain::Point> EnvelopeTool::handles() const {
    std::vector<domain::Point> points(envelope_.corners.begin(), envelope_.corners.end());
    points.insert(points.end(), envelope_.middles.begin(), envelope_.middles.end());
    return points;
}

void EnvelopeTool::set_handle(std::size_t index, domain::Point point) {
    if (index < envelope_.corners.size()) {
        envelope_.corners.at(index) = point;
    } else {
        envelope_.middles.at(index - envelope_.corners.size()) = point;
    }
}

void EnvelopeTool::press(const PointerEvent& event) {
    if (event.button != Qt::LeftButton || !box_) {
        return;
    }
    const std::vector<domain::Point> points = handles();
    for (std::size_t index = 0; index < points.size(); ++index) {
        if (overlay::near(host().view().to_screen(points[index]), event.screen)) {
            dragged_ = index;
            return;
        }
    }
}

void EnvelopeTool::move(const PointerEvent& event) {
    if (dragged_) {
        set_handle(*dragged_, event.document);
        host().refresh();
    }
}

void EnvelopeTool::release(const PointerEvent& /*event*/) {
    dragged_.reset();
}

bool EnvelopeTool::key(const QKeyEvent& event) {
    switch (event.key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        apply();
        return true;
    case Qt::Key_Escape:
        host().activate_tool(ToolKind::Select);
        return true;
    default:
        return false;
    }
}

void EnvelopeTool::paint(QPainter& painter) const {
    if (!box_) {
        return;
    }
    const ViewTransform& view = host().view();
    painter.save();
    painter.setTransform(view.qt(), true);
    painter.setPen(QPen{theme::qt(domain::brand::ELECTRIC_BLUE), 0.0});
    painter.setBrush(Qt::NoBrush);
    for (const auto& [id, outline] : originals_) {
        painter.drawPath(infra::to_qt(domain::enveloped(outline, *box_, envelope_)));
    }
    painter.restore();
    painter.setPen(overlay::dashed_pen());
    const auto& corners = envelope_.corners;
    for (std::size_t index = 0; index < corners.size(); ++index) {
        painter.drawLine(
            view.to_screen(corners.at(index)),
            view.to_screen(corners.at((index + 1) % corners.size())));
    }
    for (const domain::Point point : handles()) {
        overlay::square(
            painter, view.to_screen(point), HANDLE_PX, theme::qt(domain::brand::ELECTRIC_BLUE));
    }
}

QString EnvelopeTool::hint() const {
    return QCoreApplication::translate(
        "Tools",
        "Envelope: drag the corners and the middles of the sides to bend the selection; Enter "
        "applies, Escape cancels.");
}

void EnvelopeTool::apply() {
    if (!box_) {
        host().activate_tool(ToolKind::Select);
        return;
    }
    const domain::Rect box = *box_;
    const domain::Envelope envelope = envelope_;
    auto& controller = host().controller();
    controller.apply(controller.editor().reshape_selection(
        [box, envelope](const domain::Path& outline) {
            return domain::enveloped(outline, box, envelope);
        },
        application::EditAction::Envelope));
    host().activate_tool(ToolKind::Select);
}

} // namespace borba::draw::ui
