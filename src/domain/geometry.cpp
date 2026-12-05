#include "borba/draw/domain/geometry.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace borba::draw::domain {

namespace {

constexpr double HALF_TURN_DEGREES = 180.0;

} // namespace

double length(Vector offset) {
    return std::hypot(offset.dx, offset.dy);
}

double distance(Point from, Point to) {
    return length(to - from);
}

double distance_to_segment(Point point, Point start, Point end) {
    const Vector along = end - start;
    const double squared_length = (along.dx * along.dx) + (along.dy * along.dy);
    if (squared_length < LENGTH_EPSILON) {
        return distance(point, start);
    }
    const Vector to_point = point - start;
    const double projection =
        ((to_point.dx * along.dx) + (to_point.dy * along.dy)) / squared_length;
    return distance(point, lerp(start, end, std::clamp(projection, 0.0, 1.0)));
}

std::optional<Rect> bounding_rect(std::span<const Point> points) {
    if (points.empty()) {
        return std::nullopt;
    }
    Rect bounds{points.front(), points.front()};
    for (const Point point : points) {
        bounds = bounds.united(Rect{point, point});
    }
    return bounds;
}

std::optional<Rect> united(std::span<const Rect> rects) {
    if (rects.empty()) {
        return std::nullopt;
    }
    Rect bounds = rects.front();
    for (const Rect& rect : rects) {
        bounds = bounds.united(rect);
    }
    return bounds;
}

Angle Angle::from_degrees(double degrees) {
    return {degrees * std::numbers::pi / HALF_TURN_DEGREES};
}

double Angle::degrees() const {
    return radians * HALF_TURN_DEGREES / std::numbers::pi;
}

Transform Transform::translation(Vector offset) {
    Transform transform;
    transform.e_ = offset.dx;
    transform.f_ = offset.dy;
    return transform;
}

Transform Transform::scaling(Scale factors, Point origin) {
    Transform transform;
    transform.a_ = factors.x;
    transform.d_ = factors.y;
    transform.e_ = origin.x - (factors.x * origin.x);
    transform.f_ = origin.y - (factors.y * origin.y);
    return transform;
}

Transform Transform::rotation(Angle angle, Point pivot) {
    const double cosine = std::cos(angle.radians);
    const double sine = std::sin(angle.radians);
    Transform transform;
    transform.a_ = cosine;
    transform.b_ = sine;
    transform.c_ = -sine;
    transform.d_ = cosine;
    transform.e_ = pivot.x - (cosine * pivot.x) + (sine * pivot.y);
    transform.f_ = pivot.y - (sine * pivot.x) - (cosine * pivot.y);
    return transform;
}

Transform Transform::from_matrix(const AffineMatrix& matrix) {
    const auto [a, b, c, d, e, f] = matrix;
    Transform transform;
    transform.a_ = a;
    transform.b_ = b;
    transform.c_ = c;
    transform.d_ = d;
    transform.e_ = e;
    transform.f_ = f;
    return transform;
}

AffineMatrix Transform::matrix() const {
    return {a_, b_, c_, d_, e_, f_};
}

Transform Transform::then(const Transform& next) const {
    Transform combined;
    combined.a_ = (next.a_ * a_) + (next.c_ * b_);
    combined.b_ = (next.b_ * a_) + (next.d_ * b_);
    combined.c_ = (next.a_ * c_) + (next.c_ * d_);
    combined.d_ = (next.b_ * c_) + (next.d_ * d_);
    combined.e_ = (next.a_ * e_) + (next.c_ * f_) + next.e_;
    combined.f_ = (next.b_ * e_) + (next.d_ * f_) + next.f_;
    return combined;
}

Point Transform::apply(Point point) const {
    return {(a_ * point.x) + (c_ * point.y) + e_, (b_ * point.x) + (d_ * point.y) + f_};
}

Vector Transform::apply(Vector offset) const {
    return {(a_ * offset.dx) + (c_ * offset.dy), (b_ * offset.dx) + (d_ * offset.dy)};
}

std::optional<Transform> Transform::inverted() const {
    const double determinant = (a_ * d_) - (b_ * c_);
    if (std::abs(determinant) < LENGTH_EPSILON) {
        return std::nullopt;
    }
    Transform inverse;
    inverse.a_ = d_ / determinant;
    inverse.b_ = -b_ / determinant;
    inverse.c_ = -c_ / determinant;
    inverse.d_ = a_ / determinant;
    inverse.e_ = ((c_ * f_) - (d_ * e_)) / determinant;
    inverse.f_ = ((b_ * e_) - (a_ * f_)) / determinant;
    return inverse;
}

double Transform::mean_scale() const {
    return std::sqrt(std::abs((a_ * d_) - (b_ * c_)));
}

bool Transform::is_identity() const {
    return *this == Transform{};
}

Rect transformed_bounds(const Rect& rect, const Transform& transform) {
    const std::array<Point, CORNER_COUNT> corners = rect.corners();
    std::array<Point, CORNER_COUNT> mapped{};
    std::ranges::transform(
        corners, mapped.begin(), [&transform](Point corner) { return transform.apply(corner); });
    return bounding_rect(mapped).value_or(rect);
}

} // namespace borba::draw::domain
