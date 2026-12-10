#include "tools/overlay.hpp"

#include <QLineF>
#include <QPainter>
#include <QPixmap>
#include <cmath>
#include <numbers>

#include "borba/draw/infra/renderer.hpp"
#include "borba/draw/ui/theme.hpp"

namespace borba::draw::ui::overlay {

namespace {

constexpr qreal DASH_PX = 4.0;
constexpr qreal GAP_PX = 3.0;
constexpr double EIGHTH_TURN_DEGREES = 45.0;
/// Room around a stamped marker for its one-pixel outline and antialiasing.
constexpr double STAMP_MARGIN_PX = 4.0;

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

namespace {

/// A transparent picture big enough for a marker of `size` turned any way, with its pen.
QPixmap blank_stamp(double size, qreal ratio) {
    const int side = static_cast<int>(std::ceil((size * std::numbers::sqrt2) + STAMP_MARGIN_PX));
    QPixmap stamp{QSize{side, side} * ratio};
    stamp.setDevicePixelRatio(ratio);
    stamp.fill(Qt::transparent);
    return stamp;
}

} // namespace

QPixmap square_stamp(double size, const QColor& fill, qreal ratio) {
    QPixmap stamp = blank_stamp(size, ratio);
    QPainter painter{&stamp};
    square(painter, stamp_offset(stamp), size, fill);
    return stamp;
}

QPixmap diamond_stamp(double size, const QColor& fill, qreal ratio) {
    QPixmap stamp = blank_stamp(size, ratio);
    QPainter painter{&stamp};
    painter.setRenderHint(QPainter::Antialiasing);
    diamond(painter, stamp_offset(stamp), size, fill);
    return stamp;
}

QPointF stamp_offset(const QPixmap& stamp) {
    return QPointF{stamp.deviceIndependentSize().width(), stamp.deviceIndependentSize().height()} *
           domain::HALFWAY;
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

bool keeps_straight(Qt::KeyboardModifiers modifiers) {
    return modifiers.testFlag(Qt::ControlModifier) || modifiers.testFlag(Qt::ShiftModifier);
}

double constrained_angle(double radians) {
    const double step = domain::Angle::from_degrees(ANGLE_STEP_DEGREES).radians;
    return std::round(radians / step) * step;
}

domain::Point constrained(domain::Point start, domain::Point end) {
    const domain::Vector offset = end - start;
    const double angle = constrained_angle(std::atan2(offset.dy, offset.dx));
    const double reach = domain::length(offset);
    return start + domain::Vector{reach * std::cos(angle), reach * std::sin(angle)};
}

} // namespace borba::draw::ui::overlay
