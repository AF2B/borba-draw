#include "borba/draw/application/editor.hpp"

#include <algorithm>
#include <array>
#include <utility>

#include "borba/draw/domain/overloaded.hpp"

namespace borba::draw::application {

namespace {

using domain::Document;
using domain::DocumentError;
using domain::Shape;
using domain::ShapeId;

/// Fewest shapes a boolean operation or a spread needs.
constexpr std::size_t MIN_COMBINED = 2;
/// No history revision has this number: the document differs from every saved state.
constexpr std::uint64_t NEVER_SAVED = 0;

EditResult<> lift(std::expected<void, DocumentError> outcome) {
    if (!outcome) {
        return std::unexpected(EditError{outcome.error()});
    }
    return {};
}

std::unexpected<EditError> fail(EditFailure failure) {
    return std::unexpected(EditError{failure});
}

void restyle(Shape& shape, const std::function<void(domain::Style&)>& edit) {
    if (auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        group->children.edit_each([&edit](Shape& child) { restyle(child, edit); });
        return;
    }
    edit(shape.style);
}

bool valid_font(const domain::Font& font) {
    return font.size_pt >= MIN_FONT_SIZE_PT && font.size_pt <= MAX_FONT_SIZE_PT;
}

/// Texts from outside (paste, import) are measured again: fonts differ between machines.
void measure_texts(Shape& shape, const domain::TextEngine& engine) {
    if (auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        group->children.edit_each([&engine](Shape& child) { measure_texts(child, engine); });
        return;
    }
    if (auto* text = std::get_if<domain::TextGeometry>(&shape.geometry)) {
        text->font.size_pt = std::clamp(text->font.size_pt, MIN_FONT_SIZE_PT, MAX_FONT_SIZE_PT);
        text->extent = engine.measure(text->content, text->font, text->layout);
    }
}

std::vector<domain::Rect> bounds_of(const Document& document, std::span<const ShapeId> ids) {
    std::vector<domain::Rect> boxes;
    boxes.reserve(ids.size());
    for (const ShapeId id : ids) {
        const auto shape = document.find(id);
        const std::optional<domain::Rect> box = shape ? domain::bounds(shape->get()) : std::nullopt;
        boxes.push_back(box.value_or(domain::Rect{}));
    }
    return boxes;
}

EditResult<> move_each(
    Document& document, std::span<const ShapeId> ids, std::span<const domain::Vector> offsets) {
    for (std::size_t index = 0; index < ids.size(); ++index) {
        const domain::Transform move = domain::Transform::translation(offsets[index]);
        const auto moved = document.update(ids[index], [&move](Shape& shape) {
            shape = domain::transformed(std::move(shape), move);
        });
        if (!moved) {
            return lift(moved);
        }
    }
    return {};
}

} // namespace

Editor::Editor(
    const domain::PathAlgebra& algebra, const domain::TextEngine& text, domain::Document document)
    : algebra_(algebra)
    , text_(text)
    , history_(std::move(document))
    , saved_revision_(history_.revision()) {}

bool Editor::modified() const {
    return history_.revision() != saved_revision_;
}

const ShapeIndex& Editor::index() const {
    if (!index_) {
        index_.emplace(document());
        index_generation_ = history_.generation();
    } else if (index_generation_ != history_.generation()) {
        ShapeIndex next{document(), *index_};
        index_ = std::move(next);
        index_generation_ = history_.generation();
    }
    return *index_;
}

void Editor::mark_saved() {
    saved_revision_ = history_.revision();
}

std::uint64_t Editor::revision() const {
    return history_.revision();
}

void Editor::mark_saved_at(std::uint64_t revision) {
    saved_revision_ = revision;
}

void Editor::mark_unsaved() {
    saved_revision_ = NEVER_SAVED;
}

void Editor::reset(domain::Document document) {
    history_.reset(std::move(document));
    selection_.clear();
    saved_revision_ = history_.revision();
}

std::optional<EditAction> Editor::undo() {
    const std::optional<EditAction> action = history_.undo();
    selection_.retain_selectable(document());
    return action;
}

std::optional<EditAction> Editor::redo() {
    const std::optional<EditAction> action = history_.redo();
    selection_.retain_selectable(document());
    return action;
}

void Editor::select(std::vector<domain::ShapeId> ids) {
    selection_.set(ids);
    selection_.retain_selectable(document());
}

void Editor::toggle(domain::ShapeId id) {
    selection_.toggle(id);
    selection_.retain_selectable(document());
}

void Editor::select_all() {
    selection_.set(document().selectable());
}

void Editor::clear_selection() {
    selection_.clear();
}

std::optional<domain::Rect> Editor::selection_bounds() const {
    // The index measured every shown shape once for this state of the document: the box of
    // a selection of thousands is a union of stored boxes, not thousands of curve extremes.
    // Hidden shapes are not indexed and are measured here.
    const ShapeIndex& shown = index();
    std::optional<domain::Rect> result;
    for (const ShapeId id : selection_.ids()) {
        std::optional<domain::Rect> box = shown.bounds_of(id);
        if (!box) {
            const auto shape = document().find(id);
            box = shape ? domain::bounds(shape->get()) : std::nullopt;
        }
        if (box) {
            result = result ? result->united(*box) : *box;
        }
    }
    return result;
}

std::vector<domain::Shape> Editor::selected_shapes() const {
    std::vector<Shape> shapes;
    for (const ShapeId id : document().back_to_front(selection_.ids())) {
        if (const auto shape = document().find(id)) {
            shapes.push_back(shape->get());
        }
    }
    return shapes;
}

EditResult<domain::ShapeId> Editor::add(domain::Shape draft) {
    if (auto* text = std::get_if<domain::TextGeometry>(&draft.geometry)) {
        if (text->content.empty()) {
            return fail(EditFailure::EmptyText);
        }
        if (!valid_font(text->font)) {
            return fail(EditFailure::InvalidFontSize);
        }
        text->extent = text_.measure(text->content, text->font, text->layout);
    }
    ShapeId added{};
    auto outcome = commit(EditAction::Draw, [&](Document& next) {
        Shape shape = next.with_fresh_ids(std::move(draft));
        added = shape.id;
        return lift(next.insert(std::move(shape)));
    });
    if (!outcome) {
        return std::unexpected(outcome.error());
    }
    selection_.set(std::array{added});
    return added;
}

EditResult<> Editor::insert(std::vector<domain::Shape> shapes, EditAction action) {
    if (shapes.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    for (Shape& shape : shapes) {
        measure_texts(shape, text_);
    }
    std::vector<ShapeId> added;
    auto outcome = commit(action, [&](Document& next) -> EditResult<> {
        for (Shape& draft : shapes) {
            Shape shape = next.with_fresh_ids(std::move(draft));
            added.push_back(shape.id);
            if (const auto inserted = next.insert(std::move(shape)); !inserted) {
                return lift(inserted);
            }
        }
        return {};
    });
    if (outcome) {
        selection_.set(added);
    }
    return outcome;
}

EditResult<> Editor::transform_selection(const domain::Transform& transform, EditAction action) {
    if (selection_.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    return commit(action, [&](Document& next) -> EditResult<> {
        for (const ShapeId id : ids) {
            const auto moved = next.update(id, [&transform](Shape& shape) {
                shape = domain::transformed(std::move(shape), transform);
            });
            if (!moved) {
                return lift(moved);
            }
        }
        return {};
    });
}

EditResult<> Editor::set_fill(std::optional<domain::Color> fill) {
    return restyle_selection(EditAction::Fill, [fill](domain::Style& style) { style.fill = fill; });
}

EditResult<> Editor::set_stroke_color(std::optional<domain::Color> color) {
    return restyle_selection(EditAction::Stroke, [color](domain::Style& style) {
        if (!color) {
            style.stroke.reset();
            return;
        }
        domain::Stroke stroke = style.stroke.value_or(domain::Stroke{});
        stroke.color = *color;
        style.stroke = stroke;
    });
}

EditResult<> Editor::set_stroke_width(double width) {
    if (!domain::checked_stroke_width(width)) {
        return fail(EditFailure::InvalidStyle);
    }
    return restyle_selection(EditAction::Stroke, [width](domain::Style& style) {
        domain::Stroke stroke = style.stroke.value_or(domain::Stroke{});
        stroke.width = width;
        style.stroke = stroke;
    });
}

EditResult<> Editor::set_opacity(domain::Opacity opacity) {
    return restyle_selection(
        EditAction::Opacity, [opacity](domain::Style& style) { style.opacity = opacity; });
}

EditResult<> Editor::remove_selection() {
    if (selection_.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    return commit(EditAction::Delete, [&ids](Document& next) { return lift(next.remove(ids)); });
}

EditResult<> Editor::duplicate_selection(domain::Vector offset) {
    std::vector<Shape> copies = selected_shapes();
    if (copies.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const domain::Transform move = domain::Transform::translation(offset);
    for (Shape& copy : copies) {
        copy = domain::transformed(std::move(copy), move);
    }
    return insert(std::move(copies), EditAction::Duplicate);
}

EditResult<> Editor::group_selection() {
    if (selection_.size() < MIN_COMBINED) {
        return fail(EditFailure::NeedsTwoShapes);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    ShapeId group_id{};
    auto outcome = commit(EditAction::Group, [&](Document& next) {
        group_id = next.allocate_id();
        return lift(next.group(ids, group_id));
    });
    if (outcome) {
        selection_.set(std::array{group_id});
    }
    return outcome;
}

EditResult<> Editor::ungroup_selection() {
    if (selection_.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    std::vector<ShapeId> released;
    auto outcome = commit(EditAction::Ungroup, [&](Document& next) -> EditResult<> {
        bool any_group = false;
        for (const ShapeId id : ids) {
            const auto shape = next.find(id);
            if (!shape || domain::kind_of(shape->get().geometry) != domain::ShapeKind::Group) {
                released.push_back(id);
                continue;
            }
            auto children = next.ungroup(id);
            if (!children) {
                return std::unexpected(EditError{children.error()});
            }
            any_group = true;
            released.insert(released.end(), children->begin(), children->end());
        }
        if (!any_group) {
            return fail(EditFailure::NotAGroup);
        }
        return {};
    });
    if (outcome) {
        selection_.set(released);
    }
    return outcome;
}

EditResult<> Editor::reorder_selection(domain::ZOrder order) {
    if (selection_.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    return commit(
        EditAction::Arrange, [&](Document& next) { return lift(next.reorder(ids, order)); });
}

EditResult<> Editor::align_selection(domain::Alignment alignment) {
    if (selection_.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    return commit(EditAction::Align, [&](Document& next) {
        const std::vector<domain::Rect> boxes = bounds_of(next, ids);
        const std::vector<domain::Vector> offsets = domain::align_offsets(boxes, alignment);
        return move_each(next, ids, offsets);
    });
}

EditResult<> Editor::distribute_selection(domain::Axis axis) {
    if (selection_.size() < MIN_COMBINED) {
        return fail(EditFailure::NeedsTwoShapes);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    return commit(EditAction::Distribute, [&](Document& next) {
        const std::vector<domain::Rect> boxes = bounds_of(next, ids);
        const std::vector<domain::Vector> offsets = domain::distribute_offsets(boxes, axis);
        return move_each(next, ids, offsets);
    });
}

EditResult<> Editor::combine_selection(domain::BooleanOperation operation) {
    const std::vector<ShapeId> ordered = document().back_to_front(selection_.ids());
    if (ordered.size() < MIN_COMBINED) {
        return fail(EditFailure::NeedsTwoShapes);
    }
    const auto base_view = document().find(ordered.front());
    if (!base_view) {
        return std::unexpected(EditError{DocumentError::ShapeNotFound});
    }
    const Shape base = base_view->get();
    std::optional<domain::Path> result = outline_in_parent(base);
    for (std::size_t index = 1; index < ordered.size() && result; ++index) {
        const auto operand_shape = document().find(ordered[index]);
        const std::optional<domain::Path> operand =
            operand_shape ? outline_in_parent(operand_shape->get()) : std::nullopt;
        if (operand) {
            result = algebra_.combine(*result, *operand, operation);
        }
    }
    if (!result || result->empty()) {
        return fail(EditFailure::EmptyResult);
    }
    Shape combined{
        base.id, base.name, domain::PathGeometry{std::move(*result)}, {}, base.style, {}, {}};
    if (domain::kind_of(base.geometry) == domain::ShapeKind::Group) {
        combined.style = Shape{}.style;
    }
    const std::vector<ShapeId> consumed(ordered.begin() + 1, ordered.end());
    auto outcome = commit(EditAction::Combine, [&](Document& next) -> EditResult<> {
        if (const auto replaced = next.replace(base.id, combined); !replaced) {
            return lift(replaced);
        }
        return lift(next.remove(consumed));
    });
    if (outcome) {
        selection_.set(std::array{base.id});
    }
    return outcome;
}

EditResult<> Editor::convert_selection_to_curves() {
    if (selection_.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    return commit(EditAction::ConvertToCurves, [&](Document& next) -> EditResult<> {
        for (const ShapeId id : ids) {
            const auto converted =
                next.update(id, [this](Shape& shape) { shape = as_curves(std::move(shape)); });
            if (!converted) {
                return lift(converted);
            }
        }
        return {};
    });
}

EditResult<> Editor::set_path(domain::ShapeId id, domain::Path path) {
    const auto shape = document().find(id);
    if (!shape) {
        return std::unexpected(EditError{DocumentError::ShapeNotFound});
    }
    if (domain::kind_of(shape->get().geometry) != domain::ShapeKind::Path) {
        return fail(EditFailure::NotAPath);
    }
    if (path.empty()) {
        return fail(EditFailure::EmptyResult);
    }
    return commit(EditAction::EditNodes, [&](Document& next) {
        return lift(next.update(id, [&path](Shape& edited) {
            edited.geometry = domain::PathGeometry{std::move(path)};
        }));
    });
}

EditResult<> Editor::set_text(domain::ShapeId id, std::string content, domain::Font font) {
    const auto shape = document().find(id);
    if (!shape) {
        return std::unexpected(EditError{DocumentError::ShapeNotFound});
    }
    if (domain::kind_of(shape->get().geometry) != domain::ShapeKind::Text) {
        return fail(EditFailure::NotAText);
    }
    if (content.empty()) {
        return fail(EditFailure::EmptyText);
    }
    if (!valid_font(font)) {
        return fail(EditFailure::InvalidFontSize);
    }
    const auto* current_text = std::get_if<domain::TextGeometry>(&shape->get().geometry);
    const domain::TextLayout layout =
        current_text != nullptr ? current_text->layout : domain::TextLayout{};
    const domain::Size extent = text_.measure(content, font, layout);
    return commit(EditAction::EditText, [&](Document& next) {
        return lift(next.update(id, [&](Shape& edited) {
            auto& text = std::get<domain::TextGeometry>(edited.geometry);
            text.content = std::move(content);
            text.font = std::move(font);
            text.extent = extent;
        }));
    });
}

EditResult<> Editor::set_corner_radius(double radius) {
    if (selection_.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    const double clamped = std::max(radius, 0.0);
    return commit(EditAction::EditShape, [&](Document& next) -> EditResult<> {
        for (const ShapeId id : ids) {
            const auto edited = next.update(id, [clamped](Shape& shape) {
                if (auto* rectangle = std::get_if<domain::RectangleGeometry>(&shape.geometry)) {
                    rectangle->corner_radius = clamped;
                }
            });
            if (!edited) {
                return lift(edited);
            }
        }
        return {};
    });
}

EditResult<> Editor::set_polygon_sides(domain::PolygonSides sides) {
    if (selection_.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    return commit(EditAction::EditShape, [&](Document& next) -> EditResult<> {
        for (const ShapeId id : ids) {
            const auto edited = next.update(id, [sides](Shape& shape) {
                if (auto* polygon = std::get_if<domain::PolygonGeometry>(&shape.geometry)) {
                    polygon->sides = sides;
                }
            });
            if (!edited) {
                return lift(edited);
            }
        }
        return {};
    });
}

EditResult<> Editor::move_selection_to_layer(domain::LayerId layer) {
    if (selection_.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    return commit(
        EditAction::Layers, [&](Document& next) { return lift(next.move_to_layer(ids, layer)); });
}

EditResult<domain::LayerId> Editor::add_layer(std::string name) {
    domain::LayerId added{};
    auto outcome = commit(EditAction::Layers, [&](Document& next) -> EditResult<> {
        added = next.add_layer(std::move(name));
        return {};
    });
    if (!outcome) {
        return std::unexpected(outcome.error());
    }
    return added;
}

EditResult<> Editor::remove_layer(domain::LayerId layer) {
    return commit(
        EditAction::Layers, [layer](Document& next) { return lift(next.remove_layer(layer)); });
}

EditResult<> Editor::rename_layer(domain::LayerId layer, std::string name) {
    return commit(EditAction::Layers, [&](Document& next) {
        return lift(next.rename_layer(layer, std::move(name)));
    });
}

EditResult<> Editor::set_layer_visibility(domain::LayerId layer, domain::Visibility visibility) {
    return commit(EditAction::Layers, [&](Document& next) {
        return lift(next.set_layer_visibility(layer, visibility));
    });
}

EditResult<> Editor::set_layer_lock(domain::LayerId layer, domain::Lock lock) {
    return commit(
        EditAction::Layers, [&](Document& next) { return lift(next.set_layer_lock(layer, lock)); });
}

EditResult<> Editor::activate_layer(domain::LayerId layer) {
    return commit(
        EditAction::Layers, [layer](Document& next) { return lift(next.activate_layer(layer)); });
}

EditResult<> Editor::reorder_layer(domain::LayerId layer, domain::ZOrder order) {
    return commit(
        EditAction::Layers, [&](Document& next) { return lift(next.reorder_layer(layer, order)); });
}

EditResult<> Editor::add_guide(domain::Guide guide) {
    return commit(EditAction::Guides, [guide](Document& next) -> EditResult<> {
        next.add_guide(guide);
        return {};
    });
}

EditResult<> Editor::move_guide(std::size_t index, double position) {
    return commit(
        EditAction::Guides, [&](Document& next) { return lift(next.move_guide(index, position)); });
}

EditResult<> Editor::remove_guide(std::size_t index) {
    return commit(
        EditAction::Guides, [index](Document& next) { return lift(next.remove_guide(index)); });
}

EditResult<> Editor::set_page(domain::PageSize page) {
    return commit(EditAction::Page, [page](Document& next) -> EditResult<> {
        next.set_page(page);
        return {};
    });
}

EditResult<> Editor::commit(EditAction action, const Change& change) {
    Document next = document();
    if (auto outcome = change(next); !outcome) {
        return outcome;
    }
    if (next != document()) {
        history_.commit(std::move(next), action);
    }
    selection_.retain_selectable(document());
    return {};
}

EditResult<>
Editor::restyle_selection(EditAction action, const std::function<void(domain::Style&)>& edit) {
    if (selection_.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const std::vector<ShapeId> ids(selection_.ids().begin(), selection_.ids().end());
    return commit(action, [&](Document& next) -> EditResult<> {
        for (const ShapeId id : ids) {
            const auto edited = next.update(id, [&edit](Shape& shape) { restyle(shape, edit); });
            if (!edited) {
                return lift(edited);
            }
        }
        return {};
    });
}

std::optional<domain::Path> Editor::outline_in_parent(const domain::Shape& shape) const {
    return std::visit(
        domain::Overloaded{
            [&](const domain::TextGeometry& text) -> std::optional<domain::Path> {
                return domain::transformed(text_.outline(text), shape.transform);
            },
            [&](const domain::GroupGeometry& group) -> std::optional<domain::Path> {
                domain::Path joined;
                for (const Shape& child : group.children) {
                    if (const auto piece = outline_in_parent(child)) {
                        joined = domain::concatenated(std::move(joined), *piece);
                    }
                }
                return domain::transformed(joined, shape.transform);
            },
            [&](const auto&) -> std::optional<domain::Path> {
                const std::optional<domain::Path> outline =
                    domain::primitive_outline(shape.geometry);
                if (!outline) {
                    return std::nullopt;
                }
                return domain::transformed(*outline, shape.transform);
            }},
        shape.geometry);
}

domain::Shape Editor::as_curves(domain::Shape shape) const {
    if (auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        group->children.edit_each([this](Shape& child) { child = as_curves(std::move(child)); });
        return shape;
    }
    if (const auto* text = std::get_if<domain::TextGeometry>(&shape.geometry)) {
        shape.geometry = domain::PathGeometry{text_.outline(*text)};
        return shape;
    }
    if (const std::optional<domain::Path> outline = domain::primitive_outline(shape.geometry)) {
        shape.geometry = domain::PathGeometry{*outline};
    }
    return shape;
}

} // namespace borba::draw::application
