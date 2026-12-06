#include <algorithm>

#include "borba/draw/application/editor.hpp"

namespace borba::draw::application {

namespace {

using domain::Document;
using domain::DocumentError;
using domain::Shape;
using domain::ShapeId;

EditResult<> lift(std::expected<void, DocumentError> outcome) {
    if (!outcome) {
        return std::unexpected(EditError{outcome.error()});
    }
    return {};
}

std::unexpected<EditError> fail(EditFailure failure) {
    return std::unexpected(EditError{failure});
}

/// Every shape of a page, back to front, layer by layer.
std::vector<Shape> shapes_of(const domain::Sheet& sheet) {
    std::vector<Shape> shapes;
    for (const domain::Layer& layer : sheet.layers) {
        shapes.insert(shapes.end(), layer.shapes.begin(), layer.shapes.end());
    }
    return shapes;
}

std::optional<domain::Rect> bounds_of(std::span<const Shape> shapes) {
    std::vector<domain::Rect> boxes;
    for (const Shape& shape : shapes) {
        if (const auto box = domain::bounds(shape)) {
            boxes.push_back(*box);
        }
    }
    return domain::united(boxes);
}

} // namespace

EditResult<domain::SymbolId> Editor::make_symbol(std::string name) {
    const std::vector<ShapeId> ids = document().back_to_front(selection_.ids());
    if (ids.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    domain::SymbolId symbol{};
    ShapeId instance{};
    auto outcome = commit(EditAction::MakeSymbol, [&](Document& next) -> EditResult<> {
        std::vector<Shape> shapes;
        for (const ShapeId id : ids) {
            if (const auto found = next.find(id)) {
                shapes.push_back(found->get());
            }
        }
        symbol = next.add_symbol(std::move(name), shapes);
        instance = next.allocate_id();
        Shape group;
        group.id = instance;
        group.name = next.find_symbol(symbol)->get().name;
        group.geometry = domain::GroupGeometry{std::move(shapes), domain::ClipMode::None, symbol};
        group.style.stroke.reset();
        const std::vector<ShapeId> behind(ids.begin(), ids.end() - 1);
        if (!behind.empty()) {
            if (const auto removed = next.remove(behind); !removed) {
                return lift(removed);
            }
        }
        return lift(next.replace(ids.back(), std::move(group)));
    });
    if (!outcome) {
        return std::unexpected(outcome.error());
    }
    selection_.set(std::array{instance});
    return symbol;
}

EditResult<> Editor::place_symbol(domain::SymbolId id, domain::Point centre) {
    const auto symbol = document().find_symbol(id);
    if (!symbol) {
        return std::unexpected(EditError{DocumentError::SymbolNotFound});
    }
    const domain::Rect box = bounds_of(symbol->get().shapes).value_or(domain::Rect{});
    ShapeId instance{};
    auto outcome = commit(EditAction::PlaceSymbol, [&](Document& next) -> EditResult<> {
        Shape group;
        group.id = next.allocate_id();
        instance = group.id;
        group.name = symbol->get().name;
        std::vector<Shape> children;
        for (const Shape& original : next.find_symbol(id)->get().shapes) {
            children.push_back(next.with_fresh_ids(original));
        }
        group.geometry = domain::GroupGeometry{std::move(children), domain::ClipMode::None, id};
        group.transform = domain::Transform::translation(centre - box.center());
        group.style.stroke.reset();
        return lift(next.insert(std::move(group)));
    });
    if (outcome) {
        selection_.set(std::array{instance});
    }
    return outcome;
}

EditResult<>
Editor::edit_symbol(domain::SymbolId id, std::string page_name, std::string layer_name) {
    auto outcome = commit(EditAction::EditSymbol, [&](Document& next) -> EditResult<> {
        const auto added = next.add_symbol_sheet(id, std::move(page_name), std::move(layer_name));
        if (!added) {
            return std::unexpected(EditError{added.error()});
        }
        return {};
    });
    selection_.clear();
    return outcome;
}

EditResult<> Editor::finish_symbol_edit() {
    const Document& current = document();
    const std::size_t index = current.active_sheet();
    const domain::Sheet& sheet = current.sheets()[index];
    if (!sheet.editing) {
        return fail(EditFailure::NotEditingSymbol);
    }
    const domain::SymbolId id = *sheet.editing;
    std::vector<Shape> shapes = shapes_of(sheet);
    if (shapes.empty()) {
        return fail(EditFailure::EmptyResult);
    }
    if (domain::contains_instance(shapes, id)) {
        return fail(EditFailure::SymbolInsideItself);
    }
    auto outcome = commit(EditAction::FinishSymbol, [&](Document& next) -> EditResult<> {
        if (const auto redefined = next.redefine_symbol(id, std::move(shapes)); !redefined) {
            return lift(redefined);
        }
        if (const auto removed = next.remove_sheet(index); !removed) {
            return lift(removed);
        }
        return lift(next.activate_sheet(index > 0 ? index - 1 : 0));
    });
    selection_.clear();
    return outcome;
}

EditResult<> Editor::rename_symbol(domain::SymbolId id, std::string name) {
    return commit(EditAction::RenameSymbol, [&](Document& next) {
        return lift(next.rename_symbol(id, std::move(name)));
    });
}

EditResult<> Editor::remove_symbol(domain::SymbolId id) {
    return commit(
        EditAction::RemoveSymbol, [id](Document& next) { return lift(next.remove_symbol(id)); });
}

EditResult<> Editor::break_symbol_links() {
    std::vector<ShapeId> instances;
    for (const ShapeId id : selection_.ids()) {
        const auto found = document().find(id);
        if (!found) {
            continue;
        }
        const auto* group = std::get_if<domain::GroupGeometry>(&found->get().geometry);
        if (group != nullptr && group->symbol) {
            instances.push_back(id);
        }
    }
    if (instances.empty()) {
        return fail(EditFailure::NotASymbol);
    }
    return commit(EditAction::BreakSymbol, [&](Document& next) -> EditResult<> {
        for (const ShapeId id : instances) {
            const auto changed = next.update(id, [](Shape& shape) {
                if (auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
                    group->symbol.reset();
                }
            });
            if (!changed) {
                return lift(changed);
            }
        }
        return {};
    });
}

} // namespace borba::draw::application
