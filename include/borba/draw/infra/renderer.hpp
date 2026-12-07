#pragma once

#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QRegion>
#include <functional>
#include <memory>

#include "borba/draw/domain/document.hpp"

/// Painting of documents with `QPainter`: the canvas and every export share it, so what is
/// exported is exactly what is seen.
namespace borba::draw::infra {

/// Paints one shape and, for a group, its children; hidden shapes paint nothing.
/// @param painter the painter, in the coordinates of the shape's parent
/// @param shape the shape painted
void paint_shape(QPainter& painter, const domain::Shape& shape);

/// Decides whether a shape is painted, before any work is spent on it: shapes out of sight, or
/// shown by a preview instead, are skipped. It is asked of every shape, the children of groups
/// included, so one piece of a group can be left out; it gets the shape and the map from the
/// shape's parent coordinates to the painted device, to tell where on screen the shape lands.
using ShapeFilter = std::function<bool(const domain::Shape&, const QTransform&)>;

/// Paints the visible layers of the active page, back to front, keeping only the shapes
/// `include` accepts.
/// @param painter the painter, in page millimetres
/// @param document the document painted
/// @param include which shapes are painted; a group left out takes its children with it
void paint_layers(QPainter& painter, const domain::Document& document, const ShapeFilter& include);

/// The wireframe of the shapes `include` accepts.
/// @param painter the painter, in page millimetres
/// @param document the document painted
/// @param include which shapes are painted; a group left out takes its children with it
void paint_wireframe(
    QPainter& painter, const domain::Document& document, const ShapeFilter& include);

/// The wireframe of one shape.
/// @param painter the painter, in the coordinates of the shape's parent
/// @param shape the shape painted
void paint_wireframe_shape(QPainter& painter, const domain::Shape& shape);

/// The wireframe of one shape, keeping only the pieces `include` accepts.
/// @param painter the painter, in the coordinates of the shape's parent
/// @param shape the shape painted
/// @param include which shapes are painted, the children of groups included
void paint_wireframe_shape(
    QPainter& painter, const domain::Shape& shape, const ShapeFilter& include);

/// Paints every visible layer of the active page, back to front.
/// @param painter the painter, in page millimetres
/// @param document the document painted
void paint_layers(QPainter& painter, const domain::Document& document);

/// Paints every visible layer of one page, back to front.
/// @param painter the painter, in page millimetres
/// @param sheet the page painted
void paint_sheet(QPainter& painter, const domain::Sheet& sheet);

/// Paints every visible shape of the active page as a hairline outline, without fills,
/// strokes or pictures (an image shows as its frame): the wireframe view, which shows exactly
/// the lines a cutting machine follows.
/// @param painter the painter, in page millimetres
/// @param document the document painted
void paint_wireframe(QPainter& painter, const domain::Document& document);

/// How many threads painting may use: half the cores, so the rest of the machine stays
/// responsive, and at least one.
int painting_threads();

/// Paints an image in horizontal strips, several at once, each on its own thread and straight
/// into the image's memory. The painting must be safe to run on several threads (no text: the
/// font machinery is not), and must only read shared data.
/// @param image the image painted; it must not be shared with another `QImage` while painting
/// @param threads how many strips are painted at once; 1 paints everything on this thread
/// @param paint paints one strip: gets a painter whose user space is the image's (logical
///        pixels) and the strip, in the painter's device coordinates
void paint_in_strips(
    QImage& image,
    int threads,
    const std::function<void(QPainter& painter, const QRegion& strip)>& paint);

/// Paints the page as a sheet of paper.
/// @param painter the painter, in page millimetres
/// @param page the page size
void paint_paper(QPainter& painter, domain::PageSize page);

/// The outline of a shape in its parent's coordinates, as filled by the renderer.
/// @param shape the shape
QPainterPath shape_outline(const domain::Shape& shape);

/// The pixels of an image, decoded once and kept while the image is alive and recently
/// painted, within a memory budget.
/// @param data the encoded image
QImage decoded(const std::shared_ptr<const domain::ImageData>& data);

/// Memory held by decoded pictures, in bytes: at most 512 MB, or the single newest picture
/// when it is larger on its own.
qsizetype decoded_image_bytes();

/// Label of a dimension: its length in millimetres, one decimal.
/// @param dimension the dimension
QString dimension_label(const domain::DimensionGeometry& dimension);

} // namespace borba::draw::infra
