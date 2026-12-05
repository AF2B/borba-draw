#include "borba/draw/infra/renderer.hpp"

#include <QPen>

#include "borba/draw/infra/qt_engines.hpp"
#include "borba/draw/infra/qt_geometry.hpp"

namespace borba::draw::infra {

namespace {

Qt::PenJoinStyle to_qt(domain::LineJoin join) {
    switch (join) {
    case domain::LineJoin::Miter:
        return Qt::MiterJoin;
    case domain::LineJoin::Round:
        return Qt::RoundJoin;
    case domain::LineJoin::Bevel:
        return Qt::BevelJoin;
    }
    return Qt::MiterJoin;
}

Qt::PenCapStyle to_qt(domain::LineCap cap) {
    switch (cap) {
    case domain::LineCap::Butt:
        return Qt::FlatCap;
    case domain::LineCap::Round:
        return Qt::RoundCap;
    case domain::LineCap::Square:
        return Qt::SquareCap;
    }
    return Qt::FlatCap;
}

QPen pen_for(const domain::Style& style) {
    if (!style.stroke) {
        return QPen{Qt::NoPen};
    }
    QPen pen{infra::to_qt(style.stroke->color)};
    pen.setWidthF(style.stroke->width);
    pen.setJoinStyle(to_qt(style.stroke->join));
    pen.setCapStyle(to_qt(style.stroke->cap));
    return pen;
}

QBrush brush_for(const domain::Style& style) {
    return style.fill ? QBrush{infra::to_qt(*style.fill)} : QBrush{Qt::NoBrush};
}

QPainterPath outline_of(const domain::Shape& shape) {
    if (const auto* text = std::get_if<domain::TextGeometry>(&shape.geometry)) {
        return text_path(*text);
    }
    const std::optional<domain::Path> outline = domain::primitive_outline(shape.geometry);
    return outline ? infra::to_qt(*outline) : QPainterPath{};
}

} // namespace

void paint_shape(QPainter& painter, const domain::Shape& shape) {
    if (shape.visibility == domain::Visibility::Hidden) {
        return;
    }
    painter.save();
    painter.setTransform(infra::to_qt(shape.transform), true);
    painter.setOpacity(painter.opacity() * shape.style.opacity.value());
    if (const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        for (const domain::Shape& child : group->children) {
            paint_shape(painter, child);
        }
    } else {
        painter.setPen(pen_for(shape.style));
        painter.setBrush(brush_for(shape.style));
        painter.drawPath(outline_of(shape));
    }
    painter.restore();
}

void paint_layers(QPainter& painter, const domain::Document& document) {
    for (const domain::Layer& layer : document.layers()) {
        if (layer.visibility == domain::Visibility::Hidden) {
            continue;
        }
        for (const domain::Shape& shape : layer.shapes) {
            paint_shape(painter, shape);
        }
    }
}

void paint_paper(QPainter& painter, domain::PageSize page) {
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(infra::to_qt(domain::brand::WHITE));
    painter.drawRect(infra::to_qt(page.rect()));
    painter.restore();
}

} // namespace borba::draw::infra
