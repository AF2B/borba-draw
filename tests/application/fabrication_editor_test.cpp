#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/application/editor.hpp"
#include "borba/draw/domain/reshape.hpp"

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

TEST_CASE("combine joins outlines and break apart splits them back", "[shaping]") {
    Fixture fixture;
    const domain::ShapeId first = fixture.draw({0, 0}, {10, 10});
    const domain::ShapeId second = fixture.draw({20, 0}, {30, 10});
    fixture.editor.select({first, second});
    REQUIRE(fixture.editor.merge_selection());
    REQUIRE(fixture.editor.document().layers().front().shapes.size() == 1);
    REQUIRE(
        std::get<domain::PathGeometry>(fixture.shape(first).geometry).path.subpaths.size() == 2);
    REQUIRE(fixture.editor.break_apart_selection());
    REQUIRE(fixture.editor.document().layers().front().shapes.size() == 2);
    REQUIRE(fixture.editor.selection().size() == 2);
}

TEST_CASE("join curves closes a broken outline", "[shaping]") {
    Fixture fixture;
    domain::Shape top;
    top.geometry = domain::PathGeometry{domain::Path{{domain::SubPath{
        {0, 0},
        {domain::LineSegment{{10, 0}}, domain::LineSegment{{10, 10}}},
        domain::Closure::Open}}}};
    domain::Shape bottom;
    bottom.geometry = domain::PathGeometry{domain::Path{{domain::SubPath{
        {10.1, 10},
        {domain::LineSegment{{0, 10}}, domain::LineSegment{{0, 0.1}}},
        domain::Closure::Open}}}};
    const auto first = fixture.editor.add(top);
    const auto second = fixture.editor.add(bottom);
    fixture.editor.select({*first, *second});
    REQUIRE(fixture.editor.join_curves(0.5));
    const auto& path = std::get<domain::PathGeometry>(fixture.shape(*first).geometry).path;
    REQUIRE(path.subpaths.size() == 1);
    REQUIRE(path.subpaths.front().closure == domain::Closure::Closed);
}

TEST_CASE("select same finds shapes with the same fill or kind", "[shaping]") {
    Fixture fixture;
    const domain::ShapeId first = fixture.draw({0, 0}, {10, 10});
    fixture.draw({20, 0}, {30, 10});
    domain::Shape other = testing::rectangle({40, 0}, {50, 10});
    other.style.fill = domain::brand::DESTRUCTIVE;
    REQUIRE(fixture.editor.add(other));
    fixture.editor.select({first});
    REQUIRE(fixture.editor.select_same(application::SameAs::Fill));
    REQUIRE(fixture.editor.selection().size() == 2);
    fixture.editor.select({first});
    REQUIRE(fixture.editor.select_same(application::SameAs::Kind));
    REQUIRE(fixture.editor.selection().size() == 3);
}

TEST_CASE("an engraving hatch is added above each outline", "[shaping]") {
    Fixture fixture;
    const domain::ShapeId box = fixture.draw({0, 0}, {20, 20});
    fixture.editor.select({box});
    REQUIRE(fixture.editor.hatch_selection(2.0, 0.0));
    const auto shapes = fixture.editor.document().layers().front().shapes;
    REQUIRE(shapes.size() == 2);
    const auto& lines = std::get<domain::PathGeometry>(shapes.back().geometry).path;
    REQUIRE(lines.subpaths.size() == 10);
    REQUIRE_FALSE(shapes.back().style.fill.has_value());
}

TEST_CASE("the history lists done and undone steps", "[shaping]") {
    Fixture fixture;
    fixture.draw({0, 0}, {10, 10});
    fixture.draw({20, 0}, {30, 10});
    REQUIRE(fixture.editor.done_steps().size() == 2);
    REQUIRE(fixture.editor.undo());
    REQUIRE(fixture.editor.done_steps().size() == 1);
    REQUIRE(fixture.editor.undone_steps().size() == 1);
}

TEST_CASE("outline commands leave images alone", "[shaping]") {
    Fixture fixture;
    const domain::ShapeId box = fixture.draw({0, 0}, {10, 10});
    domain::Shape picture;
    picture.geometry =
        domain::ImageGeometry{{{20, 0}, {40, 20}}, std::make_shared<domain::ImageData>()};
    const auto image = fixture.editor.add(picture);
    REQUIRE(image);
    fixture.editor.select({box, *image});
    REQUIRE(fixture.editor.reshape_selection(
        [](const domain::Path& outline) { return outline; }, EditAction::Corners));
    REQUIRE(domain::kind_of(fixture.shape(*image).geometry) == domain::ShapeKind::Image);
    REQUIRE(fixture.editor.selected_outlines().size() == 1);
}

TEST_CASE("a local bend reworks only the pieces of a group within reach", "[bend]") {
    Fixture fixture;
    const domain::ShapeId near = fixture.draw({0, 0}, {10, 10});
    const domain::ShapeId far = fixture.draw({100, 100}, {110, 110});
    fixture.editor.select({near, far});
    REQUIRE(fixture.editor.group_selection());
    const domain::Shape group = fixture.editor.selected_shapes().front();
    const domain::Point grab{10, 5};
    constexpr double REACH = 8.0;
    const application::Reshape bend = [grab](const domain::Path& path) {
        return domain::bent(path, grab, {4, 0}, REACH);
    };

    const application::LocalReshape local = fixture.editor.prepare_local_reshape(grab, REACH);
    REQUIRE(local.leaves.size() == 1);
    REQUIRE(local.leaves.front().shape.id == near);
    REQUIRE(local.leaves.front().top == group.id);
    const auto preview = Editor::reshaped_leaves(local, bend);
    REQUIRE(preview.size() == 1);
    REQUIRE(preview.front().id == near);

    // Same document as reshaping the whole selection, minus the untouched piece's rework.
    Fixture whole;
    const domain::ShapeId whole_near = whole.draw({0, 0}, {10, 10});
    const domain::ShapeId whole_far = whole.draw({100, 100}, {110, 110});
    whole.editor.select({whole_near, whole_far});
    REQUIRE(whole.editor.group_selection());
    REQUIRE(whole.editor.reshape_selection(bend, EditAction::Bend));

    REQUIRE(fixture.editor.apply_local_reshape(local, bend, EditAction::Bend));
    const auto& children =
        std::get<domain::GroupGeometry>(fixture.shape(group.id).geometry).children;
    const domain::Shape whole_group = whole.editor.selected_shapes().front();
    const auto& expected = std::get<domain::GroupGeometry>(whole_group.geometry).children;
    REQUIRE(children.size() == 2);
    REQUIRE(children.front().geometry == expected.front().geometry);
    // The far piece was not rebuilt: it keeps its rectangle geometry and transform.
    const auto& before = std::get<domain::GroupGeometry>(group.geometry).children;
    REQUIRE(children.back() == before.back());
    REQUIRE(fixture.editor.undo() == EditAction::Bend);
    REQUIRE(fixture.shape(group.id) == group);
}

TEST_CASE("a local bend out of reach of everything does nothing", "[bend]") {
    Fixture fixture;
    const domain::ShapeId box = fixture.draw({0, 0}, {10, 10});
    fixture.editor.select({box});
    const auto local = fixture.editor.prepare_local_reshape({100, 100}, 5);
    REQUIRE(local.leaves.empty());
    REQUIRE_FALSE(fixture.editor.apply_local_reshape(
        local, [](const domain::Path& path) { return path; }, EditAction::Bend));
    REQUIRE(fixture.editor.done_steps().size() == 1);
}
