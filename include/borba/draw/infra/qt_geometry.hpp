#pragma once

#include <QColor>
#include <QPainterPath>
#include <QPointF>
#include <QRectF>
#include <QTransform>

#include "borba/draw/domain/color.hpp"
#include "borba/draw/domain/geometry.hpp"
#include "borba/draw/domain/path.hpp"

/// Conversions between domain values and their Qt counterparts.
namespace borba::draw::infra {

/// @param point a domain point
QPointF to_qt(domain::Point point);

/// @param rect a domain rectangle
QRectF to_qt(const domain::Rect& rect);

/// @param transform a domain map
QTransform to_qt(const domain::Transform& transform);

/// @param color a domain colour
QColor to_qt(domain::Color color);

/// Non-zero filled Qt path with the same sub-paths.
/// @param path a domain path
QPainterPath to_qt(const domain::Path& path);

/// @param point a Qt point
domain::Point from_qt(QPointF point);

/// @param rect a Qt rectangle
domain::Rect from_qt(const QRectF& rect);

/// @param color a Qt colour
domain::Color from_qt(const QColor& color);

/// Sub-paths that end where they start come back closed.
/// @param path a Qt path
domain::Path from_qt(const QPainterPath& path);

} // namespace borba::draw::infra
