// Curve tracing: outlines (pixel loops smoothed, cut at corners and fitted with Bézier curves)
// and centrelines (the bitmap thinned to one pixel, then followed stroke by stroke).
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <numbers>

#include "borba/draw/domain/curve_fit.hpp"
#include "borba/draw/domain/trace.hpp"

#include "pixel_loops.hpp"

namespace borba::draw::domain {

namespace {

/// Points looked at on each side when measuring how sharply an outline turns.
constexpr std::size_t CORNER_REACH = 6;
/// Smoothing passes on the copy of an outline that corners are looked for on.
constexpr int CORNER_SEARCH_PASSES = 3;
/// Loops of fewer points are too small to curve and stay polygons.
constexpr std::size_t MIN_CURVE_POINTS = 8;
/// Smoothing passes at full smoothing.
constexpr double MAX_SMOOTHING_PASSES = 8.0;
/// Weights of the smoothing kernel: neighbours, then the point itself.
constexpr double NEIGHBOUR_WEIGHT = 0.25;
constexpr double SELF_WEIGHT = 0.5;
constexpr double STRAIGHT_DEGREES = 180.0;
/// Centrelines run through pixel centres.
constexpr double PIXEL_CENTRE = 0.5;
/// A stroke from a junction to a tip shorter than this many pixels is a thinning artefact.
constexpr std::size_t SPUR_LENGTH = 4;
/// Strokes of fewer pixels are dropped.
constexpr std::size_t MIN_STROKE_PIXELS = 2;
/// Zhang–Suen: a pixel is removable with this many inked neighbours.
constexpr int MIN_THINNING_NEIGHBOURS = 2;
constexpr int MAX_THINNING_NEIGHBOURS = 6;

struct Pixel {
    int x = 0;
    int y = 0;

    friend constexpr bool operator==(const Pixel&, const Pixel&) = default;
};

/// Pixels around a pixel.
constexpr std::size_t NEIGHBOURS = 8;

/// The eight neighbours clockwise from north (P2 to P9 in Zhang and Suen's paper).
constexpr std::array<Pixel, NEIGHBOURS> RING{
    {{0, -1}, {1, -1}, {1, 0}, {1, 1}, {0, 1}, {-1, 1}, {-1, 0}, {-1, -1}}};
/// The same neighbours, edge-sharing ones first: following strokes visits stair steps in order.
constexpr std::array<Pixel, NEIGHBOURS> WALK_ORDER{
    {{0, -1}, {1, 0}, {0, 1}, {-1, 0}, {1, -1}, {1, 1}, {-1, 1}, {-1, -1}}};

double degrees_between(Vector first, Vector second) {
    const double lengths = length(first) * length(second);
    if (lengths <= LENGTH_EPSILON) {
        return STRAIGHT_DEGREES;
    }
    const double cosine =
        std::clamp(((first.dx * second.dx) + (first.dy * second.dy)) / lengths, -1.0, 1.0);
    return std::acos(cosine) * STRAIGHT_DEGREES / std::numbers::pi;
}

std::size_t wrapped(std::size_t index, std::ptrdiff_t offset, std::size_t count) {
    const auto signed_count = static_cast<std::ptrdiff_t>(count);
    const std::ptrdiff_t position = (static_cast<std::ptrdiff_t>(index) + offset) % signed_count;
    return static_cast<std::size_t>(position < 0 ? position + signed_count : position);
}

/// The midpoints of the pixel edges: staircases of the grid become straight diagonals.
std::vector<Point> edge_midpoints(const std::vector<Point>& corners) {
    std::vector<Point> midpoints;
    midpoints.reserve(corners.size());
    for (std::size_t index = 0; index < corners.size(); ++index) {
        midpoints.push_back(lerp(corners[index], corners[(index + 1) % corners.size()], HALFWAY));
    }
    return midpoints;
}

/// Indices where the line turns more sharply than `corner_angle`, the sharpest of each bend.
std::vector<std::size_t>
corners_of(const std::vector<Point>& points, Closure closure, double corner_angle) {
    const std::size_t count = points.size();
    const std::size_t reach = std::min(CORNER_REACH, (count - 1) / 2);
    std::vector<std::size_t> corners;
    if (reach == 0) {
        return corners;
    }
    const auto signed_reach = static_cast<std::ptrdiff_t>(reach);
    const bool closed = closure == Closure::Closed;
    std::vector<double> angles(count, STRAIGHT_DEGREES);
    for (std::size_t index = 0; index < count; ++index) {
        if (!closed && (index < reach || index + reach >= count)) {
            continue;
        }
        const Point before = points[wrapped(index, -signed_reach, count)];
        const Point after = points[wrapped(index, signed_reach, count)];
        angles[index] = degrees_between(before - points[index], after - points[index]);
    }
    for (std::size_t index = 0; index < count; ++index) {
        if (angles[index] >= corner_angle) {
            continue;
        }
        bool sharpest = true;
        for (std::ptrdiff_t offset = -signed_reach; offset <= signed_reach && sharpest; ++offset) {
            if (offset == 0 || (!closed && (static_cast<std::ptrdiff_t>(index) + offset < 0 ||
                                            static_cast<std::ptrdiff_t>(index) + offset >=
                                                static_cast<std::ptrdiff_t>(count)))) {
                continue;
            }
            const std::size_t other = wrapped(index, offset, count);
            // Ties go to the earlier point, so a flat-bottomed bend gets one corner.
            sharpest = offset < 0 ? angles[other] > angles[index] : angles[other] >= angles[index];
        }
        if (sharpest) {
            corners.push_back(index);
        }
    }
    return corners;
}

/// The points averaged with their neighbours `passes` times; corners and open ends stay put.
std::vector<Point> smoothed(
    std::vector<Point> points,
    Closure closure,
    const std::vector<std::size_t>& corners,
    int passes) {
    const std::size_t count = points.size();
    std::vector<bool> fixed(count, false);
    for (const std::size_t corner : corners) {
        fixed[corner] = true;
    }
    if (closure == Closure::Open && count > 0) {
        fixed.front() = true;
        fixed.back() = true;
    }
    std::vector<Point> next = points;
    for (int pass = 0; pass < passes; ++pass) {
        for (std::size_t index = 0; index < count; ++index) {
            if (fixed[index]) {
                next[index] = points[index];
                continue;
            }
            const Point before = points[wrapped(index, -1, count)];
            const Point after = points[wrapped(index, 1, count)];
            next[index] = {
                (before.x * NEIGHBOUR_WEIGHT) + (points[index].x * SELF_WEIGHT) +
                    (after.x * NEIGHBOUR_WEIGHT),
                (before.y * NEIGHBOUR_WEIGHT) + (points[index].y * SELF_WEIGHT) +
                    (after.y * NEIGHBOUR_WEIGHT)};
        }
        std::swap(points, next);
    }
    return points;
}

int smoothing_passes(double smoothing) {
    return static_cast<int>(std::lround(std::clamp(smoothing, 0.0, 1.0) * MAX_SMOOTHING_PASSES));
}

void append(std::vector<Segment>& segments, std::vector<Segment> more) {
    segments.insert(
        segments.end(), std::make_move_iterator(more.begin()), std::make_move_iterator(more.end()));
}

/// The points from index `first` to `last` of a loop, wrapping past its end.
std::vector<Point> run_of(const std::vector<Point>& points, std::size_t first, std::size_t last) {
    std::vector<Point> run;
    for (std::size_t index = first;; index = (index + 1) % points.size()) {
        run.push_back(points[index]);
        if (index == last && run.size() > 1) {
            break;
        }
    }
    return run;
}

/// A closed loop of points fitted with curves, cut at its corners.
SubPath fitted_loop(
    const std::vector<Point>& points, const std::vector<std::size_t>& corners, double accuracy) {
    const std::size_t count = points.size();
    std::vector<Segment> segments;
    Point start = points.front();
    if (corners.empty()) {
        // No corner: two halves meeting with the same tangent at both joins.
        const std::size_t half = count / 2;
        const auto through = [&](std::size_t index) {
            return unit(points[wrapped(index, 1, count)] - points[wrapped(index, -1, count)]);
        };
        append(segments, fit_curve(run_of(points, 0, half), through(0), through(half), accuracy));
        append(segments, fit_curve(run_of(points, half, 0), through(half), through(0), accuracy));
    } else {
        start = points[corners.front()];
        for (std::size_t index = 0; index < corners.size(); ++index) {
            const std::size_t from = corners[index];
            const std::size_t to = corners[(index + 1) % corners.size()];
            append(
                segments,
                fit_curve(run_of(points, from, to), std::nullopt, std::nullopt, accuracy));
        }
    }
    // A closed sub-path returns to its start by itself; a straight closing segment is implied.
    if (!segments.empty() && std::holds_alternative<LineSegment>(segments.back())) {
        segments.pop_back();
    }
    return SubPath{start, std::move(segments), Closure::Closed};
}

SubPath polygon(const std::vector<Point>& points) {
    SubPath subpath{points.front(), {}, Closure::Closed};
    for (std::size_t index = 1; index < points.size(); ++index) {
        subpath.segments.emplace_back(LineSegment{points[index]});
    }
    return subpath;
}

SubPath outline_of(const std::vector<Point>& corners, const OutlineOptions& options) {
    const std::vector<Point> midpoints = edge_midpoints(corners);
    if (midpoints.size() < MIN_CURVE_POINTS) {
        return polygon(midpoints);
    }
    // Corners are looked for on a lightly smoothed copy, so pixel noise along a straight
    // edge does not read as a corner.
    const std::vector<std::size_t> sharp = corners_of(
        smoothed(midpoints, Closure::Closed, {}, CORNER_SEARCH_PASSES),
        Closure::Closed,
        options.corner_angle);
    const std::vector<Point> smooth =
        smoothed(midpoints, Closure::Closed, sharp, smoothing_passes(options.smoothing));
    return fitted_loop(smooth, sharp, options.accuracy);
}

/// An open line of points fitted with curves, cut at its corners.
SubPath fitted_line(const std::vector<Point>& points, const OutlineOptions& options) {
    std::vector<std::size_t> anchors{0};
    for (const std::size_t corner : corners_of(points, Closure::Open, options.corner_angle)) {
        anchors.push_back(corner);
    }
    anchors.push_back(points.size() - 1);
    const std::vector<Point> smooth =
        smoothed(points, Closure::Open, anchors, smoothing_passes(options.smoothing));
    SubPath subpath{smooth.front(), {}, Closure::Open};
    for (std::size_t index = 0; index + 1 < anchors.size(); ++index) {
        const auto first = static_cast<std::ptrdiff_t>(anchors[index]);
        const auto last = static_cast<std::ptrdiff_t>(anchors[index + 1]);
        append(
            subpath.segments,
            fit_curve(
                std::vector<Point>(smooth.begin() + first, smooth.begin() + last + 1),
                std::nullopt,
                std::nullopt,
                options.accuracy));
    }
    return subpath;
}

/// A closed line of points (a stroke that loops) fitted with curves.
SubPath fitted_ring(const std::vector<Point>& points, const OutlineOptions& options) {
    if (points.size() < MIN_CURVE_POINTS) {
        return polygon(points);
    }
    const std::vector<std::size_t> sharp =
        corners_of(points, Closure::Closed, options.corner_angle);
    return fitted_loop(
        smoothed(points, Closure::Closed, sharp, smoothing_passes(options.smoothing)),
        sharp,
        options.accuracy);
}

// --- Thinning -------------------------------------------------------------------------------

std::array<bool, NEIGHBOURS> ring_of(const Bitmap& bitmap, int x, int y) {
    std::array<bool, NEIGHBOURS> ring{};
    for (std::size_t index = 0; index < RING.size(); ++index) {
        ring[index] = bitmap.inked(x + RING[index].x, y + RING[index].y);
    }
    return ring;
}

/// Paper-to-ink changes going once around the neighbours.
int crossings(const std::array<bool, NEIGHBOURS>& ring) {
    int count = 0;
    for (std::size_t index = 0; index < ring.size(); ++index) {
        if (!ring[index] && ring[(index + 1) % ring.size()]) {
            ++count;
        }
    }
    return count;
}

/// The bitmap thinned to strokes one pixel wide (Zhang and Suen, 1984).
std::optional<Bitmap> thinned(const Bitmap& bitmap, const std::stop_token& stop) {
    // Ring positions, named as in the paper.
    constexpr std::size_t P2 = 0;
    constexpr std::size_t P4 = 2;
    constexpr std::size_t P6 = 4;
    constexpr std::size_t P8 = 6;
    Bitmap image = bitmap;
    bool changed = true;
    std::vector<Pixel> removed;
    while (changed) {
        changed = false;
        for (const bool first_step : {true, false}) {
            if (stop.stop_requested()) {
                return std::nullopt;
            }
            removed.clear();
            for (int y = 0; y < image.height; ++y) {
                for (int x = 0; x < image.width; ++x) {
                    if (!image.inked(x, y)) {
                        continue;
                    }
                    const std::array<bool, NEIGHBOURS> ring = ring_of(image, x, y);
                    const auto neighbours = static_cast<int>(std::ranges::count(ring, true));
                    if (neighbours < MIN_THINNING_NEIGHBOURS ||
                        neighbours > MAX_THINNING_NEIGHBOURS || crossings(ring) != 1) {
                        continue;
                    }
                    const bool removable = first_step ? (!ring[P2] || !ring[P4] || !ring[P6]) &&
                                                            (!ring[P4] || !ring[P6] || !ring[P8])
                                                      : (!ring[P2] || !ring[P4] || !ring[P8]) &&
                                                            (!ring[P2] || !ring[P6] || !ring[P8]);
                    if (removable) {
                        removed.push_back({x, y});
                    }
                }
            }
            for (const Pixel pixel : removed) {
                image.set(pixel.x, pixel.y, false);
            }
            changed = changed || !removed.empty();
        }
    }
    return image;
}

/// The strokes of a one-pixel skeleton, as runs of pixels.
class StrokeWalker {
public:
    explicit StrokeWalker(const Bitmap& skeleton)
        : skeleton_(skeleton)
        , visited_(Bitmap::blank(skeleton.width, skeleton.height))
        , crossing_(
              static_cast<std::size_t>(skeleton.width) * static_cast<std::size_t>(skeleton.height),
              0) {
        for (int y = 0; y < skeleton.height; ++y) {
            for (int x = 0; x < skeleton.width; ++x) {
                crossing_[index_of({x, y})] =
                    static_cast<std::uint8_t>(crossings(ring_of(skeleton, x, y)));
            }
        }
    }

    /// A stroke and whether it loops back to its start.
    struct Stroke {
        std::vector<Pixel> pixels;
        Closure closure = Closure::Open;
        bool spur = false; ///< Runs from a junction to a free tip.
    };

    std::vector<Stroke> strokes() {
        std::vector<Stroke> found;
        for (int y = 0; y < skeleton_.height; ++y) {
            for (int x = 0; x < skeleton_.width; ++x) {
                if (!node({x, y})) {
                    continue;
                }
                for (const Pixel step : WALK_ORDER) {
                    const Pixel next{x + step.x, y + step.y};
                    if (skeleton_.inked(next.x, next.y) && !node(next) &&
                        !visited_.inked(next.x, next.y)) {
                        found.push_back(follow({x, y}, next));
                    }
                }
            }
        }
        // What is left are loops with no tip and no junction.
        for (int y = 0; y < skeleton_.height; ++y) {
            for (int x = 0; x < skeleton_.width; ++x) {
                if (skeleton_.inked(x, y) && !visited_.inked(x, y) && !node({x, y})) {
                    Stroke loop = follow({x, y}, {x, y});
                    loop.closure = Closure::Closed;
                    found.push_back(std::move(loop));
                }
            }
        }
        return found;
    }

private:
    [[nodiscard]] std::size_t index_of(Pixel pixel) const {
        return (static_cast<std::size_t>(pixel.y) * static_cast<std::size_t>(skeleton_.width)) +
               static_cast<std::size_t>(pixel.x);
    }

    /// Tips and junctions: every pixel that is not the inside of a stroke.
    [[nodiscard]] bool node(Pixel pixel) const {
        constexpr std::uint8_t STROKE_CROSSINGS = 2;
        return skeleton_.inked(pixel.x, pixel.y) && crossing_[index_of(pixel)] != STROKE_CROSSINGS;
    }

    [[nodiscard]] bool tip(Pixel pixel) const {
        return skeleton_.inked(pixel.x, pixel.y) && crossing_[index_of(pixel)] <= 1;
    }

    Stroke follow(Pixel start, Pixel first) {
        Stroke stroke;
        stroke.pixels.push_back(start);
        Pixel previous = start;
        Pixel current = first;
        if (first == start) {
            stroke.pixels.clear();
        }
        while (true) {
            visited_.set(current.x, current.y, true);
            stroke.pixels.push_back(current);
            std::optional<Pixel> next;
            for (const Pixel step : WALK_ORDER) {
                const Pixel candidate{current.x + step.x, current.y + step.y};
                if (!skeleton_.inked(candidate.x, candidate.y) || candidate == previous) {
                    continue;
                }
                if (node(candidate)) {
                    if (candidate == start && stroke.pixels.size() <= 2) {
                        continue;
                    }
                    next = candidate;
                    break;
                }
                if (!visited_.inked(candidate.x, candidate.y)) {
                    next = candidate;
                    break;
                }
            }
            if (!next) {
                break;
            }
            if (node(*next)) {
                stroke.pixels.push_back(*next);
                break;
            }
            previous = current;
            current = *next;
        }
        stroke.spur = tip(stroke.pixels.front()) != tip(stroke.pixels.back());
        return stroke;
    }

    const Bitmap& skeleton_;
    Bitmap visited_;
    std::vector<std::uint8_t> crossing_;
};

std::vector<Point> centres_of(const std::vector<Pixel>& pixels) {
    std::vector<Point> points;
    points.reserve(pixels.size());
    for (const Pixel pixel : pixels) {
        points.push_back({pixel.x + PIXEL_CENTRE, pixel.y + PIXEL_CENTRE});
    }
    return points;
}

} // namespace

std::optional<Path>
trace_outline(const Bitmap& bitmap, const OutlineOptions& options, const std::stop_token& stop) {
    const auto loops = pixel_loops(bitmap, stop);
    if (!loops) {
        return std::nullopt;
    }
    Path path;
    for (const std::vector<Point>& loop : *loops) {
        if (stop.stop_requested()) {
            return std::nullopt;
        }
        const double area = signed_area(loop);
        if (std::abs(area) < static_cast<double>(options.min_area)) {
            continue;
        }
        if (options.holes == HoleRule::Fill && area < 0.0) {
            continue;
        }
        path.subpaths.push_back(outline_of(loop, options));
    }
    return path;
}

std::optional<Centrelines> trace_centrelines(
    const Bitmap& bitmap, const OutlineOptions& options, const std::stop_token& stop) {
    const auto skeleton = thinned(bitmap, stop);
    if (!skeleton) {
        return std::nullopt;
    }
    const std::size_t shortest = std::max(
        MIN_STROKE_PIXELS,
        static_cast<std::size_t>(std::sqrt(static_cast<double>(options.min_area))));
    Centrelines result;
    StrokeWalker walker{*skeleton};
    for (const StrokeWalker::Stroke& stroke : walker.strokes()) {
        if (stop.stop_requested()) {
            return std::nullopt;
        }
        if (stroke.pixels.size() < shortest ||
            (stroke.spur && stroke.pixels.size() < SPUR_LENGTH)) {
            continue;
        }
        const std::vector<Point> points = centres_of(stroke.pixels);
        switch (stroke.closure) {
        case Closure::Open:
            result.path.subpaths.push_back(fitted_line(points, options));
            break;
        case Closure::Closed:
            result.path.subpaths.push_back(fitted_ring(points, options));
            break;
        }
    }
    const std::size_t skeleton_pixels = skeleton->ink_count();
    result.stroke_width = skeleton_pixels == 0 ? 0.0
                                               : static_cast<double>(bitmap.ink_count()) /
                                                     static_cast<double>(skeleton_pixels);
    return result;
}

} // namespace borba::draw::domain
