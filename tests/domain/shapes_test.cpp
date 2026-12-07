#include <catch2/catch_test_macros.hpp>

#include "borba/draw/domain/document.hpp"

#include "support/shapes.hpp"

using namespace borba::draw::domain;
using borba::draw::testing::rectangle;

namespace {

Shape numbered(std::uint64_t id) {
    Shape shape = rectangle({0, 0}, {static_cast<double>(id), 1});
    shape.id = ShapeId{id};
    return shape;
}

std::vector<std::uint64_t> ids_of(const Shapes& shapes) {
    std::vector<std::uint64_t> ids;
    for (const Shape& shape : shapes) {
        ids.push_back(shape.id.value);
    }
    return ids;
}

} // namespace

TEST_CASE("a copied list shares every shape until one is edited", "[shapes]") {
    Shapes original{numbered(1), numbered(2), numbered(3)};
    Shapes copy = original;
    REQUIRE(&copy[0] == &original[0]);
    REQUIRE(&copy[2] == &original[2]);

    copy.edit(1).name = "changed";
    REQUIRE(original[1].name.empty());
    REQUIRE(copy[1].name == "changed");
    REQUIRE(&copy[1] != &original[1]);
    // The others are still the very same objects.
    REQUIRE(&copy[0] == &original[0]);
    REQUIRE(&copy[2] == &original[2]);
    REQUIRE(copy != original);
}

TEST_CASE("a shape no other list shares is edited in place", "[shapes]") {
    Shapes shapes{numbered(1)};
    const Shape* before = &shapes[0];
    shapes.edit(0).name = "kept";
    REQUIRE(&shapes[0] == before);
}

TEST_CASE("lists compare by their shapes, shared or not", "[shapes]") {
    const Shapes left{numbered(1), numbered(2)};
    const Shapes right{numbered(1), numbered(2)};
    REQUIRE(left == right);
    REQUIRE(left != Shapes{numbered(1)});
    REQUIRE(Shapes{} == Shapes{});
}

TEST_CASE("reordering moves shapes without copying them", "[shapes]") {
    Shapes shapes{numbered(1), numbered(2), numbered(3), numbered(4)};
    const Shape* last = &shapes[3];
    shapes.move_to(3, 0);
    REQUIRE(ids_of(shapes) == std::vector<std::uint64_t>{4, 1, 2, 3});
    REQUIRE(&shapes[0] == last);
    shapes.move_to(0, 3);
    REQUIRE(ids_of(shapes) == std::vector<std::uint64_t>{1, 2, 3, 4});
    shapes.swap_at(0, 1);
    REQUIRE(ids_of(shapes) == std::vector<std::uint64_t>{2, 1, 3, 4});
    shapes.stable_partition([](const Shape& shape) { return shape.id.value % 2 == 1; });
    REQUIRE(ids_of(shapes) == std::vector<std::uint64_t>{1, 3, 2, 4});
    REQUIRE(shapes.erase_if([](const Shape& shape) { return shape.id.value > 2; }) == 2);
    REQUIRE(ids_of(shapes) == std::vector<std::uint64_t>{1, 2});
}

TEST_CASE("an edit leaves the shapes it did not touch shared with the step before", "[shapes]") {
    Document document = Document::create(PageSize::a4(), "Layer 1");
    REQUIRE(document.insert(document.with_fresh_ids(rectangle({0, 0}, {10, 10}))));
    REQUIRE(document.insert(document.with_fresh_ids(rectangle({20, 0}, {30, 10}))));
    const Document before = document;
    const ShapeId moved = document.layers().front().shapes.back().id;
    REQUIRE(document.update(
        moved, [](Shape& shape) { shape.transform = Transform::translation({5, 0}); }));
    const auto& now = document.layers().front().shapes;
    const auto& then = before.layers().front().shapes;
    REQUIRE(&now[0] == &then[0]);
    REQUIRE(&now[1] != &then[1]);
    REQUIRE(then[1].transform == Transform{});
}
