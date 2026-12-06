#include "borba/draw/infra/dxf.hpp"

#include <QFile>
#include <QHash>
#include <QSaveFile>
#include <QStringList>
#include <QTextStream>
#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>
#include <optional>

namespace borba::draw::infra {

namespace {

/// DXF group codes used here.
namespace code {
constexpr int ENTITY = 0;
constexpr int TEXT = 1;
constexpr int NAME = 2;
constexpr int LAYER = 8;
constexpr int X = 10;
constexpr int Y = 20;
constexpr int X_END = 11;
constexpr int Y_END = 21;
constexpr int HEIGHT = 40;
constexpr int RADIUS = 40;
constexpr int START_ANGLE = 50;
constexpr int END_ANGLE = 51;
constexpr int FLAGS = 70;
constexpr int FOLLOWS = 66;
constexpr int SCALE_X = 41;
constexpr int SCALE_Y = 42;
constexpr int BULGE = 42;
constexpr int RATIO = 40;
constexpr int START_PARAMETER = 41;
constexpr int END_PARAMETER = 42;
constexpr int KNOT = 40;
constexpr int WEIGHT = 41;
constexpr int DEGREE = 71;
constexpr int EDGE_TYPE = 72;
constexpr int HAS_BULGE = 72;
constexpr int IS_CLOSED = 73;
constexpr int PATH_FLAGS = 92;
constexpr int COUNT = 93;
constexpr int SOURCE_COUNT = 97;
} // namespace code

namespace word {
constexpr auto SECTION = "SECTION";
constexpr auto ENDSEC = "ENDSEC";
constexpr auto ENTITIES = "ENTITIES";
constexpr auto END_OF_FILE = "EOF";
constexpr auto LINE = "LINE";
constexpr auto LWPOLYLINE = "LWPOLYLINE";
constexpr auto POLYLINE = "POLYLINE";
constexpr auto VERTEX = "VERTEX";
constexpr auto SEQEND = "SEQEND";
constexpr auto CIRCLE = "CIRCLE";
constexpr auto ARC = "ARC";
constexpr auto TEXT = "TEXT";
constexpr auto MTEXT = "MTEXT";
constexpr auto ELLIPSE = "ELLIPSE";
constexpr auto SPLINE = "SPLINE";
constexpr auto HATCH = "HATCH";
constexpr auto INSERT = "INSERT";
constexpr auto BLOCKS = "BLOCKS";
constexpr auto BLOCK = "BLOCK";
constexpr auto ENDBLK = "ENDBLK";
} // namespace word

/// Bit of the polyline flags that marks a closed polyline.
constexpr int CLOSED_FLAG = 1;

bool is_closed(double flags) {
    return (static_cast<unsigned>(flags) & static_cast<unsigned>(CLOSED_FLAG)) != 0U;
}
/// Arcs and circles are flattened into this many straight pieces per full turn.
constexpr int ARC_PIECES_PER_TURN = 72;
constexpr double FULL_TURN_DEGREES = 360.0;
constexpr int COORDINATE_DECIMALS = 6;
constexpr auto DEFAULT_LAYER = "0";
constexpr auto TEXT_FONT = "Inter";
constexpr double FULL_TURN_RADIANS = 2.0 * std::numbers::pi;
/// Spline points are weighted (x·w, y·w, w) while they are blended.
constexpr std::size_t HOMOGENEOUS_AXES = 3;
/// Bulges smaller than this are straight segments.
constexpr double BULGE_EPSILON = 1e-9;
/// Spline spans are sampled this many times each.
constexpr std::size_t SPLINE_SAMPLES_PER_SPAN = 12;
/// Degree of a spline that does not say.
constexpr double SPLINE_DEGREE = 3.0;
/// Hatch boundary paths with this flag bit are polylines; edge types of the others.
constexpr unsigned POLYLINE_PATH_FLAG = 2U;
constexpr int LINE_EDGE = 1;
constexpr int ARC_EDGE = 2;
/// Blocks inserted inside blocks deeper than this are skipped (a guard against loops).
constexpr int MAX_BLOCK_DEPTH = 16;
/// Fewest corners that make a polyline.
constexpr std::size_t MIN_POLYLINE_POINTS = 2;

class Writer {
public:
    void pair(int group, const QString& value) {
        text_ += QString::number(group) + QLatin1Char('\n') + value + QLatin1Char('\n');
    }

    void pair(int group, double value) {
        pair(group, QString::number(value, 'f', COORDINATE_DECIMALS));
    }

    void pair(int group, int value) {
        pair(group, QString::number(value));
    }

    void word(int group, const char* value) {
        pair(group, QString::fromLatin1(value));
    }

    [[nodiscard]] QByteArray bytes() const {
        return text_.toUtf8();
    }

private:
    QString text_;
};

void write_polyline(
    Writer& writer, const QString& layer, const domain::Polyline& line, double page_height) {
    writer.word(code::ENTITY, word::POLYLINE);
    writer.pair(code::LAYER, layer);
    writer.pair(code::FOLLOWS, 1);
    writer.pair(code::FLAGS, line.closure == domain::Closure::Closed ? CLOSED_FLAG : 0);
    for (const domain::Point point : line.points) {
        writer.word(code::ENTITY, word::VERTEX);
        writer.pair(code::LAYER, layer);
        writer.pair(code::X, point.x);
        writer.pair(code::Y, page_height - point.y);
    }
    writer.word(code::ENTITY, word::SEQEND);
}

void write_shape(
    Writer& writer,
    const QString& layer,
    const domain::Shape& shape,
    const domain::Transform& parent,
    double page_height) {
    if (shape.visibility == domain::Visibility::Hidden) {
        return;
    }
    const domain::Transform placement = shape.transform.then(parent);
    if (const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        for (const domain::Shape& child : group->children) {
            write_shape(writer, layer, child, placement, page_height);
        }
        return;
    }
    if (const auto* text = std::get_if<domain::TextGeometry>(&shape.geometry)) {
        const double height = text->font.size_pt * domain::MM_PER_POINT;
        const domain::Point base = placement.apply(text->origin + domain::Vector{0.0, height});
        writer.word(code::ENTITY, word::TEXT);
        writer.pair(code::LAYER, layer);
        writer.pair(code::X, base.x);
        writer.pair(code::Y, page_height - base.y);
        writer.pair(code::HEIGHT, height * placement.mean_scale());
        writer.pair(code::TEXT, QString::fromStdString(text->content).simplified());
        return;
    }
    const std::optional<domain::Path> outline = domain::primitive_outline(shape.geometry);
    if (!outline) {
        return;
    }
    for (const domain::Polyline& line : domain::flatten(domain::transformed(*outline, placement))) {
        write_polyline(writer, layer, line, page_height);
    }
}

/// The group codes of a DXF file as (code, value) pairs.
std::vector<std::pair<int, QString>> pairs_of(const QByteArray& bytes) {
    const QStringList lines = QString::fromUtf8(bytes).split(QLatin1Char('\n'));
    std::vector<std::pair<int, QString>> pairs;
    for (qsizetype index = 0; index + 1 < lines.size(); index += 2) {
        bool ok = false;
        const int group = lines.at(index).trimmed().toInt(&ok);
        if (!ok) {
            return {};
        }
        pairs.emplace_back(group, lines.at(index + 1).trimmed());
    }
    return pairs;
}

/// One entity's group codes, in file order, collected until the next entity starts.
struct Entity {
    QString type;
    std::vector<std::pair<int, QString>> values;

    [[nodiscard]] double number(int group, double fallback = 0.0) const {
        for (const auto& [key, value] : values) {
            if (key == group) {
                return value.toDouble();
            }
        }
        return fallback;
    }

    [[nodiscard]] QString text(int group) const {
        for (const auto& [key, value] : values) {
            if (key == group) {
                return value;
            }
        }
        return {};
    }

    [[nodiscard]] bool is(const char* name) const {
        return type == QLatin1StringView{name};
    }
};

/// DXF counts y upwards, the page downwards.
domain::Point flipped(domain::Point point) {
    return {point.x, -point.y};
}

std::vector<domain::Point> flipped(std::vector<domain::Point> points) {
    for (domain::Point& point : points) {
        point = flipped(point);
    }
    return points;
}

domain::Shape line_shape(std::vector<domain::Point> points, domain::Closure closure) {
    domain::SubPath subpath{points.front(), {}, closure};
    for (std::size_t index = 1; index < points.size(); ++index) {
        subpath.segments.emplace_back(domain::LineSegment{points[index]});
    }
    domain::Shape shape;
    shape.geometry = domain::PathGeometry{domain::Path{{subpath}}};
    return shape;
}

int pieces_for(double sweep_radians) {
    return std::max(
        1,
        static_cast<int>(
            std::ceil(std::abs(sweep_radians) / FULL_TURN_RADIANS * ARC_PIECES_PER_TURN)));
}

/// Points of an arc in DXF space (y up), counter-clockwise from start to end, both included.
std::vector<domain::Point>
arc_points(domain::Point center, double radius, double start_degrees, double end_degrees) {
    double sweep = end_degrees - start_degrees;
    if (sweep <= 0.0) {
        sweep += FULL_TURN_DEGREES;
    }
    const double start = domain::Angle::from_degrees(start_degrees).radians;
    const double span = domain::Angle::from_degrees(sweep).radians;
    const int pieces = pieces_for(span);
    std::vector<domain::Point> points;
    for (int piece = 0; piece <= pieces; ++piece) {
        const double angle = start + (span * piece / pieces);
        points.push_back(
            {center.x + (radius * std::cos(angle)), center.y + (radius * std::sin(angle))});
    }
    return points;
}

/// The points after `from` along a polyline segment with a bulge (the tangent of a quarter of
/// its included angle; positive turns counter-clockwise), `to` included.
std::vector<domain::Point> bulge_points(domain::Point from, domain::Point to, double bulge) {
    const double chord = domain::distance(from, to);
    if (std::abs(bulge) <= BULGE_EPSILON || chord <= domain::LENGTH_EPSILON) {
        return {to};
    }
    const double included = 4.0 * std::atan(bulge);
    const double radius = chord / (2.0 * std::sin(included / 2.0));
    const domain::Point middle = domain::lerp(from, to, domain::HALFWAY);
    const domain::Vector along = (to - from) * (1.0 / chord);
    const domain::Vector left{-along.dy, along.dx};
    const double rise = radius * std::cos(included / 2.0);
    const domain::Point center = middle + (left * rise);
    const double start = std::atan2(from.y - center.y, from.x - center.x);
    const int pieces = pieces_for(included);
    std::vector<domain::Point> points;
    for (int piece = 1; piece < pieces; ++piece) {
        const double angle = start + (included * piece / pieces);
        points.push_back(
            {center.x + (std::abs(radius) * std::cos(angle)),
             center.y + (std::abs(radius) * std::sin(angle))});
    }
    points.push_back(to);
    return points;
}

/// A vertex of a polyline and the bulge of the segment that leaves it.
struct BulgedVertex {
    domain::Point point;
    double bulge = 0.0;
};

std::vector<domain::Point> polyline_points(const std::vector<BulgedVertex>& vertices, bool closed) {
    std::vector<domain::Point> points;
    if (vertices.empty()) {
        return points;
    }
    points.push_back(vertices.front().point);
    const std::size_t count = vertices.size();
    const std::size_t segments = closed ? count : count - 1;
    for (std::size_t index = 0; index < segments; ++index) {
        const BulgedVertex& from = vertices[index];
        const domain::Point to = vertices[(index + 1) % count].point;
        for (const domain::Point point : bulge_points(from.point, to, from.bulge)) {
            points.push_back(point);
        }
    }
    if (closed && points.size() > 1) {
        points.pop_back();
    }
    return points;
}

/// The vertices of a lightweight polyline, with their bulges.
std::vector<BulgedVertex> lightweight_vertices(const Entity& entity) {
    std::vector<BulgedVertex> vertices;
    for (const auto& [key, value] : entity.values) {
        if (key == code::X) {
            vertices.push_back({{value.toDouble(), 0.0}, 0.0});
        } else if (key == code::Y && !vertices.empty()) {
            vertices.back().point.y = value.toDouble();
        } else if (key == code::BULGE && !vertices.empty()) {
            vertices.back().bulge = value.toDouble();
        }
    }
    return vertices;
}

/// Points along an ellipse (or an elliptical arc) in DXF space.
std::vector<domain::Point> ellipse_points(const Entity& entity) {
    const domain::Point center{entity.number(code::X), entity.number(code::Y)};
    const domain::Vector major{entity.number(code::X_END), entity.number(code::Y_END)};
    const double ratio = entity.number(code::RATIO, 1.0);
    const domain::Vector minor{-major.dy * ratio, major.dx * ratio};
    const double start = entity.number(code::START_PARAMETER, 0.0);
    double end = entity.number(code::END_PARAMETER, FULL_TURN_RADIANS);
    if (end <= start) {
        end += FULL_TURN_RADIANS;
    }
    const int pieces = pieces_for(end - start);
    std::vector<domain::Point> points;
    for (int piece = 0; piece <= pieces; ++piece) {
        const double t = start + ((end - start) * piece / pieces);
        points.push_back(center + (major * std::cos(t)) + (minor * std::sin(t)));
    }
    return points;
}

/// Points along a B-spline (rational when weights are given), by de Boor's algorithm; the fit
/// points when the file gives no control points.
std::vector<domain::Point> spline_points(const Entity& entity) {
    std::vector<domain::Point> controls;
    std::vector<domain::Point> fits;
    std::vector<double> knots;
    std::vector<double> weights;
    for (const auto& [key, value] : entity.values) {
        if (key == code::X) {
            controls.push_back({value.toDouble(), 0.0});
        } else if (key == code::Y && !controls.empty()) {
            controls.back().y = value.toDouble();
        } else if (key == code::X_END) {
            fits.push_back({value.toDouble(), 0.0});
        } else if (key == code::Y_END && !fits.empty()) {
            fits.back().y = value.toDouble();
        } else if (key == code::KNOT) {
            knots.push_back(value.toDouble());
        } else if (key == code::WEIGHT) {
            weights.push_back(value.toDouble());
        }
    }
    const auto degree = static_cast<std::size_t>(entity.number(code::DEGREE, SPLINE_DEGREE));
    if (controls.size() <= degree || knots.size() != controls.size() + degree + 1) {
        return fits;
    }
    if (weights.size() != controls.size()) {
        weights.assign(controls.size(), 1.0);
    }
    const double first = knots[degree];
    const double last = knots[controls.size()];
    const auto samples = controls.size() * SPLINE_SAMPLES_PER_SPAN;
    std::vector<domain::Point> points;
    for (std::size_t sample = 0; sample <= samples; ++sample) {
        const double u =
            first + ((last - first) * static_cast<double>(sample) / static_cast<double>(samples));
        std::size_t span = degree;
        while (span + 1 < controls.size() && u >= knots[span + 1]) {
            ++span;
        }
        // de Boor on homogeneous coordinates.
        std::vector<std::array<double, HOMOGENEOUS_AXES>> d;
        for (std::size_t j = 0; j <= degree; ++j) {
            const std::size_t index = span - degree + j;
            const double weight = weights[index];
            d.push_back({controls[index].x * weight, controls[index].y * weight, weight});
        }
        for (std::size_t r = 1; r <= degree; ++r) {
            for (std::size_t j = degree; j >= r; --j) {
                const std::size_t index = span - degree + j;
                const double denominator = knots[index + degree + 1 - r] - knots[index];
                const double alpha =
                    denominator <= domain::LENGTH_EPSILON ? 0.0 : (u - knots[index]) / denominator;
                for (std::size_t axis = 0; axis < HOMOGENEOUS_AXES; ++axis) {
                    d[j][axis] = ((1.0 - alpha) * d[j - 1][axis]) + (alpha * d[j][axis]);
                }
            }
        }
        const auto& point = d[degree];
        if (std::abs(point[2]) > domain::LENGTH_EPSILON) {
            points.push_back({point[0] / point[2], point[1] / point[2]});
        }
    }
    return points;
}

/// The boundary loops of a hatch, in DXF space: polyline paths and line and arc edges.
std::vector<std::vector<domain::Point>> hatch_loops(const Entity& entity) {
    std::vector<std::vector<domain::Point>> loops;
    const auto& values = entity.values;
    std::size_t index = 0;
    const auto next_number = [&](int group) -> std::optional<double> {
        while (index < values.size()) {
            const auto& [key, value] = values[index++];
            if (key == group) {
                return value.toDouble();
            }
            if (key == code::PATH_FLAGS || key == code::SOURCE_COUNT) {
                --index;
                return std::nullopt;
            }
        }
        return std::nullopt;
    };
    while (index < values.size()) {
        if (values[index].first != code::PATH_FLAGS) {
            ++index;
            continue;
        }
        const auto flags = static_cast<unsigned>(values[index++].second.toInt());
        std::vector<domain::Point> loop;
        if ((flags & POLYLINE_PATH_FLAG) != 0U) {
            const bool bulged = next_number(code::HAS_BULGE).value_or(0.0) != 0.0;
            const bool closed = next_number(code::IS_CLOSED).value_or(1.0) != 0.0;
            const auto count = static_cast<std::size_t>(next_number(code::COUNT).value_or(0.0));
            std::vector<BulgedVertex> vertices;
            for (std::size_t vertex = 0; vertex < count; ++vertex) {
                const auto x = next_number(code::X);
                const auto y = next_number(code::Y);
                if (!x || !y) {
                    break;
                }
                vertices.push_back(
                    {{*x, *y}, bulged ? next_number(code::BULGE).value_or(0.0) : 0.0});
            }
            loop = polyline_points(vertices, closed);
        } else {
            const auto count = static_cast<std::size_t>(next_number(code::COUNT).value_or(0.0));
            for (std::size_t edge = 0; edge < count; ++edge) {
                const auto kind = static_cast<int>(next_number(code::EDGE_TYPE).value_or(0.0));
                if (kind == LINE_EDGE) {
                    const auto x = next_number(code::X);
                    const auto y = next_number(code::Y);
                    const auto x_end = next_number(code::X_END);
                    const auto y_end = next_number(code::Y_END);
                    if (x && y && x_end && y_end) {
                        if (loop.empty()) {
                            loop.push_back({*x, *y});
                        }
                        loop.push_back({*x_end, *y_end});
                    }
                } else if (kind == ARC_EDGE) {
                    const auto x = next_number(code::X);
                    const auto y = next_number(code::Y);
                    const auto radius = next_number(code::RADIUS);
                    const auto from = next_number(code::START_ANGLE);
                    const auto to = next_number(code::END_ANGLE);
                    const bool counter_clockwise =
                        next_number(code::IS_CLOSED).value_or(1.0) != 0.0;
                    if (x && y && radius && from && to) {
                        // Clockwise edges store their angles mirrored: the same arc, run
                        // backwards.
                        std::vector<domain::Point> arc =
                            counter_clockwise ? arc_points({*x, *y}, *radius, *from, *to)
                                              : arc_points({*x, *y}, *radius, -*to, -*from);
                        if (!counter_clockwise) {
                            std::ranges::reverse(arc);
                        }
                        loop.insert(loop.end(), arc.begin(), arc.end());
                    }
                } else {
                    // Elliptic and spline edges are not read: the loop stays as far as it got.
                    break;
                }
            }
        }
        if (loop.size() >= MIN_POLYLINE_POINTS) {
            loops.push_back(std::move(loop));
        }
    }
    return loops;
}

std::optional<domain::Shape> hatch_shape(const Entity& entity) {
    domain::Path path;
    for (const std::vector<domain::Point>& loop : hatch_loops(entity)) {
        const std::vector<domain::Point> page = flipped(loop);
        domain::SubPath subpath{page.front(), {}, domain::Closure::Closed};
        for (std::size_t index = 1; index < page.size(); ++index) {
            subpath.segments.emplace_back(domain::LineSegment{page[index]});
        }
        path.subpaths.push_back(std::move(subpath));
    }
    if (path.empty()) {
        return std::nullopt;
    }
    domain::Shape shape;
    shape.geometry = domain::PathGeometry{std::move(path)};
    shape.style.fill = domain::brand::BLACK;
    shape.style.stroke.reset();
    return shape;
}

/// A named block: its base point and entities, placed by INSERT entities.
struct Block {
    domain::Point base;
    std::vector<Entity> entities;
};

using Blocks = QHash<QString, Block>;

std::vector<domain::Shape>
shapes_of(const std::vector<Entity>& entities, const Blocks& blocks, int depth);

std::optional<domain::Shape> simple_shape(const Entity& entity) {
    if (entity.is(word::LINE)) {
        return line_shape(
            {flipped({entity.number(code::X), entity.number(code::Y)}),
             flipped({entity.number(code::X_END), entity.number(code::Y_END)})},
            domain::Closure::Open);
    }
    if (entity.is(word::LWPOLYLINE)) {
        const bool closed = is_closed(entity.number(code::FLAGS));
        std::vector<domain::Point> points =
            flipped(polyline_points(lightweight_vertices(entity), closed));
        if (points.size() < MIN_POLYLINE_POINTS) {
            return std::nullopt;
        }
        return line_shape(
            std::move(points), closed ? domain::Closure::Closed : domain::Closure::Open);
    }
    if (entity.is(word::CIRCLE)) {
        const domain::Point center = flipped({entity.number(code::X), entity.number(code::Y)});
        const double radius = entity.number(code::RADIUS);
        domain::Shape shape;
        shape.geometry = domain::EllipseGeometry{
            {center - domain::Vector{radius, radius}, center + domain::Vector{radius, radius}}};
        return shape;
    }
    if (entity.is(word::ARC)) {
        return line_shape(
            flipped(arc_points(
                {entity.number(code::X), entity.number(code::Y)},
                entity.number(code::RADIUS),
                entity.number(code::START_ANGLE),
                entity.number(code::END_ANGLE))),
            domain::Closure::Open);
    }
    if (entity.is(word::ELLIPSE) || entity.is(word::SPLINE)) {
        std::vector<domain::Point> points =
            flipped(entity.is(word::ELLIPSE) ? ellipse_points(entity) : spline_points(entity));
        if (points.size() < MIN_POLYLINE_POINTS) {
            return std::nullopt;
        }
        const bool closed = entity.is(word::SPLINE) && is_closed(entity.number(code::FLAGS));
        return line_shape(
            std::move(points), closed ? domain::Closure::Closed : domain::Closure::Open);
    }
    if (entity.is(word::HATCH)) {
        return hatch_shape(entity);
    }
    if (entity.is(word::TEXT) || entity.is(word::MTEXT)) {
        const double height = entity.number(code::HEIGHT, 1.0);
        QString content = entity.text(code::TEXT);
        content.replace(QStringLiteral("\\P"), QStringLiteral("\n"));
        domain::Shape shape;
        shape.geometry = domain::TextGeometry{
            {entity.number(code::X), -entity.number(code::Y) - height},
            content.toStdString(),
            {TEXT_FONT, height / domain::MM_PER_POINT, {}, {}},
            {},
            {},
            std::nullopt};
        shape.style.fill = domain::brand::BLACK;
        shape.style.stroke.reset();
        return shape;
    }
    return std::nullopt;
}

/// A block placed by an INSERT: moved, scaled and turned, as a group.
std::optional<domain::Shape> inserted(const Entity& entity, const Blocks& blocks, int depth) {
    const auto block = blocks.constFind(entity.text(code::NAME));
    if (block == blocks.constEnd() || depth >= MAX_BLOCK_DEPTH) {
        return std::nullopt;
    }
    std::vector<domain::Shape> children = shapes_of(block->entities, blocks, depth + 1);
    if (children.empty()) {
        return std::nullopt;
    }
    const domain::Point base = flipped(block->base);
    const domain::Point at = flipped({entity.number(code::X), entity.number(code::Y)});
    // The page runs y down, so a counter-clockwise DXF turn is a clockwise one here.
    const domain::Transform place =
        domain::Transform::translation(domain::Point{} - base)
            .then(
                domain::Transform::scaling(
                    {entity.number(code::SCALE_X, 1.0), entity.number(code::SCALE_Y, 1.0)}, {}))
            .then(
                domain::Transform::rotation(
                    domain::Angle::from_degrees(-entity.number(code::START_ANGLE)), {}))
            .then(domain::Transform::translation(at - domain::Point{}));
    domain::Shape group;
    group.geometry =
        domain::GroupGeometry{std::move(children), domain::ClipMode::None, std::nullopt};
    group.style.stroke.reset();
    return domain::transformed(std::move(group), place);
}

std::vector<domain::Shape>
shapes_of(const std::vector<Entity>& entities, const Blocks& blocks, int depth) {
    std::vector<domain::Shape> shapes;
    std::vector<domain::Point> vertices;
    bool polyline_closed = false;
    for (const Entity& entity : entities) {
        if (entity.is(word::POLYLINE)) {
            vertices.clear();
            polyline_closed = is_closed(entity.number(code::FLAGS));
        } else if (entity.is(word::VERTEX)) {
            vertices.push_back(flipped({entity.number(code::X), entity.number(code::Y)}));
        } else if (entity.is(word::SEQEND)) {
            if (vertices.size() >= MIN_POLYLINE_POINTS) {
                shapes.push_back(line_shape(
                    vertices, polyline_closed ? domain::Closure::Closed : domain::Closure::Open));
            }
            vertices.clear();
        } else if (entity.is(word::INSERT)) {
            if (auto group = inserted(entity, blocks, depth)) {
                shapes.push_back(std::move(*group));
            }
        } else if (auto shape = simple_shape(entity)) {
            shapes.push_back(std::move(*shape));
        }
    }
    return shapes;
}

/// The entities of the ENTITIES section and the blocks of the BLOCKS section.
struct Sections {
    std::vector<Entity> entities;
    Blocks blocks;
};

Sections sections_of(const std::vector<std::pair<int, QString>>& pairs) {
    Sections sections;
    QString section;
    bool expecting_name = false;
    std::optional<Entity> current;
    std::optional<std::pair<QString, Block>> block;
    const auto finish = [&] {
        if (!current) {
            return;
        }
        if (section == QLatin1StringView{word::BLOCKS}) {
            if (current->is(word::BLOCK)) {
                block.emplace(
                    current->text(code::NAME),
                    Block{{current->number(code::X), current->number(code::Y)}, {}});
            } else if (current->is(word::ENDBLK)) {
                if (block) {
                    sections.blocks.insert(block->first, std::move(block->second));
                }
                block.reset();
            } else if (block) {
                block->second.entities.push_back(std::move(*current));
            }
        } else if (section == QLatin1StringView{word::ENTITIES}) {
            sections.entities.push_back(std::move(*current));
        }
        current.reset();
    };
    for (const auto& [group, value] : pairs) {
        if (group == code::ENTITY) {
            finish();
            if (value == QLatin1StringView{word::SECTION}) {
                expecting_name = true;
            } else if (value == QLatin1StringView{word::ENDSEC}) {
                section.clear();
            } else if (!section.isEmpty()) {
                current = Entity{value, {}};
            }
            continue;
        }
        if (expecting_name && group == code::NAME) {
            section = value;
            expecting_name = false;
            continue;
        }
        if (current) {
            current->values.emplace_back(group, value);
        }
    }
    finish();
    return sections;
}

} // namespace

QByteArray encode_dxf(const domain::Document& document) {
    Writer writer;
    writer.word(code::ENTITY, word::SECTION);
    writer.word(code::NAME, word::ENTITIES);
    const double page_height = document.page().height();
    for (const domain::Layer& layer : document.layers()) {
        if (layer.visibility == domain::Visibility::Hidden) {
            continue;
        }
        const QString name = layer.name.empty() ? QString::fromLatin1(DEFAULT_LAYER)
                                                : QString::fromStdString(layer.name);
        for (const domain::Shape& shape : layer.shapes) {
            write_shape(writer, name, shape, {}, page_height);
        }
    }
    writer.word(code::ENTITY, word::ENDSEC);
    writer.word(code::ENTITY, word::END_OF_FILE);
    return writer.bytes();
}

std::expected<void, FileError> export_dxf(const domain::Document& document, const QString& path) {
    QSaveFile file{path};
    const QByteArray bytes = encode_dxf(document);
    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) {
        return std::unexpected(FileError::CannotWrite);
    }
    return {};
}

std::expected<std::vector<domain::Shape>, FileError> decode_dxf(const QByteArray& bytes) {
    const std::vector<std::pair<int, QString>> pairs = pairs_of(bytes);
    if (pairs.empty()) {
        return std::unexpected(FileError::Malformed);
    }
    const Sections sections = sections_of(pairs);
    std::vector<domain::Shape> shapes = shapes_of(sections.entities, sections.blocks, 0);
    std::optional<domain::Rect> area;
    for (const domain::Shape& shape : shapes) {
        if (const auto box = domain::bounds(shape)) {
            area = area ? area->united(*box) : *box;
        }
    }
    if (!area) {
        return std::unexpected(FileError::Malformed);
    }
    const domain::Transform to_origin = domain::Transform::translation(domain::Point{} - area->min);
    for (domain::Shape& shape : shapes) {
        shape = domain::transformed(std::move(shape), to_origin);
    }
    return shapes;
}

std::expected<std::vector<domain::Shape>, FileError> import_dxf_file(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(FileError::CannotRead);
    }
    return decode_dxf(file.readAll());
}

} // namespace borba::draw::infra
