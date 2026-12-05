#include "borba/draw/infra/svg_path_data.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

namespace borba::draw::infra {

namespace {

using domain::CubicSegment;
using domain::LineSegment;
using domain::Point;
using domain::Vector;

/// Arcs are split into pieces of at most a quarter turn; each piece becomes one cubic.
constexpr double MAX_ARC_PIECE = std::numbers::pi / 2.0;
/// Cubic handle length for an arc piece: 4/3 · tan(θ/4) of the radius.
constexpr double ARC_HANDLE_NUMERATOR = 4.0;
constexpr double ARC_HANDLE_DENOMINATOR = 3.0;
constexpr double QUARTER = 4.0;
/// A quadratic control sits 2/3 of the way from each end to the cubic controls.
constexpr double QUADRATIC_TO_CUBIC = 2.0 / 3.0;
constexpr double FULL_TURN = 2.0 * std::numbers::pi;

bool is_separator(char character) {
    return character == ' ' || character == ',' || character == '\t' || character == '\n' ||
           character == '\r' || character == '\f';
}

bool is_command(char character) {
    constexpr std::string_view COMMANDS = "MmLlHhVvCcSsQqTtAaZz";
    return COMMANDS.contains(character);
}

class Cursor {
public:
    explicit Cursor(std::string_view text)
        : text_(text) {}

    void skip_separators() {
        while (position_ < text_.size() && is_separator(text_[position_])) {
            ++position_;
        }
    }

    [[nodiscard]] bool at_end() {
        skip_separators();
        return position_ >= text_.size();
    }

    [[nodiscard]] std::size_t position() const {
        return position_;
    }

    /// The next command letter, if the next token is one.
    std::optional<char> command() {
        skip_separators();
        if (position_ < text_.size() && is_command(text_[position_])) {
            return text_[position_++];
        }
        return std::nullopt;
    }

    /// Whether a number follows (another argument group of the same command).
    [[nodiscard]] bool number_follows() {
        skip_separators();
        if (position_ >= text_.size()) {
            return false;
        }
        const char next = text_[position_];
        return (next >= '0' && next <= '9') || next == '-' || next == '+' || next == '.';
    }

    std::optional<double> number() {
        skip_separators();
        if (position_ < text_.size() && text_[position_] == '+') {
            ++position_;
        }
        double value = 0.0;
        const std::string_view rest = text_.substr(position_);
        const char* begin = std::to_address(rest.begin());
        const auto [stop, error] = std::from_chars(begin, std::to_address(rest.end()), value);
        if (error != std::errc{}) {
            return std::nullopt;
        }
        position_ += static_cast<std::size_t>(std::distance(begin, stop));
        return value;
    }

    /// Arc flags may be written without separators: "a1 1 0 00 1 1".
    std::optional<bool> flag() {
        skip_separators();
        if (position_ < text_.size() && (text_[position_] == '0' || text_[position_] == '1')) {
            return text_[position_++] == '1';
        }
        return std::nullopt;
    }

private:
    std::string_view text_;
    std::size_t position_ = 0;
};

struct ArcRequest {
    Point from;
    Vector radii;
    double rotation;
    bool large_arc;
    bool sweep;
    Point to;
};

/// SVG arc from endpoint to centre parameterisation (SVG 1.1, appendix F.6.5), then cubics.
std::vector<CubicSegment> arc_to_cubics(ArcRequest arc) {
    double rx = std::abs(arc.radii.dx);
    double ry = std::abs(arc.radii.dy);
    if (rx < domain::LENGTH_EPSILON || ry < domain::LENGTH_EPSILON) {
        return {CubicSegment{arc.from, arc.to, arc.to}};
    }
    const double cos_phi = std::cos(arc.rotation);
    const double sin_phi = std::sin(arc.rotation);
    const double half_dx = (arc.from.x - arc.to.x) * domain::HALFWAY;
    const double half_dy = (arc.from.y - arc.to.y) * domain::HALFWAY;
    const double x1 = (cos_phi * half_dx) + (sin_phi * half_dy);
    const double y1 = (-sin_phi * half_dx) + (cos_phi * half_dy);
    const double radii_check = ((x1 * x1) / (rx * rx)) + ((y1 * y1) / (ry * ry));
    if (radii_check > 1.0) {
        rx *= std::sqrt(radii_check);
        ry *= std::sqrt(radii_check);
    }
    const double numerator = (rx * rx * ry * ry) - (rx * rx * y1 * y1) - (ry * ry * x1 * x1);
    const double denominator = (rx * rx * y1 * y1) + (ry * ry * x1 * x1);
    double factor = std::sqrt(std::max(0.0, numerator / denominator));
    if (arc.large_arc == arc.sweep) {
        factor = -factor;
    }
    const double cx1 = factor * rx * y1 / ry;
    const double cy1 = -factor * ry * x1 / rx;
    const Point center{
        (cos_phi * cx1) - (sin_phi * cy1) + ((arc.from.x + arc.to.x) * domain::HALFWAY),
        (sin_phi * cx1) + (cos_phi * cy1) + ((arc.from.y + arc.to.y) * domain::HALFWAY)};
    const double start = std::atan2((y1 - cy1) / ry, (x1 - cx1) / rx);
    double sweep = std::atan2((-y1 - cy1) / ry, (-x1 - cx1) / rx) - start;
    if (arc.sweep && sweep < 0.0) {
        sweep += FULL_TURN;
    } else if (!arc.sweep && sweep > 0.0) {
        sweep -= FULL_TURN;
    }
    const auto pieces =
        static_cast<int>(std::ceil((std::abs(sweep) / MAX_ARC_PIECE) - domain::LENGTH_EPSILON));
    const int piece_count = std::max(pieces, 1);
    const double step = sweep / piece_count;
    const double handle = ARC_HANDLE_NUMERATOR / ARC_HANDLE_DENOMINATOR * std::tan(step / QUARTER);
    const auto map = [&](double unit_x, double unit_y) {
        const double x = unit_x * rx;
        const double y = unit_y * ry;
        return Point{
            center.x + (cos_phi * x) - (sin_phi * y), center.y + (sin_phi * x) + (cos_phi * y)};
    };
    std::vector<CubicSegment> cubics;
    double angle = start;
    for (int piece = 0; piece < piece_count; ++piece) {
        const double next = angle + step;
        const Point control1 =
            map(std::cos(angle) - (handle * std::sin(angle)),
                std::sin(angle) + (handle * std::cos(angle)));
        const Point control2 = map(
            std::cos(next) + (handle * std::sin(next)), std::sin(next) - (handle * std::cos(next)));
        const Point end = piece + 1 == piece_count ? arc.to : map(std::cos(next), std::sin(next));
        cubics.push_back({control1, control2, end});
        angle = next;
    }
    return cubics;
}

class PathBuilder {
public:
    void move_to(Point point) {
        path_.subpaths.push_back(domain::SubPath{point, {}, domain::Closure::Open});
        current_ = point;
        subpath_start_ = point;
        last_control_.reset();
    }

    void line_to(Point point) {
        subpath().segments.emplace_back(LineSegment{point});
        current_ = point;
        last_control_.reset();
    }

    void cubic_to(Point control1, Point control2, Point to) {
        subpath().segments.emplace_back(CubicSegment{control1, control2, to});
        current_ = to;
        last_control_ = LastControl{control2, LastControl::Kind::Cubic};
    }

    void quadratic_to(Point control, Point to) {
        const Point control1 = domain::lerp(current_, control, QUADRATIC_TO_CUBIC);
        const Point control2 = domain::lerp(to, control, QUADRATIC_TO_CUBIC);
        subpath().segments.emplace_back(CubicSegment{control1, control2, to});
        current_ = to;
        last_control_ = LastControl{control, LastControl::Kind::Quadratic};
    }

    void arc_to(ArcRequest arc) {
        for (const CubicSegment& cubic : arc_to_cubics(arc)) {
            subpath().segments.emplace_back(cubic);
        }
        current_ = arc.to;
        last_control_.reset();
    }

    void close() {
        subpath().closure = domain::Closure::Closed;
        current_ = subpath_start_;
        last_control_.reset();
    }

    /// Reflection of the previous control of the same kind, for S and T.
    [[nodiscard]] Point reflected(bool cubic) const {
        const bool matches =
            last_control_ && (last_control_->kind == LastControl::Kind::Cubic) == cubic;
        if (!matches) {
            return current_;
        }
        return current_ + (current_ - last_control_->point);
    }

    [[nodiscard]] bool started() const {
        return !path_.subpaths.empty();
    }

    [[nodiscard]] Point current() const {
        return current_;
    }

    domain::Path take() {
        std::erase_if(path_.subpaths, [](const domain::SubPath& subpath) {
            return subpath.segments.empty();
        });
        return std::move(path_);
    }

private:
    struct LastControl {
        enum class Kind : std::uint8_t { Cubic, Quadratic };
        Point point;
        Kind kind;
    };

    domain::SubPath& subpath() {
        if (path_.subpaths.empty() || path_.subpaths.back().closure == domain::Closure::Closed) {
            const Point start = current_;
            path_.subpaths.push_back(domain::SubPath{start, {}, domain::Closure::Open});
        }
        return path_.subpaths.back();
    }

    domain::Path path_;
    Point current_;
    Point subpath_start_;
    std::optional<LastControl> last_control_;
};

class Parser {
public:
    explicit Parser(std::string_view data)
        : cursor_(data) {}

    std::expected<domain::Path, PathDataError> run() {
        while (!cursor_.at_end()) {
            const std::optional<char> command = cursor_.command();
            if (!command) {
                return failure(PathDataError::Kind::ExpectedCommand);
            }
            if (!builder_.started() && *command != 'M' && *command != 'm') {
                return failure(PathDataError::Kind::ExpectedMoveTo);
            }
            if (!apply(*command)) {
                return failure(PathDataError::Kind::ExpectedNumber);
            }
        }
        return builder_.take();
    }

private:
    [[nodiscard]] std::unexpected<PathDataError> failure(PathDataError::Kind kind) const {
        return std::unexpected(PathDataError{kind, cursor_.position()});
    }

    std::optional<Point> point(bool relative) {
        const std::optional<double> x = cursor_.number();
        const std::optional<double> y = x ? cursor_.number() : std::nullopt;
        if (!y) {
            return std::nullopt;
        }
        const Point base = relative ? builder_.current() : Point{};
        return Point{base.x + *x, base.y + *y};
    }

    /// Runs one command and its implicit repetitions; false when an argument is missing.
    bool apply(char command) {
        const bool relative = command >= 'a' && command <= 'z';
        const char upper = relative ? static_cast<char>(command - ('a' - 'A')) : command;
        if (upper == 'Z') {
            builder_.close();
            return true;
        }
        if (!step(upper, relative, true)) {
            return false;
        }
        while (cursor_.number_follows()) {
            if (!step(upper, relative, false)) {
                return false;
            }
        }
        return true;
    }

    bool step(char command, bool relative, bool first) {
        switch (command) {
        case 'M':
            return move(relative, first);
        case 'L':
            return line(relative);
        case 'H':
            return axis_line(relative, true);
        case 'V':
            return axis_line(relative, false);
        case 'C':
            return cubic(relative);
        case 'S':
            return smooth_cubic(relative);
        case 'Q':
            return quadratic(relative);
        case 'T':
            return smooth_quadratic(relative);
        case 'A':
            return arc(relative);
        default:
            return false;
        }
    }

    bool move(bool relative, bool first) {
        const std::optional<Point> to = point(relative);
        if (!to) {
            return false;
        }
        if (first) {
            builder_.move_to(*to);
        } else {
            builder_.line_to(*to);
        }
        return true;
    }

    bool line(bool relative) {
        const std::optional<Point> to = point(relative);
        if (to) {
            builder_.line_to(*to);
        }
        return to.has_value();
    }

    bool axis_line(bool relative, bool horizontal) {
        const std::optional<double> value = cursor_.number();
        if (!value) {
            return false;
        }
        Point to = builder_.current();
        double& coordinate = horizontal ? to.x : to.y;
        coordinate = relative ? coordinate + *value : *value;
        builder_.line_to(to);
        return true;
    }

    bool cubic(bool relative) {
        const std::optional<Point> control1 = point(relative);
        const std::optional<Point> control2 = control1 ? point(relative) : std::nullopt;
        const std::optional<Point> to = control2 ? point(relative) : std::nullopt;
        if (to) {
            builder_.cubic_to(*control1, *control2, *to);
        }
        return to.has_value();
    }

    bool smooth_cubic(bool relative) {
        const Point control1 = builder_.reflected(true);
        const std::optional<Point> control2 = point(relative);
        const std::optional<Point> to = control2 ? point(relative) : std::nullopt;
        if (to) {
            builder_.cubic_to(control1, *control2, *to);
        }
        return to.has_value();
    }

    bool quadratic(bool relative) {
        const std::optional<Point> control = point(relative);
        const std::optional<Point> to = control ? point(relative) : std::nullopt;
        if (to) {
            builder_.quadratic_to(*control, *to);
        }
        return to.has_value();
    }

    bool smooth_quadratic(bool relative) {
        const Point control = builder_.reflected(false);
        const std::optional<Point> to = point(relative);
        if (to) {
            builder_.quadratic_to(control, *to);
        }
        return to.has_value();
    }

    bool arc(bool relative) {
        const std::optional<double> rx = cursor_.number();
        const std::optional<double> ry = rx ? cursor_.number() : std::nullopt;
        const std::optional<double> rotation = ry ? cursor_.number() : std::nullopt;
        const std::optional<bool> large = rotation ? cursor_.flag() : std::nullopt;
        const std::optional<bool> sweep = large ? cursor_.flag() : std::nullopt;
        const std::optional<Point> to = sweep ? point(relative) : std::nullopt;
        if (!to) {
            return false;
        }
        builder_.arc_to(
            ArcRequest{
                builder_.current(),
                {*rx, *ry},
                domain::Angle::from_degrees(*rotation).radians,
                *large,
                *sweep,
                *to});
        return true;
    }

    Cursor cursor_;
    PathBuilder builder_;
};

} // namespace

std::expected<domain::Path, PathDataError> parse_path_data(std::string_view data) {
    return Parser{data}.run();
}

} // namespace borba::draw::infra
