#pragma once

// The drawing the benchmarks time: the shapes of a traced ornament with its hatching, about
// 9 000 shapes and 300 000 nodes at scale 1. Shared by `borbadraw_bench` and
// `borbadraw_ui_bench`.
#include <cmath>
#include <cstdint>
#include <numbers>
#include <random>

#include "borba/draw/domain/document.hpp"

namespace borba::draw::bench {

inline constexpr int LEAVES = 400;
inline constexpr int LEAF_SEGMENTS = 80;
inline constexpr int HATCHES = 8000;
inline constexpr int HATCH_SEGMENTS = 8;
inline constexpr double PAGE_MM = 600.0;
inline constexpr std::uint32_t SEED = 42;

/// A wobbly closed outline of `segments` curves around `centre`.
inline domain::Path blob(domain::Point centre, double radius, int segments, std::mt19937& random) {
    std::uniform_real_distribution<double> wobble{0.7, 1.3};
    const auto at = [&](int index, double factor) {
        const double angle = 2.0 * std::numbers::pi * index / segments;
        return domain::Point{
            centre.x + (radius * factor * std::cos(angle)),
            centre.y + (radius * factor * std::sin(angle))};
    };
    domain::SubPath outline{at(0, 1.0), {}, domain::Closure::Closed};
    for (int index = 1; index <= segments; ++index) {
        outline.segments.emplace_back(
            domain::CubicSegment{
                at(index - 1, wobble(random)), at(index, wobble(random)), at(index, 1.0)});
    }
    return domain::Path{{outline}};
}

inline domain::Document ornament(int scale) {
    domain::Document document =
        domain::Document::create(*domain::PageSize::of(PAGE_MM, PAGE_MM), "Layer 1");
    std::mt19937 random{SEED};
    std::uniform_real_distribution<double> place{20.0, PAGE_MM - 20.0};
    const auto add = [&](domain::Path path) {
        domain::Shape shape;
        shape.geometry = domain::PathGeometry{std::move(path)};
        shape.style.fill = domain::Paint{domain::brand::BLACK};
        shape.style.stroke.reset();
        (void)document.insert(document.with_fresh_ids(std::move(shape)));
    };
    for (int leaf = 0; leaf < LEAVES * scale; ++leaf) {
        add(blob({place(random), place(random)}, 15.0, LEAF_SEGMENTS, random));
    }
    for (int hatch = 0; hatch < HATCHES * scale; ++hatch) {
        add(blob({place(random), place(random)}, 1.0, HATCH_SEGMENTS, random));
    }
    return document;
}

} // namespace borba::draw::bench
