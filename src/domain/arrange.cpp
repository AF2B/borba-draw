#include "borba/draw/domain/arrange.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace borba::draw::domain {

namespace {

/// Fewest shapes that leave any gap to even out.
constexpr std::size_t MIN_DISTRIBUTED = 3;
constexpr double FULL_TURN_DEGREES = 360.0;

Vector offset_to(const Rect& box, const Rect& all, Alignment alignment) {
    switch (alignment) {
    case Alignment::Left:
        return {all.min.x - box.min.x, 0.0};
    case Alignment::CenterHorizontal:
        return {all.center().x - box.center().x, 0.0};
    case Alignment::Right:
        return {all.max.x - box.max.x, 0.0};
    case Alignment::Top:
        return {0.0, all.min.y - box.min.y};
    case Alignment::CenterVertical:
        return {0.0, all.center().y - box.center().y};
    case Alignment::Bottom:
        return {0.0, all.max.y - box.max.y};
    }
    return {};
}

double center_along(const Rect& box, Axis axis) {
    switch (axis) {
    case Axis::Horizontal:
        return box.center().x;
    case Axis::Vertical:
        return box.center().y;
    }
    return 0.0;
}

Vector along(Axis axis, double distance) {
    switch (axis) {
    case Axis::Horizontal:
        return {distance, 0.0};
    case Axis::Vertical:
        return {0.0, distance};
    }
    return {};
}

} // namespace

std::vector<Vector> align_offsets(std::span<const Rect> boxes, Alignment alignment) {
    const std::optional<Rect> all = united(boxes);
    std::vector<Vector> offsets;
    offsets.reserve(boxes.size());
    for (const Rect& box : boxes) {
        offsets.push_back(all ? offset_to(box, *all, alignment) : Vector{});
    }
    return offsets;
}

std::vector<Vector> distribute_offsets(std::span<const Rect> boxes, Axis axis) {
    std::vector<Vector> offsets(boxes.size());
    if (boxes.size() < MIN_DISTRIBUTED) {
        return offsets;
    }
    std::vector<std::size_t> order(boxes.size());
    std::ranges::iota(order, std::size_t{0});
    std::ranges::stable_sort(order, [&](std::size_t left, std::size_t right) {
        return center_along(boxes[left], axis) < center_along(boxes[right], axis);
    });
    const double first = center_along(boxes[order.front()], axis);
    const double last = center_along(boxes[order.back()], axis);
    const double step = (last - first) / static_cast<double>(boxes.size() - 1);
    for (std::size_t rank = 0; rank < order.size(); ++rank) {
        const std::size_t index = order[rank];
        const double target = first + (step * static_cast<double>(rank));
        offsets[index] = along(axis, target - center_along(boxes[index], axis));
    }
    return offsets;
}

std::vector<Vector> grid_array(int rows, int columns, Vector spacing) {
    std::vector<Vector> offsets;
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            if (row == 0 && column == 0) {
                continue;
            }
            offsets.push_back(
                {spacing.dx * static_cast<double>(column), spacing.dy * static_cast<double>(row)});
        }
    }
    return offsets;
}

std::vector<Transform> circular_array(int count, Point center, Angle sweep) {
    std::vector<Transform> maps;
    if (count < 2) {
        return maps;
    }
    const bool full_turn = std::abs(std::abs(sweep.degrees()) - FULL_TURN_DEGREES) < LENGTH_EPSILON;
    const int gaps = full_turn ? count : count - 1;
    const double step = sweep.radians / static_cast<double>(gaps);
    for (int item = 1; item < count; ++item) {
        maps.push_back(Transform::rotation({step * static_cast<double>(item)}, center));
    }
    return maps;
}

} // namespace borba::draw::domain
