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

namespace {

constexpr double PERCENT = 100.0;
/// Skews this close to a right angle would throw the shape to infinity.
constexpr double MAX_SKEW_DEGREES = 89.0;

/// The factor that takes `current` to `wanted`; 1 for a box flat on that axis.
std::optional<double> size_factor(double current, double wanted) {
    if (current < LENGTH_EPSILON) {
        return 1.0;
    }
    if (std::abs(wanted) < LENGTH_EPSILON) {
        return std::nullopt;
    }
    return wanted / current;
}

Transform about(Point pivot, const AffineMatrix& linear) {
    return Transform::translation(Point{} - pivot)
        .then(Transform::from_matrix(linear))
        .then(Transform::translation(pivot - Point{}));
}

} // namespace

Point reference_point(const Rect& box, Reference reference) {
    const Point centre = box.center();
    switch (reference) {
    case Reference::TopLeft:
        return box.min;
    case Reference::Top:
        return {centre.x, box.min.y};
    case Reference::TopRight:
        return {box.max.x, box.min.y};
    case Reference::Left:
        return {box.min.x, centre.y};
    case Reference::Centre:
        return centre;
    case Reference::Right:
        return {box.max.x, centre.y};
    case Reference::BottomLeft:
        return {box.min.x, box.max.y};
    case Reference::Bottom:
        return {centre.x, box.max.y};
    case Reference::BottomRight:
        return box.max;
    }
    return centre;
}

std::optional<Transform> numeric_map(const Rect& box, const NumericTransform& request) {
    const Point pivot = reference_point(box, request.reference);
    switch (request.kind) {
    case TransformKind::Position:
        return request.placement == Placement::Relative
                   ? Transform::translation({request.first, request.second})
                   : Transform::translation(Point{request.first, request.second} - pivot);
    case TransformKind::Rotate:
        // The page's y grows downwards, so a counter-clockwise turn is a negative angle.
        return Transform::rotation(Angle::from_degrees(-request.first), pivot);
    case TransformKind::Scale: {
        const Scale factors{request.first / PERCENT, request.second / PERCENT};
        if (std::abs(factors.x) < LENGTH_EPSILON || std::abs(factors.y) < LENGTH_EPSILON) {
            return std::nullopt;
        }
        return Transform::scaling(factors, pivot);
    }
    case TransformKind::Size: {
        const auto x = size_factor(box.width(), request.first);
        const auto y = size_factor(box.height(), request.second);
        if (!x || !y) {
            return std::nullopt;
        }
        return Transform::scaling({*x, *y}, pivot);
    }
    case TransformKind::Skew: {
        if (std::abs(request.first) > MAX_SKEW_DEGREES ||
            std::abs(request.second) > MAX_SKEW_DEGREES) {
            return std::nullopt;
        }
        const double horizontal = std::tan(Angle::from_degrees(request.first).radians);
        const double vertical = std::tan(Angle::from_degrees(request.second).radians);
        return about(pivot, {1.0, vertical, horizontal, 1.0, 0.0, 0.0});
    }
    }
    return std::nullopt;
}

std::vector<Transform> repeated(const Transform& map, int copies) {
    std::vector<Transform> maps;
    maps.reserve(static_cast<std::size_t>(std::max(copies, 0)));
    Transform current = map;
    for (int copy = 0; copy < copies; ++copy) {
        maps.push_back(current);
        current = current.then(map);
    }
    return maps;
}

} // namespace borba::draw::domain
