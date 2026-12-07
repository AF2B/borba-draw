#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/application/editor.hpp"

#include "support/fake_engines.hpp"
#include "support/shapes.hpp"

using namespace borba::draw;
using application::EditAction;
using application::EditError;
using application::EditFailure;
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

bool is_failure(const EditError& error, EditFailure failure) {
    const auto* found = std::get_if<EditFailure>(&error);
    return found != nullptr && *found == failure;
}

} // namespace

TEST_CASE("drawing selects the new shape and marks the document modified", "[editor]") {
    Fixture fixture;
    REQUIRE_FALSE(fixture.editor.modified());
    const domain::ShapeId id = fixture.draw({0, 0}, {10, 10});
    REQUIRE(fixture.editor.selection().contains(id));
    REQUIRE(fixture.editor.modified());
    fixture.editor.mark_saved();
    REQUIRE_FALSE(fixture.editor.modified());
}

TEST_CASE("undo and redo walk the history one command at a time", "[editor][history]") {
    Fixture fixture;
    const domain::ShapeId id = fixture.draw({0, 0}, {10, 10});
    REQUIRE(fixture.editor.transform_selection(
        domain::Transform::translation({5, 0}), EditAction::Move));
    REQUIRE(fixture.editor.next_undo() == EditAction::Move);
    REQUIRE(fixture.editor.undo() == EditAction::Move);
    REQUIRE(domain::bounds(fixture.shape(id))->min == domain::Point{0, 0});
    REQUIRE(fixture.editor.undo() == EditAction::Draw);
    REQUIRE(fixture.editor.document().layers().front().shapes.empty());
    REQUIRE_FALSE(fixture.editor.modified());
    REQUIRE_FALSE(fixture.editor.undo().has_value());
    REQUIRE(fixture.editor.redo() == EditAction::Draw);
    REQUIRE(fixture.editor.redo() == EditAction::Move);
    REQUIRE(domain::bounds(fixture.shape(id))->min == domain::Point{5, 0});
}

TEST_CASE("a command that changes nothing adds no undo step", "[editor][history]") {
    Fixture fixture;
    fixture.draw({0, 0}, {10, 10});
    REQUIRE(fixture.editor.set_fill(domain::brand::ELECTRIC_BLUE));
    REQUIRE(fixture.editor.next_undo() == EditAction::Draw);
}

TEST_CASE("commands on an empty selection are refused", "[editor]") {
    Fixture fixture;
    REQUIRE(is_failure(fixture.editor.remove_selection().error(), EditFailure::NothingSelected));
    REQUIRE(
        is_failure(fixture.editor.set_fill(std::nullopt).error(), EditFailure::NothingSelected));
}

TEST_CASE("style edits reach every child of a group", "[editor]") {
    Fixture fixture;
    const domain::ShapeId a = fixture.draw({0, 0}, {1, 1});
    const domain::ShapeId b = fixture.draw({2, 2}, {3, 3});
    fixture.editor.select({a, b});
    REQUIRE(fixture.editor.group_selection());
    REQUIRE(fixture.editor.set_stroke_color(std::nullopt));
    REQUIRE(fixture.editor.ungroup_selection());
    REQUIRE_FALSE(fixture.shape(a).style.stroke.has_value());
    REQUIRE_FALSE(fixture.shape(b).style.stroke.has_value());
    REQUIRE(fixture.editor.selection().size() == 2);
}

TEST_CASE("stroke width creates a stroke when there is none", "[editor]") {
    Fixture fixture;
    const domain::ShapeId id = fixture.draw({0, 0}, {1, 1});
    REQUIRE(fixture.editor.set_stroke_color(std::nullopt));
    REQUIRE(fixture.editor.set_stroke_width(2.0));
    REQUIRE(fixture.shape(id).style.stroke->width == 2.0);
    REQUIRE(is_failure(fixture.editor.set_stroke_width(-1).error(), EditFailure::InvalidStyle));
}

TEST_CASE("duplicates are fresh shapes offset from the originals", "[editor]") {
    Fixture fixture;
    const domain::ShapeId original = fixture.draw({0, 0}, {10, 10});
    REQUIRE(fixture.editor.duplicate_selection({5, 5}));
    REQUIRE(fixture.editor.selection().size() == 1);
    const domain::ShapeId copy = fixture.editor.selection().ids().front();
    REQUIRE(copy != original);
    REQUIRE(domain::bounds(fixture.shape(copy))->min == domain::Point{5, 5});
}

TEST_CASE("aligning moves the selection onto one edge", "[editor]") {
    Fixture fixture;
    const domain::ShapeId a = fixture.draw({0, 0}, {10, 10});
    const domain::ShapeId b = fixture.draw({30, 40}, {35, 45});
    fixture.editor.select({a, b});
    REQUIRE(fixture.editor.align_selection(domain::Alignment::Right));
    REQUIRE_THAT(domain::bounds(fixture.shape(a))->max.x, WithinAbs(35, 1e-9));
    REQUIRE_THAT(domain::bounds(fixture.shape(b))->max.x, WithinAbs(35, 1e-9));
}

TEST_CASE("combining keeps the backmost shape and removes the others", "[editor]") {
    Fixture fixture;
    const domain::ShapeId back = fixture.draw({0, 0}, {10, 10});
    const domain::ShapeId front = fixture.draw({5, 5}, {15, 15});
    fixture.editor.select({front, back});
    REQUIRE(fixture.editor.combine_selection(domain::BooleanOperation::Union));
    REQUIRE(fixture.editor.document().layers().front().shapes.size() == 1);
    REQUIRE(domain::kind_of(fixture.shape(back).geometry) == domain::ShapeKind::Path);
    REQUIRE(fixture.editor.selection().ids().front() == back);
}

TEST_CASE("converting to curves keeps the look of the shape", "[editor]") {
    Fixture fixture;
    const domain::ShapeId id = fixture.draw({0, 0}, {10, 10});
    const auto before = domain::bounds(fixture.shape(id));
    REQUIRE(fixture.editor.convert_selection_to_curves());
    REQUIRE(domain::kind_of(fixture.shape(id).geometry) == domain::ShapeKind::Path);
    REQUIRE(domain::bounds(fixture.shape(id)) == before);
}

TEST_CASE("texts are measured when drawn and when edited", "[editor][text]") {
    Fixture fixture;
    domain::Shape draft;
    draft.geometry =
        domain::TextGeometry{{0, 0}, "abc", {"Inter", 12, {}, {}}, {}, {}, std::nullopt};
    const auto id = fixture.editor.add(draft);
    REQUIRE(id.has_value());
    const auto& text = std::get<domain::TextGeometry>(fixture.shape(*id).geometry);
    REQUIRE(text.extent == domain::Size{3, 2});
    REQUIRE(fixture.editor.set_text(*id, "ab\ncd", {"Inter", 12, {}, {}}));
    REQUIRE(
        std::get<domain::TextGeometry>(fixture.shape(*id).geometry).extent == domain::Size{5, 4});
    REQUIRE(is_failure(
        fixture.editor.set_text(*id, "", {"Inter", 12, {}, {}}).error(), EditFailure::EmptyText));
    REQUIRE(is_failure(
        fixture.editor.set_text(*id, "x", {"Inter", 0.1, {}, {}}).error(),
        EditFailure::InvalidFontSize));
}

TEST_CASE("pasted shapes get fresh ids and become the selection", "[editor]") {
    Fixture fixture;
    fixture.draw({0, 0}, {10, 10});
    const std::vector<domain::Shape> clipboard = fixture.editor.selected_shapes();
    REQUIRE(fixture.editor.insert(clipboard, EditAction::Paste));
    REQUIRE(fixture.editor.document().layers().front().shapes.size() == 2);
    REQUIRE(fixture.editor.selection().ids().front() != clipboard.front().id);
}

TEST_CASE("selection drops shapes that undo removed", "[editor]") {
    Fixture fixture;
    fixture.draw({0, 0}, {10, 10});
    REQUIRE(fixture.editor.undo());
    REQUIRE(fixture.editor.selection().empty());
}

TEST_CASE("hidden layers make their shapes unselectable", "[editor][layers]") {
    Fixture fixture;
    fixture.draw({0, 0}, {10, 10});
    const domain::LayerId layer = fixture.editor.document().active_layer();
    REQUIRE(fixture.editor.set_layer_visibility(layer, domain::Visibility::Hidden));
    REQUIRE(fixture.editor.selection().empty());
    fixture.editor.select_all();
    REQUIRE(fixture.editor.selection().empty());
}

TEST_CASE("history forgets the oldest steps past its limit", "[history]") {
    application::History history{domain::Document::create(domain::PageSize::a4(), "L")};
    for (std::size_t step = 0; step < application::History::LIMIT + 10; ++step) {
        domain::Document next = history.current();
        next.add_guide({domain::Orientation::Vertical, static_cast<double>(step)});
        history.commit(next, EditAction::Guides);
    }
    std::size_t undone = 0;
    while (history.undo()) {
        ++undone;
    }
    REQUIRE(undone == application::History::LIMIT);
}

TEST_CASE("the selection box follows every edit", "[editor]") {
    Fixture fixture;
    const domain::ShapeId left = fixture.draw({0, 0}, {10, 10});
    const domain::ShapeId right = fixture.draw({20, 5}, {30, 40});
    fixture.editor.select({left, right});
    auto box = fixture.editor.selection_bounds();
    REQUIRE(box.has_value());
    REQUIRE(*box == domain::Rect{{0, 0}, {30, 40}});

    // Moved: the box is the one of the new state, not of the one measured before.
    REQUIRE(fixture.editor.transform_selection(
        domain::Transform::translation({5, 0}), EditAction::Move));
    box = fixture.editor.selection_bounds();
    REQUIRE(box.has_value());
    REQUIRE(*box == domain::Rect{{5, 0}, {35, 40}});
}
