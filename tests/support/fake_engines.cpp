#include "support/fake_engines.hpp"

#include <algorithm>

namespace borba::draw::testing {

domain::Path JoiningAlgebra::combine(
    const domain::Path& first,
    const domain::Path& second,
    domain::BooleanOperation /*operation*/) const {
    return domain::concatenated(first, second);
}

domain::Path
JoiningAlgebra::stroked(const domain::Path& path, const domain::Stroke& /*stroke*/) const {
    return path;
}

domain::Size BoxTextEngine::measure(
    const std::string& content,
    const domain::Font& /*font*/,
    const domain::TextLayout& /*layout*/) const {
    const auto lines = static_cast<double>(std::ranges::count(content, '\n') + 1);
    return {static_cast<double>(content.size()) * CHARACTER_WIDTH, lines * LINE_HEIGHT};
}

domain::Path BoxTextEngine::outline(const domain::TextGeometry& text) const {
    const domain::Rect box{
        text.origin, text.origin + domain::Vector{text.extent.width, text.extent.height}};
    const auto corners = box.corners();
    return domain::Path{{domain::SubPath{
        corners[0],
        {domain::LineSegment{corners[1]},
         domain::LineSegment{corners[2]},
         domain::LineSegment{corners[3]}},
        domain::Closure::Closed}}};
}

} // namespace borba::draw::testing
