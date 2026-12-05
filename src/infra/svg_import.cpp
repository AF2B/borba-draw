#include "borba/draw/infra/svg_import.hpp"

#include <QColor>
#include <QFile>
#include <QHash>
#include <QRegularExpression>
#include <QXmlStreamReader>
#include <cmath>
#include <optional>

#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/infra/svg_path_data.hpp"

namespace borba::draw::infra {

namespace {

using domain::Point;
using domain::Shape;

namespace element {
constexpr QLatin1StringView SVG{"svg"};
constexpr QLatin1StringView GROUP{"g"};
constexpr QLatin1StringView LINK{"a"};
constexpr QLatin1StringView SWITCH{"switch"};
constexpr QLatin1StringView RECT{"rect"};
constexpr QLatin1StringView CIRCLE{"circle"};
constexpr QLatin1StringView ELLIPSE{"ellipse"};
constexpr QLatin1StringView LINE{"line"};
constexpr QLatin1StringView POLYLINE{"polyline"};
constexpr QLatin1StringView POLYGON{"polygon"};
constexpr QLatin1StringView PATH{"path"};
constexpr QLatin1StringView TEXT{"text"};
} // namespace element

namespace attribute {
constexpr QLatin1StringView X{"x"};
constexpr QLatin1StringView Y{"y"};
constexpr QLatin1StringView WIDTH{"width"};
constexpr QLatin1StringView HEIGHT{"height"};
constexpr QLatin1StringView RX{"rx"};
constexpr QLatin1StringView RY{"ry"};
constexpr QLatin1StringView CX{"cx"};
constexpr QLatin1StringView CY{"cy"};
constexpr QLatin1StringView R{"r"};
constexpr QLatin1StringView X1{"x1"};
constexpr QLatin1StringView Y1{"y1"};
constexpr QLatin1StringView X2{"x2"};
constexpr QLatin1StringView Y2{"y2"};
constexpr QLatin1StringView POINTS{"points"};
constexpr QLatin1StringView D{"d"};
constexpr QLatin1StringView ID{"id"};
constexpr QLatin1StringView VIEW_BOX{"viewBox"};
constexpr QLatin1StringView TRANSFORM{"transform"};
constexpr QLatin1StringView STYLE{"style"};
constexpr QLatin1StringView DISPLAY{"display"};
constexpr QLatin1StringView VISIBILITY{"visibility"};
constexpr QLatin1StringView FILL{"fill"};
constexpr QLatin1StringView STROKE{"stroke"};
constexpr QLatin1StringView STROKE_WIDTH{"stroke-width"};
constexpr QLatin1StringView STROKE_LINEJOIN{"stroke-linejoin"};
constexpr QLatin1StringView STROKE_LINECAP{"stroke-linecap"};
constexpr QLatin1StringView OPACITY{"opacity"};
constexpr QLatin1StringView FILL_OPACITY{"fill-opacity"};
constexpr QLatin1StringView STROKE_OPACITY{"stroke-opacity"};
constexpr QLatin1StringView FONT_FAMILY{"font-family"};
constexpr QLatin1StringView FONT_SIZE{"font-size"};
constexpr QLatin1StringView FONT_WEIGHT{"font-weight"};
constexpr QLatin1StringView FONT_STYLE{"font-style"};
} // namespace attribute

namespace keyword {
constexpr QLatin1StringView NONE{"none"};
constexpr QLatin1StringView HIDDEN{"hidden"};
constexpr QLatin1StringView INHERIT{"inherit"};
constexpr QLatin1StringView ROUND{"round"};
constexpr QLatin1StringView BEVEL{"bevel"};
constexpr QLatin1StringView SQUARE{"square"};
constexpr QLatin1StringView BOLD{"bold"};
constexpr QLatin1StringView BOLDER{"bolder"};
constexpr QLatin1StringView ITALIC{"italic"};
constexpr QLatin1StringView OBLIQUE{"oblique"};
constexpr QLatin1StringView RGB_FUNCTION{"rgb("};
constexpr QLatin1StringView MATRIX{"matrix"};
constexpr QLatin1StringView TRANSLATE{"translate"};
constexpr QLatin1StringView SCALE{"scale"};
constexpr QLatin1StringView ROTATE{"rotate"};
constexpr QLatin1StringView SKEW_X{"skewX"};
constexpr QLatin1StringView SKEW_Y{"skewY"};
} // namespace keyword

/// Lengths without a unit are CSS pixels: 96 per inch.
constexpr double MM_PER_INCH = 25.4;
constexpr double PX_PER_INCH = 96.0;
constexpr double MM_PER_PX = MM_PER_INCH / PX_PER_INCH;
constexpr double MM_PER_CM = 10.0;
constexpr double POINTS_PER_INCH = 72.0;
constexpr double PICAS_PER_INCH = 6.0;
/// SVG defaults: 1 user unit wide strokes and 16 px text.
constexpr double DEFAULT_STROKE_WIDTH = 1.0;
constexpr double DEFAULT_FONT_SIZE = 16.0;
/// CSS numeric weight from which a face counts as bold.
constexpr int BOLD_WEIGHT = 600;
/// Share of the font size above the baseline; SVG places text by its baseline.
constexpr double ASCENT_SHARE = 0.8;
constexpr std::size_t VIEW_BOX_VALUES = 4;
constexpr int ROTATE_WITH_PIVOT_VALUES = 3;
constexpr int RGB_CHANNELS = 3;
constexpr double PERCENT = 100.0;
/// Fewest points that make a polyline.
constexpr qsizetype MIN_POLYLINE_POINTS = 2;
constexpr auto DEFAULT_FONT_FAMILY = "Inter";

using Properties = QHash<QString, QString>;

/// Paint and text properties that children inherit from their parents.
struct Inherited {
    std::optional<domain::Color> fill = domain::brand::BLACK;
    std::optional<domain::Color> stroke;
    double stroke_width = DEFAULT_STROKE_WIDTH;
    domain::LineJoin join = domain::LineJoin::Miter;
    domain::LineCap cap = domain::LineCap::Butt;
    double fill_opacity = domain::Opacity::OPAQUE;
    double stroke_opacity = domain::Opacity::OPAQUE;
    QString font_family = QString::fromLatin1(DEFAULT_FONT_FAMILY);
    double font_size = DEFAULT_FONT_SIZE;
    domain::FontWeight weight = domain::FontWeight::Regular;
    domain::FontSlant slant = domain::FontSlant::Upright;
};

std::vector<double> numbers_in(const QString& text) {
    static const QRegularExpression separators{QStringLiteral("[\\s,]+")};
    std::vector<double> values;
    for (const QString& token : text.split(separators, Qt::SkipEmptyParts)) {
        bool ok = false;
        const double value = token.toDouble(&ok);
        if (ok) {
            values.push_back(value);
        }
    }
    return values;
}

std::optional<double> length_in_mm(const QString& text) {
    static const QRegularExpression pattern{QStringLiteral("^\\s*([-+0-9.eE]+)\\s*([a-z%]*)\\s*$")};
    const QRegularExpressionMatch match = pattern.match(text);
    if (!match.hasMatch()) {
        return std::nullopt;
    }
    bool ok = false;
    const double value = match.captured(1).toDouble(&ok);
    if (!ok) {
        return std::nullopt;
    }
    const QString unit = match.captured(2);
    if (unit.isEmpty() || unit == QLatin1StringView{"px"}) {
        return value * MM_PER_PX;
    }
    if (unit == QLatin1StringView{"mm"}) {
        return value;
    }
    if (unit == QLatin1StringView{"cm"}) {
        return value * MM_PER_CM;
    }
    if (unit == QLatin1StringView{"in"}) {
        return value * MM_PER_INCH;
    }
    if (unit == QLatin1StringView{"pt"}) {
        return value * MM_PER_INCH / POINTS_PER_INCH;
    }
    if (unit == QLatin1StringView{"pc"}) {
        return value * MM_PER_INCH / PICAS_PER_INCH;
    }
    return std::nullopt;
}

double number_or(const Properties& properties, QLatin1StringView name, double fallback) {
    const std::vector<double> values =
        numbers_in(properties.value(QString{name}).remove(QStringLiteral("px")));
    return values.empty() ? fallback : values.front();
}

std::optional<domain::Color> rgb_function(const QString& text) {
    const QString inside = text.mid(keyword::RGB_FUNCTION.size()).chopped(1);
    const QStringList parts = inside.split(QLatin1Char(','));
    if (parts.size() != RGB_CHANNELS) {
        return std::nullopt;
    }
    std::array<std::uint8_t, RGB_CHANNELS> channels{};
    for (qsizetype index = 0; index < RGB_CHANNELS; ++index) {
        QString part = parts.at(index).trimmed();
        const bool percent = part.endsWith(QLatin1Char('%'));
        if (percent) {
            part.chop(1);
        }
        const double value =
            part.toDouble() * (percent ? domain::Color::CHANNEL_MAX / PERCENT : 1.0);
        channels.at(static_cast<std::size_t>(index)) = static_cast<std::uint8_t>(
            std::clamp(std::round(value), 0.0, static_cast<double>(domain::Color::CHANNEL_MAX)));
    }
    return domain::Color::rgb(channels[0], channels[1], channels[2]);
}

/// A paint value: nothing for `none`, the colour, or black for paint servers we do not read.
std::optional<domain::Color> paint(const QString& value) {
    const QString trimmed = value.trimmed();
    if (trimmed == keyword::NONE) {
        return std::nullopt;
    }
    if (trimmed.startsWith(keyword::RGB_FUNCTION)) {
        return rgb_function(trimmed).value_or(domain::brand::BLACK);
    }
    const QColor color = QColor::fromString(trimmed);
    return color.isValid() ? from_qt(color) : domain::brand::BLACK;
}

Properties properties_of(const QXmlStreamAttributes& attributes) {
    Properties properties;
    for (const QXmlStreamAttribute& attribute : attributes) {
        properties.insert(attribute.name().toString(), attribute.value().toString());
    }
    const QString style = properties.value(QString{attribute::STYLE});
    for (const QString& declaration : style.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const qsizetype colon = declaration.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            properties.insert(
                declaration.left(colon).trimmed(), declaration.mid(colon + 1).trimmed());
        }
    }
    return properties;
}

bool displayed(const Properties& properties) {
    return properties.value(QString{attribute::DISPLAY}) != keyword::NONE &&
           properties.value(QString{attribute::VISIBILITY}) != keyword::HIDDEN;
}

domain::LineJoin join_of(const QString& value) {
    if (value == keyword::ROUND) {
        return domain::LineJoin::Round;
    }
    if (value == keyword::BEVEL) {
        return domain::LineJoin::Bevel;
    }
    return domain::LineJoin::Miter;
}

domain::LineCap cap_of(const QString& value) {
    if (value == keyword::ROUND) {
        return domain::LineCap::Round;
    }
    if (value == keyword::SQUARE) {
        return domain::LineCap::Square;
    }
    return domain::LineCap::Butt;
}

void inherit_paint(Inherited& state, const Properties& properties) {
    const auto present = [&](QLatin1StringView name) {
        const QString value = properties.value(QString{name});
        return !value.isEmpty() && value != keyword::INHERIT;
    };
    if (present(attribute::FILL)) {
        state.fill = paint(properties.value(QString{attribute::FILL}));
    }
    if (present(attribute::STROKE)) {
        state.stroke = paint(properties.value(QString{attribute::STROKE}));
    }
    state.stroke_width = number_or(properties, attribute::STROKE_WIDTH, state.stroke_width);
    state.fill_opacity = number_or(properties, attribute::FILL_OPACITY, state.fill_opacity);
    state.stroke_opacity = number_or(properties, attribute::STROKE_OPACITY, state.stroke_opacity);
    const QString join = properties.value(QString{attribute::STROKE_LINEJOIN});
    if (!join.isEmpty()) {
        state.join = join_of(join);
    }
    const QString cap = properties.value(QString{attribute::STROKE_LINECAP});
    if (!cap.isEmpty()) {
        state.cap = cap_of(cap);
    }
}

void inherit_font(Inherited& state, const Properties& properties) {
    const QString family = properties.value(QString{attribute::FONT_FAMILY});
    if (!family.isEmpty()) {
        state.font_family = family.split(QLatin1Char(','))
                                .front()
                                .trimmed()
                                .remove(QLatin1Char('\''))
                                .remove(QLatin1Char('"'));
    }
    state.font_size = number_or(properties, attribute::FONT_SIZE, state.font_size);
    const QString weight = properties.value(QString{attribute::FONT_WEIGHT});
    if (!weight.isEmpty()) {
        const bool bold =
            weight == keyword::BOLD || weight == keyword::BOLDER || weight.toInt() >= BOLD_WEIGHT;
        state.weight = bold ? domain::FontWeight::Bold : domain::FontWeight::Regular;
    }
    const QString slant = properties.value(QString{attribute::FONT_STYLE});
    if (!slant.isEmpty()) {
        const bool italic = slant == keyword::ITALIC || slant == keyword::OBLIQUE;
        state.slant = italic ? domain::FontSlant::Italic : domain::FontSlant::Upright;
    }
}

Inherited inherit(Inherited state, const Properties& properties) {
    inherit_paint(state, properties);
    inherit_font(state, properties);
    return state;
}

std::uint8_t alpha_of(double opacity) {
    const double clamped =
        std::clamp(opacity, domain::Opacity::TRANSPARENT, domain::Opacity::OPAQUE);
    return static_cast<std::uint8_t>(std::round(clamped * domain::Color::CHANNEL_MAX));
}

domain::Opacity element_opacity(const Properties& properties) {
    return domain::Opacity::of(number_or(properties, attribute::OPACITY, domain::Opacity::OPAQUE))
        .value_or(domain::Opacity::opaque());
}

domain::Style style_of(const Inherited& state, const Properties& properties) {
    domain::Style style;
    if (state.fill) {
        style.fill = state.fill->with_alpha(alpha_of(state.fill_opacity));
    }
    if (state.stroke) {
        style.stroke = domain::Stroke{
            state.stroke->with_alpha(alpha_of(state.stroke_opacity)),
            state.stroke_width,
            state.join,
            state.cap};
    } else {
        style.stroke.reset();
    }
    style.opacity = element_opacity(properties);
    return style;
}

domain::Transform single_transform(const QString& name, const std::vector<double>& values) {
    const auto value = [&](std::size_t index, double fallback) {
        return index < values.size() ? values[index] : fallback;
    };
    if (name == keyword::MATRIX && values.size() == domain::AFFINE_COEFFICIENTS) {
        domain::AffineMatrix matrix{};
        std::ranges::copy(values, matrix.begin());
        return domain::Transform::from_matrix(matrix);
    }
    if (name == keyword::TRANSLATE) {
        return domain::Transform::translation({value(0, 0.0), value(1, 0.0)});
    }
    if (name == keyword::SCALE) {
        const double x = value(0, 1.0);
        return domain::Transform::scaling({x, value(1, x)}, {});
    }
    if (name == keyword::ROTATE) {
        const Point pivot =
            values.size() == ROTATE_WITH_PIVOT_VALUES ? Point{values[1], values[2]} : Point{};
        return domain::Transform::rotation(domain::Angle::from_degrees(value(0, 0.0)), pivot);
    }
    if (name == keyword::SKEW_X) {
        const double shear = std::tan(domain::Angle::from_degrees(value(0, 0.0)).radians);
        return domain::Transform::from_matrix({1.0, 0.0, shear, 1.0, 0.0, 0.0});
    }
    if (name == keyword::SKEW_Y) {
        const double shear = std::tan(domain::Angle::from_degrees(value(0, 0.0)).radians);
        return domain::Transform::from_matrix({1.0, shear, 0.0, 1.0, 0.0, 0.0});
    }
    return {};
}

/// `transform` lists maps left to right; the rightmost applies to the element first.
domain::Transform transform_of(const Properties& properties) {
    static const QRegularExpression pattern{QStringLiteral("(\\w+)\\s*\\(([^)]*)\\)")};
    domain::Transform result;
    QRegularExpressionMatchIterator matches =
        pattern.globalMatch(properties.value(QString{attribute::TRANSFORM}));
    while (matches.hasNext()) {
        const QRegularExpressionMatch match = matches.next();
        result = single_transform(match.captured(1), numbers_in(match.captured(2))).then(result);
    }
    return result;
}

std::vector<Point> points_of(const QString& text) {
    const std::vector<double> values = numbers_in(text);
    std::vector<Point> points;
    for (std::size_t index = 0; index + 1 < values.size(); index += 2) {
        points.push_back({values[index], values[index + 1]});
    }
    return points;
}

domain::Path polyline(const std::vector<Point>& points, domain::Closure closure) {
    domain::SubPath subpath{points.front(), {}, closure};
    for (std::size_t index = 1; index < points.size(); ++index) {
        subpath.segments.emplace_back(domain::LineSegment{points[index]});
    }
    return domain::Path{{subpath}};
}

std::optional<domain::Geometry> geometry_of(
    QStringView name, const Properties& properties, const Inherited& state, QXmlStreamReader& xml) {
    const auto number = [&](QLatin1StringView key) {
        return number_or(properties, key, 0.0);
    };
    if (name == element::RECT) {
        const Point corner{number(attribute::X), number(attribute::Y)};
        const domain::Rect bounds{
            corner, corner + domain::Vector{number(attribute::WIDTH), number(attribute::HEIGHT)}};
        const double radius = number_or(properties, attribute::RX, number(attribute::RY));
        return domain::RectangleGeometry{bounds, radius};
    }
    if (name == element::CIRCLE || name == element::ELLIPSE) {
        const Point center{number(attribute::CX), number(attribute::CY)};
        const double radius_x =
            name == element::CIRCLE ? number(attribute::R) : number(attribute::RX);
        const double radius_y = name == element::CIRCLE ? radius_x : number(attribute::RY);
        return domain::EllipseGeometry{
            {center - domain::Vector{radius_x, radius_y},
             center + domain::Vector{radius_x, radius_y}}};
    }
    if (name == element::LINE) {
        return domain::PathGeometry{polyline(
            {{number(attribute::X1), number(attribute::Y1)},
             {number(attribute::X2), number(attribute::Y2)}},
            domain::Closure::Open)};
    }
    if (name == element::POLYLINE || name == element::POLYGON) {
        const std::vector<Point> points = points_of(properties.value(QString{attribute::POINTS}));
        if (std::cmp_less(points.size(), MIN_POLYLINE_POINTS)) {
            return std::nullopt;
        }
        const auto closure =
            name == element::POLYGON ? domain::Closure::Closed : domain::Closure::Open;
        return domain::PathGeometry{polyline(points, closure)};
    }
    if (name == element::PATH) {
        const auto path = parse_path_data(properties.value(QString{attribute::D}).toStdString());
        if (!path || path->empty()) {
            return std::nullopt;
        }
        return domain::PathGeometry{*path};
    }
    if (name == element::TEXT) {
        const QString content =
            xml.readElementText(QXmlStreamReader::IncludeChildElements).simplified();
        if (content.isEmpty()) {
            return std::nullopt;
        }
        const Point baseline{number(attribute::X), number(attribute::Y)};
        return domain::TextGeometry{
            {baseline.x, baseline.y - (state.font_size * ASCENT_SHARE)},
            content.toStdString(),
            domain::Font{
                state.font_family.toStdString(),
                state.font_size / domain::MM_PER_POINT,
                state.weight,
                state.slant},
            {},
            {},
            std::nullopt};
    }
    return std::nullopt;
}

bool is_container(QStringView name) {
    return name == element::GROUP || name == element::LINK || name == element::SWITCH ||
           name == element::SVG;
}

bool is_shape(QStringView name) {
    return name == element::RECT || name == element::CIRCLE || name == element::ELLIPSE ||
           name == element::LINE || name == element::POLYLINE || name == element::POLYGON ||
           name == element::PATH || name == element::TEXT;
}

std::vector<Shape> read_children(QXmlStreamReader& xml, const Inherited& inherited);

std::optional<Shape>
read_group(QXmlStreamReader& xml, const Properties& properties, const Inherited& state) {
    std::vector<Shape> children = read_children(xml, state);
    if (children.empty()) {
        return std::nullopt;
    }
    const domain::Transform transform = transform_of(properties);
    const domain::Opacity opacity = element_opacity(properties);
    if (children.size() == 1) {
        Shape only = domain::transformed(std::move(children.front()), transform);
        only.style.opacity =
            domain::Opacity::of(only.style.opacity.value() * opacity.value()).value_or(opacity);
        return only;
    }
    Shape group{
        {},
        properties.value(QString{attribute::ID}).toStdString(),
        domain::GroupGeometry{std::move(children)},
        transform,
        {},
        {},
        {}};
    group.style.opacity = opacity;
    return group;
}

std::optional<Shape> read_element(QXmlStreamReader& xml, const Inherited& inherited) {
    const QString name = xml.name().toString();
    const Properties properties = properties_of(xml.attributes());
    if (!displayed(properties) || (!is_container(name) && !is_shape(name))) {
        xml.skipCurrentElement();
        return std::nullopt;
    }
    const Inherited state = inherit(inherited, properties);
    if (is_container(name)) {
        return read_group(xml, properties, state);
    }
    std::optional<domain::Geometry> geometry = geometry_of(name, properties, state, xml);
    if (name != element::TEXT) {
        xml.skipCurrentElement();
    }
    if (!geometry) {
        return std::nullopt;
    }
    const domain::Style style = style_of(state, properties);
    return Shape{
        {},
        properties.value(QString{attribute::ID}).toStdString(),
        std::move(*geometry),
        transform_of(properties),
        style,
        {},
        {}};
}

std::vector<Shape> read_children(QXmlStreamReader& xml, const Inherited& inherited) {
    std::vector<Shape> shapes;
    while (xml.readNextStartElement()) {
        if (std::optional<Shape> shape = read_element(xml, inherited)) {
            shapes.push_back(std::move(*shape));
        }
    }
    return shapes;
}

/// Maps the user units of the root element to millimetres.
domain::Transform root_transform(const Properties& properties) {
    const std::vector<double> view_box = numbers_in(properties.value(QString{attribute::VIEW_BOX}));
    const std::optional<double> width = length_in_mm(properties.value(QString{attribute::WIDTH}));
    const std::optional<double> height = length_in_mm(properties.value(QString{attribute::HEIGHT}));
    const auto unit_scale = domain::Transform::scaling({MM_PER_PX, MM_PER_PX}, {});
    if (view_box.size() != VIEW_BOX_VALUES) {
        return unit_scale;
    }
    std::array<double, VIEW_BOX_VALUES> box{};
    std::ranges::copy(view_box, box.begin());
    const auto [min_x, min_y, box_width, box_height] = box;
    if (box_width <= 0.0 || box_height <= 0.0) {
        return unit_scale;
    }
    const double scale_x = width ? *width / box_width : MM_PER_PX;
    const double scale_y = height ? *height / box_height : scale_x;
    const double scale = std::min(scale_x, scale_y);
    return domain::Transform::translation({-min_x, -min_y})
        .then(domain::Transform::scaling({scale, scale}, {}));
}

} // namespace

std::expected<std::vector<domain::Shape>, FileError> import_svg(const QByteArray& bytes) {
    QXmlStreamReader xml{bytes};
    if (!xml.readNextStartElement() || xml.name() != element::SVG) {
        return std::unexpected(xml.hasError() ? FileError::InvalidSvg : FileError::NotSvg);
    }
    const Properties root = properties_of(xml.attributes());
    const domain::Transform to_mm = transform_of(root).then(root_transform(root));
    std::vector<Shape> shapes = read_children(xml, inherit(Inherited{}, root));
    if (xml.hasError()) {
        return std::unexpected(FileError::InvalidSvg);
    }
    for (Shape& shape : shapes) {
        shape = domain::transformed(std::move(shape), to_mm);
    }
    return shapes;
}

std::expected<std::vector<domain::Shape>, FileError> import_svg_file(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(FileError::CannotRead);
    }
    return import_svg(file.readAll());
}

} // namespace borba::draw::infra
