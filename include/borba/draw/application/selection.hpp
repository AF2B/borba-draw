#pragma once

#include <span>
#include <vector>

#include "borba/draw/domain/document.hpp"

namespace borba::draw::application {

/// The shapes the next edit applies to, in the order they were picked.
class Selection {
public:
    [[nodiscard]] std::span<const domain::ShapeId> ids() const {
        return ids_;
    }

    [[nodiscard]] bool empty() const {
        return ids_.empty();
    }

    [[nodiscard]] std::size_t size() const {
        return ids_.size();
    }

    /// @param id the shape looked up
    [[nodiscard]] bool contains(domain::ShapeId id) const;

    /// Replaces the selection; repeated ids are kept once.
    /// @param ids the new selection
    void set(std::span<const domain::ShapeId> ids);

    /// Adds the shape, or removes it when it is already selected.
    /// @param id the shape toggled
    void toggle(domain::ShapeId id);

    void clear();

    /// Drops ids the document no longer has or can no longer select.
    /// @param document the document the ids belong to
    void retain_selectable(const domain::Document& document);

private:
    std::vector<domain::ShapeId> ids_;
};

} // namespace borba::draw::application
