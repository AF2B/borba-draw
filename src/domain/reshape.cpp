#include "borba/draw/domain/reshape.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "borba/draw/domain/curve_fit.hpp"
#include "borba/draw/domain/overloaded.hpp"

namespace borba::draw::domain {

namespace {

/// Nodes where the outline turns by more than this many degrees stay corners when simplified.
constexpr double CORNER_TURN_DEGREES = 35.0;
constexpr double STRAIGHT_DEGREES = 180.0;
/// Handle length of an arc of angle φ, over its radius, is 4/3·tan(φ/4).
constexpr double ARC_HANDLE = 4.0 / 3.0;
constexpr double QUARTER = 0.25;
/// A hatch with more rows than this is refused: it would freeze the drawing.
constexpr std::size_t MAX_HATCH_ROWS = 20'000;
/// Fewer points than this are kept as they are.
constexpr std::size_t MIN_FITTED_POINTS = 3;
/// Corners this close to straight are left alone.
constexpr double FLAT_CORNER = 1e-6;

double dot(Vector left, Vector right) {
    return (left.dx * right.dx) + (left.dy * right.dy);
}

/// Whether a point is inside a polygon (even-odd crossing).
bool inside(const std::vector<Point>& polygon, Point point) {
    bool in = false;
    for (std::size_t index = 0, previous = polygon.size() - 1; index < polygon.size();
         previous = index++) {
        const Point a = polygon[index];
        const Point b = polygon[previous];
        if ((a.y > point.y) != (b.y > point.y) &&
            point.x < ((b.x - a.x) * (point.y - a.y) / (b.y - a.y)) + a.x) {
            in = !in;
        }
    }
    return in;
}

/// The nodes of a sub-path: its start and the end of each segment.
std::vector<Point> nodes_of(const SubPath& subpath) {
    std::vector<Point> nodes{subpath.start};
    for (const Segment& segment : subpath.segments) {
        nodes.push_back(end_of(segment));
    }
    return nodes;
}

/// The same sub-path run the other way.
SubPath reversed(const SubPath& subpath) {
    const std::vector<Point> nodes = nodes_of(subpath);
    SubPath result{nodes.back(), {}, subpath.closure};
    for (std::size_t index = subpath.segments.size(); index > 0; --index) {
        const Point to = nodes[index - 1];
        result.segments.push_back(
            std::visit(
                Overloaded{
                    [&](const LineSegment&) -> Segment { return LineSegment{to}; },
                    [&](const CubicSegment& cubic) -> Segment {
                        return CubicSegment{cubic.control2, cubic.control1, to};
                    }},
                subpath.segments[index - 1]));
    }
    return result;
}

Point last_point(const SubPath& subpath) {
    return subpath.segments.empty() ? subpath.start : end_of(subpath.segments.back());
}

/// Points along a sub-path, and which of them are its nodes.
struct Sampled {
    std::vector<Point> points;
    std::vector<std::size_t> nodes; ///< Index of each node in `points`.
};

Sampled sampled(const SubPath& subpath) {
    Sampled result{{subpath.start}, {0}};
    Point at = subpath.start;
    for (const Segment& segment : subpath.segments) {
        std::visit(
            Overloaded{
                [&](const LineSegment& line) { result.points.push_back(line.to); },
                [&](const CubicSegment& cubic) {
                    for (int step = 1; step <= CUBIC_FLATTEN_STEPS; ++step) {
                        result.points.push_back(cubic_point(
                            at, cubic, static_cast<double>(step) / CUBIC_FLATTEN_STEPS));
                    }
                }},
            segment);
        at = end_of(segment);
        result.nodes.push_back(result.points.size() - 1);
    }
    return result;
}

double turn_degrees(Vector in, Vector out) {
    const auto a = unit(in);
    const auto b = unit(out);
    if (!a || !b) {
        return 0.0;
    }
    return std::acos(std::clamp(dot(*a, *b), -1.0, 1.0)) * STRAIGHT_DEGREES / std::numbers::pi;
}

void append(std::vector<Segment>& target, const std::vector<Segment>& more) {
    target.insert(target.end(), more.begin(), more.end());
}

std::vector<Point> slice(const std::vector<Point>& points, std::size_t from, std::size_t to) {
    return {
        points.begin() + static_cast<std::ptrdiff_t>(from),
        points.begin() + static_cast<std::ptrdiff_t>(to) + 1};
}

SubPath simplified_subpath(const SubPath& subpath, double tolerance) {
    Sampled samples = sampled(subpath);
    const bool closed = subpath.closure == Closure::Closed;
    if (closed && distance(samples.points.back(), samples.points.front()) > LENGTH_EPSILON) {
        samples.points.push_back(samples.points.front());
        samples.nodes.push_back(samples.points.size() - 1);
    }
    const auto& points = samples.points;
    if (points.size() < MIN_FITTED_POINTS) {
        return subpath;
    }
    // Anchors: the ends, and every node where the outline turns sharply.
    std::vector<std::size_t> anchors{0};
    for (std::size_t node = 1; node + 1 < samples.nodes.size(); ++node) {
        const std::size_t at = samples.nodes[node];
        if (turn_degrees(points[at] - points[at - 1], points[at + 1] - points[at]) >
            CORNER_TURN_DEGREES) {
            anchors.push_back(at);
        }
    }
    anchors.push_back(points.size() - 1);
    const bool start_is_corner =
        closed && turn_degrees(points.back() - points[points.size() - 2], points[1] - points[0]) >
                      CORNER_TURN_DEGREES;
    SubPath result{points.front(), {}, subpath.closure};
    for (std::size_t index = 0; index + 1 < anchors.size(); ++index) {
        std::optional<Vector> leaving;
        std::optional<Vector> arriving;
        // A smooth closed outline joins at its start with one shared tangent.
        if (closed && !start_is_corner) {
            const Vector through = points[1] - points[points.size() - 2];
            if (index == 0) {
                leaving = through;
            }
            if (index + 2 == anchors.size()) {
                arriving = through;
            }
        }
        append(
            result.segments,
            fit_curve(
                slice(points, anchors[index], anchors[index + 1]), leaving, arriving, tolerance));
    }
    if (closed && !result.segments.empty() &&
        std::holds_alternative<LineSegment>(result.segments.back())) {
        result.segments.pop_back();
    }
    return result;
}

/// The two points where a corner is cut, and the piece that replaces the corner.
struct ShapedCorner {
    Point enter;
    Point leave;
    CubicSegment curve;    ///< The rounded piece, when the corner is not cut straight.
    bool straight = false; ///< A chamfer: a straight line from `enter` to `leave`.

    [[nodiscard]] Segment piece() const {
        return straight ? Segment{LineSegment{leave}} : Segment{curve};
    }
};

std::optional<ShapedCorner>
shaped_corner(Point before, Point corner, Point after, double radius, CornerStyle style) {
    const double back = distance(before, corner);
    const double ahead = distance(corner, after);
    const auto a = unit(before - corner);
    const auto b = unit(after - corner);
    if (!a || !b || radius <= 0.0) {
        return std::nullopt;
    }
    const double inner = std::acos(std::clamp(dot(*a, *b), -1.0, 1.0));
    if (inner <= FLAT_CORNER || std::numbers::pi - inner <= FLAT_CORNER) {
        return std::nullopt;
    }
    double cut = radius;
    if (style == CornerStyle::Fillet) {
        cut = radius / std::tan(inner * HALFWAY);
    }
    cut = std::min({cut, back * HALFWAY, ahead * HALFWAY});
    const Point enter = corner + (*a * cut);
    const Point leave = corner + (*b * cut);
    switch (style) {
    case CornerStyle::Chamfer:
        return ShapedCorner{enter, leave, {}, true};
    case CornerStyle::Fillet: {
        const double turn = std::numbers::pi - inner;
        const double arc_radius = cut * std::tan(inner * HALFWAY);
        const double handle = ARC_HANDLE * std::tan(turn * QUARTER) * arc_radius;
        return ShapedCorner{
            enter, leave, CubicSegment{enter - (*a * handle), leave - (*b * handle), leave}, false};
    }
    case CornerStyle::Scallop: {
        // An arc around the corner itself, from one side to the other.
        const auto towards_b = unit(*b + (*a * -dot(*a, *b)));
        const auto towards_a = unit(*a + (*b * -dot(*a, *b)));
        if (!towards_a || !towards_b) {
            return std::nullopt;
        }
        const double handle = ARC_HANDLE * std::tan(inner * QUARTER) * cut;
        return ShapedCorner{
            enter,
            leave,
            CubicSegment{enter + (*towards_b * handle), leave + (*towards_a * handle), leave},
            false};
    }
    }
    return std::nullopt;
}

SubPath cornered_subpath(const SubPath& subpath, double radius, CornerStyle style) {
    const bool closed = subpath.closure == Closure::Closed;
    std::vector<Segment> edges = subpath.segments;
    if (closed && !edges.empty() && distance(last_point(subpath), subpath.start) > LENGTH_EPSILON) {
        edges.emplace_back(LineSegment{subpath.start});
    }
    const std::size_t count = edges.size();
    if (count < 2) {
        return subpath;
    }
    std::vector<Point> nodes{subpath.start};
    for (const Segment& edge : edges) {
        nodes.push_back(end_of(edge));
    }
    // Corner `i` sits where edge i-1 ends and edge i starts.
    std::vector<std::optional<ShapedCorner>> corners(count);
    for (std::size_t corner = 0; corner < count; ++corner) {
        if (!closed && corner == 0) {
            continue;
        }
        const std::size_t before = (corner + count - 1) % count;
        if (!std::holds_alternative<LineSegment>(edges[before]) ||
            !std::holds_alternative<LineSegment>(edges[corner])) {
            continue;
        }
        corners[corner] =
            shaped_corner(nodes[before], nodes[corner], nodes[corner + 1], radius, style);
    }
    Point start = subpath.start;
    if (const std::optional<ShapedCorner>& first = corners.front()) {
        start = first->leave;
    }
    SubPath result{start, {}, subpath.closure};
    for (std::size_t edge = 0; edge < count; ++edge) {
        const std::size_t next = edge + 1;
        const bool wraps = next == count;
        std::optional<ShapedCorner> at_end;
        if (!wraps) {
            at_end = corners[next];
        } else if (closed) {
            at_end = corners.front();
        }
        std::visit(
            Overloaded{
                [&](const LineSegment& line) {
                    result.segments.emplace_back(LineSegment{at_end ? at_end->enter : line.to});
                },
                [&](const CubicSegment& cubic) { result.segments.emplace_back(cubic); }},
            edges[edge]);
        if (at_end) {
            result.segments.push_back(at_end->piece());
        }
    }
    if (closed && !result.segments.empty() &&
        std::holds_alternative<LineSegment>(result.segments.back()) &&
        distance(end_of(result.segments.back()), result.start) <= LENGTH_EPSILON) {
        result.segments.pop_back();
    }
    return result;
}

} // namespace

std::vector<Path> pieces_of(const Path& path) {
    const std::vector<Polyline> flat = flatten(path);
    const std::size_t count = std::min(flat.size(), path.subpaths.size());
    std::vector<std::size_t> depth(count, 0);
    for (std::size_t index = 0; index < count; ++index) {
        if (flat[index].points.empty()) {
            continue;
        }
        for (std::size_t other = 0; other < count; ++other) {
            if (other != index && path.subpaths[other].closure == Closure::Closed &&
                flat[other].points.size() > 2 &&
                inside(flat[other].points, flat[index].points.front())) {
                ++depth[index];
            }
        }
    }
    std::vector<Path> pieces;
    for (std::size_t index = 0; index < count; ++index) {
        const bool open = path.subpaths[index].closure == Closure::Open;
        if (open) {
            pieces.push_back(Path{{path.subpaths[index]}});
            continue;
        }
        if (depth[index] % 2 == 1) {
            continue;
        }
        Path piece{{path.subpaths[index]}};
        for (std::size_t hole = 0; hole < count; ++hole) {
            if (hole != index && path.subpaths[hole].closure == Closure::Closed &&
                depth[hole] == depth[index] + 1 && !flat[hole].points.empty() &&
                inside(flat[index].points, flat[hole].points.front())) {
                piece.subpaths.push_back(path.subpaths[hole]);
            }
        }
        pieces.push_back(std::move(piece));
    }
    return pieces;
}

Path joined(const Path& path, double tolerance) {
    Path result;
    std::vector<SubPath> open;
    for (const SubPath& subpath : path.subpaths) {
        (subpath.closure == Closure::Closed ? result.subpaths : open).push_back(subpath);
    }
    std::vector<bool> used(open.size(), false);
    for (std::size_t first = 0; first < open.size(); ++first) {
        if (used[first]) {
            continue;
        }
        used[first] = true;
        SubPath chain = open[first];
        bool grew = true;
        while (grew) {
            grew = false;
            for (std::size_t other = 0; other < open.size(); ++other) {
                if (used[other]) {
                    continue;
                }
                SubPath next = open[other];
                const Point end = last_point(chain);
                if (distance(end, last_point(next)) <= tolerance) {
                    next = reversed(next);
                } else if (distance(chain.start, next.start) <= tolerance) {
                    chain = reversed(chain);
                } else if (distance(chain.start, last_point(next)) <= tolerance) {
                    std::swap(chain, next);
                } else if (distance(end, next.start) > tolerance) {
                    continue;
                }
                const Point join_from = last_point(chain);
                if (distance(join_from, next.start) > LENGTH_EPSILON) {
                    chain.segments.emplace_back(LineSegment{next.start});
                }
                append(chain.segments, next.segments);
                used[other] = true;
                grew = true;
            }
        }
        if (!chain.segments.empty() && distance(last_point(chain), chain.start) <= tolerance) {
            chain.closure = Closure::Closed;
            if (std::holds_alternative<LineSegment>(chain.segments.back())) {
                chain.segments.pop_back();
            }
        }
        result.subpaths.push_back(std::move(chain));
    }
    return result;
}

Path simplified(const Path& path, double tolerance) {
    Path result;
    for (const SubPath& subpath : path.subpaths) {
        result.subpaths.push_back(simplified_subpath(subpath, tolerance));
    }
    return result;
}

Path with_corners(const Path& path, double radius, CornerStyle style) {
    Path result;
    for (const SubPath& subpath : path.subpaths) {
        result.subpaths.push_back(cornered_subpath(subpath, radius, style));
    }
    return result;
}

Path hatch(const Path& outline, double spacing, double angle_degrees) {
    Path lines;
    if (spacing <= 0.0) {
        return lines;
    }
    const Transform turn = Transform::rotation(Angle::from_degrees(-angle_degrees), {});
    const Transform back = Transform::rotation(Angle::from_degrees(angle_degrees), {});
    std::vector<std::vector<Point>> polygons;
    for (const Polyline& polyline : flatten(transformed(outline, turn))) {
        if (polyline.closure == Closure::Closed && polyline.points.size() > 2) {
            polygons.push_back(polyline.points);
        }
    }
    std::vector<Point> all;
    for (const auto& polygon : polygons) {
        all.insert(all.end(), polygon.begin(), polygon.end());
    }
    const auto box = bounding_rect(all);
    if (!box) {
        return lines;
    }
    bool forwards = true;
    const auto rows = static_cast<std::size_t>(std::ceil(box->height() / spacing));
    if (rows > MAX_HATCH_ROWS) {
        return lines;
    }
    for (std::size_t line = 0; line < rows; ++line) {
        const double y = box->min.y + (spacing * HALFWAY) + (spacing * static_cast<double>(line));
        if (y >= box->max.y) {
            break;
        }
        // Crossings with their winding direction; runs with a non-zero winding are inside.
        std::vector<std::pair<double, int>> crossings;
        for (const auto& polygon : polygons) {
            for (std::size_t index = 0; index < polygon.size(); ++index) {
                const Point a = polygon[index];
                const Point b = polygon[(index + 1) % polygon.size()];
                if ((a.y <= y) == (b.y <= y)) {
                    continue;
                }
                const double x = a.x + ((y - a.y) * (b.x - a.x) / (b.y - a.y));
                crossings.emplace_back(x, a.y < b.y ? 1 : -1);
            }
        }
        std::ranges::sort(crossings);
        std::vector<SubPath> row;
        int winding = 0;
        for (std::size_t index = 0; index + 1 < crossings.size(); ++index) {
            winding += crossings[index].second;
            if (winding != 0 &&
                crossings[index + 1].first - crossings[index].first > LENGTH_EPSILON) {
                const Point from = back.apply(Point{crossings[index].first, y});
                const Point to = back.apply(Point{crossings[index + 1].first, y});
                row.push_back(SubPath{from, {LineSegment{to}}, Closure::Open});
            }
        }
        // Every other row runs back, so the laser does not travel back across the part.
        if (!forwards) {
            std::ranges::reverse(row);
            for (SubPath& run : row) {
                run = reversed(run);
            }
        }
        lines.subpaths.insert(lines.subpaths.end(), row.begin(), row.end());
        forwards = !forwards;
    }
    return lines;
}

std::optional<PixelRect> content_rect(const Raster& raster, int tolerance_percent) {
    if (raster.empty()) {
        return std::nullopt;
    }
    const Rgba reference = dominant_border_colour(raster);
    const double tolerance = distance_of_tolerance(tolerance_percent);
    const auto margin = [&](Rgba pixel) {
        return !visible(pixel) ||
               (visible(reference) && colour_distance(pixel, reference) <= tolerance);
    };
    int left = raster.width;
    int top = raster.height;
    int right = -1;
    int bottom = -1;
    for (int y = 0; y < raster.height; ++y) {
        for (int x = 0; x < raster.width; ++x) {
            if (margin(raster.at(x, y))) {
                continue;
            }
            left = std::min(left, x);
            right = std::max(right, x);
            top = std::min(top, y);
            bottom = std::max(bottom, y);
        }
    }
    if (right < left || bottom < top) {
        return std::nullopt;
    }
    return PixelRect{left, top, right - left + 1, bottom - top + 1};
}

namespace {

/// Pieces a curve near the grab is cut into, per reach of length: enough for a smooth bend.
constexpr double BEND_PIECES_PER_REACH = 4.0;
/// Most pieces one segment is cut into, however long.
constexpr int MAX_BEND_PIECES = 32;
constexpr double ONE_THIRD = 1.0 / 3.0;
constexpr double TWO_THIRDS = 2.0 / 3.0;

/// The share of the pull a point at `distance` from the grab follows: 1 at the grab, easing to
/// 0 at `reach` with no kink at either end.
double follow(double distance, double reach) {
    if (distance >= reach) {
        return 0.0;
    }
    const double ratio = distance / reach;
    const double remaining = 1.0 - (ratio * ratio);
    return remaining * remaining;
}

CubicSegment as_cubic(Point from, const Segment& segment) {
    return std::visit(
        Overloaded{
            [from](const LineSegment& line) {
                return CubicSegment{
                    from + ((line.to - from) * ONE_THIRD),
                    from + ((line.to - from) * TWO_THIRDS),
                    line.to};
            },
            [](const CubicSegment& cubic) { return cubic; }},
        segment);
}

/// Distance from a point to the box around a segment and its control points. Called for every
/// segment on every move of a bend, so it allocates nothing.
double distance_to_hull(Point point, Point from, const Segment& segment) {
    Rect box{from, from};
    const auto include = [&box](Point corner) {
        box.min = {std::min(box.min.x, corner.x), std::min(box.min.y, corner.y)};
        box.max = {std::max(box.max.x, corner.x), std::max(box.max.y, corner.y)};
    };
    include(end_of(segment));
    if (const auto* cubic = std::get_if<CubicSegment>(&segment)) {
        include(cubic->control1);
        include(cubic->control2);
    }
    const double dx = std::max({box.min.x - point.x, 0.0, point.x - box.max.x});
    const double dy = std::max({box.min.y - point.y, 0.0, point.y - box.max.y});
    return std::hypot(dx, dy);
}

/// The curve cut at `t` (de Casteljau): the first part, and what is left.
std::pair<CubicSegment, CubicSegment> split_at(Point from, const CubicSegment& curve, double t) {
    const auto mix = [t](Point first, Point second) {
        return first + ((second - first) * t);
    };
    const Point a = mix(from, curve.control1);
    const Point b = mix(curve.control1, curve.control2);
    const Point c = mix(curve.control2, curve.to);
    const Point ab = mix(a, b);
    const Point bc = mix(b, c);
    const Point middle = mix(ab, bc);
    return {CubicSegment{a, ab, middle}, CubicSegment{bc, c, curve.to}};
}

/// The curve cut into pieces short enough to bend smoothly within `reach`.
std::vector<CubicSegment> pieces_for_bending(Point from, const CubicSegment& curve, double reach) {
    const double length = distance(from, curve.control1) +
                          distance(curve.control1, curve.control2) +
                          distance(curve.control2, curve.to);
    const int count = std::clamp(
        static_cast<int>(std::ceil(length * BEND_PIECES_PER_REACH / reach)), 1, MAX_BEND_PIECES);
    std::vector<CubicSegment> pieces;
    pieces.reserve(static_cast<std::size_t>(count));
    CubicSegment rest = curve;
    Point start = from;
    for (int left = count; left > 1; --left) {
        const auto [piece, remainder] = split_at(start, rest, 1.0 / left);
        pieces.push_back(piece);
        start = piece.to;
        rest = remainder;
    }
    pieces.push_back(rest);
    return pieces;
}

} // namespace

Path bent(const Path& path, Point grab, Vector pull, double reach) {
    if (reach <= LENGTH_EPSILON) {
        return path;
    }
    const auto moved = [&](Point point) {
        return point + (pull * follow(distance(point, grab), reach));
    };
    Path result;
    for (const SubPath& subpath : path.subpaths) {
        SubPath shaped{moved(subpath.start), {}, subpath.closure};
        Point from = subpath.start;
        for (const Segment& segment : subpath.segments) {
            const Point to = end_of(segment);
            if (distance_to_hull(grab, from, segment) >= reach) {
                shaped.segments.push_back(segment); // Out of reach: stays exactly as it was.
            } else {
                for (const CubicSegment& piece :
                     pieces_for_bending(from, as_cubic(from, segment), reach)) {
                    shaped.segments.emplace_back(
                        CubicSegment{
                            moved(piece.control1), moved(piece.control2), moved(piece.to)});
                }
            }
            from = to;
        }
        result.subpaths.push_back(std::move(shaped));
    }
    return result;
}

bool within_bend(const Path& path, Point grab, double reach) {
    if (reach <= LENGTH_EPSILON) {
        return false;
    }
    return std::ranges::any_of(path.subpaths, [grab, reach](const SubPath& subpath) {
        if (distance(subpath.start, grab) < reach) {
            return true;
        }
        Point from = subpath.start;
        for (const Segment& segment : subpath.segments) {
            if (distance_to_hull(grab, from, segment) < reach) {
                return true;
            }
            from = end_of(segment);
        }
        return false;
    });
}

std::optional<Path>
continued(Path path, std::size_t subpath, PathEnd end, const SubPath& extension) {
    if (subpath >= path.subpaths.size() || path.subpaths[subpath].closure != Closure::Open) {
        return std::nullopt;
    }
    SubPath& line = path.subpaths[subpath];
    switch (end) {
    case PathEnd::Finish:
        line.segments.insert(
            line.segments.end(), extension.segments.begin(), extension.segments.end());
        break;
    case PathEnd::Start: {
        SubPath drawn_on = reversed(extension);
        drawn_on.closure = Closure::Open;
        drawn_on.segments.insert(
            drawn_on.segments.end(), line.segments.begin(), line.segments.end());
        line = std::move(drawn_on);
        break;
    }
    }
    return path;
}

} // namespace borba::draw::domain
