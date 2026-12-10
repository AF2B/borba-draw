#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/application/editor.hpp"

#include "support/fake_engines.hpp"
#include "support/shapes.hpp"

using namespace borba::draw;
using application::EditAction;
using application::EditFailure;
using application::Editor;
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

    [[nodiscard]] std::size_t count() const {
        return editor.document().layers().front().shapes.size();
    }

    [[nodiscard]] const domain::Shape& shape(domain::ShapeId id) const {
        return editor.document().find(id)->get();
    }
};

bool is_failure(const application::EditError& error, EditFailure failure) {
    const auto* found = std::get_if<EditFailure>(&error);
    return found != nullptr && *found == failure;
}

} // namespace

TEST_CASE("gradients and dashes reach the selection", "[editor][paint]") {
    Fixture fixture;
    const auto id = fixture.draw({0, 0}, {10, 10});
    REQUIRE(fixture.editor.set_fill_gradient(domain::Gradient{}));
    REQUIRE(std::holds_alternative<domain::Gradient>(*fixture.shape(id).style.fill));
    domain::Gradient broken;
    broken.stops.clear();
    REQUIRE(
        is_failure(fixture.editor.set_fill_gradient(broken).error(), EditFailure::InvalidGradient));
    REQUIRE(fixture.editor.set_stroke_dash(domain::DashStyle::Dot));
    REQUIRE(fixture.editor.set_markers(domain::Marker::None, domain::Marker::Arrow));
    REQUIRE(fixture.shape(id).style.stroke->dash == domain::DashStyle::Dot);
    REQUIRE(fixture.shape(id).style.stroke->end_marker == domain::Marker::Arrow);
}

TEST_CASE("saved styles apply to other shapes", "[editor][styles]") {
    Fixture fixture;
    fixture.draw({0, 0}, {10, 10});
    REQUIRE(fixture.editor.set_fill(domain::brand::STATUS_OK));
    REQUIRE(fixture.editor.save_style("Green"));
    const auto other = fixture.draw({20, 0}, {30, 10});
    REQUIRE(fixture.editor.apply_saved_style(0));
    REQUIRE(domain::solid_color(fixture.shape(other).style.fill) == domain::brand::STATUS_OK);
    REQUIRE(fixture.editor.remove_style(0));
    REQUIRE(fixture.editor.document().styles().empty());
}

TEST_CASE("a PowerClip puts the frontmost shape first as the container", "[editor][powerclip]") {
    Fixture fixture;
    const auto content = fixture.draw({0, 0}, {100, 100});
    const auto frame = fixture.draw({10, 10}, {20, 20});
    fixture.editor.select({content, frame});
    REQUIRE(fixture.editor.powerclip_selection());
    REQUIRE(fixture.count() == 1);
    const std::vector<domain::Shape> selected = fixture.editor.selected_shapes();
    const auto& group = std::get<domain::GroupGeometry>(selected.front().geometry);
    REQUIRE(group.clip == domain::ClipMode::FirstChildClips);
    REQUIRE(group.children.front().id == frame);
}

TEST_CASE("arrays copy the selection once per map", "[editor][arrays]") {
    Fixture fixture;
    fixture.draw({0, 0}, {1, 1});
    const auto offsets = domain::grid_array(2, 2, {5, 5});
    std::vector<domain::Transform> maps;
    for (const domain::Vector offset : offsets) {
        maps.push_back(domain::Transform::translation(offset));
    }
    REQUIRE(fixture.editor.array_selection(maps));
    REQUIRE(fixture.count() == 4);
    REQUIRE(fixture.editor.next_undo() == EditAction::Array);
    REQUIRE(is_failure(fixture.editor.array_selection({}).error(), EditFailure::InvalidArray));
}

TEST_CASE("outlines become filled shapes of their own", "[editor][outline]") {
    Fixture fixture;
    const auto id = fixture.draw({0, 0}, {10, 10});
    REQUIRE(fixture.editor.outline_to_object());
    REQUIRE(fixture.count() == 2);
    REQUIRE_FALSE(fixture.shape(id).style.stroke.has_value());
    const auto created = fixture.editor.selection().ids().front();
    REQUIRE(domain::solid_color(fixture.shape(created).style.fill) == domain::brand::BLACK);
}

TEST_CASE("contours land behind outside and in front inside", "[editor][offset]") {
    Fixture fixture;
    const auto id = fixture.draw({0, 0}, {10, 10});
    REQUIRE(fixture.editor.offset_selection(2.0));
    REQUIRE(fixture.editor.document().layers().front().shapes.back().id == id);
    REQUIRE(is_failure(fixture.editor.offset_selection(0.0).error(), EditFailure::InvalidStyle));
}

TEST_CASE("texts follow the outline of another shape and can be straightened", "[editor][text]") {
    Fixture fixture;
    const auto path = fixture.draw({0, 0}, {50, 10});
    domain::Shape draft;
    draft.geometry =
        domain::TextGeometry{{0, 0}, "abc", {"Inter", 12, {}, {}}, {}, {}, std::nullopt};
    const auto text = fixture.editor.add(draft);
    REQUIRE(text.has_value());
    REQUIRE(fixture.editor.fit_text_to_path(*text, path));
    REQUIRE(std::get<domain::TextGeometry>(fixture.shape(*text).geometry).along.has_value());
    REQUIRE(fixture.editor.straighten_text(*text));
    REQUIRE_FALSE(std::get<domain::TextGeometry>(fixture.shape(*text).geometry).along.has_value());
    REQUIRE(fixture.editor.set_text_layout(*text, {domain::TextAlignment::Right, 150.0, 2.0}));
    REQUIRE(
        std::get<domain::TextGeometry>(fixture.shape(*text).geometry).layout.alignment ==
        domain::TextAlignment::Right);
    REQUIRE(is_failure(fixture.editor.set_text_layout(path, {}).error(), EditFailure::NotAText));
}

TEST_CASE("switching pages is not an undoable step", "[editor][pages]") {
    Fixture fixture;
    fixture.draw({0, 0}, {1, 1});
    REQUIRE(fixture.editor.add_sheet("Back", "L"));
    REQUIRE(fixture.editor.document().active_sheet() == 1);
    REQUIRE(fixture.editor.activate_sheet(0));
    REQUIRE(fixture.editor.next_undo() == EditAction::Pages);
    REQUIRE(fixture.count() == 1);
    REQUIRE_FALSE(fixture.editor.activate_sheet(7).has_value());
}

namespace {

/// An unfilled straight line from `from` to `to`, as the pen draws one.
domain::Shape line(domain::Point from, domain::Point to) {
    domain::Shape shape;
    shape.geometry = domain::PathGeometry{
        domain::Path{{domain::SubPath{from, {domain::LineSegment{to}}, domain::Closure::Open}}}};
    shape.style.fill.reset();
    return shape;
}

/// A closed box the fake algebra takes as the area the eraser sweeps.
domain::Path sweep(domain::Point min, domain::Point max) {
    return domain::Path{{domain::SubPath{
        min,
        {domain::LineSegment{{max.x, min.y}},
         domain::LineSegment{max},
         domain::LineSegment{{min.x, max.y}}},
        domain::Closure::Closed}}};
}

std::size_t pieces_of_line(const domain::Shape& shape) {
    const auto* path = std::get_if<domain::PathGeometry>(&shape.geometry);
    return path == nullptr ? 0 : path->path.subpaths.size();
}

} // namespace

TEST_CASE("the eraser cuts a line in two shapes, as the knife does", "[editor][erase]") {
    Fixture fixture;
    const auto added = fixture.editor.add(line({0, 50}, {100, 50}));
    REQUIRE(added);
    fixture.editor.clear_selection();
    REQUIRE(fixture.editor.erase(sweep({40, 45}, {60, 55}), 4.0));
    REQUIRE(fixture.count() == 2);
    for (const domain::Shape& piece : fixture.editor.document().layers().front().shapes) {
        REQUIRE(pieces_of_line(piece) == 1);
    }
    REQUIRE(pieces_of_line(fixture.shape(*added)) == 1);
}

TEST_CASE("a selected line cut in two keeps both pieces selected", "[editor][erase]") {
    Fixture fixture;
    const auto added = fixture.editor.add(line({0, 50}, {100, 50}));
    REQUIRE(added);
    fixture.editor.select({*added});
    REQUIRE(fixture.editor.erase(sweep({40, 45}, {60, 55}), 4.0));
    REQUIRE(fixture.count() == 2);
    REQUIRE(fixture.editor.selection().size() == 2);
}

TEST_CASE("a shape already made of several pieces stays one under the eraser", "[editor][erase]") {
    Fixture fixture;
    domain::Shape strokes = line({0, 50}, {100, 50});
    std::get<domain::PathGeometry>(strokes.geometry)
        .path.subpaths.push_back(
            domain::SubPath{{0, 80}, {domain::LineSegment{{100, 80}}}, domain::Closure::Open});
    const auto added = fixture.editor.add(strokes);
    REQUIRE(added);
    fixture.editor.clear_selection();
    REQUIRE(fixture.editor.erase(sweep({40, 45}, {60, 55}), 4.0));
    REQUIRE(fixture.count() == 1);
    REQUIRE(pieces_of_line(fixture.shape(*added)) == 3);
}

TEST_CASE("the eraser reaches what it crosses when the selection is elsewhere", "[editor][erase]") {
    Fixture fixture;
    const auto away = fixture.draw({150, 150}, {160, 160});
    const auto crossed = fixture.editor.add(line({0, 50}, {100, 50}));
    REQUIRE(crossed);
    fixture.editor.select({away});
    REQUIRE(fixture.editor.erase(sweep({40, 45}, {60, 55}), 4.0));
    REQUIRE(fixture.count() == 3);
    REQUIRE(pieces_of_line(fixture.shape(*crossed)) == 1);
    REQUIRE(domain::kind_of(fixture.shape(away).geometry) == domain::ShapeKind::Rectangle);
}

TEST_CASE("the eraser rubs out the members of a group", "[editor][erase]") {
    Fixture fixture;
    const auto first = fixture.editor.add(line({0, 50}, {100, 50}));
    const auto second = fixture.editor.add(line({0, 80}, {100, 80}));
    REQUIRE(first);
    REQUIRE(second);
    fixture.editor.select({*first, *second});
    REQUIRE(fixture.editor.group_selection());
    fixture.editor.clear_selection();
    REQUIRE(fixture.count() == 1);
    REQUIRE(fixture.editor.erase(sweep({40, 45}, {60, 55}), 4.0));
    const domain::Shape& group = fixture.editor.document().layers().front().shapes.front();
    const auto* members = std::get_if<domain::GroupGeometry>(&group.geometry);
    REQUIRE(members != nullptr);
    // The two pieces of the line cut stay in the group, as members of their own.
    REQUIRE(members->children.size() == 3);
    REQUIRE(fixture.count() == 1);
    for (const domain::Shape& member : members->children) {
        REQUIRE(pieces_of_line(member) == 1);
    }
}

TEST_CASE("the eraser names the pictures it reaches for their pixels", "[editor][erase]") {
    Fixture fixture;
    domain::Shape picture;
    picture.geometry = domain::ImageGeometry{{{0, 40}, {100, 60}}, nullptr};
    const auto image = fixture.editor.add(picture);
    const auto beside = fixture.editor.add(line({0, 50}, {100, 50}));
    REQUIRE(image);
    REQUIRE(beside);
    fixture.editor.clear_selection();
    const domain::Path area = fixture.editor.eraser_area(sweep({40, 45}, {60, 55}), 4.0);
    REQUIRE(fixture.editor.pictures_under_eraser(area) == std::vector{*image});
    REQUIRE(fixture.editor.pictures_under_eraser(sweep({150, 150}, {160, 160})).empty());
}

TEST_CASE("an eraser crossing nothing says so", "[editor][erase]") {
    Fixture fixture;
    fixture.draw({0, 0}, {10, 10});
    const auto outcome = fixture.editor.erase(sweep({150, 150}, {160, 160}), 4.0);
    REQUIRE_FALSE(outcome);
    REQUIRE(is_failure(outcome.error(), EditFailure::NothingToErase));
}

TEST_CASE("the eraser removes shapes it covers entirely", "[editor][erase]") {
    Fixture fixture;
    fixture.draw({0, 0}, {10, 10});
    const domain::Path swipe{
        {domain::SubPath{{0, 5}, {domain::LineSegment{{10, 5}}}, domain::Closure::Open}}};
    REQUIRE(fixture.editor.erase(swipe, 4.0));
    REQUIRE(fixture.editor.next_undo() == EditAction::Erase);
}

TEST_CASE("a line dragged onto the end of another becomes one line with it", "[editor][join]") {
    Fixture fixture;
    const auto first = fixture.editor.add(line({0, 0}, {40, 0}));
    const auto second = fixture.editor.add(line({50, 0}, {90, 0}));
    REQUIRE(first);
    REQUIRE(second);
    const domain::Path moved{
        {domain::SubPath{{0, 0}, {domain::LineSegment{{50, 0}}}, domain::Closure::Open}}};
    REQUIRE(fixture.editor.join_path_with(*first, moved, *second, 1e-4));
    REQUIRE(fixture.count() == 1);
    REQUIRE(fixture.editor.next_undo() == EditAction::JoinCurves);
    const auto& joined = std::get<domain::PathGeometry>(fixture.shape(*first).geometry).path;
    REQUIRE(joined.subpaths.size() == 1);
    REQUIRE(joined.subpaths.front().segments.size() == 2);
    REQUIRE(joined.subpaths.front().closure == domain::Closure::Open);
    REQUIRE(fixture.editor.selection().size() == 1);
}

TEST_CASE("joining a line to a missing shape or to itself fails", "[editor][join]") {
    Fixture fixture;
    const auto first = fixture.editor.add(line({0, 0}, {40, 0}));
    REQUIRE(first);
    const domain::Path same = std::get<domain::PathGeometry>(fixture.shape(*first).geometry).path;
    REQUIRE_FALSE(fixture.editor.join_path_with(*first, same, *first, 1e-4));
    REQUIRE_FALSE(fixture.editor.join_path_with(*first, same, domain::ShapeId{9'999}, 1e-4));
    REQUIRE(fixture.count() == 1);
}
