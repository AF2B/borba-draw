#include <QMenu>
#include <algorithm>
#include <optional>
#include <vector>

#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/main_window.hpp"

namespace borba::draw::ui {

namespace {

/// Shapes it takes for a menu entry that arranges or combines several.
constexpr std::size_t SEVERAL = 2;

/// Whether Convert to Curves changes a shape of this kind.
bool turns_into_curves(domain::ShapeKind kind) {
    switch (kind) {
    case domain::ShapeKind::Rectangle:
    case domain::ShapeKind::Ellipse:
    case domain::ShapeKind::Polygon:
    case domain::ShapeKind::Text:
    case domain::ShapeKind::Group:
        return true;
    case domain::ShapeKind::Path:
    case domain::ShapeKind::Image:
    case domain::ShapeKind::Dimension:
        return false;
    }
    return false;
}

/// Whether any of the shapes is of a kind the test accepts.
/// @param shapes the selected shapes
/// @param test the kinds sought
bool any_kind(const std::vector<domain::Shape>& shapes, bool (*test)(domain::ShapeKind)) {
    return std::ranges::any_of(shapes, [test](const domain::Shape& shape) {
        return test(domain::kind_of(shape.geometry));
    });
}

bool is_group(domain::ShapeKind kind) {
    return kind == domain::ShapeKind::Group;
}

bool is_image(domain::ShapeKind kind) {
    return kind == domain::ShapeKind::Image;
}

/// The kind of the one shape selected, if only one is.
std::optional<domain::ShapeKind> lone_kind(const std::vector<domain::Shape>& shapes) {
    if (shapes.size() != 1) {
        return std::nullopt;
    }
    return domain::kind_of(shapes.front().geometry);
}

} // namespace

void MainWindow::show_context_menu(QPoint global) {
    const std::vector<domain::Shape> selected = controller_.editor().selected_shapes();
    auto* menu = new QMenu{this};
    menu->setObjectName(QString::fromLatin1(CONTEXT_MENU_NAME));
    menu->setAttribute(Qt::WA_DeleteOnClose);
    if (selected.empty()) {
        menu->addAction(undo_);
        menu->addAction(redo_);
        menu->addSeparator();
        menu->addAction(context_.paste);
        menu->addAction(context_.select_all);
        menu->popup(global);
        return;
    }

    const std::optional<domain::ShapeKind> kind = lone_kind(selected);
    if (kind == domain::ShapeKind::Text) {
        const domain::ShapeId id = selected.front().id;
        menu->addAction(
            tr("Edit Text"), this, [this, id] { canvas_->edit_text(id, domain::Point{}); });
        menu->addSeparator();
    } else if (kind == domain::ShapeKind::Path) {
        menu->addAction(tr("Edit Nodes"), this, [this] { canvas_->set_tool(ToolKind::Node); });
        menu->addSeparator();
    }
    menu->addAction(context_.cut);
    menu->addAction(context_.copy);
    menu->addAction(context_.paste);
    menu->addAction(context_.duplicate);
    menu->addAction(context_.remove);
    menu->addSeparator();

    const bool several = selected.size() >= SEVERAL;
    if (several) {
        menu->addAction(context_.group);
    }
    if (any_kind(selected, is_group)) {
        menu->addAction(context_.ungroup);
    }
    if (any_kind(selected, turns_into_curves)) {
        menu->addAction(context_.curves);
    }
    if (several) {
        menu->addMenu(context_.shaping);
        menu->addMenu(context_.align);
    }
    menu->addMenu(context_.order);
    menu->addSeparator();
    menu->addAction(context_.flip_horizontal);
    menu->addAction(context_.flip_vertical);
    menu->addAction(context_.rotate_clockwise);
    menu->addAction(context_.rotate_counterclockwise);
    if (any_kind(selected, is_image)) {
        menu->addSeparator();
        menu->addMenu(context_.bitmaps);
    }
    menu->popup(global);
}

} // namespace borba::draw::ui
