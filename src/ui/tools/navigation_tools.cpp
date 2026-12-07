#include <QCoreApplication>
#include <QLineF>

#include "borba/draw/ui/tools/tools.hpp"

#include "tools/overlay.hpp"

namespace borba::draw::ui {

namespace {

/// One click of the zoom tool doubles or halves the zoom.
constexpr double CLICK_ZOOM_FACTOR = 2.0;

} // namespace

void Tool::press(const PointerEvent& /*event*/) {}

void Tool::move(const PointerEvent& /*event*/) {}

void Tool::release(const PointerEvent& /*event*/) {}

void Tool::double_click(const PointerEvent& event) {
    press(event);
}

bool Tool::key(const QKeyEvent& /*event*/) {
    return false;
}

void Tool::paint(QPainter& /*painter*/) const {}

void Tool::cancel() {}

Qt::CursorShape Tool::cursor() const {
    return Qt::CrossCursor;
}

std::unique_ptr<Tool> make_tool(ToolKind kind, ToolHost& host) {
    switch (kind) {
    case ToolKind::Select:
        return std::make_unique<SelectTool>(host);
    case ToolKind::Node:
        return std::make_unique<NodeTool>(host);
    case ToolKind::Rectangle:
        return std::make_unique<BoxShapeTool>(host, domain::ShapeKind::Rectangle);
    case ToolKind::Ellipse:
        return std::make_unique<BoxShapeTool>(host, domain::ShapeKind::Ellipse);
    case ToolKind::Polygon:
        return std::make_unique<BoxShapeTool>(host, domain::ShapeKind::Polygon);
    case ToolKind::Line:
        return std::make_unique<LineTool>(host);
    case ToolKind::Pen:
        return std::make_unique<PenTool>(host);
    case ToolKind::Pencil:
        return std::make_unique<PencilTool>(host);
    case ToolKind::Text:
        return std::make_unique<TextTool>(host);
    case ToolKind::Dimension:
        return std::make_unique<DimensionTool>(host);
    case ToolKind::Measure:
        return std::make_unique<MeasureTool>(host);
    case ToolKind::Bend:
        return std::make_unique<BendTool>(host);
    case ToolKind::Eyedropper:
        return std::make_unique<EyedropperTool>(host);
    case ToolKind::MagicWand:
        return std::make_unique<MagicWandTool>(host);
    case ToolKind::Knife:
        return std::make_unique<KnifeTool>(host);
    case ToolKind::Eraser:
        return std::make_unique<EraserTool>(host);
    case ToolKind::Pan:
        return std::make_unique<PanTool>(host);
    case ToolKind::Zoom:
        return std::make_unique<ZoomTool>(host);
    }
    return std::make_unique<SelectTool>(host);
}

void PanTool::press(const PointerEvent& event) {
    last_ = event.screen;
    host().set_cursor(Qt::ClosedHandCursor);
}

void PanTool::move(const PointerEvent& event) {
    if (!last_) {
        return;
    }
    host().set_view(host().view().panned(event.screen - *last_));
    last_ = event.screen;
}

void PanTool::release(const PointerEvent& /*event*/) {
    last_.reset();
    host().set_cursor(cursor());
}

QString PanTool::hint() const {
    return QCoreApplication::translate(
        "Tools", "Pan: drag to move the view. The middle button pans with any tool.");
}

Qt::CursorShape PanTool::cursor() const {
    return Qt::OpenHandCursor;
}

void ZoomTool::press(const PointerEvent& event) {
    start_ = event.screen;
    current_ = event.screen;
}

void ZoomTool::move(const PointerEvent& event) {
    if (start_) {
        current_ = event.screen;
        host().refresh();
    }
}

void ZoomTool::release(const PointerEvent& event) {
    if (!start_) {
        return;
    }
    const bool clicked = QLineF{*start_, event.screen}.length() < overlay::CLICK_SLOP_PX;
    const bool out = event.button == Qt::RightButton || event.modifiers.testFlag(Qt::AltModifier);
    if (clicked) {
        host().set_view(
            host().view().zoomed(event.screen, out ? 1.0 / CLICK_ZOOM_FACTOR : CLICK_ZOOM_FACTOR));
    } else {
        host().zoom_to(domain::Rect::spanning(host().view().to_document(*start_), event.document));
    }
    start_.reset();
    host().refresh();
}

void ZoomTool::paint(QPainter& painter) const {
    if (start_) {
        painter.setPen(overlay::dashed_pen());
        painter.setBrush(Qt::NoBrush);
        painter.drawRect(QRectF{*start_, current_}.normalized());
    }
}

void ZoomTool::cancel() {
    start_.reset();
}

QString ZoomTool::hint() const {
    return QCoreApplication::translate(
        "Tools",
        "Zoom: click to zoom in, right click or Alt to zoom out, drag to zoom to an area.");
}

} // namespace borba::draw::ui
