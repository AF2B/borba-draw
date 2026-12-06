#include "borba/draw/application/shape_index.hpp"

#include <algorithm>
#include <ranges>
#include <variant>

namespace borba::draw::application {

namespace {

using domain::Shape;

/// The widest outline in a shape, its children included, in the shape's parent coordinates.
double widest_outline(const Shape& shape) {
    double widest = shape.style.stroke ? shape.style.stroke->width : 0.0;
    if (const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        for (const Shape& child : group->children) {
            widest = std::max(widest, widest_outline(child));
        }
    }
    return widest * shape.transform.mean_scale();
}

bool unlocked(const domain::Layer& layer, const Shape& shape) {
    return layer.lock == domain::Lock::Unlocked && shape.lock == domain::Lock::Unlocked;
}

} // namespace

ShapeIndex::ShapeIndex(const domain::Document& document) {
    for (const domain::Layer& layer : document.layers()) {
        if (layer.visibility == domain::Visibility::Hidden) {
            continue;
        }
        for (const Shape& shape : layer.shapes) {
            if (shape.visibility == domain::Visibility::Hidden) {
                continue;
            }
            const auto box = domain::bounds(shape);
            if (!box) {
                continue;
            }
            positions_.emplace(shape.id.value, entries_.size());
            // Half the widest outline sticks out of the bounds; markers reach further.
            entries_.push_back(
                Entry{shape.id, *box, widest_outline(shape), unlocked(layer, shape), &shape});
        }
    }
}

std::optional<domain::Rect> ShapeIndex::bounds_of(domain::ShapeId id) const {
    const auto found = positions_.find(id.value);
    if (found == positions_.end()) {
        return std::nullopt;
    }
    return entries_[found->second].bounds;
}

const ShapeIndex::Entry* ShapeIndex::find(domain::ShapeId id) const {
    const auto found = positions_.find(id.value);
    return found == positions_.end() ? nullptr : &entries_[found->second];
}

std::optional<domain::ShapeId> ShapeIndex::shape_at(domain::Point point, double tolerance) const {
    for (const Entry& entry : std::views::reverse(entries_)) {
        if (!entry.selectable || !entry.bounds.inflated(tolerance + entry.reach).contains(point)) {
            continue;
        }
        if (domain::hits(*entry.shape, point, tolerance)) {
            return entry.id;
        }
    }
    return std::nullopt;
}

std::vector<domain::ShapeId>
ShapeIndex::shapes_in(const domain::Rect& area, domain::AreaSelection mode) const {
    std::vector<domain::ShapeId> found;
    for (const Entry& entry : entries_) {
        if (!entry.selectable) {
            continue;
        }
        bool selected = false;
        switch (mode) {
        case domain::AreaSelection::Enclosed:
            selected = area.contains(entry.bounds);
            break;
        case domain::AreaSelection::Touching:
            selected = area.intersects(entry.bounds);
            break;
        }
        if (selected) {
            found.push_back(entry.id);
        }
    }
    return found;
}

} // namespace borba::draw::application
