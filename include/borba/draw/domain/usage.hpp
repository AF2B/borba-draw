#pragma once

#include <cstddef>
#include <vector>

#include "borba/draw/domain/document.hpp"

namespace borba::draw::domain {

/// The flat colours a document uses (fills, outlines and gradient stops of every page), each
/// once, in the order they first appear.
/// @param document the document read
/// @param limit how many colours at most
std::vector<Color> colors_used(const Document& document, std::size_t limit);

} // namespace borba::draw::domain
