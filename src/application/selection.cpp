#include "borba/draw/application/selection.hpp"

#include <algorithm>

namespace borba::draw::application {

bool Selection::contains(domain::ShapeId id) const {
    return std::ranges::find(ids_, id) != ids_.end();
}

void Selection::set(std::span<const domain::ShapeId> ids) {
    const std::vector<domain::ShapeId> incoming(ids.begin(), ids.end());
    ids_.clear();
    ids_.reserve(incoming.size());
    for (const domain::ShapeId id : incoming) {
        if (!contains(id)) {
            ids_.push_back(id);
        }
    }
}

void Selection::toggle(domain::ShapeId id) {
    if (contains(id)) {
        std::erase(ids_, id);
    } else {
        ids_.push_back(id);
    }
}

void Selection::clear() {
    ids_.clear();
}

void Selection::retain_selectable(const domain::Document& document) {
    const std::vector<domain::ShapeId> selectable = document.selectable();
    std::erase_if(ids_, [&selectable](domain::ShapeId id) {
        return std::ranges::find(selectable, id) == selectable.end();
    });
}

} // namespace borba::draw::application
