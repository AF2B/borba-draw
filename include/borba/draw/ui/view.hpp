#pragma once

#include <QPointF>
#include <QRectF>
#include <QSizeF>
#include <QTransform>

#include "borba/draw/domain/geometry.hpp"

namespace borba::draw::ui {

/// Where the drawing sits on screen: `screen = document · zoom + offset`.
class ViewTransform {
public:
    /// Screen pixels per millimetre at 100 % zoom (a 96 DPI screen).
    static constexpr double PIXELS_PER_MM = 96.0 / 25.4;
    /// Zoom limits, as fractions of 100 %.
    static constexpr double MIN_ZOOM = 0.02;
    static constexpr double MAX_ZOOM = 256.0;

    ViewTransform() = default;

    /// @param zoom fraction of 100 %, clamped to the limits
    /// @param offset screen position of the document origin
    ViewTransform(double zoom, QPointF offset);

    /// The view that fits `area` in `viewport` with a margin, centred.
    /// @param area the document area shown
    /// @param viewport the screen size
    /// @param margin_px empty pixels kept around
    static ViewTransform fitting(const domain::Rect& area, QSizeF viewport, double margin_px);

    [[nodiscard]] double zoom() const {
        return zoom_;
    }

    [[nodiscard]] QPointF offset() const {
        return offset_;
    }

    /// Screen pixels per document millimetre.
    [[nodiscard]] double scale() const {
        return zoom_ * PIXELS_PER_MM;
    }

    /// @param point a document point
    [[nodiscard]] QPointF to_screen(domain::Point point) const;

    /// @param point a screen point
    [[nodiscard]] domain::Point to_document(QPointF point) const;

    /// Millimetres covered by a distance in screen pixels.
    /// @param pixels the screen distance
    [[nodiscard]] double to_document_length(double pixels) const;

    /// Map from document millimetres to screen pixels.
    [[nodiscard]] QTransform qt() const;

    /// The same view zoomed by `factor`, keeping `anchor` (screen) still.
    /// @param anchor the screen point that stays put
    /// @param factor how much to zoom; above 1 zooms in
    [[nodiscard]] ViewTransform zoomed(QPointF anchor, double factor) const;

    /// The same view moved by a screen distance.
    /// @param delta how far the drawing moves on screen
    [[nodiscard]] ViewTransform panned(QPointF delta) const;

private:
    double zoom_ = 1.0;
    QPointF offset_;
};

} // namespace borba::draw::ui
