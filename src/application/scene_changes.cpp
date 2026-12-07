#include "borba/draw/application/scene_changes.hpp"

#include <algorithm>
#include <iterator>
#include <unordered_map>
#include <variant>

#include "borba/draw/application/shape_index.hpp"

namespace borba::draw::application {

namespace {

using domain::Shape;

/// Collects the page areas of changed shapes.
class Changes {
public:
    void add(const Shape& shape, const domain::Transform& parent_to_page) {
        const auto box = domain::bounds(shape);
        if (!box) {
            return;
        }
        areas_.push_back(
            PaintedArea{
                domain::transformed_bounds(*box, parent_to_page),
                outline_reach(shape) * parent_to_page.mean_scale()});
    }

    /// Compares two states of one shape, at the same place in the drawing.
    void compare(const Shape& before, const Shape& after, const domain::Transform& parent_to_page) {
        if (&before == &after) {
            return; // Left alone by the edit: the very same object.
        }
        if (same_frame(before, after)) {
            const auto& old_children = std::get<domain::GroupGeometry>(before.geometry).children;
            const auto& new_children = std::get<domain::GroupGeometry>(after.geometry).children;
            const domain::Transform own = after.transform.then(parent_to_page);
            for (std::size_t index = 0; index < new_children.size(); ++index) {
                compare(old_children[index], new_children[index], own);
            }
            return;
        }
        add(before, parent_to_page);
        add(after, parent_to_page);
    }

    [[nodiscard]] std::vector<PaintedArea> take() {
        return std::move(areas_);
    }

private:
    /// Both are the same plain group, painted the same way, with the same children in the same
    /// order: then only the children that changed need repainting.
    static bool same_frame(const Shape& before, const Shape& after) {
        const auto* old_group = std::get_if<domain::GroupGeometry>(&before.geometry);
        const auto* new_group = std::get_if<domain::GroupGeometry>(&after.geometry);
        if (old_group == nullptr || new_group == nullptr || before.id != after.id ||
            before.transform != after.transform || before.style != after.style ||
            before.visibility != after.visibility || old_group->clip != new_group->clip ||
            new_group->clip != domain::ClipMode::None ||
            old_group->children.size() != new_group->children.size()) {
            return false;
        }
        return std::ranges::equal(
            old_group->children, new_group->children, {}, &Shape::id, &Shape::id);
    }

    std::vector<PaintedArea> areas_;
};

/// Adds the areas of the shapes, at any depth, whose ids are in `ids` (sorted).
void add_listed(
    const domain::Document& document, std::span<const std::uint64_t> ids, Changes& changes) {
    if (ids.empty()) {
        return;
    }
    const auto visit = [&](this const auto& self,
                           const Shape& shape,
                           const domain::Transform& parent_to_page) -> void {
        if (std::ranges::binary_search(ids, shape.id.value)) {
            changes.add(shape, parent_to_page);
            return;
        }
        if (const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
            const domain::Transform own = shape.transform.then(parent_to_page);
            for (const Shape& child : group->children) {
                self(child, own);
            }
        }
    };
    for (const domain::Layer& layer : document.layers()) {
        for (const Shape& shape : layer.shapes) {
            visit(shape, {});
        }
    }
}

/// Compares the shapes of one layer in two states; false when they were reordered.
bool compare_layer(const domain::Layer& before, const domain::Layer& after, Changes& changes) {
    std::unordered_map<std::uint64_t, std::size_t> old_positions;
    old_positions.reserve(before.shapes.size());
    for (std::size_t index = 0; index < before.shapes.size(); ++index) {
        old_positions.emplace(before.shapes[index].id.value, index);
    }
    std::vector<bool> kept(before.shapes.size(), false);
    std::size_t last_position = 0;
    bool first = true;
    for (const Shape& shape : after.shapes) {
        const auto found = old_positions.find(shape.id.value);
        if (found == old_positions.end()) {
            changes.add(shape, {}); // Added.
            continue;
        }
        if (!first && found->second < last_position) {
            return false; // Reordered: what overlaps what changed everywhere.
        }
        first = false;
        last_position = found->second;
        kept[found->second] = true;
        changes.compare(before.shapes[found->second], shape, {});
    }
    for (std::size_t index = 0; index < before.shapes.size(); ++index) {
        if (!kept[index]) {
            changes.add(before.shapes[index], {}); // Removed.
        }
    }
    return true;
}

} // namespace

std::optional<std::vector<PaintedArea>> repainted_areas(
    const domain::Document& before,
    std::span<const std::uint64_t> hidden_before,
    const domain::Document& after,
    std::span<const std::uint64_t> hidden_after) {
    const auto old_layers = before.layers();
    const auto new_layers = after.layers();
    if (before.active_sheet() != after.active_sheet() || old_layers.size() != new_layers.size()) {
        return std::nullopt;
    }
    Changes changes;
    for (std::size_t index = 0; index < new_layers.size(); ++index) {
        const domain::Layer& old_layer = old_layers[index];
        const domain::Layer& new_layer = new_layers[index];
        if (old_layer.id != new_layer.id || old_layer.visibility != new_layer.visibility ||
            !compare_layer(old_layer, new_layer, changes)) {
            return std::nullopt;
        }
    }
    // Shapes shown or hidden by a preview change too, wherever they are in either state.
    std::vector<std::uint64_t> toggled;
    std::ranges::set_symmetric_difference(hidden_before, hidden_after, std::back_inserter(toggled));
    add_listed(before, toggled, changes);
    add_listed(after, toggled, changes);
    return changes.take();
}

} // namespace borba::draw::application
