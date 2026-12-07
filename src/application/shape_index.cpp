#include "borba/draw/application/shape_index.hpp"

#include <algorithm>
#include <ranges>
#include <utility>
#include <variant>

namespace borba::draw::application {

namespace {

using domain::Shape;

bool unlocked(const domain::Layer& layer, const Shape& shape) {
    return layer.lock == domain::Lock::Unlocked && shape.lock == domain::Lock::Unlocked;
}

} // namespace

double outline_reach(const Shape& shape) {
    double widest = shape.style.stroke ? shape.style.stroke->width : 0.0;
    if (const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        for (const Shape& child : group->children) {
            widest = std::max(widest, outline_reach(child));
        }
    }
    return widest * shape.transform.mean_scale();
}

ShapeIndex::ShapeIndex(const domain::Document& document)
    : ShapeIndex(document, nullptr) {}

ShapeIndex::ShapeIndex(const domain::Document& document, const ShapeIndex& previous)
    : ShapeIndex(document, &previous) {}

ShapeIndex::ShapeIndex(domain::Document document, const ShapeIndex* previous)
    : document_(std::move(document)) {
    for (const domain::Layer& layer : document_.layers()) {
        if (layer.visibility == domain::Visibility::Hidden) {
            continue;
        }
        for (const Shape& shape : layer.shapes) {
            if (shape.visibility == domain::Visibility::Hidden) {
                continue;
            }
            const Measure* measured = measure(shape, previous);
            if (measured == nullptr) {
                continue;
            }
            positions_.emplace(shape.id.value, entries_.size());
            entries_.push_back(
                Entry{shape.id, measured->bounds, measured->reach, unlocked(layer, shape), &shape});
        }
    }
}

const ShapeIndex::Measure* ShapeIndex::measure(const Shape& shape, const ShapeIndex* previous) {
    // The same object as before: an edit left it alone, so its measures (and its pieces') hold.
    if (previous != nullptr) {
        if (const Measure* known = previous->measure_of(shape)) {
            const auto copy = [&](this const auto& self, const Shape& piece) -> void {
                if (const Measure* found = previous->measure_of(piece)) {
                    measures_.insert_or_assign(&piece, *found);
                }
                if (const auto* group = std::get_if<domain::GroupGeometry>(&piece.geometry)) {
                    for (const Shape& child : group->children) {
                        self(child);
                    }
                }
            };
            copy(shape);
            return &measures_.insert_or_assign(&shape, *known).first->second;
        }
    }
    std::optional<domain::Rect> box;
    if (const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        std::optional<domain::Rect> pieces;
        for (const Shape& child : group->children) {
            if (const Measure* piece = measure(child, previous)) {
                pieces = pieces ? pieces->united(piece->bounds) : piece->bounds;
            }
        }
        // Without rotation or skew, the box of the pieces moved with the group is exact: no
        // need to measure every piece again through `domain::bounds`.
        const domain::AffineMatrix matrix = shape.transform.matrix();
        const bool axis_aligned = matrix[1] == 0.0 && matrix[2] == 0.0;
        if (group->clip == domain::ClipMode::None && axis_aligned) {
            if (pieces) {
                box = domain::transformed_bounds(*pieces, shape.transform);
            }
        } else {
            box = domain::bounds(shape);
        }
    } else {
        box = domain::bounds(shape);
    }
    if (!box) {
        return nullptr;
    }
    // Half the widest outline sticks out of the bounds; markers reach further.
    return &measures_.insert_or_assign(&shape, Measure{*box, outline_reach(shape)}).first->second;
}

const ShapeIndex::Measure* ShapeIndex::measure_of(const Shape& shape) const {
    const auto found = measures_.find(&shape);
    return found == measures_.end() ? nullptr : &found->second;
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
