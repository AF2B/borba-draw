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

bool selectable(const Shape& shape) {
    return shape.visibility == Visibility::Visible && shape.lock == Lock::Unlocked;
}

bool selectable(const Layer& layer) {
    return layer.visibility == Visibility::Visible && layer.lock == Lock::Unlocked;
}

bool contains_id(std::span<const ShapeId> ids, ShapeId id) {
    return std::ranges::find(ids, id) != ids.end();
}

void raise_marked(std::vector<Shape>& shapes, std::span<const ShapeId> ids) {
    for (std::size_t index = shapes.size(); index-- > 1;) {
        const bool lower_marked = contains_id(ids, shapes[index - 1].id);
        const bool upper_marked = contains_id(ids, shapes[index].id);
        if (lower_marked && !upper_marked) {
            std::swap(shapes[index - 1], shapes[index]);
        }
    }
}

void lower_marked(std::vector<Shape>& shapes, std::span<const ShapeId> ids) {
    for (std::size_t index = 1; index < shapes.size(); ++index) {
        const bool lower_marked = contains_id(ids, shapes[index - 1].id);
        const bool upper_marked = contains_id(ids, shapes[index].id);
        if (upper_marked && !lower_marked) {
            std::swap(shapes[index - 1], shapes[index]);
        }
    }
}

void reorder_shapes(std::vector<Shape>& shapes, std::span<const ShapeId> ids, ZOrder order) {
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
        std::ranges::stable_partition(shapes, std::not_fn(marked));
        break;
    case ZOrder::ToBack:
        std::ranges::stable_partition(shapes, marked);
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

Document::Document(
    PageSize page, std::vector<Layer> layers, std::vector<Guide> guides, LayerId active)
    : page_(page)
    , layers_(std::move(layers))
    , guides_(std::move(guides))
    , active_layer_(active) {
    for (const ShapeId id : all_ids(layers_)) {
        next_shape_id_ = std::max(next_shape_id_, id.value + 1);
    }
    for (const Layer& layer : layers_) {
        next_layer_id_ = std::max(next_layer_id_, layer.id.value + 1);
    }
}

Document Document::create(PageSize page, std::string layer_name) {
    const LayerId first{1};
    return Document{page, {Layer{first, std::move(layer_name), {}, {}, {}}}, {}, first};
}

std::expected<Document, DocumentError> Document::restore(
    PageSize page, std::vector<Layer> layers, std::vector<Guide> guides, LayerId active) {
    if (layers.empty()) {
        return std::unexpected(DocumentError::NoLayers);
    }
    if (std::ranges::none_of(layers, [active](const Layer& layer) { return layer.id == active; })) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    std::vector<ShapeId> ids = all_ids(layers);
    std::ranges::sort(ids);
    if (std::ranges::adjacent_find(ids) != ids.end()) {
        return std::unexpected(DocumentError::DuplicateId);
    }
    std::set<LayerId> layer_ids;
    for (const Layer& layer : layers) {
        if (!layer_ids.insert(layer.id).second) {
            return std::unexpected(DocumentError::DuplicateId);
        }
    }
    return Document{page, std::move(layers), std::move(guides), active};
}

void Document::set_page(PageSize page) {
    page_ = page;
}

std::expected<void, DocumentError> Document::activate_layer(LayerId layer) {
    if (!layer_index(layer)) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    active_layer_ = layer;
    return {};
}

LayerId Document::add_layer(std::string name) {
    const LayerId id{next_layer_id_++};
    layers_.push_back(Layer{id, std::move(name), {}, {}, {}});
    active_layer_ = id;
    return id;
}

std::expected<void, DocumentError> Document::remove_layer(LayerId layer) {
    const std::optional<std::size_t> index = layer_index(layer);
    if (!index) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    if (layers_.size() == 1) {
        return std::unexpected(DocumentError::LastLayer);
    }
    layers_.erase(layers_.begin() + static_cast<std::ptrdiff_t>(*index));
    if (active_layer_ == layer) {
        active_layer_ = layers_[std::min(*index, layers_.size() - 1)].id;
    }
    return {};
}

std::expected<void, DocumentError> Document::rename_layer(LayerId layer, std::string name) {
    const std::optional<std::size_t> index = layer_index(layer);
    if (!index) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    layers_[*index].name = std::move(name);
    return {};
}

std::expected<void, DocumentError>
Document::set_layer_visibility(LayerId layer, Visibility visibility) {
    const std::optional<std::size_t> index = layer_index(layer);
    if (!index) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    layers_[*index].visibility = visibility;
    return {};
}

std::expected<void, DocumentError> Document::set_layer_lock(LayerId layer, Lock lock) {
    const std::optional<std::size_t> index = layer_index(layer);
    if (!index) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    layers_[*index].lock = lock;
    return {};
}

std::expected<void, DocumentError> Document::reorder_layer(LayerId layer, ZOrder order) {
    const std::optional<std::size_t> index = layer_index(layer);
    if (!index) {
        return std::unexpected(DocumentError::LayerNotFound);
    }
    move_item(layers_, *index, order);
    return {};
}

ShapeId Document::allocate_id() {
    return ShapeId{next_shape_id_++};
}

Shape Document::with_fresh_ids(Shape shape) {
    shape.id = allocate_id();
    if (auto* group = std::get_if<GroupGeometry>(&shape.geometry)) {
        for (Shape& child : group->children) {
            child = with_fresh_ids(std::move(child));
        }
    }
    return shape;
}

std::expected<void, DocumentError> Document::insert(Shape shape) {
    const std::size_t index = layer_index(active_layer_).value_or(0);
    if (layers_[index].lock == Lock::Locked) {
        return std::unexpected(DocumentError::LayerLocked);
    }
    std::vector<ShapeId> incoming;
    collect_ids(shape, incoming);
    if (std::ranges::any_of(incoming, [this](ShapeId id) { return id_in_use(id); })) {
        return std::unexpected(DocumentError::DuplicateId);
    }
    for (const ShapeId id : incoming) {
        next_shape_id_ = std::max(next_shape_id_, id.value + 1);
    }
    layers_[index].shapes.push_back(std::move(shape));
    return {};
}

std::optional<ShapeView> Document::find(ShapeId id) const {
    const std::optional<Location> location = locate(id);
    if (!location) {
        return std::nullopt;
    }
    return std::cref(layers_[location->layer].shapes[location->index]);
}

std::optional<LayerId> Document::layer_of(ShapeId id) const {
    const std::optional<Location> location = locate(id);
    if (!location) {
        return std::nullopt;
    }
    return layers_[location->layer].id;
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
    Shape& shape = layers_[location->layer].shapes[location->index];
    edit(shape);
    shape.id = id;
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
    collect_ids(layers_[location->layer].shapes[location->index], outgoing);
    const auto clashes = [&](ShapeId candidate) {
        return id_in_use(candidate) && !contains_id(outgoing, candidate);
    };
    if (std::ranges::any_of(incoming, clashes)) {
        return std::unexpected(DocumentError::DuplicateId);
    }
    for (const ShapeId incoming_id : incoming) {
        next_shape_id_ = std::max(next_shape_id_, incoming_id.value + 1);
    }
    layers_[location->layer].shapes[location->index] = std::move(replacement);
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
    for (Layer& layer : layers_) {
        std::erase_if(
            layer.shapes, [ids](const Shape& shape) { return contains_id(ids, shape.id); });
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
    for (Layer& layer : layers_) {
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
    if (layers_[*target].lock == Lock::Locked) {
        return std::unexpected(DocumentError::LayerLocked);
    }
    std::vector<Shape> moving;
    for (const ShapeId id : back_to_front(ids)) {
        if (const std::optional<Location> location = locate(id)) {
            moving.push_back(layers_[location->layer].shapes[location->index]);
        }
    }
    if (auto removed = remove(ids); !removed) {
        return removed;
    }
    std::ranges::move(moving, std::back_inserter(layers_[*target].shapes));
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
        group.children.push_back(layers_[location.layer].shapes[location.index]);
    }
    if (auto removed = remove(ordered); !removed) {
        return removed;
    }
    auto& shapes = layers_[front.layer].shapes;
    const auto position = static_cast<std::ptrdiff_t>(front.index - members_below_front);
    shapes.insert(shapes.begin() + position, Shape{group_id, {}, std::move(group), {}, {}, {}, {}});
    next_shape_id_ = std::max(next_shape_id_, group_id.value + 1);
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
    auto& shapes = layers_[location->layer].shapes;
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
    const auto position = shapes.begin() + static_cast<std::ptrdiff_t>(location->index);
    shapes.insert(shapes.erase(position), children.begin(), children.end());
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
    for (const Layer& layer : std::views::reverse(layers_)) {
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
    for (const Layer& layer : layers_) {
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
    for (const Layer& layer : layers_) {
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
    for (std::size_t layer = 0; layer < layers_.size(); ++layer) {
        const auto& shapes = layers_[layer].shapes;
        for (std::size_t index = 0; index < shapes.size(); ++index) {
            if (shapes[index].id == id) {
                return Location{layer, index};
            }
        }
    }
    return std::nullopt;
}

std::optional<std::size_t> Document::layer_index(LayerId layer) const {
    for (std::size_t index = 0; index < layers_.size(); ++index) {
        if (layers_[index].id == layer) {
            return index;
        }
    }
    return std::nullopt;
}

bool Document::id_in_use(ShapeId id) const {
    return contains_id(all_ids(layers_), id);
}

std::expected<void, DocumentError> Document::check_editable(Location location) const {
    if (layers_[location.layer].lock == Lock::Locked) {
        return std::unexpected(DocumentError::LayerLocked);
    }
    return {};
}

} // namespace borba::draw::domain
