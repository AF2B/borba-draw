#include "borba/draw/ui/window_placement.hpp"

#include <QGuiApplication>
#include <QScreen>
#include <algorithm>

namespace borba::draw::ui {

bool fits_a_screen(const QRect& window, std::span<const QRect> areas) {
    return std::ranges::any_of(
        areas, [&window](const QRect& area) { return area.contains(window); });
}

QList<QRect> available_areas() {
    QList<QRect> areas;
    if (const QScreen* primary = QGuiApplication::primaryScreen()) {
        areas.append(primary->availableGeometry());
    }
    for (const QScreen* screen : QGuiApplication::screens()) {
        if (screen != QGuiApplication::primaryScreen()) {
            areas.append(screen->availableGeometry());
        }
    }
    return areas;
}

} // namespace borba::draw::ui
