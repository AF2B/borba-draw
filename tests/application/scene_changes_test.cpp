#include <algorithm>
#include <array>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/application/scene_changes.hpp"

#include "support/shapes.hpp"

using namespace borba::draw;
using application::repainted_areas;
using testing::rectangle;

namespace {

struct Drawing {
    domain::Document document = domain::Document::create(domain::PageSize::a4(), "Layer 1");

    domain::ShapeId add(domain::Shape shape) {
        shape = document.with_fresh_ids(std::move(shape));
        const domain::ShapeId id = shape.id;
        REQUIRE(document.insert(std::move(shape)));
        return id;
    }
};

bool covers(const std::vector<application::PaintedArea>& areas, const domain::Rect& box) {
    return std::ranges::any_of(areas, [&box](const application::PaintedArea& area) {
        return area.bounds.min.x <= box.min.x && area.bounds.min.y <= box.min.y &&
               area.bounds.max.x >= box.max.x && area.bounds.max.y >= box.max.y;
    });
}

} // namespace

TEST_CASE("an untouched drawing repaints nothing", "[scene]") {
    Drawing drawing;
    drawing.add(rectangle({0, 0}, {10, 10}));
    const domain::Document before = drawing.document;
    const auto areas = repainted_areas(before, {}, drawing.document, {});
    REQUIRE(areas);
    REQUIRE(areas->empty());
}

TEST_CASE("a moved shape repaints where it was and where it went, nothing else", "[scene]") {
    Drawing drawing;
    drawing.add(rectangle({0, 0}, {10, 10}));
    const domain::ShapeId moved = drawing.add(rectangle({50, 50}, {60, 60}));
    const domain::Document before = drawing.document;
    REQUIRE(drawing.document.update(moved, [](domain::Shape& shape) {
        shape.transform = domain::Transform::translation({100, 0});
    }));
    const auto areas = repainted_areas(before, {}, drawing.document, {});
    REQUIRE(areas);
    REQUIRE(areas->size() == 2);
    REQUIRE(covers(*areas, {{50, 50}, {60, 60}}));
    REQUIRE(covers(*areas, {{150, 50}, {160, 60}}));
    REQUIRE_FALSE(covers(*areas, {{0, 0}, {10, 10}}));
}

TEST_CASE("one changed piece of a group repaints only that piece", "[scene]") {
    Drawing drawing;
    domain::Shape group;
    group.geometry = domain::GroupGeometry{
        .children = {rectangle({0, 0}, {10, 10}), rectangle({100, 100}, {110, 110})},
        .clip = domain::ClipMode::None,
        .symbol = std::nullopt};
    const domain::ShapeId id = drawing.add(group);
    const domain::Document before = drawing.document;
    REQUIRE(drawing.document.update(id, [](domain::Shape& shape) {
        auto& children = std::get<domain::GroupGeometry>(shape.geometry).children;
        children.edit(0).transform = domain::Transform::translation({0, 5});
    }));
    const auto areas = repainted_areas(before, {}, drawing.document, {});
    REQUIRE(areas);
    REQUIRE(areas->size() == 2);
    REQUIRE(covers(*areas, {{0, 0}, {10, 10}}));
    REQUIRE(covers(*areas, {{0, 5}, {10, 15}}));
    REQUIRE_FALSE(covers(*areas, {{100, 100}, {110, 110}}));
}

TEST_CASE("added, removed and hidden shapes repaint; reordering repaints everything", "[scene]") {
    Drawing drawing;
    const domain::ShapeId first = drawing.add(rectangle({0, 0}, {10, 10}));
    const domain::ShapeId second = drawing.add(rectangle({20, 0}, {30, 10}));
    const domain::Document before = drawing.document;

    const std::array hidden{std::min(first.value, second.value)};
    const auto toggled = repainted_areas(before, {}, before, hidden);
    REQUIRE(toggled);
    REQUIRE(toggled->size() == 2); // In both states: before and after the toggle.

    const std::array removed{first};
    REQUIRE(drawing.document.remove(removed));
    const auto after_removal = repainted_areas(before, {}, drawing.document, {});
    REQUIRE(after_removal);
    REQUIRE(covers(*after_removal, {{0, 0}, {10, 10}}));

    Drawing reordered;
    const domain::ShapeId back = reordered.add(rectangle({0, 0}, {10, 10}));
    reordered.add(rectangle({5, 0}, {15, 10}));
    const domain::Document stacked = reordered.document;
    const std::array raised{back};
    REQUIRE(reordered.document.reorder(raised, domain::ZOrder::ToFront));
    REQUIRE_FALSE(repainted_areas(stacked, {}, reordered.document, {}));
}
