#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <vector>

#include "borba/draw/domain/document.hpp"

namespace borba::draw::application {

/// A part of the page whose painting changed.
struct PaintedArea {
    domain::Rect bounds; ///< In page coordinates, outlines not included.
    double reach = 0.0;  ///< How far painted outlines stick out of the bounds.
};

/// Where two states of the page being edited paint differently, so a cached picture of the
/// first can be brought up to date by repainting only those parts. Shapes an edit left alone
/// are the same objects in both states (see `domain::Shapes`), so finding the changes costs a
/// pointer comparison per shape; inside a group whose own look did not change, only the
/// changed pieces count, so bending one leaf of a traced ornament repaints just that leaf.
///
/// @param before the state painted
/// @param hidden_before ids of shapes, at any depth, left out of that painting; sorted
/// @param after the new state
/// @param hidden_after ids of shapes left out of the new painting; sorted
/// @return the areas, in no particular order; nothing when everything has to be repainted
///         (another page, layers added, removed, reordered, shown or hidden, or shapes
///         reordered)
std::optional<std::vector<PaintedArea>> repainted_areas(
    const domain::Document& before,
    std::span<const std::uint64_t> hidden_before,
    const domain::Document& after,
    std::span<const std::uint64_t> hidden_after);

} // namespace borba::draw::application
