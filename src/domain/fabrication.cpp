#include "borba/draw/domain/fabrication.hpp"

#include <algorithm>
#include <cmath>
#include <format>
#include <limits>
#include <numeric>
#include <utility>

namespace borba::draw::domain {

namespace {

// Densities in g/cm³ (typical handbook values).
constexpr double CARBON_STEEL_DENSITY = 7.85;
constexpr double STAINLESS_DENSITY = 8.00;
constexpr double ALUMINIUM_DENSITY = 2.70;
constexpr double BRASS_DENSITY = 8.50;
constexpr double COPPER_DENSITY = 8.96;
constexpr double MDF_DENSITY = 0.75;
constexpr double ACRYLIC_DENSITY = 1.19;
/// mm³ in a cm³, grams in a kilogram, millimetres in a metre.
constexpr double CUBIC_MM_PER_CUBIC_CM = 1000.0;
constexpr double GRAMS_PER_KG = 1000.0;
constexpr double MM_PER_METRE = 1000.0;
/// Coordinates and feeds are written with this many decimals.
constexpr int GCODE_DECIMALS = 3;
/// Points checked along a cubic to accept it as a circle.
constexpr std::array ARC_PROBES{0.25, 0.5, 0.75};
/// Arcs are written only up to this radius; flatter ones are lines for the machine anyway.
constexpr double MAX_ARC_RADIUS = 10'000.0;
/// Fewest corners of an outline with an inside.
constexpr std::size_t MIN_POLYGON_CORNERS = 3;
/// A gap is kept on both sides of a part.
constexpr double BOTH_SIDES = 2.0;
/// How far, as a share of the lead-in, the side test steps off the outline.
constexpr double SIDE_PROBE = 0.25;

double signed_area(const Polyline& polyline) {
    double twice = 0.0;
    const auto& points = polyline.points;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Point here = points[index];
        const Point next = points[(index + 1) % points.size()];
        twice += (here.x * next.y) - (next.x * here.y);
    }
    return twice * HALFWAY;
}

double length_of(const Polyline& polyline) {
    double total = 0.0;
    const auto& points = polyline.points;
    for (std::size_t index = 1; index < points.size(); ++index) {
        total += distance(points[index - 1], points[index]);
    }
    if (polyline.closure == Closure::Closed && points.size() > 1) {
        total += distance(points.back(), points.front());
    }
    return total;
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

/// Circle through three points, or nothing when they are in line.
std::optional<CircularArc> circle_through(Point a, Point b, Point c) {
    const double d = 2.0 * ((a.x * (b.y - c.y)) + (b.x * (c.y - a.y)) + (c.x * (a.y - b.y)));
    if (std::abs(d) <= LENGTH_EPSILON) {
        return std::nullopt;
    }
    const double a2 = (a.x * a.x) + (a.y * a.y);
    const double b2 = (b.x * b.x) + (b.y * b.y);
    const double c2 = (c.x * c.x) + (c.y * c.y);
    const Point center{
        ((a2 * (b.y - c.y)) + (b2 * (c.y - a.y)) + (c2 * (a.y - b.y))) / d,
        ((a2 * (c.x - b.x)) + (b2 * (a.x - c.x)) + (c2 * (b.x - a.x))) / d};
    return CircularArc{center, distance(center, a)};
}

/// One sub-path to cut, with how deeply other sub-paths enclose it.
struct Loop {
    SubPath subpath;
    std::vector<Point> polygon;
    std::size_t depth = 0;
};

std::vector<Loop> loops_of(std::span<const Path> outlines) {
    std::vector<Loop> loops;
    for (const Path& path : outlines) {
        const std::vector<Polyline> flat = flatten(path);
        for (std::size_t index = 0; index < path.subpaths.size() && index < flat.size(); ++index) {
            if (flat[index].points.size() >= 2) {
                loops.push_back({path.subpaths[index], flat[index].points, 0});
            }
        }
    }
    for (Loop& loop : loops) {
        for (const Loop& other : loops) {
            if (&other != &loop && other.subpath.closure == Closure::Closed &&
                inside(other.polygon, loop.polygon.front())) {
                ++loop.depth;
            }
        }
    }
    return loops;
}

class Program {
public:
    Program(const Rect& area, GcodeOptions options)
        : area_(area)
        , options_(std::move(options)) {}

    void header() {
        line("(BorbaDraw cutting program, millimetres)");
        line("G21");
        line("G90");
        line("G17");
    }

    void footer() {
        line("G0 X0 Y0");
        line("M30");
    }

    void cut(const Loop& loop) {
        const SubPath& subpath = loop.subpath;
        const Point start = subpath.start;
        const std::optional<Point> lead = lead_in_point(loop);
        travel(lead.value_or(start));
        line(options_.tool_on);
        if (options_.pierce_delay > 0.0) {
            line(std::format("G4 P{:.{}f}", options_.pierce_delay, GCODE_DECIMALS));
        }
        if (lead) {
            feed_to(start);
        }
        Point at = start;
        for (const Segment& segment : subpath.segments) {
            at = std::visit([&](const auto& piece) { return emit(at, piece); }, segment);
        }
        if (subpath.closure == Closure::Closed && distance(at, start) > LENGTH_EPSILON) {
            feed_to(start);
        }
        line(options_.tool_off);
    }

    [[nodiscard]] std::string text() const {
        return text_;
    }

private:
    void line(const std::string& text) {
        if (!text.empty()) {
            text_ += text;
            text_ += '\n';
        }
    }

    [[nodiscard]] double x_of(Point point) const {
        return point.x - area_.min.x;
    }

    [[nodiscard]] double y_of(Point point) const {
        return area_.max.y - point.y;
    }

    void travel(Point point) {
        line(
            std::format(
                "G0 X{:.{}f} Y{:.{}f}", x_of(point), GCODE_DECIMALS, y_of(point), GCODE_DECIMALS));
    }

    void feed_to(Point point) {
        line(
            std::format(
                "G1 X{:.{}f} Y{:.{}f} F{:.0f}",
                x_of(point),
                GCODE_DECIMALS,
                y_of(point),
                GCODE_DECIMALS,
                options_.feed));
    }

    Point emit(Point /*from*/, const LineSegment& segment) {
        feed_to(segment.to);
        return segment.to;
    }

    Point emit(Point from, const CubicSegment& segment) {
        if (const auto arc = circle_of(from, segment, options_.arc_tolerance)) {
            // Machine coordinates keep the picture (only the y axis is renumbered), so a turn
            // that looks clockwise on the page, a positive cross product with y down, is G2.
            const Point middle = cubic_point(from, segment, HALFWAY);
            const double turn = ((middle.x - from.x) * (segment.to.y - middle.y)) -
                                ((middle.y - from.y) * (segment.to.x - middle.x));
            const char* const code = turn > 0.0 ? "G2" : "G3";
            line(
                std::format(
                    "{} X{:.{}f} Y{:.{}f} I{:.{}f} J{:.{}f} F{:.0f}",
                    code,
                    x_of(segment.to),
                    GCODE_DECIMALS,
                    y_of(segment.to),
                    GCODE_DECIMALS,
                    arc->center.x - from.x,
                    GCODE_DECIMALS,
                    from.y - arc->center.y,
                    GCODE_DECIMALS,
                    options_.feed));
            return segment.to;
        }
        for (int step = 1; step <= CUBIC_FLATTEN_STEPS; ++step) {
            feed_to(cubic_point(from, segment, static_cast<double>(step) / CUBIC_FLATTEN_STEPS));
        }
        return segment.to;
    }

    /// Where the run-in starts: off the start point, on the scrap side (outside a part,
    /// inside a hole).
    [[nodiscard]] std::optional<Point> lead_in_point(const Loop& loop) const {
        if (options_.lead_in <= 0.0 || loop.subpath.closure != Closure::Closed ||
            loop.polygon.size() < MIN_POLYGON_CORNERS) {
            return std::nullopt;
        }
        const Point start = loop.subpath.start;
        const Vector along = loop.polygon[1] - loop.polygon.front();
        const double size = length(along);
        if (size <= LENGTH_EPSILON) {
            return std::nullopt;
        }
        const Vector normal{-along.dy / size, along.dx / size};
        const bool hole = loop.depth % 2 == 1;
        const Point probe = start + (normal * (options_.lead_in * SIDE_PROBE));
        const bool probe_inside = inside(loop.polygon, probe);
        const bool scrap_side = hole ? probe_inside : !probe_inside;
        return start + (normal * (scrap_side ? options_.lead_in : -options_.lead_in));
    }

    Rect area_;
    GcodeOptions options_;
    std::string text_;
};

/// Whether a cubic hugs its chord within `tolerance`.
bool nearly_straight(Point from, const CubicSegment& segment, double tolerance) {
    return distance_to_segment(segment.control1, from, segment.to) <= tolerance &&
           distance_to_segment(segment.control2, from, segment.to) <= tolerance;
}

} // namespace

double density_of(MaterialKind material) {
    switch (material) {
    case MaterialKind::CarbonSteel:
        return CARBON_STEEL_DENSITY;
    case MaterialKind::StainlessSteel:
        return STAINLESS_DENSITY;
    case MaterialKind::Aluminium:
        return ALUMINIUM_DENSITY;
    case MaterialKind::Brass:
        return BRASS_DENSITY;
    case MaterialKind::Copper:
        return COPPER_DENSITY;
    case MaterialKind::Mdf:
        return MDF_DENSITY;
    case MaterialKind::Acrylic:
        return ACRYLIC_DENSITY;
    }
    return CARBON_STEEL_DENSITY;
}

ProductionFigures production_figures(std::span<const Path> outlines) {
    ProductionFigures figures;
    for (const Path& path : outlines) {
        double signed_total = 0.0;
        for (const Polyline& polyline : flatten(path)) {
            figures.cut_length += length_of(polyline);
            if (polyline.closure == Closure::Closed) {
                signed_total += signed_area(polyline);
            }
            ++figures.pierces;
        }
        figures.area += std::abs(signed_total);
        if (const auto box = bounds(path)) {
            figures.bounds = figures.bounds ? figures.bounds->united(*box) : *box;
        }
    }
    return figures;
}

CostEstimate estimate(const ProductionFigures& figures, const CostInputs& inputs) {
    CostEstimate cost;
    const double volume_cm3 = figures.area * inputs.thickness / CUBIC_MM_PER_CUBIC_CM;
    cost.weight_kg = volume_cm3 * density_of(inputs.material) / GRAMS_PER_KG;
    cost.material_cost = cost.weight_kg * inputs.price_per_kg;
    cost.cutting_cost = figures.cut_length / MM_PER_METRE * inputs.price_per_metre;
    cost.total = cost.material_cost + cost.cutting_cost;
    return cost;
}

std::optional<CircularArc> circle_of(Point start, const CubicSegment& segment, double tolerance) {
    if (tolerance <= 0.0) {
        return std::nullopt;
    }
    const auto circle = circle_through(start, cubic_point(start, segment, HALFWAY), segment.to);
    if (!circle || circle->radius > MAX_ARC_RADIUS) {
        return std::nullopt;
    }
    for (const double t : ARC_PROBES) {
        if (std::abs(distance(cubic_point(start, segment, t), circle->center) - circle->radius) >
            tolerance) {
            return std::nullopt;
        }
    }
    return circle;
}

std::string gcode(std::span<const Path> outlines, const Rect& area, const GcodeOptions& options) {
    std::vector<Loop> loops = loops_of(outlines);
    Program program{area, options};
    program.header();
    // Deepest first (holes before the part around them), nearest next within a depth.
    std::vector<bool> done(loops.size(), false);
    auto at = Point{area.min.x, area.max.y};
    std::size_t remaining = loops.size();
    while (remaining > 0) {
        std::size_t deepest = 0;
        for (std::size_t index = 0; index < loops.size(); ++index) {
            if (!done[index]) {
                deepest = std::max(deepest, loops[index].depth);
            }
        }
        std::optional<std::size_t> next;
        double nearest = std::numeric_limits<double>::infinity();
        for (std::size_t index = 0; index < loops.size(); ++index) {
            if (done[index] || loops[index].depth != deepest) {
                continue;
            }
            const double gap = distance(at, loops[index].subpath.start);
            if (gap < nearest) {
                nearest = gap;
                next = index;
            }
        }
        if (!next) {
            break;
        }
        done[*next] = true;
        --remaining;
        program.cut(loops[*next]);
        at = loops[*next].subpath.start;
    }
    program.footer();
    return program.text();
}

NestResult nest(std::span<const Size> boxes, Size sheet, double gap, bool may_turn) {
    struct Item {
        std::size_t index;
        Size size;
        bool turned;
    };
    std::vector<Item> items;
    for (std::size_t index = 0; index < boxes.size(); ++index) {
        Size size = boxes[index];
        bool turned = false;
        // Lying down keeps shelves low, as long as the part still fits across the sheet.
        if (may_turn && size.height > size.width &&
            size.height + (BOTH_SIDES * gap) <= sheet.width) {
            size = {size.height, size.width};
            turned = true;
        }
        items.push_back({index, size, turned});
    }
    std::ranges::stable_sort(items, [](const Item& left, const Item& right) {
        return left.size.height > right.size.height;
    });
    struct Shelf {
        double top;
        double height;
        double used;
    };
    std::vector<Shelf> shelves;
    NestResult result;
    double covered = 0.0;
    const auto fits_across = [&](double used, double width) {
        return used + width + gap <= sheet.width + LENGTH_EPSILON;
    };
    for (const Item& item : items) {
        std::optional<NestPlacement> placement;
        for (Shelf& shelf : shelves) {
            if (item.size.height <= shelf.height + LENGTH_EPSILON &&
                fits_across(shelf.used, item.size.width)) {
                placement = NestPlacement{item.index, {shelf.used, shelf.top}, item.turned};
                shelf.used += item.size.width + gap;
                break;
            }
        }
        if (!placement) {
            const double top =
                shelves.empty() ? gap : shelves.back().top + shelves.back().height + gap;
            if (top + item.size.height + gap <= sheet.height + LENGTH_EPSILON &&
                fits_across(gap, item.size.width)) {
                shelves.push_back({top, item.size.height, gap + item.size.width + gap});
                placement = NestPlacement{item.index, {gap, top}, item.turned};
            }
        }
        if (placement) {
            result.placed.push_back(*placement);
            covered += item.size.width * item.size.height;
        } else {
            result.left_out.push_back(item.index);
        }
    }
    const double sheet_area = sheet.width * sheet.height;
    result.usage = sheet_area > 0.0 ? covered / sheet_area : 0.0;
    return result;
}

std::vector<Rect> tiles(const Rect& area, Size printable, double overlap) {
    std::vector<Rect> result;
    const double step_x = printable.width - overlap;
    const double step_y = printable.height - overlap;
    if (step_x <= 0.0 || step_y <= 0.0 || area.width() < 0.0 || area.height() < 0.0) {
        return result;
    }
    const auto count = [](double length, double size, double step) {
        return std::max(1, static_cast<int>(std::ceil(std::max(length - size, 0.0) / step)) + 1);
    };
    const int columns = count(area.width(), printable.width, step_x);
    const int rows = count(area.height(), printable.height, step_y);
    for (int row = 0; row < rows; ++row) {
        for (int column = 0; column < columns; ++column) {
            const Point corner{area.min.x + (column * step_x), area.min.y + (row * step_y)};
            result.push_back({corner, corner + Vector{printable.width, printable.height}});
        }
    }
    return result;
}

std::vector<Rect> bridge_bars(const Path& outline, double width) {
    std::vector<Rect> bars;
    const std::vector<Polyline> flat = flatten(outline);
    const auto whole = bounds(outline);
    if (!whole || width <= 0.0) {
        return bars;
    }
    for (std::size_t index = 0; index < flat.size(); ++index) {
        const bool hole = std::ranges::any_of(flat, [&](const Polyline& other) {
            return &other != &flat[index] && other.closure == Closure::Closed &&
                   !flat[index].points.empty() && inside(other.points, flat[index].points.front());
        });
        if (!hole) {
            continue;
        }
        const auto box = bounding_rect(flat[index].points);
        if (!box) {
            continue;
        }
        const double middle = box->center().x;
        bars.push_back(
            {{middle - (width * HALFWAY), whole->min.y - width},
             {middle + (width * HALFWAY), whole->max.y + width}});
    }
    return bars;
}

Path cleaned_for_cutting(const Path& path, double tolerance) {
    Path result;
    for (const SubPath& subpath : path.subpaths) {
        SubPath clean{subpath.start, {}, subpath.closure};
        Point at = subpath.start;
        for (const Segment& segment : subpath.segments) {
            Segment simple = segment;
            if (const auto* cubic = std::get_if<CubicSegment>(&segment);
                cubic != nullptr && nearly_straight(at, *cubic, tolerance)) {
                simple = LineSegment{cubic->to};
            }
            const Point end = end_of(simple);
            if (distance(at, end) < tolerance && std::holds_alternative<LineSegment>(simple)) {
                continue;
            }
            // A line that carries on the previous line in the same direction replaces it.
            if (!clean.segments.empty() && std::holds_alternative<LineSegment>(simple) &&
                std::holds_alternative<LineSegment>(clean.segments.back())) {
                const Point before = clean.segments.size() > 1
                                         ? end_of(clean.segments[clean.segments.size() - 2])
                                         : clean.start;
                if (distance_to_segment(at, before, end) <= tolerance) {
                    clean.segments.back() = LineSegment{end};
                    at = end;
                    continue;
                }
            }
            clean.segments.push_back(simple);
            at = end;
        }
        if (!clean.segments.empty()) {
            result.subpaths.push_back(std::move(clean));
        }
    }
    return result;
}

} // namespace borba::draw::domain
