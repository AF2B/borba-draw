#include <catch2/catch_test_macros.hpp>

#include "borba/draw/domain/document.hpp"

#include "support/shapes.hpp"

using namespace borba::draw::domain;
using borba::draw::testing::rectangle;

namespace {

Document blank() {
    return Document::create(PageSize::a4(), "Layer 1");
}

ShapeId add(Document& document, Shape shape) {
    shape = document.with_fresh_ids(std::move(shape));
    const ShapeId id = shape.id;
    REQUIRE(document.insert(std::move(shape)).has_value());
    return id;
}

std::vector<ShapeId> order_of(const Document& document) {
    std::vector<ShapeId> ids;
    for (const Shape& shape : document.layers().front().shapes) {
        ids.push_back(shape.id);
    }
    return ids;
}

} // namespace

TEST_CASE("a new document has one active layer and an A4 page", "[document]") {
    const Document document = blank();
    REQUIRE(document.layers().size() == 1);
    REQUIRE(document.active_layer() == document.layers().front().id);
    REQUIRE(document.page().width() == 210.0);
    REQUIRE(document.page().height() == 297.0);
}

TEST_CASE("page sizes outside the limits are refused", "[document]") {
    REQUIRE(PageSize::of(0.5, 100).error() == DocumentError::InvalidPageSize);
    REQUIRE(PageSize::of(100, PageSize::MAX_MM + 1).error() == DocumentError::InvalidPageSize);
}

TEST_CASE("ids are never handed out twice", "[document]") {
    Document document = blank();
    const ShapeId first = add(document, rectangle({0, 0}, {1, 1}));
    const ShapeId second = add(document, rectangle({0, 0}, {1, 1}));
    REQUIRE(first != second);
    Shape clash = rectangle({0, 0}, {1, 1});
    clash.id = first;
    REQUIRE(document.insert(clash).error() == DocumentError::DuplicateId);
}

TEST_CASE("a locked layer refuses new shapes and edits", "[document]") {
    Document document = blank();
    const ShapeId id = add(document, rectangle({0, 0}, {1, 1}));
    REQUIRE(document.set_layer_lock(document.active_layer(), Lock::Locked).has_value());
    REQUIRE(
        document.insert(document.with_fresh_ids(rectangle({0, 0}, {1, 1}))).error() ==
        DocumentError::LayerLocked);
    REQUIRE(document.update(id, [](Shape&) {}).error() == DocumentError::LayerLocked);
}

TEST_CASE("the last layer cannot be removed", "[document]") {
    Document document = blank();
    REQUIRE(document.remove_layer(document.active_layer()).error() == DocumentError::LastLayer);
    const LayerId second = document.add_layer("Layer 2");
    REQUIRE(document.active_layer() == second);
    REQUIRE(document.remove_layer(second).has_value());
    REQUIRE(document.active_layer() == document.layers().front().id);
}

TEST_CASE("z-order moves shapes within their layer", "[document]") {
    Document document = blank();
    const ShapeId back = add(document, rectangle({0, 0}, {1, 1}));
    const ShapeId middle = add(document, rectangle({0, 0}, {1, 1}));
    const ShapeId front = add(document, rectangle({0, 0}, {1, 1}));
    const std::array moving{back};
    REQUIRE(document.reorder(moving, ZOrder::Raise).has_value());
    REQUIRE(order_of(document) == std::vector{middle, back, front});
    REQUIRE(document.reorder(moving, ZOrder::ToFront).has_value());
    REQUIRE(order_of(document) == std::vector{middle, front, back});
    REQUIRE(document.reorder(moving, ZOrder::ToBack).has_value());
    REQUIRE(order_of(document) == std::vector{back, middle, front});
}

TEST_CASE("grouping keeps the stacking place of the frontmost member", "[document]") {
    Document document = blank();
    const ShapeId first = add(document, rectangle({0, 0}, {1, 1}));
    const ShapeId other = add(document, rectangle({0, 0}, {1, 1}));
    const ShapeId second = add(document, rectangle({5, 5}, {6, 6}));
    const ShapeId group_id = document.allocate_id();
    const std::array members{second, first};
    REQUIRE(document.group(members, group_id).has_value());
    REQUIRE(order_of(document) == std::vector{other, group_id});
    const auto children = document.ungroup(group_id);
    REQUIRE(children.has_value());
    REQUIRE(*children == std::vector{first, second});
    REQUIRE(order_of(document) == std::vector{other, first, second});
}

TEST_CASE("ungrouping bakes the group transform into the children", "[document]") {
    Document document = blank();
    const ShapeId a = add(document, rectangle({0, 0}, {1, 1}));
    const ShapeId b = add(document, rectangle({2, 2}, {3, 3}));
    const ShapeId group_id = document.allocate_id();
    const std::array members{a, b};
    REQUIRE(document.group(members, group_id).has_value());
    REQUIRE(document.update(
        group_id, [](Shape& group) { group.transform = Transform::translation({10, 0}); }));
    REQUIRE(document.ungroup(group_id).has_value());
    REQUIRE(bounds(document.find(a)->get())->min == Point{10, 0});
}

TEST_CASE("only one shape is not a group", "[document]") {
    Document document = blank();
    const std::array members{add(document, rectangle({0, 0}, {1, 1}))};
    REQUIRE(
        document.group(members, document.allocate_id()).error() == DocumentError::NothingToGroup);
}

TEST_CASE("clicks find the frontmost selectable shape", "[document]") {
    Document document = blank();
    const ShapeId back = add(document, rectangle({0, 0}, {10, 10}));
    const ShapeId front = add(document, rectangle({5, 5}, {15, 15}));
    REQUIRE(document.shape_at({7, 7}, 0.1) == front);
    REQUIRE(document.update(front, [](Shape& shape) { shape.lock = Lock::Locked; }));
    REQUIRE(document.shape_at({7, 7}, 0.1) == back);
    REQUIRE_FALSE(document.shape_at({50, 50}, 0.1).has_value());
}

TEST_CASE("area selection distinguishes enclosed from touching", "[document]") {
    Document document = blank();
    const ShapeId inside = add(document, rectangle({1, 1}, {2, 2}));
    const ShapeId across = add(document, rectangle({8, 8}, {20, 20}));
    REQUIRE(document.shapes_in({{0, 0}, {10, 10}}, AreaSelection::Enclosed) == std::vector{inside});
    REQUIRE(
        document.shapes_in({{0, 0}, {10, 10}}, AreaSelection::Touching) ==
        std::vector{inside, across});
}

TEST_CASE("restoring refuses documents that break an invariant", "[document]") {
    const LayerId layer{1};
    REQUIRE(Document::restore(PageSize::a4(), {}, {}, layer).error() == DocumentError::NoLayers);
    Shape shape = rectangle({0, 0}, {1, 1});
    shape.id = ShapeId{4};
    std::vector<Layer> twice{Layer{layer, "A", {}, {}, {shape, shape}}};
    REQUIRE(
        Document::restore(PageSize::a4(), twice, {}, layer).error() == DocumentError::DuplicateId);
    std::vector<Layer> once{Layer{layer, "A", {}, {}, {shape}}};
    REQUIRE(
        Document::restore(PageSize::a4(), once, {}, LayerId{9}).error() ==
        DocumentError::LayerNotFound);
    auto restored = Document::restore(PageSize::a4(), once, {}, layer);
    REQUIRE(restored.has_value());
    REQUIRE(restored->allocate_id().value == 5);
}

TEST_CASE("guides are added, moved and removed by index", "[document]") {
    Document document = blank();
    document.add_guide({Orientation::Vertical, 10});
    REQUIRE(document.move_guide(0, 20).has_value());
    REQUIRE(document.guides().front().position == 20);
    REQUIRE(document.remove_guide(3).error() == DocumentError::GuideNotFound);
    REQUIRE(document.remove_guide(0).has_value());
    REQUIRE(document.guides().empty());
}

TEST_CASE("an id already on the page is refused however it got there", "[document]") {
    Document document = blank();
    const ShapeId loose = add(document, rectangle({0, 0}, {10, 10}));

    // Pieces a group gained through an edit count as used too.
    const ShapeId holder = add(document, rectangle({20, 0}, {30, 10}));
    Shape piece = document.with_fresh_ids(rectangle({40, 0}, {50, 10}));
    const ShapeId piece_id = piece.id;
    REQUIRE(document.update(holder, [&piece](Shape& shape) {
        shape.geometry = GroupGeometry{Shapes{{piece}}, ClipMode::None, std::nullopt};
    }));

    for (const ShapeId used : {loose, holder, piece_id}) {
        Shape clash = rectangle({60, 0}, {70, 10});
        clash.id = used;
        REQUIRE(document.insert(clash).error() == DocumentError::DuplicateId);
    }

    // Fresh ids still go in, many at once.
    constexpr int MANY = 500;
    for (int count = 0; count < MANY; ++count) {
        add(document, rectangle({0, 20}, {5, 25}));
    }
    REQUIRE(document.layers().front().shapes.size() == 2 + MANY);
}
