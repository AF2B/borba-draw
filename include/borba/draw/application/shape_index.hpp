#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "borba/draw/domain/document.hpp"

namespace borba::draw::application {

/// The top-level shapes of the page being edited, with their bounds worked out once per
/// document state. Clicks, area selection, snapping and painting look at these boxes first and
/// at the geometry only for the few shapes a box lets through: on a traced ornament of
/// thousands of shapes that is the difference between a click taking 40 ms and well under one.
class ShapeIndex {
public:
    /// A shape of a visible layer that is not hidden.
    struct Entry {
        domain::ShapeId id;
        domain::Rect bounds;     ///< In page coordinates, outlines not included.
        double reach = 0.0;      ///< How far painted outlines stick out of the bounds.
        bool selectable = false; ///< Neither it nor its layer is locked.
        const domain::Shape* shape = nullptr;
    };

    /// @param document the document indexed, which must outlive the index unchanged
    explicit ShapeIndex(const domain::Document& document);

    /// Every indexed shape, back to front.
    [[nodiscard]] std::span<const Entry> entries() const {
        return entries_;
    }

    /// The bounds of a shape, outlines not included; nothing for a hidden or unknown shape.
    /// @param id the shape
    [[nodiscard]] std::optional<domain::Rect> bounds_of(domain::ShapeId id) const;

    /// The entry of a shape; nothing for a hidden or unknown shape.
    /// @param id the shape
    [[nodiscard]] const Entry* find(domain::ShapeId id) const;

    /// The frontmost selectable shape under a point, as `Document::shape_at` finds it.
    /// @param point where the click lands
    /// @param tolerance how far from an outline still counts, in millimetres
    [[nodiscard]] std::optional<domain::ShapeId>
    shape_at(domain::Point point, double tolerance) const;

    /// Selectable shapes an area selects, as `Document::shapes_in` finds them.
    /// @param area the area
    /// @param mode enclosed or touching
    [[nodiscard]] std::vector<domain::ShapeId>
    shapes_in(const domain::Rect& area, domain::AreaSelection mode) const;

private:
    std::vector<Entry> entries_;
    std::unordered_map<std::uint64_t, std::size_t> positions_;
};

} // namespace borba::draw::application
