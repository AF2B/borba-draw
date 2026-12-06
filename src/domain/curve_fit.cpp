#include "borba/draw/domain/curve_fit.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>

namespace borba::draw::domain {

namespace {

/// Newton steps tried on a piece that almost fits before it is split.
constexpr int REPARAMETERISE_STEPS = 4;
/// A piece within this many tolerances is worth reparameterising instead of splitting.
constexpr double ALMOST_FITS = 4.0;
/// Handles are a third of the chord when the least-squares solution degenerates.
constexpr double THIRD = 1.0 / 3.0;
/// Points looked ahead to estimate the tangent at an end.
constexpr std::size_t TANGENT_REACH = 2;
/// Middle coefficients of the cubic Bernstein basis (3 = "3 choose 1" = "3 choose 2").
constexpr double BINOMIAL = 3.0;
/// Second-order one-sided difference: 2·(near − end) − ½·(far − end) is twice the derivative.
constexpr double NEAR_WEIGHT = 2.0;
/// Three points or fewer are fitted whole: splitting them leaves nothing between the ends.
constexpr std::size_t SMALLEST_SPLITTABLE = 3;
/// Least-squares determinants and handle lengths below this are degenerate.
constexpr double DEGENERATE = 1e-12;

double dot(Vector left, Vector right) {
    return (left.dx * right.dx) + (left.dy * right.dy);
}

Vector negated(Vector direction) {
    return {-direction.dx, -direction.dy};
}

/// Bernstein basis of a cubic.
struct Basis {
    double b0;
    double b1;
    double b2;
    double b3;
};

Basis basis(double t) {
    const double s = 1.0 - t;
    return {s * s * s, BINOMIAL * s * s * t, BINOMIAL * s * t * t, t * t * t};
}

struct Cubic {
    Point p0;
    Point p1;
    Point p2;
    Point p3;
};

Point evaluate(const Cubic& cubic, double t) {
    return cubic_point(cubic.p0, CubicSegment{cubic.p1, cubic.p2, cubic.p3}, t);
}

/// First derivative of the cubic at `t`.
Vector derivative(const Cubic& cubic, double t) {
    const double s = 1.0 - t;
    const Vector a = (cubic.p1 - cubic.p0) * (3.0 * s * s);
    const Vector b = (cubic.p2 - cubic.p1) * (6.0 * s * t);
    const Vector c = (cubic.p3 - cubic.p2) * (3.0 * t * t);
    return a + b + c;
}

/// Second derivative of the cubic at `t`.
Vector second_derivative(const Cubic& cubic, double t) {
    const Vector a = ((cubic.p2 - cubic.p1) + (cubic.p0 - cubic.p1)) * (6.0 * (1.0 - t));
    const Vector b = ((cubic.p3 - cubic.p2) + (cubic.p1 - cubic.p2)) * (6.0 * t);
    return a + b;
}

/// Parameters proportional to the distance travelled along the points.
std::vector<double> chord_parameters(std::span<const Point> points) {
    std::vector<double> parameters(points.size(), 0.0);
    for (std::size_t index = 1; index < points.size(); ++index) {
        parameters[index] = parameters[index - 1] + distance(points[index - 1], points[index]);
    }
    const double total = parameters.back();
    if (total > 0.0) {
        for (double& parameter : parameters) {
            parameter /= total;
        }
    }
    return parameters;
}

/// The cubic with the given end tangents closest, in least squares, to the points.
Cubic least_squares(
    std::span<const Point> points,
    const std::vector<double>& parameters,
    Vector start_tangent,
    Vector end_tangent) {
    const Point first = points.front();
    const Point last = points.back();
    double c00 = 0.0;
    double c01 = 0.0;
    double c11 = 0.0;
    double x0 = 0.0;
    double x1 = 0.0;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const Basis b = basis(parameters[index]);
        const Vector a0 = start_tangent * b.b1;
        const Vector a1 = end_tangent * b.b2;
        c00 += dot(a0, a0);
        c01 += dot(a0, a1);
        c11 += dot(a1, a1);
        const Point on_chord{
            (first.x * (b.b0 + b.b1)) + (last.x * (b.b2 + b.b3)),
            (first.y * (b.b0 + b.b1)) + (last.y * (b.b2 + b.b3))};
        const Vector rest = points[index] - on_chord;
        x0 += dot(a0, rest);
        x1 += dot(a1, rest);
    }
    const double determinant = (c00 * c11) - (c01 * c01);
    const double chord = distance(first, last);
    double start_length = chord * THIRD;
    double end_length = chord * THIRD;
    if (std::abs(determinant) > DEGENERATE) {
        const double solved_start = ((x0 * c11) - (x1 * c01)) / determinant;
        const double solved_end = ((c00 * x1) - (c01 * x0)) / determinant;
        const double floor = chord * DEGENERATE;
        if (solved_start > floor && solved_end > floor) {
            start_length = solved_start;
            end_length = solved_end;
        }
    }
    return {first, first + (start_tangent * start_length), last + (end_tangent * end_length), last};
}

struct Worst {
    double error = 0.0;
    std::size_t index = 0;
};

Worst worst_point(
    std::span<const Point> points, const std::vector<double>& parameters, const Cubic& cubic) {
    Worst worst{0.0, points.size() / 2};
    for (std::size_t index = 1; index + 1 < points.size(); ++index) {
        const double error = distance(evaluate(cubic, parameters[index]), points[index]);
        if (error > worst.error) {
            worst = {error, index};
        }
    }
    return worst;
}

/// One Newton step towards the parameter of each point's nearest place on the cubic.
std::vector<double> reparameterised(
    std::span<const Point> points, const std::vector<double>& parameters, const Cubic& cubic) {
    std::vector<double> result = parameters;
    for (std::size_t index = 0; index < points.size(); ++index) {
        const double t = parameters[index];
        const Vector offset = evaluate(cubic, t) - points[index];
        const Vector first = derivative(cubic, t);
        const double numerator = dot(offset, first);
        const double denominator = dot(first, first) + dot(offset, second_derivative(cubic, t));
        if (std::abs(denominator) > DEGENERATE) {
            result[index] = std::clamp(t - (numerator / denominator), 0.0, 1.0);
        }
    }
    return result;
}

bool straight(std::span<const Point> points, double tolerance) {
    return std::ranges::all_of(points, [&](Point point) {
        return distance_to_segment(point, points.front(), points.back()) <= tolerance;
    });
}

/// The direction leaving an end (or, at the far end, leaving it backwards), from a
/// second-order difference: exact for a parabola, so it follows the curve better than a chord.
Vector estimated_tangent(std::span<const Point> points, bool at_start) {
    const std::size_t count = points.size();
    const auto point = [&](std::size_t offset) {
        return at_start ? points[offset] : points[count - 1 - offset];
    };
    const std::size_t reach = std::min(TANGENT_REACH, (count - 1) / 2);
    std::optional<Vector> direction;
    if (reach > 0) {
        const Point end = point(0);
        const Vector near = point(reach) - end;
        const Vector far = point(2 * reach) - end;
        direction = unit((near * NEAR_WEIGHT) + (far * -HALFWAY));
    }
    return direction.or_else([&] { return unit(point(count - 1) - point(0)); })
        .value_or(Vector{1.0, 0.0});
}

/// The tangent through an inner point, pointing back towards the start.
Vector centre_tangent(std::span<const Point> points, std::size_t index) {
    return unit(points[index - 1] - points[index + 1])
        .value_or(unit(points.front() - points.back()).value_or(Vector{1.0, 0.0}));
}

/// A piece still to fit: points [first, last] with the tangents at its ends.
struct Piece {
    std::size_t first;
    std::size_t last;
    Vector start_tangent;
    Vector end_tangent;
};

/// The best cubic for one piece, and how far it strays.
struct Attempt {
    Cubic cubic;
    Worst worst;
};

Attempt attempt(std::span<const Point> points, const Piece& piece, double tolerance) {
    std::vector<double> parameters = chord_parameters(points);
    Cubic cubic = least_squares(points, parameters, piece.start_tangent, piece.end_tangent);
    Worst worst = worst_point(points, parameters, cubic);
    for (int step = 0; step < REPARAMETERISE_STEPS && worst.error > tolerance &&
                       worst.error < tolerance * ALMOST_FITS;
         ++step) {
        parameters = reparameterised(points, parameters, cubic);
        cubic = least_squares(points, parameters, piece.start_tangent, piece.end_tangent);
        worst = worst_point(points, parameters, cubic);
    }
    return {cubic, worst};
}

} // namespace

std::optional<Vector> unit(Vector direction) {
    const double size = length(direction);
    if (size <= LENGTH_EPSILON) {
        return std::nullopt;
    }
    return direction * (1.0 / size);
}

std::vector<Segment> fit_curve(
    std::span<const Point> points,
    std::optional<Vector> start_tangent,
    std::optional<Vector> end_tangent,
    double tolerance) {
    std::vector<Segment> segments;
    if (points.size() < 2) {
        return segments;
    }
    if (straight(points, tolerance)) {
        segments.emplace_back(LineSegment{points.back()});
        return segments;
    }
    const Vector leaving = start_tangent.and_then(unit).value_or(estimated_tangent(points, true));
    const Vector arriving =
        end_tangent.and_then(unit).transform(negated).value_or(estimated_tangent(points, false));
    // Pieces are fitted left to right: the stack holds the right halves still to do.
    std::vector<Piece> pending{{0, points.size() - 1, leaving, arriving}};
    while (!pending.empty()) {
        const Piece piece = pending.back();
        pending.pop_back();
        const std::span<const Point> slice =
            points.subspan(piece.first, piece.last - piece.first + 1);
        if (slice.size() <= 2) {
            // Two points: handles along the tangents keep the joins smooth.
            const double handle = distance(slice.front(), slice.back()) * THIRD;
            segments.emplace_back(
                CubicSegment{
                    slice.front() + (piece.start_tangent * handle),
                    slice.back() + (piece.end_tangent * handle),
                    slice.back()});
            continue;
        }
        const Attempt fitted = attempt(slice, piece, tolerance);
        if (fitted.worst.error <= tolerance || slice.size() <= SMALLEST_SPLITTABLE) {
            segments.emplace_back(CubicSegment{fitted.cubic.p1, fitted.cubic.p2, fitted.cubic.p3});
            continue;
        }
        const std::size_t split = piece.first + fitted.worst.index;
        const Vector through = centre_tangent(points, split);
        pending.push_back({split, piece.last, negated(through), piece.end_tangent});
        pending.push_back({piece.first, split, piece.start_tangent, through});
    }
    return segments;
}

} // namespace borba::draw::domain
