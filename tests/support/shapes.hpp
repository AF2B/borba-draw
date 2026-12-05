#pragma once

#include "borba/draw/domain/shape.hpp"

namespace borba::draw::testing {

/// A filled rectangle shape spanning two corners, id 0 (the document assigns one).
inline domain::Shape rectangle(domain::Point min, domain::Point max) {
    domain::Shape shape;
    shape.geometry = domain::RectangleGeometry{{min, max}, 0.0};
    shape.style.fill = domain::brand::ELECTRIC_BLUE;
    return shape;
}

} // namespace borba::draw::testing
