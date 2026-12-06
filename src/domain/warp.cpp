#include "borba/draw/domain/warp.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

#include "borba/draw/domain/curve_fit.hpp"
#include "borba/draw/domain/overloaded.hpp"

namespace borba::draw::domain {

namespace {

constexpr std::size_t UNKNOWNS = 8;
constexpr std::size_t MATRIX_SIZE = MATRIX_ENTRIES;
/// Middle coefficient of the quadratic Bernstein basis, 2·(1−t)·t.
constexpr double QUADRATIC_MIDDLE = 2.0;
/// Pivots smaller than this mean the corners were in line.
constexpr double SINGULAR = 1e-12;
/// Each curve is split into this many before it is bent.
constexpr int ENVELOPE_SPLITS = 8;
/// Blends resample both outlines at this many points.
constexpr std::size_t BLEND_SAMPLES = 160;
/// Start points tried when matching two outlines, every this many samples.
constexpr std::size_t ALIGN_STRIDE = 2;
constexpr double BLEND_TOLERANCE = 0.05;
constexpr double THIRD = 1.0 / 3.0;
constexpr double TWO_THIRDS = 2.0 / 3.0;

/// Solves `a x = b` by Gaussian elimination with partial pivoting.
std::optional<std::array<double, UNKNOWNS>>
solve(std::array<std::array<double, UNKNOWNS + 1>, UNKNOWNS> rows) {
    for (std::size_t column = 0; column < UNKNOWNS; ++column) {
        std::size_t pivot = column;
        for (std::size_t row = column + 1; row < UNKNOWNS; ++row) {
            if (std::abs(rows[row][column]) > std::abs(rows[pivot][column])) {
                pivot = row;
            }
        }
        if (std::abs(rows[pivot][column]) < SINGULAR) {
            return std::nullopt;
        }
        std::swap(rows[pivot], rows[column]);
        for (std::size_t row = 0; row < UNKNOWNS; ++row) {
            if (row == column) {
                continue;
            }
            const double factor = rows[row][column] / rows[column][column];
            for (std::size_t entry = column; entry <= UNKNOWNS; ++entry) {
                rows[row][entry] -= factor * rows[column][entry];
            }
        }
    }
    std::array<double, UNKNOWNS> result{};
    for (std::size_t row = 0; row < UNKNOWNS; ++row) {
        result[row] = rows[row][UNKNOWNS] / rows[row][row];
    }
    return result;
}

Rgba sample(const Raster& raster, double x, double y) {
    const double fx = x - HALFWAY;
    const double fy = y - HALFWAY;
    const int left = static_cast<int>(std::floor(fx));
    const int top = static_cast<int>(std::floor(fy));
    const double across = fx - left;
    const double down = fy - top;
    const auto mix = [&](auto channel) {
        const double upper = (channel(raster.at(left, top)) * (1.0 - across)) +
                             (channel(raster.at(left + 1, top)) * across);
        const double lower = (channel(raster.at(left, top + 1)) * (1.0 - across)) +
                             (channel(raster.at(left + 1, top + 1)) * across);
        return static_cast<std::uint8_t>(std::clamp(
            std::lround((upper * (1.0 - down)) + (lower * down)), 0L, long{CHANNEL_LIMIT}));
    };
    if (left < -1 || top < -1 || left >= raster.width || top >= raster.height) {
        return {};
    }
    return {
        mix([](Rgba p) { return static_cast<double>(p.red); }),
        mix([](Rgba p) { return static_cast<double>(p.green); }),
        mix([](Rgba p) { return static_cast<double>(p.blue); }),
        mix([](Rgba p) { return static_cast<double>(p.alpha); })};
}

/// Quadratic Bézier through `start`, `end`, passing through `middle` at its half.
Point quadratic_through(Point start, Point middle, Point end, double t) {
    const Point control{
        (QUADRATIC_MIDDLE * middle.x) - (HALFWAY * (start.x + end.x)),
        (QUADRATIC_MIDDLE * middle.y) - (HALFWAY * (start.y + end.y))};
    const double s = 1.0 - t;
    return {
        (s * s * start.x) + (QUADRATIC_MIDDLE * s * t * control.x) + (t * t * end.x),
        (s * s * start.y) + (QUADRATIC_MIDDLE * s * t * control.y) + (t * t * end.y)};
}

Point coons(const Envelope& envelope, double u, double v) {
    const auto& [top_left, top_right, bottom_right, bottom_left] = envelope.corners;
    const auto& [top, right, bottom, left] = envelope.middles;
    const Point upper = quadratic_through(top_left, top, top_right, u);
    const Point lower = quadratic_through(bottom_left, bottom, bottom_right, u);
    const Point west = quadratic_through(top_left, left, bottom_left, v);
    const Point east = quadratic_through(top_right, right, bottom_right, v);
    const auto bilinear = [&](auto axis) {
        return ((1.0 - u) * (1.0 - v) * axis(top_left)) + (u * (1.0 - v) * axis(top_right)) +
               (u * v * axis(bottom_right)) + ((1.0 - u) * v * axis(bottom_left));
    };
    return {
        ((1.0 - v) * upper.x) + (v * lower.x) + ((1.0 - u) * west.x) + (u * east.x) -
            bilinear([](Point p) { return p.x; }),
        ((1.0 - v) * upper.y) + (v * lower.y) + ((1.0 - u) * west.y) + (u * east.y) -
            bilinear([](Point p) { return p.y; })};
}

/// A cubic split at `t` (de Casteljau): the first piece.
CubicSegment first_part(Point start, const CubicSegment& cubic, double t) {
    const Point a = lerp(start, cubic.control1, t);
    const Point b = lerp(cubic.control1, cubic.control2, t);
    const Point c = lerp(cubic.control2, cubic.to, t);
    const Point d = lerp(a, b, t);
    const Point e = lerp(b, c, t);
    return {a, d, lerp(d, e, t)};
}

/// The piece of a cubic between parameters `from` and `to`.
CubicSegment piece_of(Point start, const CubicSegment& cubic, double from, double to) {
    // Take the part up to `to`, then the tail of that from `from / to`.
    const CubicSegment head = first_part(start, cubic, to);
    if (from <= 0.0) {
        return head;
    }
    // The tail of `head` from `t` keeps the last two de Casteljau points as its handles.
    const double t = from / to;
    const Point b = lerp(head.control1, head.control2, t);
    const Point c = lerp(head.control2, head.to, t);
    return {lerp(b, c, t), c, head.to};
}

/// Points spaced evenly along a closed polyline.
std::vector<Point> resampled(const std::vector<Point>& points, std::size_t count) {
    std::vector<double> along{0.0};
    for (std::size_t index = 1; index <= points.size(); ++index) {
        along.push_back(along.back() + distance(points[index - 1], points[index % points.size()]));
    }
    const double total = along.back();
    std::vector<Point> result;
    std::size_t segment = 0;
    for (std::size_t sample = 0; sample < count; ++sample) {
        const double target = total * static_cast<double>(sample) / static_cast<double>(count);
        while (segment + 1 < along.size() - 1 && along[segment + 1] < target) {
            ++segment;
        }
        const double span = along[segment + 1] - along[segment];
        const double t = span > 0.0 ? (target - along[segment]) / span : 0.0;
        result.push_back(lerp(points[segment], points[(segment + 1) % points.size()], t));
    }
    return result;
}

double signed_area(const std::vector<Point>& points) {
    double twice = 0.0;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Point a = points[index];
        const Point b = points[(index + 1) % points.size()];
        twice += (a.x * b.y) - (b.x * a.y);
    }
    return twice * HALFWAY;
}

} // namespace

std::optional<Transform> calibration(Point from, Point to, double real_length) {
    const double measured = distance(from, to);
    if (measured <= LENGTH_EPSILON || real_length <= 0.0) {
        return std::nullopt;
    }
    const double factor = real_length / measured;
    return Transform::scaling({factor, factor}, from);
}

Point Homography::apply(Point point) const {
    const auto [a, b, c, d, e, f, g, h, i] = m;
    const double w = (g * point.x) + (h * point.y) + i;
    if (std::abs(w) < SINGULAR) {
        return point;
    }
    return {((a * point.x) + (b * point.y) + c) / w, ((d * point.x) + (e * point.y) + f) / w};
}

std::optional<Homography> homography(const Quad& from, const Quad& to) {
    std::array<std::array<double, UNKNOWNS + 1>, UNKNOWNS> rows{};
    for (std::size_t corner = 0; corner < from.size(); ++corner) {
        const auto [x, y] = from[corner];
        const auto [u, v] = to[corner];
        rows[2 * corner] = {x, y, 1.0, 0.0, 0.0, 0.0, -u * x, -u * y, u};
        rows[(2 * corner) + 1] = {0.0, 0.0, 0.0, x, y, 1.0, -v * x, -v * y, v};
    }
    const auto solved = solve(rows);
    if (!solved) {
        return std::nullopt;
    }
    Homography map;
    std::ranges::copy(*solved, map.m.begin());
    map.m[MATRIX_SIZE - 1] = 1.0;
    return map;
}

Raster straightened(const Raster& source, const Quad& corners, int width, int height) {
    Raster result{std::max(width, 0), std::max(height, 0), {}};
    if (result.empty()) {
        return result;
    }
    result.pixels.resize(
        static_cast<std::size_t>(result.width) * static_cast<std::size_t>(result.height));
    const Quad square{
        Point{0.0, 0.0},
        Point{static_cast<double>(width), 0.0},
        Point{static_cast<double>(width), static_cast<double>(height)},
        Point{0.0, static_cast<double>(height)}};
    const auto back = homography(square, corners);
    if (!back) {
        return result;
    }
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            const Point at = back->apply({x + HALFWAY, y + HALFWAY});
            result.pixels
                [(static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
                 static_cast<std::size_t>(x)] = sample(source, at.x, at.y);
        }
    }
    return result;
}

Envelope Envelope::of(const Rect& box) {
    return {
        box.corners(),
        {Point{box.center().x, box.min.y},
         Point{box.max.x, box.center().y},
         Point{box.center().x, box.max.y},
         Point{box.min.x, box.center().y}}};
}

Path enveloped(const Path& path, const Rect& box, const Envelope& envelope) {
    const double width = std::max(box.width(), LENGTH_EPSILON);
    const double height = std::max(box.height(), LENGTH_EPSILON);
    const auto map = [&](Point point) {
        return coons(envelope, (point.x - box.min.x) / width, (point.y - box.min.y) / height);
    };
    Path result;
    for (const SubPath& subpath : path.subpaths) {
        SubPath bent{map(subpath.start), {}, subpath.closure};
        Point at = subpath.start;
        // A closed sub-path closes with a straight side: bend that side too.
        std::vector<Segment> segments = subpath.segments;
        if (subpath.closure == Closure::Closed && !segments.empty() &&
            distance(end_of(segments.back()), subpath.start) > LENGTH_EPSILON) {
            segments.emplace_back(LineSegment{subpath.start});
        }
        for (const Segment& segment : segments) {
            const CubicSegment cubic = std::visit(
                Overloaded{
                    [&](const LineSegment& line) {
                        return CubicSegment{
                            lerp(at, line.to, THIRD), lerp(at, line.to, TWO_THIRDS), line.to};
                    },
                    [](const CubicSegment& curve) { return curve; }},
                segment);
            for (int split = 0; split < ENVELOPE_SPLITS; ++split) {
                const CubicSegment piece = piece_of(
                    at,
                    cubic,
                    static_cast<double>(split) / ENVELOPE_SPLITS,
                    static_cast<double>(split + 1) / ENVELOPE_SPLITS);
                bent.segments.emplace_back(
                    CubicSegment{map(piece.control1), map(piece.control2), map(piece.to)});
            }
            at = cubic.to;
        }
        result.subpaths.push_back(std::move(bent));
    }
    return result;
}

std::vector<Path> blended(const Path& from, const Path& to, int steps) {
    std::vector<Path> result;
    const std::vector<Polyline> first = flatten(from);
    const std::vector<Polyline> last = flatten(to);
    if (steps <= 0 || first.empty() || last.empty() || first.front().points.size() < 2 ||
        last.front().points.size() < 2) {
        return result;
    }
    const std::vector<Point> a = resampled(first.front().points, BLEND_SAMPLES);
    std::vector<Point> b = resampled(last.front().points, BLEND_SAMPLES);
    if ((signed_area(a) > 0.0) != (signed_area(b) > 0.0)) {
        std::ranges::reverse(b);
    }
    std::size_t best_shift = 0;
    double best = std::numeric_limits<double>::infinity();
    for (std::size_t shift = 0; shift < BLEND_SAMPLES; shift += ALIGN_STRIDE) {
        double total = 0.0;
        for (std::size_t index = 0; index < BLEND_SAMPLES; ++index) {
            total += distance(a[index], b[(index + shift) % BLEND_SAMPLES]);
        }
        if (total < best) {
            best = total;
            best_shift = shift;
        }
    }
    const bool closed = first.front().closure == Closure::Closed;
    for (int step = 1; step <= steps; ++step) {
        const double t = static_cast<double>(step) / (steps + 1);
        std::vector<Point> points;
        points.reserve(BLEND_SAMPLES + 1);
        for (std::size_t index = 0; index < BLEND_SAMPLES; ++index) {
            points.push_back(lerp(a[index], b[(index + best_shift) % BLEND_SAMPLES], t));
        }
        if (closed) {
            points.push_back(points.front());
        }
        SubPath subpath{
            points.front(),
            fit_curve(points, std::nullopt, std::nullopt, BLEND_TOLERANCE),
            closed ? Closure::Closed : Closure::Open};
        result.push_back(Path{{std::move(subpath)}});
    }
    return result;
}

} // namespace borba::draw::domain
