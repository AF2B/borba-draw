#include "borba/draw/domain/document.hpp"

#include <algorithm>
#include <ranges>
#include <set>
#include <utility>

namespace borba::draw::domain {

namespace {

/// Fewest shapes that make a group.
constexpr std::size_t MIN_GROUP_MEMBERS = 2;
constexpr double A4_WIDTH_MM = 210.0;
constexpr double A4_HEIGHT_MM = 297.0;

void collect_ids(const Shape& shape, std::vector<ShapeId>& ids) {
    ids.push_back(shape.id);
    if (const auto* group = std::get_if<GroupGeometry>(&shape.geometry)) {
        for (const Shape& child : group->children) {
            collect_ids(child, ids);
        }
    }
}

std::vector<ShapeId> all_ids(std::span<const Layer> layers) {
    std::vector<ShapeId> ids;
    for (const Layer& layer : layers) {
        for (const Shape& shape : layer.shapes) {
            collect_ids(shape, ids);
        }
    }
    return ids;
}

std::vector<ShapeId> every_id(std::span<const Sheet> sheets) {
    std::vector<ShapeId> ids;
    for (const Sheet& sheet : sheets) {
        const std::vector<ShapeId> page_ids = all_ids(sheet.layers);
        ids.insert(ids.end(), page_ids.begin(), page_ids.end());
    }
    return ids;
}

bool selectable(const Shape& shape) {
    return shape.visibility == Visibility::Visible && shape.lock == Lock::Unlocked;
}

bool selectable(const Layer& layer) {
    return layer.visibility == Visibility::Visible && layer.lock == Lock::Unlocked;
}

bool contains_id(std::span<const ShapeId> ids, ShapeId id) {
    return std::ranges::find(ids, id) != ids.end();
}

void raise_marked(Shapes& shapes, std::span<const ShapeId> ids) {
    for (std::size_t index = shapes.size(); index-- > 1;) {
        const bool lower_marked = contains_id(ids, shapes[index - 1].id);
        const bool upper_marked = contains_id(ids, shapes[index].id);
        if (lower_marked && !upper_marked) {
            shapes.swap_at(index - 1, index);
        }
    }
}

void lower_marked(Shapes& shapes, std::span<const ShapeId> ids) {
    for (std::size_t index = 1; index < shapes.size(); ++index) {
        const bool lower_marked = contains_id(ids, shapes[index - 1].id);
        const bool upper_marked = contains_id(ids, shapes[index].id);
        if (upper_marked && !lower_marked) {
            shapes.swap_at(index - 1, index);
        }
    }
}

void reorder_shapes(Shapes& shapes, std::span<const ShapeId> ids, ZOrder order) {
    const auto marked = [ids](const Shape& shape) {
        return contains_id(ids, shape.id);
    };
    switch (order) {
    case ZOrder::Raise:
        raise_marked(shapes, ids);
        break;
    case ZOrder::Lower:
        lower_marked(shapes, ids);
        break;
    case ZOrder::ToFront:
        shapes.stable_partition(std::not_fn(marked));
        break;
    case ZOrder::ToBack:
        shapes.stable_partition(marked);
        break;
    }
}

template <class Item> void move_item(std::vector<Item>& items, std::size_t from, ZOrder order) {
    const std::size_t last = items.size() - 1;
    std::size_t to = from;
    switch (order) {
    case ZOrder::Raise:
        to = std::min(from + 1, last);
        break;
    case ZOrder::Lower:
        to = from == 0 ? 0 : from - 1;
        break;
    case ZOrder::ToFront:
        to = last;
        break;
    case ZOrder::ToBack:
        to = 0;
        break;
    }
    Item item = std::move(items[from]);
    items.erase(items.begin() + static_cast<std::ptrdiff_t>(from));
    items.insert(items.begin() + static_cast<std::ptrdiff_t>(to), std::move(item));
}

} // namespace

std::expected<PageSize, DocumentError> PageSize::of(double width, double height) {
    const auto in_range = [](double length) {
        return length >= MIN_MM && length <= MAX_MM;
    };
    if (!in_range(width) || !in_range(height)) {
        return std::unexpected(DocumentError::InvalidPageSize);
    }
    return PageSize{width, height};
}

PageSize PageSize::a4() {
    return PageSize{A4_WIDTH_MM, A4_HEIGHT_MM};
}

Document::Document(Contents contents)
    : page_(contents.page)
    , sheets_(std::move(contents.sheets))
    , active_sheet_(contents.active_sheet)
    , guides_(std::move(contents.guides))
    , styles_(std::move(contents.styles))
    , symbols_(std::move(contents.symbols)) {
    for (const Symbol& symbol : symbols_) {
        next_symbol_id_ = std::max(next_symbol_id_, symbol.id.value + 1);
    }
    note_ids(every_id(sheets_));
    for (const Sheet& sheet : sheets_) {
        for (const Layer& layer : sheet.layers) {
            next_layer_id_ = std::max(next_layer_id_, layer.id.value + 1);
        }
    }
}

Document Document::create(PageSize page, std::string layer_name) {
    const LayerId first{1};
    return Document{Contents{
        page,
        {Sheet{{}, {Layer{first, std::move(layer_name), {}, {}, {}}}, first, std::nullopt}},
        0,
        {},
        {},
        {}}};
}

std::expected<Document, DocumentError> Document::restore(
    PageSize page, std::vector<Layer> layers, std::vector<Guide> guides, LayerId active) {
    return restore(
        Contents{
            page,
            {Sheet{{}, std::move(layers), active, std::nullopt}},
            0,
            std::move(guides),
            {},
            {}});
}

std::expected<Document, DocumentError> Document::restore(Contents contents) {
    if (contents.sheets.empty() || contents.active_sheet >= contents.sheets.size()) {
        return std::unexpected(DocumentError::SheetNotFound);
    }
    std::set<LayerId> layer_ids;
    for (const Sheet& sheet : contents.sheets) {
        if (sheet.layers.empty()) {
            return std::unexpected(DocumentError::NoLayers);
        }
        const auto active = sheet.active_layer;
        if (std::ranges::none_of(
                sheet.layers, [active](const Layer& layer) { return layer.id == active; })) {
            return std::unexpected(DocumentError::LayerNotFound);
        }
        for (const Layer& layer : sheet.layers) {
            if (!layer_ids.insert(layer.id).second) {
                return std::unexpected(DocumentError::DuplicateId);
            }
        }
    }
    std::set<SymbolId> symbol_ids;
    for (const Symbol& symbol : contents.symbols) {
        if (!symbol_ids.insert(symbol.id).second) {
            return std::unexpected(DocumentError::DuplicateId);
        }
    }
    std::vector<ShapeId> ids = every_id(contents.sheets);
    std::ranges::sort(ids);
    if (std::ranges::adjacent_find(ids) != ids.end()) {
        return std::unexpected(DocumentError::DuplicateId);
    }
    return Document{std::move(contents)};
}

std::size_t Document::add_sheet(std::string name, std::string layer_name) {
    const LayerId layer{next_layer_id_++};
    const std::size_t index = active_sheet_ + 1;
    sheets_.insert(
        sheets_.begin() + static_cast<std::ptrdiff_t>(index),
        Sheet{
            std::move(name),
            {Layer{layer, std::move(layer_name), {}, {}, {}}},
            layer,
            std::nullopt});
    active_sheet_ = index;
    return index;
}

std::expected<void, DocumentError> Document::remove_sheet(std::size_t index) {
    if (index >= sheets_.size()) {
        return std::unexpected(DocumentError::SheetNotFound);
    }
    if (sheets_.size() == 1) {
        return std::unexpected(DocumentError::LastSheet);
    }
    sheets_.erase(sheets_.begin() + static_cast<std::ptrdiff_t>(index));
    active_sheet_ =
        std::min(active_sheet_ > index ? active_sheet_ - 1 : active_sheet_, sheets_.size() - 1);
    return {};
}

std::expected<void, DocumentError> Document::activate_sheet(std::size_t index) {
    if (index >= sheets_.size()) {
        return std::unexpected(DocumentError::SheetNotFound);
    }
    active_sheet_ = index;
    return {};
}

std::expected<void, DocumentError> Document::rename_sheet(std::size_t index, std::string name) {
    if (index >= sheets_.size()) {
        return std::unexpected(DocumentError::SheetNotFound);
    }
    sheets_[index].name = std::move(name);
    return {};
}

void Document::save_style(NamedStyle style) {
    const auto same_name = [&style](const NamedStyle& saved) {
        return saved.name == style.name;
    };
    if (const auto existing = std::ranges::find_if(styles_, same_name); existing != styles_.end()) {
        existing->style = std::move(style.style);
        return;
    }
    styles_.push_back(std::move(style));
}

std::expected<void, DocumentError> Document::remove_style(std::size_t index) {
    if (index >= styles_.size()) {
        return std::unexpected(DocumentError::StyleNotFound);
    }
    styles_.erase(styles_.begin() + static_cast<std::ptrdiff_t>(index));
    return {};
}

void Document::set_page(PageSize page) {
    page_ = page;
}

std::expected<void, DocumentError> Document::activate_layer(LayerId layer) {
    if (!layer_index(layer)) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    current_active_layer() = layer;
    return {};
}

LayerId Document::add_layer(std::string name) {
    const LayerId id{next_layer_id_++};
    current_layers().push_back(Layer{id, std::move(name), {}, {}, {}});
    current_active_layer() = id;
    return id;
}

std::expected<void, DocumentError> Document::remove_layer(LayerId layer) {
    const std::optional<std::size_t> index = layer_index(layer);
    if (!index) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    if (current_layers().size() == 1) {
        return std::unexpected(DocumentError::LastLayer);
    }
    current_layers().erase(current_layers().begin() + static_cast<std::ptrdiff_t>(*index));
    if (current_active_layer() == layer) {
        current_active_layer() = current_layers()[std::min(*index, current_layers().size() - 1)].id;
    }
    return {};
}

std::expected<void, DocumentError> Document::rename_layer(LayerId layer, std::string name) {
    const std::optional<std::size_t> index = layer_index(layer);
    if (!index) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    current_layers()[*index].name = std::move(name);
    return {};
}

std::expected<void, DocumentError>
Document::set_layer_visibility(LayerId layer, Visibility visibility) {
    const std::optional<std::size_t> index = layer_index(layer);
    if (!index) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    current_layers()[*index].visibility = visibility;
    return {};
}

std::expected<void, DocumentError> Document::set_layer_lock(LayerId layer, Lock lock) {
    const std::optional<std::size_t> index = layer_index(layer);
    if (!index) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    current_layers()[*index].lock = lock;
    return {};
}

std::expected<void, DocumentError> Document::reorder_layer(LayerId layer, ZOrder order) {
    const std::optional<std::size_t> index = layer_index(layer);
    if (!index) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    move_item(current_layers(), *index, order);
    return {};
}

bool contains_instance(const Shapes& shapes, SymbolId symbol) {
    return std::ranges::any_of(shapes, [symbol](const Shape& shape) {
        const auto* group = std::get_if<GroupGeometry>(&shape.geometry);
        return group != nullptr &&
               (group->symbol == symbol || contains_instance(group->children, symbol));
    });
}

std::optional<std::reference_wrapper<const Symbol>> Document::find_symbol(SymbolId id) const {
    const auto found = std::ranges::find(symbols_, id, &Symbol::id);
    if (found == symbols_.end()) {
        return std::nullopt;
    }
    return std::cref(*found);
}

SymbolId Document::add_symbol(std::string name, std::vector<Shape> shapes) {
    const SymbolId id{next_symbol_id_++};
    symbols_.push_back(Symbol{id, std::move(name), Shapes{std::move(shapes)}});
    return id;
}

std::expected<void, DocumentError> Document::rename_symbol(SymbolId id, std::string name) {
    const auto found = std::ranges::find(symbols_, id, &Symbol::id);
    if (found == symbols_.end()) {
        return std::unexpected(DocumentError::SymbolNotFound);
    }
    found->name = std::move(name);
    return {};
}

void Document::refresh_instances(Shapes& shapes, const Symbol& symbol) {
    for (std::size_t index = 0; index < shapes.size(); ++index) {
        // Only shapes holding an instance are written to, so the rest stay shared.
        const auto* group = std::get_if<GroupGeometry>(&shapes[index].geometry);
        if (group == nullptr ||
            (group->symbol != symbol.id && !contains_instance(group->children, symbol.id))) {
            continue;
        }
        auto& editable = std::get<GroupGeometry>(shapes.edit(index).geometry);
        if (editable.symbol != symbol.id) {
            refresh_instances(editable.children, symbol);
            continue;
        }
        editable.children.clear();
        for (const Shape& original : symbol.shapes) {
            editable.children.push_back(noted(with_fresh_ids(original)));
        }
    }
}

std::expected<void, DocumentError>
Document::redefine_symbol(SymbolId id, std::vector<Shape> shapes) {
    const auto found = std::ranges::find(symbols_, id, &Symbol::id);
    if (found == symbols_.end()) {
        return std::unexpected(DocumentError::SymbolNotFound);
    }
    found->shapes = Shapes{std::move(shapes)};
    // Only other symbols' shapes change below: the definition stays where it is.
    const Symbol& symbol = *found;
    for (Sheet& sheet : sheets_) {
        for (Layer& layer : sheet.layers) {
            refresh_instances(layer.shapes, symbol);
        }
    }
    for (Symbol& other : symbols_) {
        if (other.id != id) {
            refresh_instances(other.shapes, symbol);
        }
    }
    return {};
}

std::expected<void, DocumentError> Document::remove_symbol(SymbolId id) {
    const auto found = std::ranges::find(symbols_, id, &Symbol::id);
    if (found == symbols_.end()) {
        return std::unexpected(DocumentError::SymbolNotFound);
    }
    symbols_.erase(found);
    // Only shapes holding an instance are written to, so the rest stay shared.
    const auto forget = [id](auto& self, Shapes& shapes) -> void {
        for (std::size_t index = 0; index < shapes.size(); ++index) {
            const auto* group = std::get_if<GroupGeometry>(&shapes[index].geometry);
            if (group == nullptr ||
                (group->symbol != id && !contains_instance(group->children, id))) {
                continue;
            }
            auto& editable = std::get<GroupGeometry>(shapes.edit(index).geometry);
            if (editable.symbol == id) {
                editable.symbol.reset();
            }
            self(self, editable.children);
        }
    };
    for (Sheet& sheet : sheets_) {
        for (Layer& layer : sheet.layers) {
            forget(forget, layer.shapes);
        }
    }
    for (Symbol& other : symbols_) {
        forget(forget, other.shapes);
    }
    return {};
}

std::size_t Document::instance_count(SymbolId id) const {
    const auto count = [id](auto& self, const Shapes& shapes) -> std::size_t {
        std::size_t total = 0;
        for (const Shape& shape : shapes) {
            if (const auto* group = std::get_if<GroupGeometry>(&shape.geometry)) {
                total += (group->symbol == id ? 1U : 0U) + self(self, group->children);
            }
        }
        return total;
    };
    std::size_t total = 0;
    for (const Sheet& sheet : sheets_) {
        if (sheet.editing) {
            continue;
        }
        for (const Layer& layer : sheet.layers) {
            total += count(count, layer.shapes);
        }
    }
    return total;
}

std::expected<std::size_t, DocumentError>
Document::add_symbol_sheet(SymbolId id, std::string name, std::string layer_name) {
    const auto symbol = find_symbol(id);
    if (!symbol) {
        return std::unexpected(DocumentError::SymbolNotFound);
    }
    const Shapes originals = symbol->get().shapes;
    const std::size_t index = add_sheet(std::move(name), std::move(layer_name));
    Sheet& sheet = sheets_[index];
    sheet.editing = id;
    for (const Shape& original : originals) {
        sheet.layers.front().shapes.push_back(noted(with_fresh_ids(original)));
    }
    return index;
}

ShapeId Document::allocate_id() {
    return ShapeId{next_shape_id_++};
}

Shape Document::with_fresh_ids(Shape shape) {
    shape.id = allocate_id();
    if (auto* group = std::get_if<GroupGeometry>(&shape.geometry)) {
        group->children.edit_each(
            [this](Shape& child) { child = with_fresh_ids(std::move(child)); });
    }
    return shape;
}

std::expected<void, DocumentError> Document::insert(Shape shape) {
    const std::size_t index = layer_index(current_active_layer()).value_or(0);
    if (current_layers()[index].lock == Lock::Locked) {
        return std::unexpected(DocumentError::LayerLocked);
    }
    std::vector<ShapeId> incoming;
    collect_ids(shape, incoming);
    if (std::ranges::any_of(incoming, [this](ShapeId id) { return id_in_use(id); })) {
        return std::unexpected(DocumentError::DuplicateId);
    }
    note_ids(incoming);
    current_layers()[index].shapes.push_back(std::move(shape));
    return {};
}

std::expected<void, DocumentError> Document::insert_after(ShapeId anchor, Shape shape) {
    const std::optional<Location> location = locate(anchor);
    if (!location) {
        return std::unexpected(DocumentError::ShapeNotFound);
    }
    if (auto editable = check_editable(*location); !editable) {
        return editable;
    }
    std::vector<ShapeId> incoming;
    collect_ids(shape, incoming);
    if (std::ranges::any_of(incoming, [this](ShapeId id) { return id_in_use(id); })) {
        return std::unexpected(DocumentError::DuplicateId);
    }
    note_ids(incoming);
    auto& shapes = current_layers()[location->layer].shapes;
    shapes.insert(
        shapes.begin() + static_cast<std::ptrdiff_t>(location->index) + 1, std::move(shape));
    return {};
}

std::optional<ShapeView> Document::find(ShapeId id) const {
    const std::optional<Location> location = locate(id);
    if (!location) {
        return std::nullopt;
    }
    return std::cref(current_layers()[location->layer].shapes[location->index]);
}

std::optional<LayerId> Document::layer_of(ShapeId id) const {
    const std::optional<Location> location = locate(id);
    if (!location) {
        return std::nullopt;
    }
    return current_layers()[location->layer].id;
}

std::expected<void, DocumentError>
Document::update(ShapeId id, const std::function<void(Shape&)>& edit) {
    const std::optional<Location> location = locate(id);
    if (!location) {
        return std::unexpected(DocumentError::ShapeNotFound);
    }
    if (auto editable = check_editable(*location); !editable) {
        return editable;
    }
    Shape& shape = current_layers()[location->layer].shapes.edit(location->index);
    edit(shape);
    shape.id = id;
    // An edit may bring pieces of its own (a group's new children).
    if (std::holds_alternative<GroupGeometry>(shape.geometry)) {
        std::vector<ShapeId> pieces;
        collect_ids(shape, pieces);
        note_ids(pieces);
    }
    return {};
}

std::expected<void, DocumentError> Document::replace(ShapeId id, Shape replacement) {
    const std::optional<Location> location = locate(id);
    if (!location) {
        return std::unexpected(DocumentError::ShapeNotFound);
    }
    if (auto editable = check_editable(*location); !editable) {
        return editable;
    }
    std::vector<ShapeId> incoming;
    collect_ids(replacement, incoming);
    std::vector<ShapeId> outgoing;
    collect_ids(current_layers()[location->layer].shapes[location->index], outgoing);
    const auto clashes = [&](ShapeId candidate) {
        return id_in_use(candidate) && !contains_id(outgoing, candidate);
    };
    if (std::ranges::any_of(incoming, clashes)) {
        return std::unexpected(DocumentError::DuplicateId);
    }
    note_ids(incoming);
    current_layers()[location->layer].shapes.set(location->index, std::move(replacement));
    return {};
}

std::expected<void, DocumentError> Document::remove(std::span<const ShapeId> ids) {
    for (const ShapeId id : ids) {
        const std::optional<Location> location = locate(id);
        if (!location) {
            return std::unexpected(DocumentError::ShapeNotFound);
        }
        if (auto editable = check_editable(*location); !editable) {
            return editable;
        }
    }
    for (Layer& layer : current_layers()) {
        layer.shapes.erase_if([ids](const Shape& shape) { return contains_id(ids, shape.id); });
    }
    return {};
}

std::expected<void, DocumentError> Document::reorder(std::span<const ShapeId> ids, ZOrder order) {
    for (const ShapeId id : ids) {
        const std::optional<Location> location = locate(id);
        if (!location) {
            return std::unexpected(DocumentError::ShapeNotFound);
        }
        if (auto editable = check_editable(*location); !editable) {
            return editable;
        }
    }
    for (Layer& layer : current_layers()) {
        reorder_shapes(layer.shapes, ids, order);
    }
    return {};
}

std::expected<void, DocumentError>
Document::move_to_layer(std::span<const ShapeId> ids, LayerId layer) {
    const std::optional<std::size_t> target = layer_index(layer);
    if (!target) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    if (current_layers()[*target].lock == Lock::Locked) {
        return std::unexpected(DocumentError::LayerLocked);
    }
    Shapes moving;
    for (const ShapeId id : back_to_front(ids)) {
        if (const std::optional<Location> location = locate(id)) {
            moving.push_back_shared(current_layers()[location->layer].shapes, location->index);
        }
    }
    if (auto removed = remove(ids); !removed) {
        return removed;
    }
    for (std::size_t index = 0; index < moving.size(); ++index) {
        current_layers()[*target].shapes.push_back_shared(moving, index);
    }
    return {};
}

std::expected<void, DocumentError> Document::group(std::span<const ShapeId> ids, ShapeId group_id) {
    const std::vector<ShapeId> ordered = back_to_front(ids);
    if (ordered.size() < MIN_GROUP_MEMBERS) {
        return std::unexpected(DocumentError::NothingToGroup);
    }
    if (id_in_use(group_id)) {
        return std::unexpected(DocumentError::DuplicateId);
    }
    const std::optional<Location> frontmost = locate(ordered.back());
    if (!frontmost) {
        return std::unexpected(DocumentError::ShapeNotFound);
    }
    const Location front = *frontmost;
    std::size_t members_below_front = 0;
    GroupGeometry group;
    for (const ShapeId id : ordered) {
        const std::optional<Location> found = locate(id);
        if (!found) {
            return std::unexpected(DocumentError::ShapeNotFound);
        }
        const Location location = *found;
        if (auto editable = check_editable(location); !editable) {
            return editable;
        }
        if (location.layer == front.layer && location.index < front.index) {
            ++members_below_front;
        }
        group.children.push_back_shared(current_layers()[location.layer].shapes, location.index);
    }
    if (auto removed = remove(ordered); !removed) {
        return removed;
    }
    auto& shapes = current_layers()[front.layer].shapes;
    const auto position = static_cast<std::ptrdiff_t>(front.index - members_below_front);
    shapes.insert(shapes.begin() + position, Shape{group_id, {}, std::move(group), {}, {}, {}, {}});
    note_ids(std::array{group_id});
    return {};
}

std::expected<std::vector<ShapeId>, DocumentError> Document::ungroup(ShapeId id) {
    const std::optional<Location> location = locate(id);
    if (!location) {
        return std::unexpected(DocumentError::ShapeNotFound);
    }
    if (auto editable = check_editable(*location); !editable) {
        return std::unexpected(editable.error());
    }
    auto& shapes = current_layers()[location->layer].shapes;
    const Shape group_shape = shapes[location->index];
    const auto* group = std::get_if<GroupGeometry>(&group_shape.geometry);
    if (group == nullptr) {
        return std::unexpected(DocumentError::NotAGroup);
    }
    std::vector<Shape> children;
    std::vector<ShapeId> child_ids;
    for (const Shape& child : group->children) {
        children.push_back(transformed(child, group_shape.transform));
        child_ids.push_back(child.id);
    }
    shapes.erase(shapes.begin() + static_cast<std::ptrdiff_t>(location->index));
    for (std::size_t offset = 0; offset < children.size(); ++offset) {
        shapes.insert(
            shapes.begin() + static_cast<std::ptrdiff_t>(location->index + offset),
            std::move(children[offset]));
    }
    return child_ids;
}

std::vector<ShapeId> Document::back_to_front(std::span<const ShapeId> ids) const {
    std::vector<std::pair<Location, ShapeId>> located;
    for (const ShapeId id : ids) {
        if (const std::optional<Location> location = locate(id)) {
            located.emplace_back(*location, id);
        }
    }
    std::ranges::sort(located, [](const auto& left, const auto& right) {
        return std::pair{left.first.layer, left.first.index} <
               std::pair{right.first.layer, right.first.index};
    });
    std::vector<ShapeId> ordered;
    ordered.reserve(located.size());
    for (const auto& entry : located) {
        if (ordered.empty() || ordered.back() != entry.second) {
            ordered.push_back(entry.second);
        }
    }
    return ordered;
}

std::optional<ShapeId> Document::shape_at(Point point, double tolerance) const {
    for (const Layer& layer : std::views::reverse(current_layers())) {
        if (!domain::selectable(layer)) {
            continue;
        }
        for (const Shape& shape : std::views::reverse(layer.shapes)) {
            if (domain::selectable(shape) && hits(shape, point, tolerance)) {
                return shape.id;
            }
        }
    }
    return std::nullopt;
}

std::vector<ShapeId> Document::shapes_in(const Rect& area, AreaSelection mode) const {
    std::vector<ShapeId> found;
    for (const Layer& layer : current_layers()) {
        if (!domain::selectable(layer)) {
            continue;
        }
        for (const Shape& shape : layer.shapes) {
            const std::optional<Rect> shape_bounds = bounds(shape);
            if (!domain::selectable(shape) || !shape_bounds) {
                continue;
            }
            bool selected = false;
            switch (mode) {
            case AreaSelection::Enclosed:
                selected = area.contains(*shape_bounds);
                break;
            case AreaSelection::Touching:
                selected = area.intersects(*shape_bounds);
                break;
            }
            if (selected) {
                found.push_back(shape.id);
            }
        }
    }
    return found;
}

std::vector<ShapeId> Document::selectable() const {
    std::vector<ShapeId> found;
    for (const Layer& layer : current_layers()) {
        if (!domain::selectable(layer)) {
            continue;
        }
        for (const Shape& shape : layer.shapes) {
            if (domain::selectable(shape)) {
                found.push_back(shape.id);
            }
        }
    }
    return found;
}

void Document::add_guide(Guide guide) {
    guides_.push_back(guide);
}

std::expected<void, DocumentError> Document::move_guide(std::size_t index, double position) {
    if (index >= guides_.size()) {
        return std::unexpected(DocumentError::GuideNotFound);
    }
    guides_[index].position = position;
    return {};
}

std::expected<void, DocumentError> Document::remove_guide(std::size_t index) {
    if (index >= guides_.size()) {
        return std::unexpected(DocumentError::GuideNotFound);
    }
    guides_.erase(guides_.begin() + static_cast<std::ptrdiff_t>(index));
    return {};
}

std::optional<Document::Location> Document::locate(ShapeId id) const {
    const auto& layers = current_layers();
    const auto at_place = [&layers, id](const Location& place) {
        return place.layer < layers.size() && place.index < layers[place.layer].shapes.size() &&
               layers[place.layer].shapes[place.index].id == id;
    };
    if (const auto found = locations_.places.find(id.value);
        found != locations_.places.end() && at_place(found->second)) {
        return found->second;
    }
    // Not in the cache, or the cache is stale: look the slow way, and refill the cache only
    // when the shape is there (a missing shape says nothing about the cache).
    std::optional<Location> place;
    for (std::size_t layer = 0; layer < layers.size() && !place; ++layer) {
        const auto& shapes = layers[layer].shapes;
        for (std::size_t index = 0; index < shapes.size(); ++index) {
            if (shapes[index].id == id) {
                place = Location{layer, index};
                break;
            }
        }
    }
    if (place) {
        locations_.places.clear();
        for (std::size_t layer = 0; layer < layers.size(); ++layer) {
            for (std::size_t index = 0; index < layers[layer].shapes.size(); ++index) {
                locations_.places.insert_or_assign(
                    layers[layer].shapes[index].id.value, Location{layer, index});
            }
        }
    }
    return place;
}

std::optional<std::size_t> Document::layer_index(LayerId layer) const {
    for (std::size_t index = 0; index < current_layers().size(); ++index) {
        if (current_layers()[index].id == layer) {
            return index;
        }
    }
    return std::nullopt;
}

bool Document::id_in_use(ShapeId id) const {
    if (id.value > id_ceiling_.highest) {
        return false;
    }
    return contains_id(every_id(sheets_), id);
}

Shape Document::noted(Shape shape) {
    std::vector<ShapeId> arrived;
    collect_ids(shape, arrived);
    note_ids(arrived);
    return shape;
}

void Document::note_ids(std::span<const ShapeId> ids) {
    for (const ShapeId id : ids) {
        next_shape_id_ = std::max(next_shape_id_, id.value + 1);
        id_ceiling_.highest = std::max(id_ceiling_.highest, id.value);
    }
}

std::expected<void, DocumentError> Document::check_editable(Location location) const {
    if (current_layers()[location.layer].lock == Lock::Locked) {
        return std::unexpected(DocumentError::LayerLocked);
    }
    return {};
}

} // namespace borba::draw::domain
