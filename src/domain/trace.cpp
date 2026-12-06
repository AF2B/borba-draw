#include "borba/draw/domain/trace.hpp"

#include <cstdint>
#include <optional>
#include <unordered_map>

#include "pixel_loops.hpp"

namespace borba::draw::domain {

namespace {

/// Loops shorter than this many corners are pixel noise.
constexpr std::size_t MIN_LOOP_CORNERS = 3;

/// A corner of the pixel grid.
struct Corner {
    int x = 0;
    int y = 0;
};

/// A pixel edge between ink and paper, directed so that ink is on its right.
struct Edge {
    Corner from;
    Corner to;
    bool used = false;
};

std::int64_t key_of(Corner corner, int width) {
    return (static_cast<std::int64_t>(corner.y) * (static_cast<std::int64_t>(width) + 1)) +
           corner.x;
}

std::vector<Edge> boundary_edges(const Bitmap& bitmap) {
    std::vector<Edge> edges;
    for (int y = 0; y < bitmap.height; ++y) {
        for (int x = 0; x < bitmap.width; ++x) {
            if (!bitmap.inked(x, y)) {
                continue;
            }
            if (!bitmap.inked(x, y - 1)) {
                edges.push_back({{x, y}, {x + 1, y}});
            }
            if (!bitmap.inked(x + 1, y)) {
                edges.push_back({{x + 1, y}, {x + 1, y + 1}});
            }
            if (!bitmap.inked(x, y + 1)) {
                edges.push_back({{x + 1, y + 1}, {x, y + 1}});
            }
            if (!bitmap.inked(x - 1, y)) {
                edges.push_back({{x, y + 1}, {x, y}});
            }
        }
    }
    return edges;
}

/// Turn direction: positive when `next` turns right of `previous` (y grows downwards).
int turn(const Edge& previous, const Edge& next) {
    const int ax = previous.to.x - previous.from.x;
    const int ay = previous.to.y - previous.from.y;
    const int bx = next.to.x - next.from.x;
    const int by = next.to.y - next.from.y;
    return (ax * by) - (ay * bx);
}

std::vector<Point> walk(
    std::vector<Edge>& edges,
    const std::unordered_multimap<std::int64_t, std::size_t>& starts,
    std::size_t first,
    int width) {
    std::vector<Point> loop;
    std::size_t current = first;
    while (!edges[current].used) {
        edges[current].used = true;
        loop.push_back(
            {static_cast<double>(edges[current].from.x),
             static_cast<double>(edges[current].from.y)});
        const auto [begin, end] = starts.equal_range(key_of(edges[current].to, width));
        std::optional<std::size_t> next;
        for (auto candidate = begin; candidate != end; ++candidate) {
            if (edges[candidate->second].used) {
                continue;
            }
            if (!next || turn(edges[current], edges[candidate->second]) >
                             turn(edges[current], edges[*next])) {
                next = candidate->second;
            }
        }
        if (!next) {
            break;
        }
        current = *next;
    }
    return loop;
}

/// Ramer–Douglas–Peucker on a closed loop, iterative.
std::vector<Point> simplified_loop(const std::vector<Point>& loop, double tolerance) {
    if (loop.size() <= MIN_LOOP_CORNERS) {
        return loop;
    }
    std::vector<bool> keep(loop.size() + 1, false);
    std::vector<Point> closed = loop;
    closed.push_back(loop.front());
    keep.front() = true;
    keep.back() = true;
    const std::size_t middle = closed.size() / 2;
    std::vector<std::pair<std::size_t, std::size_t>> ranges{
        {0, middle}, {middle, closed.size() - 1}};
    keep[middle] = true;
    while (!ranges.empty()) {
        const auto [first, last] = ranges.back();
        ranges.pop_back();
        double farthest = 0.0;
        std::size_t split = first;
        for (std::size_t index = first + 1; index < last; ++index) {
            const double gap = distance_to_segment(closed[index], closed[first], closed[last]);
            if (gap > farthest) {
                farthest = gap;
                split = index;
            }
        }
        if (farthest > tolerance) {
            keep[split] = true;
            ranges.emplace_back(first, split);
            ranges.emplace_back(split, last);
        }
    }
    std::vector<Point> result;
    for (std::size_t index = 0; index + 1 < closed.size(); ++index) {
        if (keep[index]) {
            result.push_back(closed[index]);
        }
    }
    return result;
}

} // namespace

std::optional<std::vector<std::vector<Point>>>
pixel_loops(const Bitmap& bitmap, const std::stop_token& stop) {
    std::vector<Edge> edges = boundary_edges(bitmap);
    std::unordered_multimap<std::int64_t, std::size_t> starts;
    starts.reserve(edges.size());
    for (std::size_t index = 0; index < edges.size(); ++index) {
        starts.emplace(key_of(edges[index].from, bitmap.width), index);
    }
    std::vector<std::vector<Point>> loops;
    for (std::size_t index = 0; index < edges.size(); ++index) {
        if (edges[index].used) {
            continue;
        }
        if (stop.stop_requested()) {
            return std::nullopt;
        }
        std::vector<Point> loop = walk(edges, starts, index, bitmap.width);
        if (loop.size() >= MIN_LOOP_CORNERS) {
            loops.push_back(std::move(loop));
        }
    }
    return loops;
}

double signed_area(const std::vector<Point>& loop) {
    double twice = 0.0;
    for (std::size_t index = 0; index < loop.size(); ++index) {
        const Point here = loop[index];
        const Point next = loop[(index + 1) % loop.size()];
        twice += (here.x * next.y) - (next.x * here.y);
    }
    return twice * HALFWAY;
}

Path trace(const Bitmap& bitmap, double pixel_size, double tolerance_px) {
    Path path;
    for (const std::vector<Point>& corners :
         pixel_loops(bitmap, {}).value_or(std::vector<std::vector<Point>>{})) {
        const std::vector<Point> loop = simplified_loop(corners, tolerance_px);
        if (loop.size() < MIN_LOOP_CORNERS) {
            continue;
        }
        SubPath subpath{scaled(loop.front(), pixel_size), {}, Closure::Closed};
        for (std::size_t corner = 1; corner < loop.size(); ++corner) {
            subpath.segments.emplace_back(LineSegment{scaled(loop[corner], pixel_size)});
        }
        path.subpaths.push_back(std::move(subpath));
    }
    return path;
}

std::size_t node_count(const Path& path) {
    std::size_t count = 0;
    for (const SubPath& subpath : path.subpaths) {
        count += 1 + subpath.segments.size();
    }
    return count;
}

} // namespace borba::draw::domain
