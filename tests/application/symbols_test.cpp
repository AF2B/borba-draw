#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/application/editor.hpp"

#include "support/fake_engines.hpp"
#include "support/shapes.hpp"

using namespace borba::draw;
using application::EditAction;
using application::EditFailure;
using application::Editor;
using Catch::Matchers::WithinAbs;
using testing::rectangle;

namespace {

constexpr double TOLERANCE = 1e-9;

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

    [[nodiscard]] const domain::GroupGeometry& group(domain::ShapeId id) const {
        return std::get<domain::GroupGeometry>(shape(id).geometry);
    }

    [[nodiscard]] domain::ShapeId only_selected() const {
        REQUIRE(editor.selection().size() == 1);
        return editor.selection().ids().front();
    }

    /// A symbol of two squares, its instance where they were, and a second instance at 150, 150.
    std::pair<domain::SymbolId, std::array<domain::ShapeId, 2>> two_instances() {
        const auto first = draw({0, 0}, {10, 10});
        const auto second = draw({20, 0}, {30, 10});
        editor.select({first, second});
        const auto symbol = editor.make_symbol("Rivet");
        REQUIRE(symbol);
        const domain::ShapeId made = only_selected();
        REQUIRE(editor.place_symbol(*symbol, {150, 150}));
        return {*symbol, {made, only_selected()}};
    }
};

} // namespace

TEST_CASE("a selection becomes a symbol and its instance takes its place", "[symbols]") {
    Fixture fixture;
    const auto [symbol, instances] = fixture.two_instances();
    const auto& document = fixture.editor.document();
    REQUIRE(document.symbols().size() == 1);
    REQUIRE(document.symbols().front().name == "Rivet");
    REQUIRE(document.layers().front().shapes.size() == 2);
    REQUIRE(document.instance_count(symbol) == 2);
    REQUIRE(fixture.group(instances[0]).symbol == symbol);
    REQUIRE(fixture.group(instances[0]).children.size() == 2);
    const auto placed = domain::bounds(fixture.shape(instances[1]));
    REQUIRE(placed);
    REQUIRE_THAT(placed->center().x, WithinAbs(150, TOLERANCE));
    REQUIRE_THAT(placed->center().y, WithinAbs(150, TOLERANCE));
}

TEST_CASE("editing a symbol changes every instance and keeps where each one is", "[symbols]") {
    Fixture fixture;
    const auto [symbol, instances] = fixture.two_instances();
    REQUIRE(fixture.editor.transform_selection(
        domain::Transform::translation({-50, 0}), EditAction::Move));

    REQUIRE(fixture.editor.edit_symbol(symbol, "Symbol: Rivet", "Layer 1"));
    const auto& editing = fixture.editor.document();
    REQUIRE(editing.sheets().size() == 2);
    REQUIRE(editing.sheets()[editing.active_sheet()].editing == symbol);
    const auto page_shapes = editing.layers().front().shapes;
    REQUIRE(page_shapes.size() == 2);
    // Drop one of the two squares and save the symbol.
    fixture.editor.select({page_shapes.back().id});
    REQUIRE(fixture.editor.remove_selection());
    REQUIRE(fixture.editor.finish_symbol_edit());

    const auto& done = fixture.editor.document();
    REQUIRE(done.sheets().size() == 1);
    REQUIRE(done.symbols().front().shapes.size() == 1);
    for (const domain::ShapeId instance : instances) {
        REQUIRE(fixture.group(instance).children.size() == 1);
    }
    // The second instance kept its own place (centred on 150, then moved 50 left): the square
    // left at 0..10 in the symbol lands at 85.
    REQUIRE_THAT(domain::bounds(fixture.shape(instances[1]))->min.x, WithinAbs(85, TOLERANCE));
    // Undoing brings back the symbol page with its edits, and the old symbol.
    REQUIRE(fixture.editor.undo() == EditAction::FinishSymbol);
    const auto& undone = fixture.editor.document();
    REQUIRE(undone.sheets()[undone.active_sheet()].editing == symbol);
    REQUIRE(undone.symbols().front().shapes.size() == 2);
}

TEST_CASE("a symbol cannot hold itself and only symbol pages can be finished", "[symbols]") {
    Fixture fixture;
    const auto [symbol, instances] = fixture.two_instances();
    REQUIRE(
        fixture.editor.finish_symbol_edit().error() ==
        application::EditError{EditFailure::NotEditingSymbol});
    REQUIRE(fixture.editor.edit_symbol(symbol, "Symbol", "Layer 1"));
    REQUIRE(fixture.editor.place_symbol(symbol, {0, 0}));
    REQUIRE(
        fixture.editor.finish_symbol_edit().error() ==
        application::EditError{EditFailure::SymbolInsideItself});
}

TEST_CASE("broken links and deleted symbols leave plain groups", "[symbols]") {
    Fixture fixture;
    const auto [symbol, instances] = fixture.two_instances();
    fixture.editor.select({instances[0]});
    REQUIRE(fixture.editor.break_symbol_links());
    REQUIRE_FALSE(fixture.group(instances[0]).symbol);
    REQUIRE(fixture.editor.document().instance_count(symbol) == 1);
    REQUIRE(
        fixture.editor.break_symbol_links().error() ==
        application::EditError{EditFailure::NotASymbol});

    REQUIRE(fixture.editor.remove_symbol(symbol));
    REQUIRE(fixture.editor.document().symbols().empty());
    REQUIRE_FALSE(fixture.group(instances[1]).symbol);
    REQUIRE(fixture.group(instances[1]).children.size() == 2);
}
