#include "borba/draw/domain/excerpt.hpp"

#include <algorithm>

namespace borba::draw::domain {

std::optional<Document>
excerpt_of_shapes(const Document& document, std::span<const ShapeId> ids, double margin) {
    std::vector<Shape> shapes;
    std::optional<Rect> area;
    for (const ShapeId id : document.back_to_front(ids)) {
        const auto found = document.find(id);
        const std::optional<Rect> box = found ? bounds(found->get()) : std::nullopt;
        if (!box) {
            continue;
        }
        shapes.push_back(found->get());
        area = area ? area->united(*box) : *box;
    }
    if (!area) {
        return std::nullopt;
    }
    const Rect framed = area->inflated(margin);
    const auto page = PageSize::of(
        std::max(framed.width(), PageSize::MIN_MM), std::max(framed.height(), PageSize::MIN_MM));
    if (!page) {
        return std::nullopt;
    }
    const Transform to_origin = Transform::translation(Point{} - framed.min);
    for (Shape& shape : shapes) {
        shape = transformed(std::move(shape), to_origin);
    }
    const LayerId layer{1};
    auto excerpt =
        Document::restore(*page, {Layer{layer, {}, {}, {}, Shapes{std::move(shapes)}}}, {}, layer);
    return excerpt ? std::optional{std::move(*excerpt)} : std::nullopt;
}

std::optional<Document> excerpt_of_layer(const Document& document, LayerId layer) {
    const auto layers = document.layers();
    const auto found = std::ranges::find(layers, layer, &Layer::id);
    if (found == layers.end()) {
        return std::nullopt;
    }
    Layer only = *found;
    only.visibility = Visibility::Visible;
    auto excerpt = Document::restore(document.page(), {std::move(only)}, {}, layer);
    return excerpt ? std::optional{std::move(*excerpt)} : std::nullopt;
}

} // namespace borba::draw::domain
