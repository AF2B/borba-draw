#include <QCoreApplication>

#include "borba/draw/ui/tools/tools.hpp"

#include "tools/overlay.hpp"

namespace borba::draw::ui {

namespace {

std::optional<domain::Rect> bounds_of(const std::vector<domain::Shape>& shapes) {
    std::vector<domain::Rect> boxes;
    for (const domain::Shape& shape : shapes) {
        if (const auto box = domain::bounds(shape)) {
            boxes.push_back(*box);
        }
    }
    return domain::united(boxes);
}

} // namespace

PlaceTool::PlaceTool(ToolHost& host, std::vector<PendingPlacement> pending)
    : Tool(host)
    , pending_(std::move(pending)) {}

void PlaceTool::press(const PointerEvent& event) {
    if (event.button == Qt::LeftButton) {
        place(host().snapped(event.document, {}));
    }
}

void PlaceTool::move(const PointerEvent& event) {
    cursor_ = host().snapped(event.document, {});
    host().refresh();
}

bool PlaceTool::key(const QKeyEvent& event) {
    switch (event.key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter: {
        if (pending_.empty()) {
            return true;
        }
        const auto box = bounds_of(pending_.front().shapes);
        const domain::Point centre = host().controller().document().page().rect().center();
        place(box ? centre - (box->center() - box->min) : centre);
        return true;
    }
    case Qt::Key_Escape:
        pending_.clear();
        host().activate_tool(ToolKind::Select);
        return true;
    default:
        return false;
    }
}

void PlaceTool::paint(QPainter& painter) const {
    if (pending_.empty() || !cursor_) {
        return;
    }
    const auto box = bounds_of(pending_.front().shapes);
    if (!box) {
        return;
    }
    const domain::Rect moved{*cursor_, *cursor_ + (box->max - box->min)};
    painter.setPen(overlay::dashed_pen());
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(overlay::on_screen(host().view(), moved));
}

void PlaceTool::cancel() {
    cursor_.reset();
}

QString PlaceTool::hint() const {
    if (pending_.empty()) {
        return {};
    }
    return QCoreApplication::translate(
               "Tools",
               "Click to place %1 (%2 left). Enter puts it in the middle of the page; Escape "
               "cancels the rest.")
        .arg(pending_.front().name)
        .arg(pending_.size());
}

Qt::CursorShape PlaceTool::cursor() const {
    return Qt::CrossCursor;
}

void PlaceTool::place(domain::Point top_left) {
    if (pending_.empty()) {
        return;
    }
    PendingPlacement next = std::move(pending_.front());
    pending_.erase(pending_.begin());
    if (const auto box = bounds_of(next.shapes)) {
        const domain::Transform move = domain::Transform::translation(top_left - box->min);
        for (domain::Shape& shape : next.shapes) {
            shape = domain::transformed(std::move(shape), move);
        }
    }
    auto& controller = host().controller();
    controller.apply(
        controller.editor().insert(std::move(next.shapes), application::EditAction::Import));
    if (pending_.empty()) {
        host().activate_tool(ToolKind::Select);
        return;
    }
    controller.inform(hint());
    host().refresh();
}

} // namespace borba::draw::ui
