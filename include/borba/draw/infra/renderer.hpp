#pragma once

#include <QPainter>

#include "borba/draw/domain/document.hpp"

/// Painting of documents with `QPainter`: the canvas and every export share it, so what is
/// exported is exactly what is seen.
namespace borba::draw::infra {

/// Paints one shape and, for a group, its children; hidden shapes paint nothing.
/// @param painter the painter, in the coordinates of the shape's parent
/// @param shape the shape painted
void paint_shape(QPainter& painter, const domain::Shape& shape);

/// Paints every visible layer, back to front.
/// @param painter the painter, in page millimetres
/// @param document the document painted
void paint_layers(QPainter& painter, const domain::Document& document);

/// Paints the page as a sheet of paper.
/// @param painter the painter, in page millimetres
/// @param page the page size
void paint_paper(QPainter& painter, domain::PageSize page);

} // namespace borba::draw::infra
