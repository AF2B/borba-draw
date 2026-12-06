#include "borba/draw/infra/dxf.hpp"

#include <QFile>
#include <QSaveFile>
#include <QStringList>
#include <QTextStream>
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

/// One entity's group codes, collected until the next entity starts.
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

    /// Every (x, y) pair in order, for lightweight polylines.
    [[nodiscard]] std::vector<domain::Point> points() const {
        std::vector<domain::Point> found;
        std::optional<double> x;
        for (const auto& [key, value] : values) {
            if (key == code::X) {
                x = value.toDouble();
            } else if (key == code::Y && x) {
                found.push_back({*x, -value.toDouble()});
                x.reset();
            }
        }
        return found;
    }
};

domain::Shape line_shape(std::vector<domain::Point> points, domain::Closure closure) {
    domain::SubPath subpath{points.front(), {}, closure};
    for (std::size_t index = 1; index < points.size(); ++index) {
        subpath.segments.emplace_back(domain::LineSegment{points[index]});
    }
    domain::Shape shape;
    shape.geometry = domain::PathGeometry{domain::Path{{subpath}}};
    return shape;
}

std::vector<domain::Point>
arc_points(domain::Point center, double radius, double start_degrees, double end_degrees) {
    double sweep = end_degrees - start_degrees;
    if (sweep <= 0.0) {
        sweep += FULL_TURN_DEGREES;
    }
    const int pieces =
        std::max(1, static_cast<int>(std::ceil(sweep / FULL_TURN_DEGREES * ARC_PIECES_PER_TURN)));
    std::vector<domain::Point> points;
    for (int piece = 0; piece <= pieces; ++piece) {
        const double angle =
            domain::Angle::from_degrees(start_degrees + (sweep * piece / pieces)).radians;
        points.push_back(
            {center.x + (radius * std::cos(angle)), -(center.y + (radius * std::sin(angle)))});
    }
    return points;
}

std::optional<domain::Shape> shape_of(const Entity& entity, std::vector<domain::Point>& vertices) {
    const QString& type = entity.type;
    if (type == QLatin1StringView{word::LINE}) {
        return line_shape(
            {{entity.number(code::X), -entity.number(code::Y)},
             {entity.number(code::X_END), -entity.number(code::Y_END)}},
            domain::Closure::Open);
    }
    if (type == QLatin1StringView{word::LWPOLYLINE}) {
        std::vector<domain::Point> points = entity.points();
        if (points.size() < MIN_POLYLINE_POINTS) {
            return std::nullopt;
        }
        const bool closed = is_closed(entity.number(code::FLAGS));
        return line_shape(
            std::move(points), closed ? domain::Closure::Closed : domain::Closure::Open);
    }
    if (type == QLatin1StringView{word::CIRCLE}) {
        const domain::Point center{entity.number(code::X), entity.number(code::Y)};
        const double radius = entity.number(code::RADIUS);
        const domain::Point flipped{center.x, -center.y};
        domain::Shape shape;
        shape.geometry = domain::EllipseGeometry{
            {flipped - domain::Vector{radius, radius}, flipped + domain::Vector{radius, radius}}};
        return shape;
    }
    if (type == QLatin1StringView{word::ARC}) {
        return line_shape(
            arc_points(
                {entity.number(code::X), entity.number(code::Y)},
                entity.number(code::RADIUS),
                entity.number(code::START_ANGLE),
                entity.number(code::END_ANGLE)),
            domain::Closure::Open);
    }
    if (type == QLatin1StringView{word::TEXT} || type == QLatin1StringView{word::MTEXT}) {
        const double height = entity.number(code::HEIGHT, 1.0);
        domain::Shape shape;
        shape.geometry = domain::TextGeometry{
            {entity.number(code::X), -entity.number(code::Y) - height},
            entity.text(code::TEXT).toStdString(),
            {TEXT_FONT, height / domain::MM_PER_POINT, {}, {}},
            {},
            {},
            std::nullopt};
        shape.style.fill = domain::brand::BLACK;
        shape.style.stroke.reset();
        return shape;
    }
    if (type == QLatin1StringView{word::VERTEX}) {
        vertices.push_back({entity.number(code::X), -entity.number(code::Y)});
    }
    return std::nullopt;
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
    std::vector<domain::Shape> shapes;
    std::vector<domain::Point> vertices;
    std::optional<Entity> current;
    bool in_entities = false;
    bool polyline_closed = false;
    const auto finish = [&] {
        if (!current) {
            return;
        }
        if (current->type == QLatin1StringView{word::POLYLINE}) {
            vertices.clear();
            polyline_closed = is_closed(current->number(code::FLAGS));
        } else if (current->type == QLatin1StringView{word::SEQEND}) {
            if (vertices.size() >= MIN_POLYLINE_POINTS) {
                shapes.push_back(line_shape(
                    vertices, polyline_closed ? domain::Closure::Closed : domain::Closure::Open));
            }
            vertices.clear();
        } else if (auto shape = shape_of(*current, vertices)) {
            shapes.push_back(std::move(*shape));
        }
        current.reset();
    };
    for (const auto& [group, value] : pairs) {
        if (group == code::NAME && value == QLatin1StringView{word::ENTITIES}) {
            in_entities = true;
            continue;
        }
        if (!in_entities) {
            continue;
        }
        if (group == code::ENTITY) {
            finish();
            if (value == QLatin1StringView{word::ENDSEC}) {
                break;
            }
            current = Entity{value, {}};
            continue;
        }
        if (current) {
            current->values.emplace_back(group, value);
        }
    }
    finish();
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
