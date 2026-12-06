#pragma once

#include <span>

#include "borba/draw/domain/document.hpp"

/// Documents cut out of another one, to export a part of it with the same exporters.
namespace borba::draw::domain {

/// A one-page document holding only the given shapes, the page fitted around them.
/// @param document the source document
/// @param ids the shapes kept (top-level shapes of the active page)
/// @param margin empty space kept around the shapes, in millimetres
std::optional<Document>
excerpt_of_shapes(const Document& document, std::span<const ShapeId> ids, double margin);

/// The active page with only one layer shown.
/// @param document the source document
/// @param layer the layer kept
std::optional<Document> excerpt_of_layer(const Document& document, LayerId layer);

} // namespace borba::draw::domain
