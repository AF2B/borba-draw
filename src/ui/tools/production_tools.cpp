// Tools that run for one command: picking points (real size, perspective) and the envelope.
#include <QCoreApplication>
#include <cmath>

#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/tools/tools.hpp"

#include "tools/overlay.hpp"

namespace borba::draw::ui {

namespace {

/// Size of a handle drawn on screen, in pixels.
constexpr double HANDLE_PX = 9.0;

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
