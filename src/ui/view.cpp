#include "borba/draw/ui/view.hpp"

#include <algorithm>

namespace borba::draw::ui {

ViewTransform::ViewTransform(double zoom, QPointF offset)
    : zoom_(std::clamp(zoom, MIN_ZOOM, MAX_ZOOM))
    , offset_(offset) {}

ViewTransform ViewTransform::fitting(const domain::Rect& area, QSizeF viewport, double margin_px) {
    const double width = std::max(viewport.width() - (2.0 * margin_px), 1.0);
    const double height = std::max(viewport.height() - (2.0 * margin_px), 1.0);
    const double area_width = std::max(area.width(), domain::LENGTH_EPSILON);
    const double area_height = std::max(area.height(), domain::LENGTH_EPSILON);
    const double scale = std::min(width / area_width, height / area_height);
    const ViewTransform sized{scale / PIXELS_PER_MM, {}};
    const domain::Point center = area.center();
    const QPointF screen_center{
        viewport.width() * domain::HALFWAY, viewport.height() * domain::HALFWAY};
    return ViewTransform{
        sized.zoom(), screen_center - QPointF{center.x * sized.scale(), center.y * sized.scale()}};
}

QPointF ViewTransform::to_screen(domain::Point point) const {
    return QPointF{point.x * scale(), point.y * scale()} + offset_;
}

domain::Point ViewTransform::to_document(QPointF point) const {
    const QPointF shifted = point - offset_;
    return {shifted.x() / scale(), shifted.y() / scale()};
}

double ViewTransform::to_document_length(double pixels) const {
    return pixels / scale();
}

QTransform ViewTransform::qt() const {
    return QTransform{scale(), 0.0, 0.0, scale(), offset_.x(), offset_.y()};
}

ViewTransform ViewTransform::zoomed(QPointF anchor, double factor) const {
    const domain::Point fixed = to_document(anchor);
    const ViewTransform scaled{zoom_ * factor, offset_};
    const QPointF drift = scaled.to_screen(fixed) - anchor;
    return ViewTransform{scaled.zoom(), offset_ - drift};
}

ViewTransform ViewTransform::panned(QPointF delta) const {
    return ViewTransform{zoom_, offset_ + delta};
}

} // namespace borba::draw::ui
