#include "borba/draw/infra/document_format.hpp"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <array>
#include <charconv>
#include <cmath>
#include <iterator>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "borba/draw/domain/overloaded.hpp"

namespace borba::draw::infra {

namespace {

namespace key {
constexpr QLatin1StringView FORMAT{"format"};
constexpr QLatin1StringView VERSION{"version"};
constexpr QLatin1StringView PAGE{"page"};
constexpr QLatin1StringView WIDTH{"width"};
constexpr QLatin1StringView HEIGHT{"height"};
constexpr QLatin1StringView ACTIVE_LAYER{"activeLayer"};
constexpr QLatin1StringView GUIDES{"guides"};
constexpr QLatin1StringView ORIENTATION{"orientation"};
constexpr QLatin1StringView POSITION{"position"};
constexpr QLatin1StringView LAYERS{"layers"};
constexpr QLatin1StringView ID{"id"};
constexpr QLatin1StringView NAME{"name"};
constexpr QLatin1StringView VISIBILITY{"visibility"};
constexpr QLatin1StringView LOCK{"lock"};
constexpr QLatin1StringView SHAPES{"shapes"};
constexpr QLatin1StringView KIND{"kind"};
constexpr QLatin1StringView TRANSFORM{"transform"};
constexpr QLatin1StringView STYLE{"style"};
constexpr QLatin1StringView FILL{"fill"};
constexpr QLatin1StringView STROKE{"stroke"};
constexpr QLatin1StringView COLOR{"color"};
constexpr QLatin1StringView JOIN{"join"};
constexpr QLatin1StringView CAP{"cap"};
constexpr QLatin1StringView OPACITY{"opacity"};
constexpr QLatin1StringView BOUNDS{"bounds"};
constexpr QLatin1StringView CORNER_RADIUS{"cornerRadius"};
constexpr QLatin1StringView SIDES{"sides"};
constexpr QLatin1StringView SUBPATHS{"subpaths"};
constexpr QLatin1StringView START{"start"};
constexpr QLatin1StringView SEGMENTS{"segments"};
constexpr QLatin1StringView CLOSED{"closed"};
constexpr QLatin1StringView ORIGIN{"origin"};
constexpr QLatin1StringView CONTENT{"content"};
constexpr QLatin1StringView FONT{"font"};
constexpr QLatin1StringView FAMILY{"family"};
constexpr QLatin1StringView SIZE{"size"};
constexpr QLatin1StringView WEIGHT{"weight"};
constexpr QLatin1StringView SLANT{"slant"};
constexpr QLatin1StringView EXTENT{"extent"};
constexpr QLatin1StringView CHILDREN{"children"};
constexpr QLatin1StringView GRADIENT{"gradient"};
constexpr QLatin1StringView END{"end"};
constexpr QLatin1StringView STOPS{"stops"};
constexpr QLatin1StringView OFFSET{"offset"};
constexpr QLatin1StringView DASH{"dash"};
constexpr QLatin1StringView START_MARKER{"startMarker"};
constexpr QLatin1StringView END_MARKER{"endMarker"};
constexpr QLatin1StringView LAYOUT{"layout"};
constexpr QLatin1StringView ALIGNMENT{"alignment"};
constexpr QLatin1StringView LETTER_SPACING{"letterSpacing"};
constexpr QLatin1StringView LINE_SPACING{"lineSpacing"};
constexpr QLatin1StringView ALONG{"along"};
constexpr QLatin1StringView CLIP{"clip"};
constexpr QLatin1StringView DATA{"data"};
constexpr QLatin1StringView FROM{"from"};
constexpr QLatin1StringView TO{"to"};
constexpr QLatin1StringView SHEETS{"sheets"};
constexpr QLatin1StringView ACTIVE_SHEET{"activeSheet"};
constexpr QLatin1StringView STYLES{"styles"};
constexpr QLatin1StringView SYMBOL{"symbol"};
constexpr QLatin1StringView SYMBOLS{"symbols"};
constexpr QLatin1StringView EDITING_SYMBOL{"editingSymbol"};
} // namespace key

constexpr QLatin1StringView FORMAT_NAME{"borbadraw"};
constexpr QLatin1StringView SHAPES_FORMAT_NAME{"borbadraw-shapes"};
constexpr QLatin1StringView LINE_CODE{"L"};
constexpr QLatin1StringView CUBIC_CODE{"C"};
constexpr qsizetype POINT_ARITY = 2;
constexpr qsizetype RECT_ARITY = 4;
constexpr qsizetype MATRIX_ARITY = 6;
/// Points after the code of a segment: the end of a line; two controls and the end of a cubic.
constexpr std::size_t LINE_POINTS = 1;
constexpr std::size_t CUBIC_POINTS = 3;
/// Characters a segment usually takes as text, to size the text up front.
constexpr std::size_t SEGMENT_TEXT_GUESS = 48;
/// Room for the shortest text of any double ("-2.2250738585072014e-308" and a margin).
constexpr std::size_t NUMBER_TEXT_CAPACITY = 32;

/// A closed set of values and their codes in the file, defined once per enum.
template <class Enum, std::size_t Count>
using CodeTable = std::array<std::pair<Enum, QLatin1StringView>, Count>;

constexpr CodeTable<domain::ShapeKind, 8> SHAPE_KIND_CODES{{
    {domain::ShapeKind::Rectangle, QLatin1StringView{"rectangle"}},
    {domain::ShapeKind::Ellipse, QLatin1StringView{"ellipse"}},
    {domain::ShapeKind::Polygon, QLatin1StringView{"polygon"}},
    {domain::ShapeKind::Path, QLatin1StringView{"path"}},
    {domain::ShapeKind::Text, QLatin1StringView{"text"}},
    {domain::ShapeKind::Group, QLatin1StringView{"group"}},
    {domain::ShapeKind::Image, QLatin1StringView{"image"}},
    {domain::ShapeKind::Dimension, QLatin1StringView{"dimension"}},
}};

constexpr CodeTable<domain::DashStyle, 4> DASH_CODES{{
    {domain::DashStyle::Solid, QLatin1StringView{"solid"}},
    {domain::DashStyle::Dash, QLatin1StringView{"dash"}},
    {domain::DashStyle::Dot, QLatin1StringView{"dot"}},
    {domain::DashStyle::DashDot, QLatin1StringView{"dashDot"}},
}};

constexpr CodeTable<domain::Marker, 3> MARKER_CODES{{
    {domain::Marker::None, QLatin1StringView{"none"}},
    {domain::Marker::Arrow, QLatin1StringView{"arrow"}},
    {domain::Marker::Circle, QLatin1StringView{"circle"}},
}};

constexpr CodeTable<domain::GradientKind, 2> GRADIENT_KIND_CODES{{
    {domain::GradientKind::Linear, QLatin1StringView{"linear"}},
    {domain::GradientKind::Radial, QLatin1StringView{"radial"}},
}};

constexpr CodeTable<domain::TextAlignment, 3> ALIGNMENT_CODES{{
    {domain::TextAlignment::Left, QLatin1StringView{"left"}},
    {domain::TextAlignment::Center, QLatin1StringView{"center"}},
    {domain::TextAlignment::Right, QLatin1StringView{"right"}},
}};

constexpr CodeTable<domain::ClipMode, 2> CLIP_CODES{{
    {domain::ClipMode::None, QLatin1StringView{"none"}},
    {domain::ClipMode::FirstChildClips, QLatin1StringView{"firstChildClips"}},
}};

constexpr CodeTable<domain::Visibility, 2> VISIBILITY_CODES{{
    {domain::Visibility::Visible, QLatin1StringView{"visible"}},
    {domain::Visibility::Hidden, QLatin1StringView{"hidden"}},
}};

constexpr CodeTable<domain::Lock, 2> LOCK_CODES{{
    {domain::Lock::Unlocked, QLatin1StringView{"unlocked"}},
    {domain::Lock::Locked, QLatin1StringView{"locked"}},
}};

constexpr CodeTable<domain::LineJoin, 3> JOIN_CODES{{
    {domain::LineJoin::Miter, QLatin1StringView{"miter"}},
    {domain::LineJoin::Round, QLatin1StringView{"round"}},
    {domain::LineJoin::Bevel, QLatin1StringView{"bevel"}},
}};

constexpr CodeTable<domain::LineCap, 3> CAP_CODES{{
    {domain::LineCap::Butt, QLatin1StringView{"butt"}},
    {domain::LineCap::Round, QLatin1StringView{"round"}},
    {domain::LineCap::Square, QLatin1StringView{"square"}},
}};

constexpr CodeTable<domain::Orientation, 2> ORIENTATION_CODES{{
    {domain::Orientation::Horizontal, QLatin1StringView{"horizontal"}},
    {domain::Orientation::Vertical, QLatin1StringView{"vertical"}},
}};

constexpr CodeTable<domain::FontWeight, 2> WEIGHT_CODES{{
    {domain::FontWeight::Regular, QLatin1StringView{"regular"}},
    {domain::FontWeight::Bold, QLatin1StringView{"bold"}},
}};

constexpr CodeTable<domain::FontSlant, 2> SLANT_CODES{{
    {domain::FontSlant::Upright, QLatin1StringView{"upright"}},
    {domain::FontSlant::Italic, QLatin1StringView{"italic"}},
}};

constexpr CodeTable<domain::Closure, 2> CLOSURE_CODES{{
    {domain::Closure::Open, QLatin1StringView{"open"}},
    {domain::Closure::Closed, QLatin1StringView{"closed"}},
}};

template <class Enum, std::size_t Count>
QString to_code(const CodeTable<Enum, Count>& table, Enum value) {
    for (const auto& [candidate, code] : table) {
        if (candidate == value) {
            return QString{code};
        }
    }
    return {};
}

template <class Enum, std::size_t Count>
std::optional<Enum> from_code(const CodeTable<Enum, Count>& table, const QString& code) {
    for (const auto& [candidate, candidate_code] : table) {
        if (code == candidate_code) {
            return candidate;
        }
    }
    return std::nullopt;
}

// ---------------------------------------------------------------- writing

QJsonArray write_point(domain::Point point) {
    return QJsonArray{point.x, point.y};
}

QJsonArray write_rect(const domain::Rect& rect) {
    return QJsonArray{rect.min.x, rect.min.y, rect.max.x, rect.max.y};
}

QJsonArray write_transform(const domain::Transform& transform) {
    QJsonArray array;
    for (const double coefficient : transform.matrix()) {
        array.append(coefficient);
    }
    return array;
}

QJsonValue write_color(const std::optional<domain::Color>& color) {
    return color ? QJsonValue{QString::fromStdString(color->to_hex())} : QJsonValue{};
}

QJsonValue write_paint(const std::optional<domain::Paint>& fill) {
    if (!fill) {
        return QJsonValue{};
    }
    return std::visit(
        domain::Overloaded{
            [](const domain::Color& color) { return write_color(color); },
            [](const domain::Gradient& gradient) {
                QJsonArray stops;
                for (const domain::GradientStop& stop : gradient.stops) {
                    stops.append(
                        QJsonObject{
                            {key::OFFSET, stop.offset}, {key::COLOR, write_color(stop.color)}});
                }
                return QJsonValue{QJsonObject{
                    {key::GRADIENT,
                     QJsonObject{
                         {key::KIND, to_code(GRADIENT_KIND_CODES, gradient.kind)},
                         {key::START, write_point(gradient.start)},
                         {key::END, write_point(gradient.end)},
                         {key::STOPS, stops}}}}};
            }},
        *fill);
}

QJsonObject write_style(const domain::Style& style) {
    QJsonObject object;
    object[key::FILL] = write_paint(style.fill);
    if (style.stroke) {
        object[key::STROKE] = QJsonObject{
            {key::COLOR, write_color(style.stroke->color)},
            {key::WIDTH, style.stroke->width},
            {key::JOIN, to_code(JOIN_CODES, style.stroke->join)},
            {key::CAP, to_code(CAP_CODES, style.stroke->cap)},
            {key::DASH, to_code(DASH_CODES, style.stroke->dash)},
            {key::START_MARKER, to_code(MARKER_CODES, style.stroke->start_marker)},
            {key::END_MARKER, to_code(MARKER_CODES, style.stroke->end_marker)}};
    } else {
        object[key::STROKE] = QJsonValue{};
    }
    object[key::OPACITY] = style.opacity.value();
    return object;
}

/// The segments of a subpath as one text of codes and numbers, "L x y C x y x y x y …": one
/// JSON value per outline instead of an array per segment, which made large traced drawings
/// slow to save and open and their files huge. Numbers take the shortest form that reads back
/// exactly the same.
QString write_segments(std::span<const domain::Segment> segments) {
    std::string text;
    text.reserve(segments.size() * SEGMENT_TEXT_GUESS);
    std::array<char, NUMBER_TEXT_CAPACITY> digits{};
    const auto number = [&](double value) {
        // The capacity holds the longest shortest form of a double, so this cannot fail.
        const auto written =
            std::to_chars(std::to_address(digits.begin()), std::to_address(digits.end()), value);
        text.push_back(' ');
        text.append(std::to_address(digits.begin()), written.ptr);
    };
    for (const domain::Segment& segment : segments) {
        if (!text.empty()) {
            text.push_back(' ');
        }
        std::visit(
            domain::Overloaded{
                [&](const domain::LineSegment& line) {
                    text.append(LINE_CODE.data(), LINE_CODE.size());
                    number(line.to.x);
                    number(line.to.y);
                },
                [&](const domain::CubicSegment& cubic) {
                    text.append(CUBIC_CODE.data(), CUBIC_CODE.size());
                    for (const domain::Point point : {cubic.control1, cubic.control2, cubic.to}) {
                        number(point.x);
                        number(point.y);
                    }
                }},
            segment);
    }
    return QString::fromLatin1(text.data(), static_cast<qsizetype>(text.size()));
}

QJsonArray write_path(const domain::Path& path) {
    QJsonArray subpaths;
    for (const domain::SubPath& subpath : path.subpaths) {
        subpaths.append(
            QJsonObject{
                {key::START, write_point(subpath.start)},
                {key::SEGMENTS, write_segments(subpath.segments)},
                {key::CLOSED, to_code(CLOSURE_CODES, subpath.closure)}});
    }
    return subpaths;
}

QJsonObject write_shape(const domain::Shape& shape);

void write_geometry(QJsonObject& object, const domain::Geometry& geometry) {
    std::visit(
        domain::Overloaded{
            [&](const domain::RectangleGeometry& rectangle) {
                object[key::BOUNDS] = write_rect(rectangle.bounds);
                object[key::CORNER_RADIUS] = rectangle.corner_radius;
            },
            [&](const domain::EllipseGeometry& ellipse) {
                object[key::BOUNDS] = write_rect(ellipse.bounds);
            },
            [&](const domain::PolygonGeometry& polygon) {
                object[key::BOUNDS] = write_rect(polygon.bounds);
                object[key::SIDES] = polygon.sides.count();
            },
            [&](const domain::PathGeometry& free) {
                object[key::SUBPATHS] = write_path(free.path);
            },
            [&](const domain::TextGeometry& text) {
                object[key::ORIGIN] = write_point(text.origin);
                object[key::CONTENT] = QString::fromStdString(text.content);
                object[key::FONT] = QJsonObject{
                    {key::FAMILY, QString::fromStdString(text.font.family)},
                    {key::SIZE, text.font.size_pt},
                    {key::WEIGHT, to_code(WEIGHT_CODES, text.font.weight)},
                    {key::SLANT, to_code(SLANT_CODES, text.font.slant)}};
                object[key::EXTENT] = QJsonArray{text.extent.width, text.extent.height};
                object[key::LAYOUT] = QJsonObject{
                    {key::ALIGNMENT, to_code(ALIGNMENT_CODES, text.layout.alignment)},
                    {key::LETTER_SPACING, text.layout.letter_spacing},
                    {key::LINE_SPACING, text.layout.line_spacing}};
                if (text.along) {
                    object[key::ALONG] = write_path(*text.along);
                }
            },
            [&](const domain::GroupGeometry& group) {
                QJsonArray children;
                for (const domain::Shape& child : group.children) {
                    children.append(write_shape(child));
                }
                object[key::CHILDREN] = children;
                object[key::CLIP] = to_code(CLIP_CODES, group.clip);
                if (group.symbol) {
                    object[key::SYMBOL] = static_cast<qint64>(group.symbol->value);
                }
            },
            [&](const domain::ImageGeometry& image) {
                object[key::BOUNDS] = write_rect(image.bounds);
                if (image.data) {
                    QByteArray bytes;
                    bytes.reserve(static_cast<qsizetype>(image.data->encoded.size()));
                    for (const std::uint8_t byte : image.data->encoded) {
                        bytes.append(static_cast<char>(byte));
                    }
                    object[key::WIDTH] = image.data->width;
                    object[key::HEIGHT] = image.data->height;
                    object[key::DATA] = QString::fromLatin1(bytes.toBase64());
                }
            },
            [&](const domain::DimensionGeometry& dimension) {
                object[key::FROM] = write_point(dimension.from);
                object[key::TO] = write_point(dimension.to);
                object[key::OFFSET] = dimension.offset;
            }},
        geometry);
}

QJsonObject write_shape(const domain::Shape& shape) {
    QJsonObject object{
        {key::ID, static_cast<qint64>(shape.id.value)},
        {key::NAME, QString::fromStdString(shape.name)},
        {key::KIND, to_code(SHAPE_KIND_CODES, domain::kind_of(shape.geometry))},
        {key::TRANSFORM, write_transform(shape.transform)},
        {key::STYLE, write_style(shape.style)},
        {key::VISIBILITY, to_code(VISIBILITY_CODES, shape.visibility)},
        {key::LOCK, to_code(LOCK_CODES, shape.lock)}};
    write_geometry(object, shape.geometry);
    return object;
}

/// @param shapes a list of shapes: a `domain::Shapes` or a span of them
template <std::ranges::input_range Range> QJsonArray write_shapes(const Range& shapes) {
    QJsonArray array;
    for (const domain::Shape& shape : shapes) {
        array.append(write_shape(shape));
    }
    return array;
}

// ---------------------------------------------------------------- reading

/// Reads values out of JSON and remembers the first thing that was wrong, so that the
/// decoding code reads straight through and checks once at the end.
class Reader {
public:
    [[nodiscard]] bool failed() const {
        return failure_.has_value();
    }

    [[nodiscard]] FileError failure() const {
        return failure_.value_or(FileError::Malformed);
    }

    void fail(FileError error) {
        if (!failure_) {
            failure_ = error;
        }
    }

    double number(const QJsonValue& value) {
        if (!value.isDouble()) {
            fail(FileError::Malformed);
            return 0.0;
        }
        return value.toDouble();
    }

    std::uint64_t id(const QJsonValue& value) {
        if (!value.isDouble() || value.toInteger() < 0) {
            fail(FileError::Malformed);
            return 0;
        }
        return static_cast<std::uint64_t>(value.toInteger());
    }

    QString text(const QJsonValue& value) {
        if (!value.isString()) {
            fail(FileError::Malformed);
        }
        return value.toString();
    }

    QJsonObject object(const QJsonValue& value) {
        if (!value.isObject()) {
            fail(FileError::Malformed);
        }
        return value.toObject();
    }

    QJsonArray array(const QJsonValue& value, std::optional<qsizetype> arity = std::nullopt) {
        if (!value.isArray() || (arity && value.toArray().size() != *arity)) {
            fail(FileError::Malformed);
            return {};
        }
        return value.toArray();
    }

    /// A value added in a later format version: its default when the file predates it.
    double number_or(const QJsonValue& value, double fallback) {
        return value.isUndefined() ? fallback : number(value);
    }

    template <class Enum, std::size_t Count>
    Enum code_or(const CodeTable<Enum, Count>& table, const QJsonValue& value, Enum fallback) {
        return value.isUndefined() ? fallback : code(table, value);
    }

    template <class Enum, std::size_t Count>
    Enum code(const CodeTable<Enum, Count>& table, const QJsonValue& value) {
        const std::optional<Enum> decoded = from_code(table, text(value));
        if (!decoded) {
            fail(FileError::Malformed);
            return table.front().first;
        }
        return *decoded;
    }

    domain::Point point(const QJsonValue& value) {
        const QJsonArray coordinates = array(value, POINT_ARITY);
        if (failed()) {
            return {};
        }
        return {number(coordinates.at(0)), number(coordinates.at(1))};
    }

    /// Consecutive (x, y) pairs of an array, from `first` on.
    std::vector<domain::Point> points(const QJsonArray& numbers, qsizetype first) {
        std::vector<domain::Point> found;
        for (qsizetype index = first; index + 1 < numbers.size(); index += POINT_ARITY) {
            found.push_back({number(numbers.at(index)), number(numbers.at(index + 1))});
        }
        return found;
    }

    domain::Rect rect(const QJsonValue& value) {
        const std::vector<domain::Point> corners = points(array(value, RECT_ARITY), 0);
        if (failed() || corners.size() != 2) {
            return {};
        }
        return {corners.front(), corners.back()};
    }

    domain::Transform transform(const QJsonValue& value) {
        const QJsonArray coefficients = array(value, MATRIX_ARITY);
        domain::AffineMatrix matrix{};
        for (qsizetype index = 0; index < coefficients.size(); ++index) {
            matrix.at(static_cast<std::size_t>(index)) = number(coefficients.at(index));
        }
        return failed() ? domain::Transform{} : domain::Transform::from_matrix(matrix);
    }

    std::optional<domain::Color> color(const QJsonValue& value) {
        if (value.isNull()) {
            return std::nullopt;
        }
        const auto parsed = domain::Color::from_hex(text(value).toStdString());
        if (!parsed) {
            fail(FileError::Malformed);
            return std::nullopt;
        }
        return *parsed;
    }

private:
    std::optional<FileError> failure_;
};

std::optional<domain::Paint> read_paint(Reader& reader, const QJsonValue& value) {
    if (!value.isObject()) {
        const std::optional<domain::Color> color = reader.color(value);
        return color ? std::optional<domain::Paint>{*color} : std::nullopt;
    }
    const QJsonObject gradient_object = reader.object(value.toObject()[key::GRADIENT]);
    domain::Gradient gradient;
    gradient.kind = reader.code(GRADIENT_KIND_CODES, gradient_object[key::KIND]);
    gradient.start = reader.point(gradient_object[key::START]);
    gradient.end = reader.point(gradient_object[key::END]);
    gradient.stops.clear();
    for (const auto& stop_value : reader.array(gradient_object[key::STOPS])) {
        const QJsonObject stop = reader.object(stop_value);
        gradient.stops.push_back(
            {reader.number(stop[key::OFFSET]),
             reader.color(stop[key::COLOR]).value_or(domain::brand::BLACK)});
    }
    if (!domain::valid(gradient)) {
        reader.fail(FileError::Malformed);
    }
    return gradient;
}

domain::Style read_style(Reader& reader, const QJsonValue& value) {
    const QJsonObject object = reader.object(value);
    domain::Style style;
    style.fill = read_paint(reader, object[key::FILL]);
    const QJsonValue stroke_value = object[key::STROKE];
    if (stroke_value.isNull()) {
        style.stroke.reset();
    } else {
        const QJsonObject stroke = reader.object(stroke_value);
        style.stroke = domain::Stroke{
            reader.color(stroke[key::COLOR]).value_or(domain::brand::BLACK),
            reader.number(stroke[key::WIDTH]),
            reader.code(JOIN_CODES, stroke[key::JOIN]),
            reader.code(CAP_CODES, stroke[key::CAP]),
            reader.code_or(DASH_CODES, stroke[key::DASH], domain::DashStyle::Solid),
            reader.code_or(MARKER_CODES, stroke[key::START_MARKER], domain::Marker::None),
            reader.code_or(MARKER_CODES, stroke[key::END_MARKER], domain::Marker::None)};
    }
    const auto opacity = domain::Opacity::of(reader.number(object[key::OPACITY]));
    if (!opacity) {
        reader.fail(FileError::Malformed);
    }
    style.opacity = opacity.value_or(domain::Opacity::opaque());
    return style;
}

domain::Segment read_segment(Reader& reader, const QJsonValue& value) {
    const QJsonArray array = reader.array(value);
    if (reader.failed() || array.isEmpty()) {
        reader.fail(FileError::Malformed);
        return domain::LineSegment{};
    }
    const QString code = reader.text(array.at(0));
    const std::vector<domain::Point> points = reader.points(array, 1);
    const bool even = array.size() % POINT_ARITY == 1;
    if (code == LINE_CODE && even && points.size() == LINE_POINTS) {
        return domain::LineSegment{points.front()};
    }
    if (code == CUBIC_CODE && even && points.size() == CUBIC_POINTS) {
        return domain::CubicSegment{points.at(0), points.at(1), points.at(2)};
    }
    reader.fail(FileError::Malformed);
    return domain::LineSegment{};
}

/// Reads the text `write_segments` writes; nothing when it is not well formed.
std::optional<std::vector<domain::Segment>> read_segment_text(const QString& written) {
    const QByteArray bytes = written.toLatin1();
    const std::string_view text{bytes.constData(), static_cast<std::size_t>(bytes.size())};
    std::size_t position = 0;
    const auto skip_space = [&] {
        while (position < text.size() && text[position] == ' ') {
            ++position;
        }
    };
    const auto number = [&] -> std::optional<double> {
        skip_space();
        const std::string_view rest = text.substr(position);
        const char* begin = std::to_address(rest.begin());
        double value = 0.0;
        const auto [stop, error] = std::from_chars(begin, std::to_address(rest.end()), value);
        if (error != std::errc{} || !std::isfinite(value)) {
            return std::nullopt;
        }
        position += static_cast<std::size_t>(std::distance(begin, stop));
        return value;
    };
    const auto point = [&] -> std::optional<domain::Point> {
        const auto x = number();
        const auto y = x ? number() : std::nullopt;
        return y ? std::optional{domain::Point{*x, *y}} : std::nullopt;
    };
    std::vector<domain::Segment> segments;
    segments.reserve(text.size() / SEGMENT_TEXT_GUESS);
    for (skip_space(); position < text.size(); skip_space()) {
        const std::string_view code = text.substr(position, 1);
        ++position;
        if (code == std::string_view{LINE_CODE.data(), LINE_CODE.size()}) {
            const auto to = point();
            if (!to) {
                return std::nullopt;
            }
            segments.emplace_back(domain::LineSegment{*to});
        } else if (code == std::string_view{CUBIC_CODE.data(), CUBIC_CODE.size()}) {
            const auto control1 = point();
            const auto control2 = control1 ? point() : std::nullopt;
            const auto to = control2 ? point() : std::nullopt;
            if (!to) {
                return std::nullopt;
            }
            segments.emplace_back(domain::CubicSegment{*control1, *control2, *to});
        } else {
            return std::nullopt;
        }
    }
    return segments;
}

domain::Path read_path(Reader& reader, const QJsonValue& value) {
    domain::Path path;
    for (const auto& subpath_value : reader.array(value)) {
        const QJsonObject object = reader.object(subpath_value);
        domain::SubPath subpath{
            reader.point(object[key::START]), {}, reader.code(CLOSURE_CODES, object[key::CLOSED])};
        const QJsonValue segments = object[key::SEGMENTS];
        if (segments.isString()) {
            auto read = read_segment_text(segments.toString());
            if (!read) {
                reader.fail(FileError::Malformed);
            }
            subpath.segments = std::move(read).value_or(std::vector<domain::Segment>{});
        } else {
            // Version 2 and older: an array per segment.
            for (const auto& segment : reader.array(segments)) {
                subpath.segments.push_back(read_segment(reader, segment));
            }
        }
        path.subpaths.push_back(std::move(subpath));
    }
    return path;
}

domain::Shape read_shape(Reader& reader, const QJsonValue& value);

domain::TextLayout read_layout(Reader& reader, const QJsonValue& value) {
    if (value.isUndefined()) {
        return {};
    }
    const QJsonObject object = reader.object(value);
    return domain::TextLayout{
        reader.code(ALIGNMENT_CODES, object[key::ALIGNMENT]),
        reader.number_or(object[key::LETTER_SPACING], domain::NORMAL_LETTER_SPACING),
        reader.number_or(object[key::LINE_SPACING], domain::NORMAL_LINE_SPACING)};
}

domain::Geometry read_geometry(Reader& reader, const QJsonObject& object, domain::ShapeKind kind) {
    switch (kind) {
    case domain::ShapeKind::Rectangle:
        return domain::RectangleGeometry{
            reader.rect(object[key::BOUNDS]), reader.number(object[key::CORNER_RADIUS])};
    case domain::ShapeKind::Ellipse:
        return domain::EllipseGeometry{reader.rect(object[key::BOUNDS])};
    case domain::ShapeKind::Polygon: {
        const auto sides =
            domain::PolygonSides::of(static_cast<int>(reader.number(object[key::SIDES])));
        if (!sides) {
            reader.fail(FileError::Malformed);
        }
        return domain::PolygonGeometry{
            reader.rect(object[key::BOUNDS]), sides.value_or(domain::PolygonSides::standard())};
    }
    case domain::ShapeKind::Path:
        return domain::PathGeometry{read_path(reader, object[key::SUBPATHS])};
    case domain::ShapeKind::Text: {
        const QJsonObject font = reader.object(object[key::FONT]);
        const domain::Point extent = reader.point(object[key::EXTENT]);
        return domain::TextGeometry{
            reader.point(object[key::ORIGIN]),
            reader.text(object[key::CONTENT]).toStdString(),
            domain::Font{
                reader.text(font[key::FAMILY]).toStdString(),
                reader.number(font[key::SIZE]),
                reader.code(WEIGHT_CODES, font[key::WEIGHT]),
                reader.code(SLANT_CODES, font[key::SLANT])},
            domain::Size{extent.x, extent.y},
            read_layout(reader, object[key::LAYOUT]),
            object[key::ALONG].isUndefined()
                ? std::nullopt
                : std::optional{read_path(reader, object[key::ALONG])}};
    }
    case domain::ShapeKind::Group: {
        domain::GroupGeometry group;
        for (const auto& child : reader.array(object[key::CHILDREN])) {
            group.children.push_back(read_shape(reader, child));
        }
        group.clip = reader.code_or(CLIP_CODES, object[key::CLIP], domain::ClipMode::None);
        if (!object[key::SYMBOL].isUndefined()) {
            group.symbol = domain::SymbolId{reader.id(object[key::SYMBOL])};
        }
        return group;
    }
    case domain::ShapeKind::Image: {
        const QByteArray bytes = QByteArray::fromBase64(reader.text(object[key::DATA]).toLatin1());
        auto data = std::make_shared<domain::ImageData>();
        data->encoded.assign(bytes.begin(), bytes.end());
        data->width = static_cast<int>(reader.number(object[key::WIDTH]));
        data->height = static_cast<int>(reader.number(object[key::HEIGHT]));
        return domain::ImageGeometry{reader.rect(object[key::BOUNDS]), std::move(data)};
    }
    case domain::ShapeKind::Dimension:
        return domain::DimensionGeometry{
            reader.point(object[key::FROM]),
            reader.point(object[key::TO]),
            reader.number(object[key::OFFSET])};
    }
    return domain::GroupGeometry{};
}

domain::Shape read_shape(Reader& reader, const QJsonValue& value) {
    const QJsonObject object = reader.object(value);
    const domain::ShapeKind kind = reader.code(SHAPE_KIND_CODES, object[key::KIND]);
    return domain::Shape{
        domain::ShapeId{reader.id(object[key::ID])},
        reader.text(object[key::NAME]).toStdString(),
        read_geometry(reader, object, kind),
        reader.transform(object[key::TRANSFORM]),
        read_style(reader, object[key::STYLE]),
        reader.code(VISIBILITY_CODES, object[key::VISIBILITY]),
        reader.code(LOCK_CODES, object[key::LOCK])};
}

std::vector<domain::Shape> read_shapes(Reader& reader, const QJsonValue& value) {
    std::vector<domain::Shape> shapes;
    for (const auto& shape : reader.array(value)) {
        shapes.push_back(read_shape(reader, shape));
    }
    return shapes;
}

domain::Layer read_layer(Reader& reader, const QJsonValue& value) {
    const QJsonObject object = reader.object(value);
    return domain::Layer{
        domain::LayerId{reader.id(object[key::ID])},
        reader.text(object[key::NAME]).toStdString(),
        reader.code(VISIBILITY_CODES, object[key::VISIBILITY]),
        reader.code(LOCK_CODES, object[key::LOCK]),
        read_shapes(reader, object[key::SHAPES])};
}

std::expected<QJsonObject, FileError>
parse_envelope(const QByteArray& bytes, QLatin1StringView format) {
    QJsonParseError error{};
    const QJsonDocument json = QJsonDocument::fromJson(bytes, &error);
    if (error.error != QJsonParseError::NoError || !json.isObject()) {
        return std::unexpected(FileError::NotJson);
    }
    QJsonObject root = json.object();
    if (root[key::FORMAT].toString() != format) {
        return std::unexpected(FileError::NotBorbaDraw);
    }
    if (!root[key::VERSION].isDouble() || root[key::VERSION].toInt() > FORMAT_VERSION) {
        return std::unexpected(FileError::UnsupportedVersion);
    }
    return root;
}

QJsonArray write_layers(std::span<const domain::Layer> layers) {
    QJsonArray array;
    for (const domain::Layer& layer : layers) {
        array.append(
            QJsonObject{
                {key::ID, static_cast<qint64>(layer.id.value)},
                {key::NAME, QString::fromStdString(layer.name)},
                {key::VISIBILITY, to_code(VISIBILITY_CODES, layer.visibility)},
                {key::LOCK, to_code(LOCK_CODES, layer.lock)},
                {key::SHAPES, write_shapes(layer.shapes)}});
    }
    return array;
}

std::vector<domain::Layer> read_layers(Reader& reader, const QJsonValue& value) {
    std::vector<domain::Layer> layers;
    for (const auto& layer : reader.array(value)) {
        layers.push_back(read_layer(reader, layer));
    }
    return layers;
}

/// Version 1 files hold a single page: layers and the active layer at the top level.
std::vector<domain::Sheet> read_sheets(Reader& reader, const QJsonObject& root) {
    if (root[key::SHEETS].isUndefined()) {
        return {domain::Sheet{
            {},
            read_layers(reader, root[key::LAYERS]),
            domain::LayerId{reader.id(root[key::ACTIVE_LAYER])},
            std::nullopt}};
    }
    std::vector<domain::Sheet> sheets;
    for (const auto& value : reader.array(root[key::SHEETS])) {
        const QJsonObject sheet = reader.object(value);
        sheets.push_back(
            {reader.text(sheet[key::NAME]).toStdString(),
             read_layers(reader, sheet[key::LAYERS]),
             domain::LayerId{reader.id(sheet[key::ACTIVE_LAYER])},
             sheet[key::EDITING_SYMBOL].isUndefined()
                 ? std::nullopt
                 : std::optional{domain::SymbolId{reader.id(sheet[key::EDITING_SYMBOL])}}});
    }
    return sheets;
}

} // namespace

QByteArray encode(const domain::Document& document) {
    QJsonArray sheets;
    for (const domain::Sheet& sheet : document.sheets()) {
        QJsonObject object{
            {key::NAME, QString::fromStdString(sheet.name)},
            {key::ACTIVE_LAYER, static_cast<qint64>(sheet.active_layer.value)},
            {key::LAYERS, write_layers(sheet.layers)}};
        if (sheet.editing) {
            object[key::EDITING_SYMBOL] = static_cast<qint64>(sheet.editing->value);
        }
        sheets.append(object);
    }
    QJsonArray symbols;
    for (const domain::Symbol& symbol : document.symbols()) {
        symbols.append(
            QJsonObject{
                {key::ID, static_cast<qint64>(symbol.id.value)},
                {key::NAME, QString::fromStdString(symbol.name)},
                {key::SHAPES, write_shapes(symbol.shapes)}});
    }
    QJsonArray guides;
    for (const domain::Guide& guide : document.guides()) {
        guides.append(
            QJsonObject{
                {key::ORIENTATION, to_code(ORIENTATION_CODES, guide.orientation)},
                {key::POSITION, guide.position}});
    }
    QJsonArray styles;
    for (const domain::NamedStyle& style : document.styles()) {
        styles.append(
            QJsonObject{
                {key::NAME, QString::fromStdString(style.name)},
                {key::STYLE, write_style(style.style)}});
    }
    const QJsonObject root{
        {key::FORMAT, QString{FORMAT_NAME}},
        {key::VERSION, FORMAT_VERSION},
        {key::PAGE,
         QJsonObject{
             {key::WIDTH, document.page().width()}, {key::HEIGHT, document.page().height()}}},
        {key::ACTIVE_SHEET, static_cast<qint64>(document.active_sheet())},
        {key::SHEETS, sheets},
        {key::GUIDES, guides},
        {key::STYLES, styles},
        {key::SYMBOLS, symbols}};
    return QJsonDocument{root}.toJson(QJsonDocument::Compact);
}

std::expected<domain::Document, FileError> decode(const QByteArray& bytes) {
    const auto root = parse_envelope(bytes, FORMAT_NAME);
    if (!root) {
        return std::unexpected(root.error());
    }
    Reader reader;
    const QJsonObject page_object = reader.object((*root)[key::PAGE]);
    const double width = reader.number(page_object[key::WIDTH]);
    const double height = reader.number(page_object[key::HEIGHT]);
    std::vector<domain::Guide> guides;
    for (const auto& value : reader.array((*root)[key::GUIDES])) {
        const QJsonObject guide = reader.object(value);
        guides.push_back(
            {reader.code(ORIENTATION_CODES, guide[key::ORIENTATION]),
             reader.number(guide[key::POSITION])});
    }
    std::vector<domain::NamedStyle> styles;
    if (!(*root)[key::STYLES].isUndefined()) {
        for (const auto& value : reader.array((*root)[key::STYLES])) {
            const QJsonObject style = reader.object(value);
            styles.push_back(
                {reader.text(style[key::NAME]).toStdString(),
                 read_style(reader, style[key::STYLE])});
        }
    }
    std::vector<domain::Symbol> symbols;
    if (!(*root)[key::SYMBOLS].isUndefined()) {
        for (const auto& value : reader.array((*root)[key::SYMBOLS])) {
            const QJsonObject symbol = reader.object(value);
            symbols.push_back(
                {domain::SymbolId{reader.id(symbol[key::ID])},
                 reader.text(symbol[key::NAME]).toStdString(),
                 read_shapes(reader, symbol[key::SHAPES])});
        }
    }
    std::vector<domain::Sheet> sheets = read_sheets(reader, *root);
    const auto active_sheet =
        static_cast<std::size_t>(reader.number_or((*root)[key::ACTIVE_SHEET], 0.0));
    if (reader.failed()) {
        return std::unexpected(reader.failure());
    }
    const auto page = domain::PageSize::of(width, height);
    if (!page) {
        return std::unexpected(FileError::InvalidDocument);
    }
    auto document = domain::Document::restore(
        domain::Document::Contents{
            *page,
            std::move(sheets),
            active_sheet,
            std::move(guides),
            std::move(styles),
            std::move(symbols)});
    if (!document) {
        return std::unexpected(FileError::InvalidDocument);
    }
    return std::move(*document);
}

QByteArray encode_shapes(std::span<const domain::Shape> shapes) {
    const QJsonObject root{
        {key::FORMAT, QString{SHAPES_FORMAT_NAME}},
        {key::VERSION, FORMAT_VERSION},
        {key::SHAPES, write_shapes(shapes)}};
    return QJsonDocument{root}.toJson(QJsonDocument::Compact);
}

std::expected<std::vector<domain::Shape>, FileError> decode_shapes(const QByteArray& bytes) {
    const auto root = parse_envelope(bytes, SHAPES_FORMAT_NAME);
    if (!root) {
        return std::unexpected(root.error());
    }
    Reader reader;
    std::vector<domain::Shape> shapes = read_shapes(reader, (*root)[key::SHAPES]);
    if (reader.failed()) {
        return std::unexpected(reader.failure());
    }
    // Symbol ids only mean something in the drawing they came from; a pasted instance may land
    // in another one, where the same id is another symbol.
    const auto unlink = [](this const auto& self, domain::Shape& shape) -> void {
        if (auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
            group->symbol.reset();
            group->children.edit_each(self);
        }
    };
    std::ranges::for_each(shapes, unlink);
    return shapes;
}

std::expected<void, FileError>
save_document(const domain::Document& document, const QString& path) {
    QSaveFile file{path};
    if (!file.open(QIODevice::WriteOnly)) {
        return std::unexpected(FileError::CannotWrite);
    }
    const QByteArray bytes = encode(document);
    if (file.write(bytes) != bytes.size() || !file.commit()) {
        return std::unexpected(FileError::CannotWrite);
    }
    return {};
}

std::expected<domain::Document, FileError> load_document(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(FileError::CannotRead);
    }
    return decode(file.readAll());
}

} // namespace borba::draw::infra
