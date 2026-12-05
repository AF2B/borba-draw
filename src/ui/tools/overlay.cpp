#include "tools/overlay.hpp"

#include <QLineF>
#include <cmath>

#include "borba/draw/infra/renderer.hpp"
#include "borba/draw/ui/theme.hpp"

namespace borba::draw::ui::overlay {

namespace {

constexpr qreal DASH_PX = 4.0;
constexpr qreal GAP_PX = 3.0;
constexpr double EIGHTH_TURN_DEGREES = 45.0;

} // namespace

QPen accent_pen() {
    QPen pen{theme::qt(domain::brand::ELECTRIC_BLUE)};
    pen.setCosmetic(true);
    pen.setWidthF(1.0);
    return pen;
}

QPen dashed_pen() {
    QPen pen = accent_pen();
    pen.setDashPattern({DASH_PX, GAP_PX});
    return pen;
}

void square(QPainter& painter, QPointF center, double size, const QColor& fill) {
    painter.save();
    painter.setPen(accent_pen());
    painter.setBrush(fill);
    const double half = size * domain::HALFWAY;
    painter.drawRect(QRectF{center.x() - half, center.y() - half, size, size});
    painter.restore();
}

void diamond(QPainter& painter, QPointF center, double size, const QColor& fill) {
    painter.save();
    painter.translate(center);
    painter.rotate(EIGHTH_TURN_DEGREES);
    square(painter, {}, size, fill);
    painter.restore();
}

QRectF on_screen(const ViewTransform& view, const domain::Rect& rect) {
    return QRectF{view.to_screen(rect.min), view.to_screen(rect.max)};
}

void draft(QPainter& painter, const ViewTransform& view, const domain::Shape& shape) {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(view.qt(), true);
    infra::paint_shape(painter, shape);
    painter.restore();
}

bool near(QPointF first, QPointF second) {
    return QLineF{first, second}.length() <= PICK_RADIUS_PX;
}

double constrained_angle(double radians) {
    const double step = domain::Angle::from_degrees(ANGLE_STEP_DEGREES).radians;
    return std::round(radians / step) * step;
}

} // namespace borba::draw::ui::overlay
