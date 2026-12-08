#include <QCoreApplication>
#include <QLineF>
#include <array>
#include <cmath>

#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/tools/tools.hpp"

#include "tools/overlay.hpp"

namespace borba::draw::ui {

namespace {

/// A drag shorter than this, in pixels, draws nothing.
constexpr double MIN_DRAW_PX = 3.0;
/// The pencil keeps a sample every this many pixels.
constexpr double PENCIL_SAMPLE_PX = 2.0;
/// The pencil drops wiggles smaller than this, in pixels.
constexpr double PENCIL_SMOOTHING_PX = 2.5;
/// Catmull-Rom tangents become Bézier handles at a sixth of the chord.
constexpr double CATMULL_ROM_DIVISOR = 6.0;
/// Fewest points that make a closed freehand shape.
constexpr std::size_t MIN_CLOSED_POINTS = 3;
constexpr std::size_t MIN_PATH_NODES = 2;
/// A dragged Bézier handle reaches this share of the drag: the full drag, mirrored on both
/// sides of the node, bends the curve much further than the hand meant.
constexpr double PEN_HANDLE_SHARE = 0.5;

domain::Style outline_style(const domain::Style& defaults) {
    domain::Style style = defaults;
    if (!style.stroke) {
        style.stroke = domain::Stroke{};
    }
    return style;
}

domain::Style style_for(const domain::Style& defaults, domain::Closure closure) {
    switch (closure) {
    case domain::Closure::Open: {
        domain::Style open = outline_style(defaults);
        open.fill.reset();
        return open;
    }
    case domain::Closure::Closed:
        return defaults;
    }
    return defaults;
}

domain::Shape path_shape(domain::Path path, const domain::Style& style) {
    domain::Shape shape;
    shape.geometry = domain::PathGeometry{std::move(path)};
    shape.style = style;
    return shape;
}

domain::Point constrained_end(domain::Point start, domain::Point end) {
    const domain::Vector offset = end - start;
    const double angle = overlay::constrained_angle(std::atan2(offset.dy, offset.dx));
    const double reach = domain::length(offset);
    return start + domain::Vector{reach * std::cos(angle), reach * std::sin(angle)};
}

/// Ramer–Douglas–Peucker, iterative so that long strokes cannot exhaust the stack.
std::vector<domain::Point> simplified(const std::vector<domain::Point>& points, double tolerance) {
    if (points.size() <= 2) {
        return points;
    }
    std::vector<bool> keep(points.size(), false);
    keep.front() = true;
    keep.back() = true;
    std::vector<std::pair<std::size_t, std::size_t>> ranges{{0, points.size() - 1}};
    while (!ranges.empty()) {
        const auto [first, last] = ranges.back();
        ranges.pop_back();
        double farthest = 0.0;
        std::size_t split = first;
        for (std::size_t index = first + 1; index < last; ++index) {
            const double gap =
                domain::distance_to_segment(points[index], points[first], points[last]);
            if (gap > farthest) {
                farthest = gap;
                split = index;
            }
        }
        if (farthest > tolerance) {
            keep[split] = true;
            ranges.emplace_back(first, split);
            ranges.emplace_back(split, last);
        }
    }
    std::vector<domain::Point> result;
    for (std::size_t index = 0; index < points.size(); ++index) {
        if (keep[index]) {
            result.push_back(points[index]);
        }
    }
    return result;
}

/// Smooth curve through every point (Catmull-Rom spline as cubic Bézier segments).
domain::Path smooth_path(const std::vector<domain::Point>& points, domain::Closure closure) {
    const std::size_t count = points.size();
    const auto at = [&](std::ptrdiff_t index) {
        if (closure == domain::Closure::Closed) {
            const auto wrapped = ((index % static_cast<std::ptrdiff_t>(count)) +
                                  static_cast<std::ptrdiff_t>(count)) %
                                 static_cast<std::ptrdiff_t>(count);
            return points[static_cast<std::size_t>(wrapped)];
        }
        return points[static_cast<std::size_t>(
            std::clamp<std::ptrdiff_t>(index, 0, static_cast<std::ptrdiff_t>(count) - 1))];
    };
    domain::SubPath subpath{points.front(), {}, closure};
    const std::size_t segments = closure == domain::Closure::Closed ? count : count - 1;
    for (std::size_t index = 0; index < segments; ++index) {
        const auto signed_index = static_cast<std::ptrdiff_t>(index);
        const domain::Point before = at(signed_index - 1);
        const domain::Point from = at(signed_index);
        const domain::Point to = at(signed_index + 1);
        const domain::Point after = at(signed_index + 2);
        const domain::Point control1 = from + ((to - before) * (1.0 / CATMULL_ROM_DIVISOR));
        const domain::Point control2 = to - ((after - from) * (1.0 / CATMULL_ROM_DIVISOR));
        subpath.segments.emplace_back(domain::CubicSegment{control1, control2, to});
    }
    return domain::Path{{subpath}};
}

std::vector<domain::ShapeId> no_ids() {
    return {};
}

} // namespace

// ------------------------------------------------------------------ BoxShapeTool

BoxShapeTool::BoxShapeTool(ToolHost& host, domain::ShapeKind kind)
    : Tool(host)
    , kind_(kind) {}

void BoxShapeTool::press(const PointerEvent& event) {
    if (event.button != Qt::LeftButton) {
        return;
    }
    start_ = host().snapped(event.document, no_ids());
    current_ = *start_;
    modifiers_ = event.modifiers;
}

void BoxShapeTool::move(const PointerEvent& event) {
    if (!start_) {
        return;
    }
    current_ = host().snapped(event.document, no_ids());
    modifiers_ = event.modifiers;
    host().refresh();
}

void BoxShapeTool::release(const PointerEvent& event) {
    if (!start_) {
        return;
    }
    current_ = host().snapped(event.document, no_ids());
    modifiers_ = event.modifiers;
    if (std::optional<domain::Shape> shape = draft()) {
        auto& controller = host().controller();
        controller.apply(controller.editor().add(std::move(*shape)));
    }
    start_.reset();
    host().refresh();
}

void BoxShapeTool::paint(QPainter& painter) const {
    if (const std::optional<domain::Shape> shape = draft()) {
        overlay::draft(painter, host().view(), *shape);
        painter.setPen(overlay::dashed_pen());
        painter.setBrush(Qt::NoBrush);
        if (const std::optional<domain::Rect> box = domain::bounds(*shape)) {
            painter.drawRect(overlay::on_screen(host().view(), *box));
        }
    }
}

void BoxShapeTool::cancel() {
    start_.reset();
}

QString BoxShapeTool::hint() const {
    return QCoreApplication::translate(
        "Tools", "Drag to draw. Ctrl keeps equal sides, Shift draws from the centre.");
}

std::optional<domain::Shape> BoxShapeTool::draft() const {
    if (!start_) {
        return std::nullopt;
    }
    domain::Vector extent = current_ - *start_;
    if (modifiers_.testFlag(Qt::ControlModifier)) {
        const double side = std::max(std::abs(extent.dx), std::abs(extent.dy));
        extent = {std::copysign(side, extent.dx), std::copysign(side, extent.dy)};
    }
    const domain::Point corner =
        modifiers_.testFlag(Qt::ShiftModifier) ? *start_ - extent : *start_;
    const domain::Rect box = domain::Rect::spanning(corner, *start_ + extent);
    const double minimum = host().view().to_document_length(MIN_DRAW_PX);
    if (box.width() < minimum || box.height() < minimum) {
        return std::nullopt;
    }
    const DrawingDefaults& defaults = host().controller().defaults();
    const auto with_geometry = [&defaults](domain::Geometry geometry) {
        return domain::Shape{{}, {}, std::move(geometry), {}, defaults.style, {}, {}};
    };
    switch (kind_) {
    case domain::ShapeKind::Rectangle:
        return with_geometry(domain::RectangleGeometry{box, 0.0});
    case domain::ShapeKind::Ellipse:
        return with_geometry(domain::EllipseGeometry{box});
    case domain::ShapeKind::Polygon:
        return with_geometry(domain::PolygonGeometry{box, defaults.sides});
    case domain::ShapeKind::Path:
    case domain::ShapeKind::Text:
    case domain::ShapeKind::Group:
    case domain::ShapeKind::Image:
    case domain::ShapeKind::Dimension:
        return std::nullopt;
    }
    return std::nullopt;
}

// ------------------------------------------------------------------ LineTool

void LineTool::press(const PointerEvent& event) {
    if (event.button == Qt::LeftButton) {
        start_ = host().snapped(event.document, no_ids());
        current_ = *start_;
    }
}

void LineTool::move(const PointerEvent& event) {
    if (!start_) {
        return;
    }
    const domain::Point end = host().snapped(event.document, no_ids());
    current_ = event.modifiers.testFlag(Qt::ShiftModifier) ? constrained_end(*start_, end) : end;
    host().refresh();
}

void LineTool::release(const PointerEvent& event) {
    move(event);
    if (std::optional<domain::Shape> shape = draft()) {
        auto& controller = host().controller();
        controller.apply(controller.editor().add(std::move(*shape)));
    }
    start_.reset();
    host().refresh();
}

void LineTool::paint(QPainter& painter) const {
    if (const std::optional<domain::Shape> shape = draft()) {
        overlay::draft(painter, host().view(), *shape);
    }
}

void LineTool::cancel() {
    start_.reset();
}

QString LineTool::hint() const {
    return QCoreApplication::translate(
        "Tools", "2-point line: drag from start to end. Shift keeps 15° steps.");
}

std::optional<domain::Shape> LineTool::draft() const {
    if (!start_ ||
        QLineF{host().view().to_screen(*start_), host().view().to_screen(current_)}.length() <
            MIN_DRAW_PX) {
        return std::nullopt;
    }
    const domain::Path line{
        {domain::SubPath{*start_, {domain::LineSegment{current_}}, domain::Closure::Open}}};
    return path_shape(line, style_for(host().controller().defaults().style, domain::Closure::Open));
}

// ------------------------------------------------------------------ PenTool

void PenTool::press(const PointerEvent& event) {
    if (event.button == Qt::RightButton) {
        finish(domain::Closure::Open);
        return;
    }
    if (event.button != Qt::LeftButton) {
        return;
    }
    if (nodes_.size() >= MIN_PATH_NODES && !continuation_ &&
        overlay::near(host().view().to_screen(nodes_.front().anchor), event.screen)) {
        finish(domain::Closure::Closed);
        return;
    }
    domain::Point anchor = anchor_for(event);
    if (nodes_.empty()) {
        if (const auto open_end = open_end_at(event.screen)) {
            continuation_ = open_end->first;
            anchor = open_end->second;
        }
    }
    nodes_.push_back({anchor, anchor, anchor});
    dragging_ = true;
    hover_ = anchor;
    host().refresh();
}

void PenTool::move(const PointerEvent& event) {
    hover_ = anchor_for(event);
    if (dragging_ && !nodes_.empty() && event.buttons.testFlag(Qt::LeftButton)) {
        Node& node = nodes_.back();
        const bool dragged = QLineF{host().view().to_screen(node.anchor), event.screen}.length() >=
                             overlay::CLICK_SLOP_PX;
        const domain::Point pulled = event.modifiers.testFlag(Qt::ShiftModifier)
                                         ? overlay::constrained(node.anchor, event.document)
                                         : event.document;
        node.out =
            dragged ? node.anchor + ((pulled - node.anchor) * PEN_HANDLE_SHARE) : node.anchor;
        // Alt breaks the node: the handle toward the previous node stays where it was.
        if (!event.modifiers.testFlag(Qt::AltModifier)) {
            node.in = node.anchor - (node.out - node.anchor);
        }
    }
    host().refresh();
}

void PenTool::release(const PointerEvent& /*event*/) {
    dragging_ = false;
}

void PenTool::double_click(const PointerEvent& /*event*/) {
    finish(domain::Closure::Open);
}

bool PenTool::key(const QKeyEvent& event) {
    switch (event.key()) {
    case Qt::Key_Return:
    case Qt::Key_Enter:
        finish(domain::Closure::Open);
        return true;
    case Qt::Key_Escape:
        cancel();
        host().refresh();
        return true;
    case Qt::Key_Backspace:
        if (!nodes_.empty()) {
            nodes_.pop_back();
            if (nodes_.empty()) {
                continuation_.reset();
            }
            host().refresh();
        }
        return true;
    default:
        return false;
    }
}

void PenTool::paint(QPainter& painter) const {
    if (nodes_.empty()) {
        return;
    }
    const ViewTransform& view = host().view();
    // While the pointer roams, the next stretch shows as it will be drawn, curve included.
    std::vector<Node> shown = nodes_;
    if (!dragging_) {
        shown.push_back({hover_, hover_, hover_});
    }
    if (shown.size() >= MIN_PATH_NODES) {
        overlay::draft(
            painter,
            view,
            path_shape(
                path(shown, domain::Closure::Open),
                style_for(host().controller().defaults().style, domain::Closure::Open)));
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    for (const Node& node : nodes_) {
        const QPointF anchor = view.to_screen(node.anchor);
        for (const domain::Point handle : {node.in, node.out}) {
            if (handle == node.anchor) {
                continue;
            }
            const QPointF tip = view.to_screen(handle);
            painter.setPen(overlay::accent_pen());
            painter.drawLine(anchor, tip);
            overlay::diamond(
                painter, tip, overlay::CONTROL_SIZE_PX, theme::qt(domain::brand::MIDNIGHT));
        }
        overlay::square(painter, anchor, overlay::NODE_SIZE_PX, theme::qt(domain::brand::WHITE));
    }
    painter.restore();
}

void PenTool::cancel() {
    nodes_.clear();
    continuation_.reset();
    dragging_ = false;
}

QString PenTool::hint() const {
    return QCoreApplication::translate(
        "Tools",
        "Bézier: click for corners, drag for smooth nodes; Alt while dragging breaks the node, "
        "Shift keeps 15° steps. Start on the end of an open line to draw it on. Click the first "
        "node to close; Enter, double click or right click to finish; Backspace removes the last "
        "node; Esc cancels.");
}

domain::Point PenTool::anchor_for(const PointerEvent& event) const {
    const domain::Point snapped = host().snapped(event.document, no_ids());
    if (event.modifiers.testFlag(Qt::ShiftModifier) && !nodes_.empty() && !dragging_) {
        return overlay::constrained(nodes_.back().anchor, snapped);
    }
    return snapped;
}

std::optional<std::pair<PenTool::Continuation, domain::Point>>
PenTool::open_end_at(QPointF screen) const {
    const auto& editor = host().controller().editor();
    const domain::Point at = host().view().to_document(screen);
    const auto hit = editor.index().shape_at(at, host().pick_tolerance());
    const auto found = hit ? editor.document().find(*hit) : std::nullopt;
    if (!found) {
        return std::nullopt;
    }
    const domain::Shape& shape = found->get();
    const auto* geometry = std::get_if<domain::PathGeometry>(&shape.geometry);
    const std::optional<domain::Transform> to_local = shape.transform.inverted();
    if (geometry == nullptr || !to_local) {
        return std::nullopt;
    }
    const auto& subpaths = geometry->path.subpaths;
    for (std::size_t index = 0; index < subpaths.size(); ++index) {
        const domain::SubPath& line = subpaths[index];
        if (line.closure != domain::Closure::Open || line.segments.empty()) {
            continue;
        }
        const std::array ends{
            std::pair{domain::PathEnd::Start, line.start},
            std::pair{domain::PathEnd::Finish, domain::end_of(line.segments.back())}};
        for (const auto& [end, local_point] : ends) {
            const domain::Point on_page = shape.transform.apply(local_point);
            if (overlay::near(host().view().to_screen(on_page), screen)) {
                return std::pair{Continuation{shape.id, index, end, *to_local}, on_page};
            }
        }
    }
    return std::nullopt;
}

domain::Path PenTool::path(const std::vector<Node>& nodes, domain::Closure closure) {
    const auto segment = [](const Node& from, const Node& to) -> domain::Segment {
        if (from.out == from.anchor && to.in == to.anchor) {
            return domain::LineSegment{to.anchor};
        }
        return domain::CubicSegment{from.out, to.in, to.anchor};
    };
    domain::SubPath subpath{nodes.front().anchor, {}, closure};
    for (std::size_t index = 1; index < nodes.size(); ++index) {
        subpath.segments.push_back(segment(nodes[index - 1], nodes[index]));
    }
    if (closure == domain::Closure::Closed) {
        subpath.segments.push_back(segment(nodes.back(), nodes.front()));
    }
    return domain::Path{{subpath}};
}

void PenTool::finish(domain::Closure closure) {
    if (nodes_.size() >= MIN_PATH_NODES) {
        auto& controller = host().controller();
        if (continuation_) {
            draw_on(controller, *continuation_);
        } else {
            controller.apply(controller.editor().add(path_shape(
                path(nodes_, closure), style_for(controller.defaults().style, closure))));
        }
    }
    cancel();
    host().refresh();
}

void PenTool::draw_on(DocumentController& controller, const Continuation& continuation) const {
    const auto found = controller.editor().document().find(continuation.shape);
    const auto* geometry =
        found ? std::get_if<domain::PathGeometry>(&found->get().geometry) : nullptr;
    if (geometry == nullptr) {
        return;
    }
    const domain::Path drawn =
        domain::transformed(path(nodes_, domain::Closure::Open), continuation.to_local);
    const std::optional<domain::Path> joined = domain::continued(
        geometry->path, continuation.subpath, continuation.end, drawn.subpaths.front());
    if (joined) {
        controller.apply(controller.editor().set_path(continuation.shape, *joined));
    }
}

// ------------------------------------------------------------------ PencilTool

void PencilTool::press(const PointerEvent& event) {
    if (event.button == Qt::LeftButton) {
        points_ = {event.document};
    }
}

void PencilTool::move(const PointerEvent& event) {
    if (points_.empty() || !event.buttons.testFlag(Qt::LeftButton)) {
        return;
    }
    if (domain::distance(points_.back(), event.document) >=
        host().view().to_document_length(PENCIL_SAMPLE_PX)) {
        points_.push_back(event.document);
        host().refresh();
    }
}

void PencilTool::release(const PointerEvent& event) {
    if (points_.empty()) {
        return;
    }
    points_.push_back(event.document);
    std::vector<domain::Point> kept =
        simplified(points_, host().view().to_document_length(PENCIL_SMOOTHING_PX));
    const bool closes =
        kept.size() >= MIN_CLOSED_POINTS &&
        overlay::near(host().view().to_screen(kept.front()), host().view().to_screen(kept.back()));
    if (closes) {
        kept.pop_back();
    }
    const auto closure = closes ? domain::Closure::Closed : domain::Closure::Open;
    if (kept.size() >= MIN_PATH_NODES) {
        auto& controller = host().controller();
        controller.apply(controller.editor().add(path_shape(
            smooth_path(kept, closure), style_for(controller.defaults().style, closure))));
    }
    points_.clear();
    host().refresh();
}

void PencilTool::paint(QPainter& painter) const {
    if (points_.size() < MIN_PATH_NODES) {
        return;
    }
    QPolygonF stroke;
    for (const domain::Point point : points_) {
        stroke << host().view().to_screen(point);
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(overlay::accent_pen());
    painter.drawPolyline(stroke);
    painter.restore();
}

void PencilTool::cancel() {
    points_.clear();
}

QString PencilTool::hint() const {
    return QCoreApplication::translate(
        "Tools", "Freehand: drag to draw; ending where you started closes the shape.");
}

// ------------------------------------------------------------------ TextTool

void TextTool::press(const PointerEvent& event) {
    if (event.button != Qt::LeftButton) {
        return;
    }
    const auto& document = host().controller().document();
    const auto hit =
        host().controller().editor().index().shape_at(event.document, host().pick_tolerance());
    const auto found = hit ? document.find(*hit) : std::nullopt;
    if (hit && found && domain::kind_of(found->get().geometry) == domain::ShapeKind::Text) {
        host().edit_text(hit, event.document);
        return;
    }
    host().edit_text(std::nullopt, host().snapped(event.document, no_ids()));
}

QString TextTool::hint() const {
    return QCoreApplication::translate(
        "Tools", "Text: click to type a new text, click a text to edit it.");
}

Qt::CursorShape TextTool::cursor() const {
    return Qt::IBeamCursor;
}

} // namespace borba::draw::ui
