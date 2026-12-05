#include "borba/draw/domain/usage.hpp"

#include <algorithm>

#include "borba/draw/domain/overloaded.hpp"

namespace borba::draw::domain {

namespace {

void remember(std::vector<Color>& found, Color color, std::size_t limit) {
    if (found.size() < limit && std::ranges::find(found, color) == found.end()) {
        found.push_back(color);
    }
}

void collect(const Shape& shape, std::vector<Color>& found, std::size_t limit) {
    if (const auto* group = std::get_if<GroupGeometry>(&shape.geometry)) {
        for (const Shape& child : group->children) {
            collect(child, found, limit);
        }
        return;
    }
    if (shape.style.fill) {
        std::visit(
            Overloaded{
                [&](const Color& color) { remember(found, color, limit); },
                [&](const Gradient& gradient) {
                    for (const GradientStop& stop : gradient.stops) {
                        remember(found, stop.color, limit);
                    }
                }},
            *shape.style.fill);
    }
    if (shape.style.stroke) {
        remember(found, shape.style.stroke->color, limit);
    }
}

} // namespace

std::vector<Color> colors_used(const Document& document, std::size_t limit) {
    std::vector<Color> found;
    for (const Sheet& sheet : document.sheets()) {
        for (const Layer& layer : sheet.layers) {
            for (const Shape& shape : layer.shapes) {
                collect(shape, found, limit);
            }
        }
    }
    return found;
}

} // namespace borba::draw::domain
