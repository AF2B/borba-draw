#include "borba/draw/domain/snap.hpp"

#include <algorithm>
#include <array>
#include <cmath>

namespace borba::draw::domain {

namespace {

void consider(std::optional<double>& best, double correction, double threshold) {
    if (std::abs(correction) > threshold) {
        return;
    }
    if (!best || std::abs(correction) < std::abs(*best)) {
        best = correction;
    }
}

} // namespace

std::optional<double> snap_correction(
    std::span<const double> moving,
    std::span<const double> targets,
    std::optional<double> grid_spacing,
    double threshold) {
    std::optional<double> best;
    for (const double coordinate : moving) {
        for (const double target : targets) {
            consider(best, target - coordinate, threshold);
        }
        if (grid_spacing && *grid_spacing > LENGTH_EPSILON) {
            const double line = std::round(coordinate / *grid_spacing) * *grid_spacing;
            consider(best, line - coordinate, threshold);
        }
    }
    return best;
}

Point snap_point(Point point, const SnapField& field, double threshold) {
    const std::array xs{point.x};
    const std::array ys{point.y};
    const double dx = snap_correction(xs, field.xs, field.grid_spacing, threshold).value_or(0.0);
    const double dy = snap_correction(ys, field.ys, field.grid_spacing, threshold).value_or(0.0);
    return point + Vector{dx, dy};
}

Vector snap_offset(const Rect& box, Vector offset, const SnapField& field, double threshold) {
    const Rect moved{box.min + offset, box.max + offset};
    const std::array xs{moved.min.x, moved.center().x, moved.max.x};
    const std::array ys{moved.min.y, moved.center().y, moved.max.y};
    const double dx = snap_correction(xs, field.xs, field.grid_spacing, threshold).value_or(0.0);
    const double dy = snap_correction(ys, field.ys, field.grid_spacing, threshold).value_or(0.0);
    return offset + Vector{dx, dy};
}

std::vector<AlignmentLine>
alignment_lines(const Rect& box, std::span<const Rect> others, double tolerance) {
    std::vector<AlignmentLine> lines;
    const std::array box_xs{box.min.x, box.center().x, box.max.x};
    const std::array box_ys{box.min.y, box.center().y, box.max.y};
    for (const Rect& other : others) {
        const std::array other_xs{other.min.x, other.center().x, other.max.x};
        const std::array other_ys{other.min.y, other.center().y, other.max.y};
        const double top = std::min(box.min.y, other.min.y);
        const double bottom = std::max(box.max.y, other.max.y);
        const double left = std::min(box.min.x, other.min.x);
        const double right = std::max(box.max.x, other.max.x);
        for (const double x : box_xs) {
            for (const double target : other_xs) {
                if (std::abs(x - target) <= tolerance) {
                    lines.push_back({{target, top}, {target, bottom}});
                }
            }
        }
        for (const double y : box_ys) {
            for (const double target : other_ys) {
                if (std::abs(y - target) <= tolerance) {
                    lines.push_back({{left, target}, {right, target}});
                }
            }
        }
    }
    return lines;
}

} // namespace borba::draw::domain
