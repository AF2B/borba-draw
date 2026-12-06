#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/application/editor.hpp"

#include "support/fake_engines.hpp"
#include "support/shapes.hpp"

using namespace borba::draw;
using application::EditAction;
using application::Editor;
using Catch::Matchers::WithinAbs;
using testing::rectangle;

namespace {

struct Fixture {
    testing::JoiningAlgebra algebra;
    testing::BoxTextEngine text;
    Editor editor{algebra, text, domain::Document::create(domain::PageSize::a4(), "Layer 1")};

    domain::ShapeId draw(domain::Point min, domain::Point max) {
        auto added = editor.add(rectangle(min, max));
        REQUIRE(added.has_value());
        return *added;
    }

    [[nodiscard]] const domain::Shape& shape(domain::ShapeId id) const {
        return editor.document().find(id)->get();
    }
};

} // namespace

TEST_CASE("several shapes move by their own maps in one step", "[fabrication]") {
    Fixture fixture;
    const domain::ShapeId first = fixture.draw({0, 0}, {10, 10});
    const domain::ShapeId second = fixture.draw({0, 0}, {10, 10});
    const std::array moves{
        std::pair{first, domain::Transform::translation({100, 0})},
        std::pair{second, domain::Transform::translation({0, 50})}};
    REQUIRE(fixture.editor.transform_each(moves, EditAction::Nest));
    REQUIRE_THAT(domain::bounds(fixture.shape(first))->min.x, WithinAbs(100, 1e-9));
    REQUIRE_THAT(domain::bounds(fixture.shape(second))->min.y, WithinAbs(50, 1e-9));
    REQUIRE(fixture.editor.undo() == EditAction::Nest);
    REQUIRE_THAT(domain::bounds(fixture.shape(first))->min.x, WithinAbs(0, 1e-9));
}

TEST_CASE("outlines replaced in page coordinates drop the transform", "[fabrication]") {
    Fixture fixture;
    const domain::ShapeId id = fixture.draw({0, 0}, {10, 10});
    fixture.editor.select({id});
    const auto outlines = fixture.editor.selected_outlines();
    REQUIRE(outlines.size() == 1);
    const domain::Path moved =
        domain::transformed(outlines.front().second, domain::Transform::translation({5, 5}));
    const std::array replaced{std::pair{id, moved}};
    REQUIRE(fixture.editor.replace_outlines(replaced, EditAction::Envelope));
    REQUIRE(domain::kind_of(fixture.shape(id).geometry) == domain::ShapeKind::Path);
    REQUIRE_THAT(domain::bounds(fixture.shape(id))->min.x, WithinAbs(5, 1e-9));
    REQUIRE(fixture.shape(id).style.fill.has_value());
}

TEST_CASE("a blend groups the steps between two shapes", "[fabrication]") {
    Fixture fixture;
    const domain::ShapeId back = fixture.draw({0, 0}, {10, 10});
    const domain::ShapeId front = fixture.draw({100, 0}, {150, 50});
    fixture.editor.select({back, front});
    REQUIRE(fixture.editor.blend_selection(4));
    const auto shapes = fixture.editor.document().layers().front().shapes;
    REQUIRE(shapes.size() == 3);
    const auto& group = std::get<domain::GroupGeometry>(shapes.at(1).geometry);
    REQUIRE(group.children.size() == 4);
    fixture.editor.select({back});
    REQUIRE_FALSE(fixture.editor.blend_selection(4));
}

TEST_CASE("cutting outlines take the selection or the whole page", "[fabrication]") {
    Fixture fixture;
    const domain::ShapeId first = fixture.draw({0, 0}, {10, 10});
    fixture.draw({20, 0}, {30, 10});
    fixture.editor.clear_selection();
    REQUIRE(fixture.editor.cutting_outlines(0.0).size() == 2);
    fixture.editor.select({first});
    REQUIRE(fixture.editor.cutting_outlines(0.0).size() == 1);
}

TEST_CASE("reshaping a group keeps each child and its colour", "[fabrication]") {
    Fixture fixture;
    const domain::ShapeId back = fixture.draw({0, 0}, {10, 10});
    const domain::ShapeId front = fixture.draw({20, 0}, {30, 10});
    fixture.editor.select({back, front});
    REQUIRE(fixture.editor.group_selection());
    REQUIRE(fixture.editor.reshape_selection(
        [](const domain::Path& outline) {
            return domain::transformed(outline, domain::Transform::translation({0, 5}));
        },
        EditAction::Envelope));
    const auto shapes = fixture.editor.document().layers().front().shapes;
    REQUIRE(shapes.size() == 1);
    const auto& group = std::get<domain::GroupGeometry>(shapes.front().geometry);
    REQUIRE(group.children.size() == 2);
    REQUIRE(group.children.front().style.fill == domain::Paint{domain::brand::ELECTRIC_BLUE});
    REQUIRE_THAT(domain::bounds(shapes.front())->min.y, WithinAbs(5, 1e-9));
}

TEST_CASE("kerf leaves open lines as drawn", "[fabrication]") {
    Fixture fixture;
    domain::Shape line;
    line.geometry = domain::PathGeometry{domain::Path{
        {domain::SubPath{{0, 0}, {domain::LineSegment{{50, 0}}}, domain::Closure::Open}}}};
    REQUIRE(fixture.editor.add(line));
    fixture.editor.clear_selection();
    const auto outlines = fixture.editor.cutting_outlines(2.0);
    REQUIRE(outlines.size() == 1);
    REQUIRE(outlines.front().subpaths.front().closure == domain::Closure::Open);
}
