#include "borba/draw/domain/parts.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#include "borba/draw/domain/curve_fit.hpp"

namespace borba::draw::domain {

namespace {

constexpr double TAU = 2.0 * std::numbers::pi;
/// Handle length of a quarter circle drawn with one cubic, over the radius.
constexpr double QUARTER_KAPPA = 0.5522847498307936;
constexpr int QUARTERS = 4;
constexpr double DIAMETER_PER_RADIUS = 2.0;
/// A star has an outer and an inner corner per point.
constexpr int CORNERS_PER_POINT = 2;
/// A frame runs along both sides.
constexpr double BOTH_SIDES = 2.0;
/// Spirals and scrolls are sampled this many times per turn, then fitted with curves.
constexpr int SAMPLES_PER_TURN = 48;
constexpr double CURVE_TOLERANCE = 0.05;
/// Shares of a gear tooth's pitch: rising flank, tip, falling flank (the rest is root).
constexpr double FLANK_SHARE = 0.15;
constexpr double TIP_SHARE = 0.30;
/// Fewest points, teeth and bars accepted.
constexpr int MIN_POINTS = 3;
constexpr int MIN_TEETH = 6;
constexpr int MIN_BARS = 1;

// Defaults, in millimetres.
constexpr int STAR_POINTS = 5;
constexpr double STAR_DIAMETER = 200.0;
constexpr double STAR_RATIO = 0.42;
constexpr int GEAR_TEETH = 24;
constexpr double GEAR_DIAMETER = 120.0;
constexpr double GEAR_DEPTH = 0.12;
constexpr double GEAR_BORE = 20.0;
constexpr double SPIRAL_DIAMETER = 150.0;
constexpr double SPIRAL_TURNS = 3.0;
constexpr double SPIRAL_BAR = 6.0;
constexpr int GRILLE_BARS = 5;
constexpr double GRILLE_WIDTH = 300.0;
constexpr double GRILLE_HEIGHT = 400.0;
constexpr double GRILLE_BAR = 12.0;
constexpr double SPEAR_WIDTH = 50.0;
constexpr double SPEAR_HEIGHT = 120.0;
constexpr double SCROLL_WIDTH = 240.0;
constexpr double SCROLL_HEIGHT = 120.0;
constexpr double SCROLL_TURNS = 1.25;
constexpr double SCROLL_BAR = 8.0;
// Shape of the spear point: neck width and height, and where the blade is widest, as shares.
constexpr double SPEAR_NECK_WIDTH = 0.3;
constexpr double SPEAR_NECK_HEIGHT = 0.18;
constexpr double SPEAR_WIDEST = 0.38;
/// Handles of the blade's curves: above the widest point, and below the tip.
constexpr double SPEAR_SHOULDER = 0.10;
constexpr double SPEAR_POINT = 0.02;
/// Each scroll volute takes a quarter of the width from the middle.
constexpr double QUARTER_SHARE = 0.25;
/// The innermost point of a spiral or volute, as a share of its outer radius.
constexpr double INNER_SHARE = 0.12;

Point polar(double radius, double angle) {
    return {radius * std::cos(angle), radius * std::sin(angle)};
}

/// A full circle; `reversed` runs it the other way, for a hole.
SubPath circle(Point center, double radius, bool reversed) {
    const double handle = radius * QUARTER_KAPPA;
    const double direction = reversed ? -1.0 : 1.0;
    SubPath subpath{center + Vector{radius, 0.0}, {}, Closure::Closed};
    for (int quarter = 1; quarter <= QUARTERS; ++quarter) {
        const double from = direction * TAU * (quarter - 1) / QUARTERS;
        const double to = direction * TAU * quarter / QUARTERS;
        const Point start = center + (polar(radius, from) - Point{});
        const Point end = center + (polar(radius, to) - Point{});
        const Vector out{-std::sin(from) * direction, std::cos(from) * direction};
        const Vector in{std::sin(to) * direction, -std::cos(to) * direction};
        subpath.segments.emplace_back(
            CubicSegment{start + (out * handle), end + (in * handle), end});
    }
    return subpath;
}

SubPath polygon(const std::vector<Point>& points) {
    SubPath subpath{points.front(), {}, Closure::Closed};
    for (std::size_t index = 1; index < points.size(); ++index) {
        subpath.segments.emplace_back(LineSegment{points[index]});
    }
    return subpath;
}

SubPath rectangle(Point corner, Size size, bool reversed) {
    const Point a = corner;
    const Point b{corner.x + size.width, corner.y};
    const Point c{corner.x + size.width, corner.y + size.height};
    const Point d{corner.x, corner.y + size.height};
    return reversed ? polygon({a, d, c, b}) : polygon({a, b, c, d});
}

SubPath smooth_line(const std::vector<Point>& points) {
    SubPath subpath{
        points.front(),
        fit_curve(points, std::nullopt, std::nullopt, CURVE_TOLERANCE),
        Closure::Open};
    return subpath;
}

Part star(const PartSettings& settings) {
    const int points = std::max(settings.count, MIN_POINTS);
    const double outer = settings.width * HALFWAY;
    const double inner = outer * std::clamp(settings.ratio, 0.05, 0.95);
    std::vector<Point> corners;
    for (int index = 0; index < CORNERS_PER_POINT * points; ++index) {
        const double angle = (TAU * index / (CORNERS_PER_POINT * points)) - (TAU / QUARTERS);
        corners.push_back(polar(index % 2 == 0 ? outer : inner, angle));
    }
    Path path{{polygon(corners)}};
    if (settings.hole > 0.0 && settings.hole < inner * DIAMETER_PER_RADIUS) {
        path.subpaths.push_back(circle({}, settings.hole * HALFWAY, true));
    }
    return {path, PartPaint::Filled, 0.0};
}

Part gear(const PartSettings& settings) {
    const int teeth = std::max(settings.count, MIN_TEETH);
    const double tip = settings.width * HALFWAY;
    const double root = tip * (1.0 - std::clamp(settings.ratio, 0.02, 0.5));
    const double pitch = TAU / teeth;
    std::vector<Point> outline;
    for (int tooth = 0; tooth < teeth; ++tooth) {
        const double start = pitch * tooth;
        outline.push_back(polar(root, start));
        outline.push_back(polar(tip, start + (pitch * FLANK_SHARE)));
        outline.push_back(polar(tip, start + (pitch * (FLANK_SHARE + TIP_SHARE))));
        outline.push_back(polar(root, start + (pitch * (FLANK_SHARE + TIP_SHARE + FLANK_SHARE))));
    }
    Path path{{polygon(outline)}};
    if (settings.hole > 0.0 && settings.hole < root * DIAMETER_PER_RADIUS) {
        path.subpaths.push_back(circle({}, settings.hole * HALFWAY, true));
    }
    return {path, PartPaint::Filled, 0.0};
}

/// An Archimedean spiral from the outer radius inwards, `turns` times round.
std::vector<Point> spiral_points(Point center, double outer, double turns, double direction) {
    const double inner = outer * INNER_SHARE;
    const int samples = std::max(2, static_cast<int>(std::ceil(turns * SAMPLES_PER_TURN)));
    std::vector<Point> points;
    for (int sample = 0; sample <= samples; ++sample) {
        const double share = static_cast<double>(sample) / samples;
        const double radius = outer + ((inner - outer) * share);
        const double angle = direction * TAU * turns * share;
        points.push_back(center + (polar(radius, angle) - Point{}));
    }
    return points;
}

Part spiral(const PartSettings& settings) {
    const double outer = std::max((settings.width * HALFWAY) - settings.bar, settings.bar);
    return {
        Path{{smooth_line(spiral_points({}, outer, std::max(settings.turns, HALFWAY), 1.0))}},
        PartPaint::Stroked,
        settings.bar};
}

Part grille(const PartSettings& settings) {
    const int bars = std::max(settings.count, MIN_BARS);
    const double frame = settings.bar;
    const Size outer{settings.width, settings.height};
    const Point corner{-outer.width * HALFWAY, -outer.height * HALFWAY};
    Path path{{rectangle(corner, outer, false)}};
    const double inner_width = outer.width - (BOTH_SIDES * frame);
    const double opening = (inner_width - (bars * frame)) / (bars + 1);
    if (opening <= 0.0 || outer.height <= BOTH_SIDES * frame) {
        return {path, PartPaint::Filled, 0.0};
    }
    for (int index = 0; index <= bars; ++index) {
        const Point at{corner.x + frame + (index * (opening + frame)), corner.y + frame};
        path.subpaths.push_back(
            rectangle(at, {opening, outer.height - (BOTH_SIDES * frame)}, true));
    }
    return {path, PartPaint::Filled, 0.0};
}

Part spear_point(const PartSettings& settings) {
    const double half = settings.width * HALFWAY;
    const double height = settings.height;
    const double neck = half * SPEAR_NECK_WIDTH;
    const double base = height * HALFWAY;
    const double tip = -height * HALFWAY;
    const double neck_top = base - (height * SPEAR_NECK_HEIGHT);
    const double widest = base - (height * SPEAR_WIDEST);
    SubPath outline{{-neck, base}, {}, Closure::Closed};
    outline.segments.emplace_back(LineSegment{{neck, base}});
    outline.segments.emplace_back(LineSegment{{neck, neck_top}});
    outline.segments.emplace_back(CubicSegment{{half, neck_top}, {half, widest}, {half, widest}});
    const double shoulder = widest - (height * SPEAR_SHOULDER);
    const double point = tip + (height * SPEAR_POINT);
    outline.segments.emplace_back(CubicSegment{{half, shoulder}, {0.0, point}, {0.0, tip}});
    outline.segments.emplace_back(CubicSegment{{0.0, point}, {-half, shoulder}, {-half, widest}});
    outline.segments.emplace_back(
        CubicSegment{{-half, widest}, {-half, neck_top}, {-neck, neck_top}});
    return {Path{{outline}}, PartPaint::Filled, 0.0};
}

Part scroll(const PartSettings& settings) {
    // An S has point symmetry: one volute, then the same volute turned half a turn about the
    // middle, joined between their outer ends.
    const double radius = std::min(settings.width * QUARTER_SHARE, settings.height * HALFWAY);
    const Point left{-settings.width * QUARTER_SHARE, 0.0};
    const std::vector<Point> volute =
        spiral_points(left, radius, std::max(settings.turns, HALFWAY), 1.0);
    std::vector<Point> points(volute.rbegin(), volute.rend());
    for (const Point point : volute) {
        points.push_back({-point.x, -point.y});
    }
    return {Path{{smooth_line(points)}}, PartPaint::Stroked, settings.bar};
}

} // namespace

PartSettings default_part(PartKind kind) {
    switch (kind) {
    case PartKind::Star:
        return {kind, STAR_POINTS, STAR_DIAMETER, 0.0, STAR_RATIO, 0.0, 0.0, 0.0};
    case PartKind::Gear:
        return {kind, GEAR_TEETH, GEAR_DIAMETER, 0.0, GEAR_DEPTH, GEAR_BORE, 0.0, 0.0};
    case PartKind::Spiral:
        return {kind, 0, SPIRAL_DIAMETER, 0.0, 0.0, 0.0, SPIRAL_BAR, SPIRAL_TURNS};
    case PartKind::Grille:
        return {kind, GRILLE_BARS, GRILLE_WIDTH, GRILLE_HEIGHT, 0.0, 0.0, GRILLE_BAR, 0.0};
    case PartKind::SpearPoint:
        return {kind, 0, SPEAR_WIDTH, SPEAR_HEIGHT, 0.0, 0.0, 0.0, 0.0};
    case PartKind::Scroll:
        return {kind, 0, SCROLL_WIDTH, SCROLL_HEIGHT, 0.0, 0.0, SCROLL_BAR, SCROLL_TURNS};
    }
    return {};
}

Part generate_part(const PartSettings& settings) {
    switch (settings.kind) {
    case PartKind::Star:
        return star(settings);
    case PartKind::Gear:
        return gear(settings);
    case PartKind::Spiral:
        return spiral(settings);
    case PartKind::Grille:
        return grille(settings);
    case PartKind::SpearPoint:
        return spear_point(settings);
    case PartKind::Scroll:
        return scroll(settings);
    }
    return {};
}

} // namespace borba::draw::domain
