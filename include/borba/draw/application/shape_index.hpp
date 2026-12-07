#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "borba/draw/domain/document.hpp"

namespace borba::draw::application {

/// How far a shape's painted outlines stick out of its bounds: half its widest outline, its
/// children included, in the coordinates of its parent.
/// @param shape the shape measured
double outline_reach(const domain::Shape& shape);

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

    /// @param document the document indexed; the index keeps its own (shared, cheap) copy
    explicit ShapeIndex(const domain::Document& document);

    /// Indexes a new state of a document, reusing the bounds of every shape an edit left alone
    /// (still the same object, see `domain::Shapes`): after an edit only the changed shapes are
    /// measured again.
    /// @param document the document indexed
    /// @param previous the index of an earlier state of it
    ShapeIndex(const domain::Document& document, const ShapeIndex& previous);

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

    /// Where a shape of the indexed state paints, in its parent's coordinates.
    struct Measure {
        domain::Rect bounds; ///< Outlines not included.
        double reach = 0.0;  ///< How far painted outlines stick out of the bounds.
    };

    /// The measure of any shape of the indexed state, the pieces inside groups included, so
    /// painting can skip pieces out of sight one by one.
    /// @param shape a shape of the indexed document itself (not a copy)
    /// @return nothing for a shape of another state, a hidden one or one without bounds
    [[nodiscard]] const Measure* measure_of(const domain::Shape& shape) const;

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
    ShapeIndex(domain::Document document, const ShapeIndex* previous);
    /// Measures a shape and, for a group, every piece inside it, reusing what `previous` knew.
    const Measure* measure(const domain::Shape& shape, const ShapeIndex* previous);

    /// Keeps every indexed shape alive, so `Entry::shape` stays valid and a shape object of
    /// an earlier state can never be mistaken for a new one at the same address.
    domain::Document document_;
    std::vector<Entry> entries_;
    std::unordered_map<std::uint64_t, std::size_t> positions_;
    /// Keyed by the shape object, which `document_` keeps alive.
    std::unordered_map<const domain::Shape*, Measure> measures_;
};

} // namespace borba::draw::application
