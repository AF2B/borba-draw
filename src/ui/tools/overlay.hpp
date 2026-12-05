#pragma once

#include <QColor>
#include <QPainter>
#include <QPen>

#include "borba/draw/domain/shape.hpp"
#include "borba/draw/ui/view.hpp"

/// Drawing helpers shared by the tools for their on-screen feedback (screen pixels).
namespace borba::draw::ui::overlay {

/// Side of a selection handle.
inline constexpr double HANDLE_SIZE_PX = 8.0;
/// Side of a path node marker.
inline constexpr double NODE_SIZE_PX = 7.0;
/// Side of a Bézier handle marker.
inline constexpr double CONTROL_SIZE_PX = 7.0;
/// How far from a handle or node a click still grabs it.
inline constexpr double PICK_RADIUS_PX = 7.0;
/// Below this drag distance a press and release is a click.
inline constexpr double CLICK_SLOP_PX = 3.0;
/// How far above the selection the rotation handle sits.
inline constexpr double ROTATE_HANDLE_OFFSET_PX = 22.0;
/// Constrained angles snap to multiples of this.
inline constexpr double ANGLE_STEP_DEGREES = 15.0;

/// One-pixel Electric Blue pen.
QPen accent_pen();

/// One-pixel dashed Electric Blue pen.
QPen dashed_pen();

/// @param painter the canvas painter
/// @param center centre of the marker
/// @param size side, in pixels
/// @param fill inside colour
void square(QPainter& painter, QPointF center, double size, const QColor& fill);

/// A square turned 45 degrees.
/// @param painter the canvas painter
/// @param center centre of the marker
/// @param size side, in pixels
/// @param fill inside colour
void diamond(QPainter& painter, QPointF center, double size, const QColor& fill);

/// @param view the canvas view
/// @param rect a document rectangle
QRectF on_screen(const ViewTransform& view, const domain::Rect& rect);

/// Paints a shape that is not in the document yet, as it will look.
/// @param painter the canvas painter
/// @param view the canvas view
/// @param shape the shape
void draft(QPainter& painter, const ViewTransform& view, const domain::Shape& shape);

/// Whether two screen points are within the pick radius.
/// @param first one point
/// @param second the other
bool near(QPointF first, QPointF second);

/// The angle constrained to multiples of ANGLE_STEP_DEGREES.
/// @param radians the angle
double constrained_angle(double radians);

} // namespace borba::draw::ui::overlay
