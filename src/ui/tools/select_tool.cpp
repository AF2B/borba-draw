#include <QCoreApplication>
#include <array>
#include <cmath>

#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/tools/tools.hpp"

#include "tools/overlay.hpp"

namespace borba::draw::ui {

namespace {

using Handle = SelectTool::Handle;

/// Arrow keys move the selection this far; with Shift, ten times as far.
constexpr double NUDGE_MM = 1.0;
constexpr double LARGE_NUDGE_FACTOR = 10.0;
/// Scaling never squashes a selection below this factor.
constexpr double MIN_SCALE = 1e-3;

constexpr std::array SCALE_HANDLES{
    Handle::TopLeft,
    Handle::Top,
    Handle::TopRight,
    Handle::Right,
    Handle::BottomRight,
    Handle::Bottom,
    Handle::BottomLeft,
    Handle::Left,
};

/// Fractions of the box width and height where a handle sits.
struct HandlePlace {
    double x;
    double y;
};

HandlePlace place_of(Handle handle) {
    switch (handle) {
    case Handle::TopLeft:
        return {0.0, 0.0};
    case Handle::Top:
        return {domain::HALFWAY, 0.0};
    case Handle::TopRight:
        return {1.0, 0.0};
    case Handle::Right:
        return {1.0, domain::HALFWAY};
    case Handle::BottomRight:
        return {1.0, 1.0};
    case Handle::Bottom:
        return {domain::HALFWAY, 1.0};
    case Handle::BottomLeft:
        return {0.0, 1.0};
    case Handle::Left:
        return {0.0, domain::HALFWAY};
    case Handle::Rotate:
        return {domain::HALFWAY, 0.0};
    }
    return {};
}

domain::Point point_at(const domain::Rect& box, HandlePlace place) {
    return {box.min.x + (box.width() * place.x), box.min.y + (box.height() * place.y)};
}

bool moves_x(Handle handle) {
    return place_of(handle).x != domain::HALFWAY;
}

bool moves_y(Handle handle) {
    return place_of(handle).y != domain::HALFWAY;
}

bool is_corner(Handle handle) {
    return moves_x(handle) && moves_y(handle);
}

Qt::CursorShape cursor_for(Handle handle) {
    switch (handle) {
    case Handle::TopLeft:
    case Handle::BottomRight:
        return Qt::SizeFDiagCursor;
    case Handle::TopRight:
    case Handle::BottomLeft:
        return Qt::SizeBDiagCursor;
    case Handle::Top:
    case Handle::Bottom:
        return Qt::SizeVerCursor;
    case Handle::Left:
    case Handle::Right:
        return Qt::SizeHorCursor;
    case Handle::Rotate:
        return Qt::CrossCursor;
    }
    return Qt::ArrowCursor;
}

double guarded(double factor) {
    if (std::abs(factor) >= MIN_SCALE) {
        return factor;
    }
    return std::signbit(factor) ? -MIN_SCALE : MIN_SCALE;
}

double angle_of(domain::Vector offset) {
    return std::atan2(offset.dy, offset.dx);
}

QPointF screen_handle(const ViewTransform& view, const domain::Rect& box, Handle handle) {
    const QPointF base = view.to_screen(point_at(box, place_of(handle)));
    if (handle == Handle::Rotate) {
        return base - QPointF{0.0, overlay::ROTATE_HANDLE_OFFSET_PX};
    }
    return base;
}

std::vector<domain::ShapeId> selected_ids(DocumentController& controller) {
    const auto ids = controller.editor().selection().ids();
    return {ids.begin(), ids.end()};
}

} // namespace

void SelectTool::press(const PointerEvent& event) {
    if (event.button != Qt::LeftButton) {
        return;
    }
    auto& editor = host().controller().editor();
    last_event_ = event;
    start_ = event.document;
    current_ = event.document;
    start_screen_ = event.screen;
    current_screen_ = event.screen;
    additive_ = event.modifiers.testFlag(Qt::ShiftModifier);
    if (const std::optional<Handle> handle = handle_at(event.screen)) {
        handle_ = *handle;
        start_bounds_ = editor.selection_bounds();
        drag_ = handle_ == Handle::Rotate ? Drag::Rotate : Drag::Scale;
        return;
    }
    if (const auto hit = editor.document().shape_at(event.document, host().pick_tolerance())) {
        if (additive_) {
            editor.toggle(*hit);
            host().controller().touch();
            drag_ = Drag::None;
            return;
        }
        if (!editor.selection().contains(*hit)) {
            editor.select({*hit});
            host().controller().touch();
        }
        start_bounds_ = editor.selection_bounds();
        drag_ = Drag::Move;
        return;
    }
    const std::optional<domain::Rect> selected_area = editor.selection_bounds();
    if (!additive_ && selected_area && selected_area->contains(event.document)) {
        start_bounds_ = selected_area;
        drag_ = Drag::Move;
        return;
    }
    if (const auto guide = host().guide_at(event.screen)) {
        guide_ = *guide;
        drag_ = Drag::Guide;
        return;
    }
    if (!additive_) {
        editor.clear_selection();
        host().controller().touch();
    }
    drag_ = Drag::Area;
}

void SelectTool::move(const PointerEvent& event) {
    last_event_ = event;
    current_ = event.document;
    current_screen_ = event.screen;
    switch (drag_) {
    case Drag::None: {
        const auto& document = host().controller().document();
        if (const auto handle = handle_at(event.screen)) {
            host().set_cursor(cursor_for(*handle));
        } else if (document.shape_at(event.document, host().pick_tolerance())) {
            host().set_cursor(Qt::SizeAllCursor);
        } else if (host().guide_at(event.screen)) {
            host().set_cursor(Qt::SplitHCursor);
        } else {
            host().set_cursor(Qt::ArrowCursor);
        }
        return;
    }
    case Drag::Move:
    case Drag::Scale:
    case Drag::Rotate:
        preview(drag_transform(event));
        return;
    case Drag::Guide: {
        domain::Document preview = host().controller().document();
        if (guide_ >= preview.guides().size()) {
            return;
        }
        const domain::Guide guide = preview.guides()[guide_];
        const double position = guide.orientation == domain::Orientation::Horizontal
                                    ? event.document.y
                                    : event.document.x;
        if (preview.move_guide(guide_, position)) {
            host().show_preview(std::move(preview));
        }
        return;
    }
    case Drag::Area:
        host().refresh();
        return;
    }
}

void SelectTool::release(const PointerEvent& event) {
    auto& controller = host().controller();
    const domain::Transform transform = drag_transform(event);
    const Drag finished = drag_;
    drag_ = Drag::None;
    host().clear_preview();
    const bool clicked = QLineF{start_screen_, event.screen}.length() < overlay::CLICK_SLOP_PX;
    switch (finished) {
    case Drag::None:
        return;
    case Drag::Move:
        if (!clicked) {
            controller.apply(
                controller.editor().transform_selection(transform, application::EditAction::Move));
        }
        return;
    case Drag::Scale:
    case Drag::Rotate:
        if (!clicked) {
            controller.apply(controller.editor().transform_selection(
                transform, application::EditAction::Transform));
        }
        return;
    case Drag::Guide: {
        if (!host().inside(event.screen)) {
            controller.apply(controller.editor().remove_guide(guide_));
            return;
        }
        const auto guides = controller.document().guides();
        if (guide_ >= guides.size()) {
            return;
        }
        const domain::Guide guide = guides[guide_];
        const double position = guide.orientation == domain::Orientation::Horizontal
                                    ? event.document.y
                                    : event.document.x;
        controller.apply(controller.editor().move_guide(guide_, position));
        return;
    }
    case Drag::Area:
        if (!clicked) {
            finish_area(event);
        }
        host().refresh();
        return;
    }
}

void SelectTool::double_click(const PointerEvent& event) {
    auto& controller = host().controller();
    const auto hit = controller.document().shape_at(event.document, host().pick_tolerance());
    const auto found = hit ? controller.document().find(*hit) : std::nullopt;
    if (!hit || !found) {
        return;
    }
    const domain::Shape& shape = found->get();
    switch (domain::kind_of(shape.geometry)) {
    case domain::ShapeKind::Text: {
        const auto& text = std::get<domain::TextGeometry>(shape.geometry);
        const auto entry = host().ask_text({QString::fromStdString(text.content), text.font});
        if (entry) {
            controller.apply(
                controller.editor().set_text(*hit, entry->content.toStdString(), entry->font));
        }
        return;
    }
    case domain::ShapeKind::Path:
        controller.editor().select({*hit});
        host().activate_tool(ToolKind::Node);
        return;
    case domain::ShapeKind::Rectangle:
    case domain::ShapeKind::Ellipse:
    case domain::ShapeKind::Polygon:
    case domain::ShapeKind::Group:
        return;
    }
}

bool SelectTool::key(const QKeyEvent& event) {
    const double step =
        event.modifiers().testFlag(Qt::ShiftModifier) ? NUDGE_MM * LARGE_NUDGE_FACTOR : NUDGE_MM;
    switch (event.key()) {
    case Qt::Key_Left:
        nudge({-step, 0.0});
        return true;
    case Qt::Key_Right:
        nudge({step, 0.0});
        return true;
    case Qt::Key_Up:
        nudge({0.0, -step});
        return true;
    case Qt::Key_Down:
        nudge({0.0, step});
        return true;
    case Qt::Key_Escape:
        cancel();
        host().controller().editor().clear_selection();
        host().controller().touch();
        return true;
    default:
        return false;
    }
}

void SelectTool::paint(QPainter& painter) const {
    if (drag_ == Drag::Area) {
        const QRectF area = QRectF{start_screen_, current_screen_}.normalized();
        QColor tint = theme::qt(domain::brand::ELECTRIC_BLUE);
        constexpr int AREA_TINT_ALPHA = 28;
        tint.setAlpha(AREA_TINT_ALPHA);
        painter.setPen(
            current_screen_.x() >= start_screen_.x() ? overlay::accent_pen()
                                                     : overlay::dashed_pen());
        painter.setBrush(tint);
        painter.drawRect(area);
        return;
    }
    const std::optional<domain::Rect> bounds = host().controller().editor().selection_bounds();
    if (!bounds) {
        return;
    }
    const domain::Rect shown =
        drag_ == Drag::None || !start_bounds_
            ? *bounds
            : domain::transformed_bounds(*start_bounds_, drag_transform(last_event_));
    const ViewTransform& view = host().view();
    painter.setPen(overlay::dashed_pen());
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(overlay::on_screen(view, shown));
    const QColor fill = theme::qt(domain::brand::WHITE);
    for (const Handle handle : SCALE_HANDLES) {
        overlay::square(painter, screen_handle(view, shown, handle), overlay::HANDLE_SIZE_PX, fill);
    }
    const QPointF top = screen_handle(view, shown, Handle::Top);
    const QPointF rotate = screen_handle(view, shown, Handle::Rotate);
    painter.setPen(overlay::accent_pen());
    painter.drawLine(top, rotate);
    overlay::diamond(
        painter, rotate, overlay::HANDLE_SIZE_PX, theme::qt(domain::brand::ELECTRIC_BLUE));
}

void SelectTool::cancel() {
    drag_ = Drag::None;
    host().clear_preview();
}

QString SelectTool::hint() const {
    return QCoreApplication::translate(
        "Tools",
        "Pick: click to select, Shift adds. Drag to move, handles scale (Shift: free) and rotate "
        "(Shift: 15°). Drag on empty space selects an area: to the right encloses, to the left "
        "touches.");
}

Qt::CursorShape SelectTool::cursor() const {
    return Qt::ArrowCursor;
}

std::optional<SelectTool::Handle> SelectTool::handle_at(QPointF screen) const {
    const std::optional<domain::Rect> bounds = host().controller().editor().selection_bounds();
    if (!bounds) {
        return std::nullopt;
    }
    if (overlay::near(screen_handle(host().view(), *bounds, Handle::Rotate), screen)) {
        return Handle::Rotate;
    }
    for (const Handle handle : SCALE_HANDLES) {
        if (overlay::near(screen_handle(host().view(), *bounds, handle), screen)) {
            return handle;
        }
    }
    return std::nullopt;
}

domain::Transform SelectTool::drag_transform(const PointerEvent& event) const {
    switch (drag_) {
    case Drag::Move: {
        domain::Vector offset = event.document - start_;
        if (event.modifiers.testFlag(Qt::ShiftModifier)) {
            if (std::abs(offset.dx) > std::abs(offset.dy)) {
                offset.dy = 0.0;
            } else {
                offset.dx = 0.0;
            }
        }
        if (start_bounds_) {
            const auto ids = selected_ids(host().controller());
            offset = host().snapped_offset(*start_bounds_, offset, ids);
        }
        return domain::Transform::translation(offset);
    }
    case Drag::Scale:
        return scale_transform(event);
    case Drag::Rotate:
        return rotate_transform(event);
    case Drag::None:
    case Drag::Area:
    case Drag::Guide:
        return {};
    }
    return {};
}

domain::Transform SelectTool::scale_transform(const PointerEvent& event) const {
    if (!start_bounds_) {
        return {};
    }
    const HandlePlace place = place_of(handle_);
    const domain::Point anchor = point_at(*start_bounds_, {1.0 - place.x, 1.0 - place.y});
    const domain::Point grabbed = point_at(*start_bounds_, place);
    const auto ids = selected_ids(host().controller());
    const domain::Point target = host().snapped(event.document, ids);
    const double width = grabbed.x - anchor.x;
    const double height = grabbed.y - anchor.y;
    double scale_x = moves_x(handle_) && std::abs(width) > domain::LENGTH_EPSILON
                         ? (target.x - anchor.x) / width
                         : 1.0;
    double scale_y = moves_y(handle_) && std::abs(height) > domain::LENGTH_EPSILON
                         ? (target.y - anchor.y) / height
                         : 1.0;
    if (is_corner(handle_) && !event.modifiers.testFlag(Qt::ShiftModifier)) {
        const double uniform = std::max(std::abs(scale_x), std::abs(scale_y));
        scale_x = std::copysign(uniform, scale_x);
        scale_y = std::copysign(uniform, scale_y);
    }
    return domain::Transform::scaling({guarded(scale_x), guarded(scale_y)}, anchor);
}

domain::Transform SelectTool::rotate_transform(const PointerEvent& event) const {
    if (!start_bounds_) {
        return {};
    }
    const domain::Point center = start_bounds_->center();
    double angle = angle_of(event.document - center) - angle_of(start_ - center);
    if (event.modifiers.testFlag(Qt::ShiftModifier)) {
        angle = overlay::constrained_angle(angle);
    }
    return domain::Transform::rotation({angle}, center);
}

void SelectTool::preview(const domain::Transform& transform) {
    domain::Document preview = host().controller().document();
    for (const domain::ShapeId id : host().controller().editor().selection().ids()) {
        const auto moved = preview.update(id, [&transform](domain::Shape& shape) {
            shape = domain::transformed(std::move(shape), transform);
        });
        if (!moved) {
            return;
        }
    }
    host().show_preview(std::move(preview));
}

void SelectTool::finish_area(const PointerEvent& event) {
    auto& editor = host().controller().editor();
    const domain::Rect area = domain::Rect::spanning(start_, event.document);
    const auto mode = event.screen.x() >= start_screen_.x() ? domain::AreaSelection::Enclosed
                                                            : domain::AreaSelection::Touching;
    std::vector<domain::ShapeId> found = editor.document().shapes_in(area, mode);
    if (additive_) {
        const auto current = editor.selection().ids();
        found.insert(found.begin(), current.begin(), current.end());
    }
    editor.select(std::move(found));
    host().controller().touch();
}

void SelectTool::nudge(domain::Vector offset) {
    auto& controller = host().controller();
    if (controller.editor().selection().empty()) {
        return;
    }
    controller.apply(controller.editor().transform_selection(
        domain::Transform::translation(offset), application::EditAction::Move));
}

} // namespace borba::draw::ui
