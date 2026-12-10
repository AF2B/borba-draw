#include <QCoreApplication>
#include <QList>
#include <QPainter>
#include <QPixmap>
#include <algorithm>
#include <utility>

#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/tools/tools.hpp"

#include "tools/overlay.hpp"

namespace borba::draw::ui {

namespace {

constexpr std::array HANDLE_SIDES{domain::HandleSide::Incoming, domain::HandleSide::Outgoing};
/// Two ends this close, in the shape's own millimetres, are one point and join.
constexpr double JOIN_TOLERANCE = 1e-4;
/// The ring around the end a dragged end will join is this much wider than a node marker.
constexpr double JOIN_RING_SCALE = 1.5;
/// A sub-path closed on itself needs at least this many segments to enclose anything.
constexpr std::size_t MIN_CLOSED_SEGMENTS = 2;

/// The point in the shape's own coordinates, or nothing when the shape is squashed flat.
std::optional<domain::Point> local(const domain::Shape& shape, domain::Point point) {
    const auto inverse = shape.transform.inverted();
    if (!inverse) {
        return std::nullopt;
    }
    return inverse->apply(point);
}

/// Where the node next to `node` along its sub-path lies, in the shape's own coordinates: the
/// one before it, or the one after it for the first node.
std::optional<domain::Point> neighbour_of(const domain::Path& path, domain::NodeRef node) {
    if (node.node > 0) {
        return domain::node_position(path, {node.subpath, node.node - 1});
    }
    return domain::node_position(path, {node.subpath, node.node + 1});
}

bool contains(const std::vector<domain::NodeRef>& nodes, domain::NodeRef node) {
    return std::ranges::find(nodes, node) != nodes.end();
}

/// Whether a node is the first or the last of an open sub-path.
bool is_open_end(const domain::Path& path, domain::NodeRef node) {
    if (node.subpath >= path.subpaths.size()) {
        return false;
    }
    const domain::SubPath& subpath = path.subpaths[node.subpath];
    return subpath.closure == domain::Closure::Open && !subpath.segments.empty() &&
           (node.node == 0 || node.node == subpath.segments.size());
}

/// The open ends of a path: the first and last node of each open sub-path.
std::vector<domain::NodeRef> open_ends(const domain::Path& path) {
    std::vector<domain::NodeRef> ends;
    for (std::size_t index = 0; index < path.subpaths.size(); ++index) {
        const domain::SubPath& subpath = path.subpaths[index];
        if (subpath.closure != domain::Closure::Open || subpath.segments.empty()) {
            continue;
        }
        ends.push_back({index, 0});
        ends.push_back({index, subpath.segments.size()});
    }
    return ends;
}

} // namespace

void NodeTool::press(const PointerEvent& event) {
    if (event.button == Qt::RightButton) {
        show_node_menu();
        return;
    }
    if (event.button != Qt::LeftButton) {
        return;
    }
    const auto current = target();
    if (current) {
        const domain::Shape& shape = current->shape.get();
        const domain::Path& path = current->path.get();
        const auto on_screen = [&](domain::Point local_point) {
            return host().view().to_screen(shape.transform.apply(local_point));
        };
        for (const domain::NodeRef node : domain::nodes(path)) {
            for (const domain::HandleSide side : HANDLE_SIDES) {
                const auto handle = domain::handle_position(path, {node, side});
                if (handle && overlay::near(on_screen(*handle), event.screen)) {
                    dragged_handle_ = domain::HandleRef{node, side};
                    edited_ = path;
                    return;
                }
            }
        }
        for (const domain::NodeRef node : domain::nodes(path)) {
            const auto position = domain::node_position(path, node);
            if (position && overlay::near(on_screen(*position), event.screen)) {
                if (event.modifiers.testFlag(Qt::ShiftModifier)) {
                    if (contains(selected_, node)) {
                        std::erase(selected_, node);
                    } else {
                        selected_.push_back(node);
                    }
                } else if (!contains(selected_, node)) {
                    selected_ = {node};
                }
                dragged_node_ = node;
                edited_ = path;
                last_local_ = local(shape, event.document).value_or(*position);
                grabbed_at_ = event.document;
                host().refresh();
                return;
            }
        }
        if (auto held = segment_at(*current, event.document)) {
            selected_.clear();
            edited_ = held->before;
            held_segment_ = std::move(held);
            host().refresh();
            return;
        }
    }
    selected_.clear();
    auto& editor = host().controller().editor();
    const auto hit = editor.index().shape_at(event.document, host().pick_tolerance());
    const auto found = hit ? editor.document().find(*hit) : std::nullopt;
    if (hit && found) {
        editor.select({*hit});
        if (domain::kind_of(found->get().geometry) != domain::ShapeKind::Path) {
            host().controller().inform(
                QCoreApplication::translate(
                    "Tools", "Convert the object to curves (Ctrl+Q) to edit its nodes."));
        }
    } else {
        editor.clear_selection();
    }
    host().controller().touch();
}

void NodeTool::move(const PointerEvent& event) {
    const auto current = target();
    if (!current || !edited_ || !event.buttons.testFlag(Qt::LeftButton)) {
        return;
    }
    const auto ids = std::array{current->shape.get().id};
    domain::Point snapped = host().snapped(event.document, ids);
    if (dragged_node_ && overlay::keeps_straight(event.modifiers)) {
        snapped = overlay::constrained(straight_from(*current, *dragged_node_), snapped);
    }
    const auto point = local(current->shape.get(), snapped);
    if (!point) {
        return;
    }
    if (dragged_handle_) {
        edited_ = event.modifiers.testFlag(Qt::AltModifier)
                      ? domain::with_handle_moved(*edited_, *dragged_handle_, *point)
                      : domain::with_handle_dragged(*edited_, *dragged_handle_, *point);
    } else if (dragged_node_) {
        // A lone open end pulled near another open end sticks to it, and joins it on release.
        join_ =
            selected_.size() == 1 ? end_near(*current, *dragged_node_, event.screen) : std::nullopt;
        const auto target_point = join_ ? local(current->shape.get(), join_->at) : point;
        const domain::Point reached = target_point.value_or(*point);
        const domain::Vector offset = reached - last_local_;
        for (const domain::NodeRef node : selected_) {
            edited_ = domain::with_node_moved(*edited_, node, offset);
        }
        last_local_ = reached;
    } else if (held_segment_) {
        const auto bent = domain::with_segment_dragged(
            held_segment_->before, held_segment_->location, *point - held_segment_->grab);
        if (bent) {
            edited_ = *bent;
        }
    }
    preview_path(*edited_);
}

void NodeTool::release(const PointerEvent& /*event*/) {
    const auto current = target();
    host().clear_preview();
    if (current && edited_ && join_ && join_->other) {
        auto& controller = host().controller();
        controller.apply(controller.editor().join_path_with(
            current->shape.get().id, *edited_, *join_->other, JOIN_TOLERANCE));
        selected_.clear();
    } else if (current && edited_ && *edited_ != current->path.get()) {
        if (join_) {
            edited_ = domain::joined(*edited_, JOIN_TOLERANCE);
            selected_.clear();
        }
        auto& controller = host().controller();
        controller.apply(controller.editor().set_path(current->shape.get().id, *edited_));
    }
    join_.reset();
    dragged_node_.reset();
    dragged_handle_.reset();
    held_segment_.reset();
    edited_.reset();
}

bool NodeTool::key(const QKeyEvent& event) {
    if (event.key() != Qt::Key_Delete && event.key() != Qt::Key_Backspace) {
        return false;
    }
    const auto current = target();
    if (!current || selected_.empty()) {
        return false;
    }
    std::vector<domain::NodeRef> doomed = selected_;
    std::ranges::sort(doomed, [](domain::NodeRef left, domain::NodeRef right) {
        return std::pair{left.subpath, left.node} > std::pair{right.subpath, right.node};
    });
    domain::Path path = current->path.get();
    for (const domain::NodeRef node : doomed) {
        auto without = domain::without_node(path, node);
        if (!without) {
            host().controller().inform(
                QCoreApplication::translate("Tools", "A path needs at least two nodes."));
            return true;
        }
        path = std::move(*without);
    }
    selected_.clear();
    auto& controller = host().controller();
    controller.apply(controller.editor().set_path(current->shape.get().id, path));
    return true;
}

void NodeTool::paint(QPainter& painter) const {
    const auto current = target();
    if (!current) {
        return;
    }
    const domain::Shape& shape = current->shape.get();
    const domain::Path& path = edited_ ? *edited_ : current->path.get();
    const QTransform to_screen = infra::to_qt(shape.transform) * host().view().qt();
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(overlay::accent_pen());
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(to_screen.map(infra::to_qt(path)));

    // A traced outline has tens of thousands of nodes: the handle arms are drawn in one call,
    // every marker is a stamp of a picture drawn once, and those off the canvas are left out.
    const QRectF shown = QRectF{painter.window()}.adjusted(
        -overlay::NODE_SIZE_PX,
        -overlay::NODE_SIZE_PX,
        overlay::NODE_SIZE_PX,
        overlay::NODE_SIZE_PX);
    std::vector<domain::NodeRef> chosen = selected_;
    const auto place = [](domain::NodeRef node) {
        return std::pair{node.subpath, node.node};
    };
    std::ranges::sort(chosen, {}, place);
    const auto is_chosen = [&chosen, &place](domain::NodeRef node) {
        return std::ranges::binary_search(chosen, place(node), {}, place);
    };
    const qreal ratio = painter.device()->devicePixelRatioF();
    const QPixmap handle_mark =
        overlay::diamond_stamp(overlay::CONTROL_SIZE_PX, theme::qt(domain::brand::MIDNIGHT), ratio);
    const QPixmap plain_mark =
        overlay::square_stamp(overlay::NODE_SIZE_PX, theme::qt(domain::brand::WHITE), ratio);
    const QPixmap chosen_mark = overlay::square_stamp(
        overlay::NODE_SIZE_PX, theme::qt(domain::brand::ELECTRIC_BLUE), ratio);
    const QPointF handle_corner = overlay::stamp_offset(handle_mark);
    const QPointF node_corner = overlay::stamp_offset(plain_mark);
    QList<QLineF> arms;
    QList<QPointF> tips;
    for (const domain::NodeRef node : domain::nodes(path)) {
        const auto anchor = domain::node_position(path, node);
        if (!anchor) {
            continue;
        }
        const QPointF at = to_screen.map(infra::to_qt(*anchor));
        for (const domain::HandleSide side : HANDLE_SIDES) {
            const auto handle = domain::handle_position(path, {node, side});
            if (!handle) {
                continue;
            }
            const QPointF tip = to_screen.map(infra::to_qt(*handle));
            if (shown.contains(at) || shown.contains(tip)) {
                arms.append(QLineF{at, tip});
                tips.append(tip);
            }
        }
    }
    painter.setPen(overlay::accent_pen());
    painter.drawLines(arms);
    for (const QPointF tip : tips) {
        painter.drawPixmap(tip - handle_corner, handle_mark);
    }
    for (const domain::NodeRef node : domain::nodes(path)) {
        const auto anchor = domain::node_position(path, node);
        if (!anchor) {
            continue;
        }
        const QPointF at = to_screen.map(infra::to_qt(*anchor));
        if (shown.contains(at)) {
            painter.drawPixmap(at - node_corner, is_chosen(node) ? chosen_mark : plain_mark);
        }
    }
    if (join_) {
        const double ring = overlay::NODE_SIZE_PX * JOIN_RING_SCALE;
        painter.setPen(overlay::accent_pen());
        painter.setBrush(Qt::NoBrush);
        painter.drawEllipse(host().view().to_screen(join_->at), ring, ring);
    }
    painter.restore();
}

void NodeTool::cancel() {
    host().clear_preview();
    join_.reset();
    dragged_node_.reset();
    dragged_handle_.reset();
    held_segment_.reset();
    edited_.reset();
    selected_.clear();
}

QString NodeTool::hint() const {
    return QCoreApplication::translate(
        "Tools",
        "Shape: drag nodes and handles (Alt breaks a smooth node), drag a segment to bend it, "
        "drag an end onto another end to join them, Ctrl keeps a dragged node in line with its "
        "neighbour, Shift adds nodes to the selection, double click adds a node, right click "
        "converts nodes and segments, Delete removes nodes.");
}

domain::Point NodeTool::straight_from(const Target& current, domain::NodeRef dragged) const {
    if (selected_.size() == 1) {
        if (const auto neighbour = neighbour_of(current.path.get(), dragged)) {
            return current.shape.get().transform.apply(*neighbour);
        }
    }
    return grabbed_at_;
}

std::optional<NodeTool::JoinTarget>
NodeTool::end_near(const Target& current, domain::NodeRef dragged, QPointF screen) const {
    const domain::Shape& shape = current.shape.get();
    const domain::Path& path = current.path.get();
    if (!is_open_end(path, dragged)) {
        return std::nullopt;
    }
    const auto reached = [&](const domain::Shape& owner,
                             const domain::Path& outline,
                             domain::NodeRef end) -> std::optional<domain::Point> {
        const auto position = domain::node_position(outline, end);
        if (!position) {
            return std::nullopt;
        }
        const domain::Point page = owner.transform.apply(*position);
        return overlay::near(host().view().to_screen(page), screen) ? std::optional{page}
                                                                    : std::nullopt;
    };
    for (const domain::NodeRef end : open_ends(path)) {
        const bool same_line = end.subpath == dragged.subpath;
        const bool too_short = path.subpaths[end.subpath].segments.size() < MIN_CLOSED_SEGMENTS;
        if (end == dragged || (same_line && too_short)) {
            continue;
        }
        if (const auto page = reached(shape, path, end)) {
            return JoinTarget{std::nullopt, *page};
        }
    }
    const auto& editor = host().controller().editor();
    const double reach = host().pick_tolerance();
    const domain::Point pointer = host().view().to_document(screen);
    const domain::Rect around{
        {pointer.x - reach, pointer.y - reach}, {pointer.x + reach, pointer.y + reach}};
    for (const domain::ShapeId id :
         editor.index().shapes_in(around, domain::AreaSelection::Touching)) {
        const auto found = editor.document().find(id);
        if (id == shape.id || !found) {
            continue;
        }
        const domain::Shape& other = found->get();
        const auto* geometry = std::get_if<domain::PathGeometry>(&other.geometry);
        if (geometry == nullptr) {
            continue;
        }
        for (const domain::NodeRef end : open_ends(geometry->path)) {
            if (const auto page = reached(other, geometry->path, end)) {
                return JoinTarget{id, *page};
            }
        }
    }
    return std::nullopt;
}

std::optional<NodeTool::HeldSegment>
NodeTool::segment_at(const Target& current, domain::Point document) const {
    const domain::Shape& shape = current.shape.get();
    const domain::Path& path = current.path.get();
    const auto point = local(shape, document);
    const auto location = point ? domain::nearest_location(path, *point) : std::nullopt;
    const double reach =
        host().pick_tolerance() / std::max(shape.transform.mean_scale(), domain::LENGTH_EPSILON);
    if (!location || location->distance > reach) {
        return std::nullopt;
    }
    return HeldSegment{*location, *point, path};
}

void NodeTool::double_click(const PointerEvent& event) {
    const auto current = target();
    if (!current) {
        return;
    }
    const domain::Shape& shape = current->shape.get();
    const auto point = local(shape, event.document);
    const auto location =
        point ? domain::nearest_location(current->path.get(), *point) : std::nullopt;
    const double reach =
        host().pick_tolerance() / std::max(shape.transform.mean_scale(), domain::LENGTH_EPSILON);
    if (!location || location->distance > reach) {
        return;
    }
    const auto inserted = domain::with_node_inserted(current->path.get(), *location);
    if (inserted) {
        selected_ = {{location->subpath, location->segment + 1}};
        auto& controller = host().controller();
        controller.apply(controller.editor().set_path(shape.id, *inserted));
    }
}

void NodeTool::show_node_menu() {
    if (!target() || selected_.empty()) {
        host().controller().inform(
            QCoreApplication::translate(
                "Tools", "Select nodes first; double click a curve to add one."));
        return;
    }
    const auto shape = [](domain::SegmentShape kind) {
        return [kind](domain::Path path, domain::NodeRef node) -> std::optional<domain::Path> {
            const auto changed = domain::with_segment_shape(std::move(path), node, kind);
            return changed ? std::optional{*changed} : std::nullopt;
        };
    };
    const auto kind = [](domain::NodeKind node_kind) {
        return [node_kind](domain::Path path, domain::NodeRef node) -> std::optional<domain::Path> {
            return domain::with_node_kind(std::move(path), node, node_kind);
        };
    };
    host().popup({
        {QCoreApplication::translate("Tools", "To Line"),
         [this, shape] { apply_to_selected(shape(domain::SegmentShape::Line)); }},
        {QCoreApplication::translate("Tools", "To Curve"),
         [this, shape] { apply_to_selected(shape(domain::SegmentShape::Curve)); }},
        {QCoreApplication::translate("Tools", "Cusp"),
         [this, kind] { apply_to_selected(kind(domain::NodeKind::Cusp)); }},
        {QCoreApplication::translate("Tools", "Smooth"),
         [this, kind] { apply_to_selected(kind(domain::NodeKind::Smooth)); }},
        {QCoreApplication::translate("Tools", "Symmetric"),
         [this, kind] { apply_to_selected(kind(domain::NodeKind::Symmetric)); }},
        {QCoreApplication::translate("Tools", "Delete Nodes"),
         [this] {
             const QKeyEvent press{QEvent::KeyPress, Qt::Key_Delete, Qt::NoModifier};
             key(press);
         }},
    });
}

void NodeTool::apply_to_selected(
    const std::function<std::optional<domain::Path>(domain::Path, domain::NodeRef)>& change) {
    const auto current = target();
    if (!current) {
        return;
    }
    domain::Path path = current->path.get();
    for (const domain::NodeRef node : selected_) {
        if (std::optional<domain::Path> changed = change(path, node)) {
            path = std::move(*changed);
        }
    }
    auto& controller = host().controller();
    controller.apply(controller.editor().set_path(current->shape.get().id, path));
}

Qt::CursorShape NodeTool::cursor() const {
    return Qt::PointingHandCursor;
}

std::optional<NodeTool::Target> NodeTool::target() const {
    const auto& editor = host().controller().editor();
    if (editor.selection().size() != 1) {
        return std::nullopt;
    }
    const auto shape = editor.document().find(editor.selection().ids().front());
    if (!shape) {
        return std::nullopt;
    }
    const auto* geometry = std::get_if<domain::PathGeometry>(&shape->get().geometry);
    if (geometry == nullptr) {
        return std::nullopt;
    }
    return Target{shape->get(), geometry->path};
}

void NodeTool::preview_path(const domain::Path& path) {
    const auto current = target();
    if (!current) {
        return;
    }
    domain::Shape edited = current->shape.get();
    edited.geometry = domain::PathGeometry{path};
    host().show_shapes_preview({std::move(edited)});
}

} // namespace borba::draw::ui
