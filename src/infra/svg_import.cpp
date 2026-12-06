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
constexpr double HALF = 0.5;

using Properties = QHash<QString, QString>;

/// Paint and text properties that children inherit from their parents.
struct Inherited {
    std::optional<domain::Color> fill = domain::brand::BLACK;
    std::optional<domain::Color> stroke;
    QString fill_server;   ///< Id of the gradient filling, when the fill is `url(#id)`.
    QString stroke_server; ///< Id of the gradient stroking, when the stroke is `url(#id)`.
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

/// The id inside `url(#id)`, or nothing for any other value.
QString referenced_id(const QString& value) {
    static const QRegularExpression pattern{QStringLiteral("^\\s*url\\(\\s*['\"]?#([^'\")]+)")};
    const QRegularExpressionMatch match = pattern.match(value);
    return match.hasMatch() ? match.captured(1) : QString{};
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
        state.fill_server = referenced_id(properties.value(QString{attribute::FILL}));
    }
    if (present(attribute::STROKE)) {
        state.stroke = paint(properties.value(QString{attribute::STROKE}));
        state.stroke_server = referenced_id(properties.value(QString{attribute::STROKE}));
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

/// An element of the file, read whole before drawing so that references (`use`, gradients,
/// clip paths, CSS) can be followed in any order.
struct Node {
    QString name;
    Properties attributes;
    QString text; ///< Character data directly inside the element.
    std::vector<Node> children;
};

/// Elements nested deeper than this are skipped (a guard against hostile files).
constexpr int MAX_DEPTH = 64;
/// Lines of a text set with `tspan` elements that start anew.
constexpr QChar LINE_BREAK{u'\n'};

namespace element_more {
constexpr QLatin1StringView DEFS{"defs"};
constexpr QLatin1StringView USE{"use"};
constexpr QLatin1StringView SYMBOL{"symbol"};
constexpr QLatin1StringView STYLE{"style"};
constexpr QLatin1StringView CLIP_PATH{"clipPath"};
constexpr QLatin1StringView LINEAR_GRADIENT{"linearGradient"};
constexpr QLatin1StringView RADIAL_GRADIENT{"radialGradient"};
constexpr QLatin1StringView STOP{"stop"};
constexpr QLatin1StringView TSPAN{"tspan"};
} // namespace element_more

namespace attribute_more {
constexpr QLatin1StringView CLASS{"class"};
constexpr QLatin1StringView HREF{"href"};
constexpr QLatin1StringView CLIP_PATH{"clip-path"};
constexpr QLatin1StringView OFFSET{"offset"};
constexpr QLatin1StringView STOP_COLOR{"stop-color"};
constexpr QLatin1StringView STOP_OPACITY{"stop-opacity"};
constexpr QLatin1StringView GRADIENT_UNITS{"gradientUnits"};
constexpr QLatin1StringView GRADIENT_TRANSFORM{"gradientTransform"};
constexpr QLatin1StringView DY{"dy"};
} // namespace attribute_more

constexpr QLatin1StringView USER_SPACE{"userSpaceOnUse"};
constexpr double FULL = 1.0;

std::optional<Node> read_node(QXmlStreamReader& xml, int depth) {
    Node node{xml.name().toString(), {}, {}, {}};
    for (const QXmlStreamAttribute& attribute : xml.attributes()) {
        node.attributes.insert(attribute.name().toString(), attribute.value().toString());
    }
    while (!xml.atEnd()) {
        switch (xml.readNext()) {
        case QXmlStreamReader::StartElement:
            if (depth >= MAX_DEPTH) {
                xml.skipCurrentElement();
            } else if (auto child = read_node(xml, depth + 1)) {
                node.children.push_back(std::move(*child));
            }
            break;
        case QXmlStreamReader::Characters:
            node.text += xml.text();
            break;
        case QXmlStreamReader::EndElement:
            return node;
        case QXmlStreamReader::NoToken:
        case QXmlStreamReader::Invalid:
            return std::nullopt;
        case QXmlStreamReader::StartDocument:
        case QXmlStreamReader::EndDocument:
        case QXmlStreamReader::Comment:
        case QXmlStreamReader::DTD:
        case QXmlStreamReader::EntityReference:
        case QXmlStreamReader::ProcessingInstruction:
            break;
        }
    }
    return node;
}

/// CSS rules of `<style>` elements, by selector: `tag`, `.class` or `#id`.
using StyleSheet = QHash<QString, Properties>;

Properties declarations(const QString& text) {
    Properties properties;
    for (const QString& declaration : text.split(QLatin1Char(';'), Qt::SkipEmptyParts)) {
        const qsizetype colon = declaration.indexOf(QLatin1Char(':'));
        if (colon > 0) {
            properties.insert(
                declaration.left(colon).trimmed(), declaration.mid(colon + 1).trimmed());
        }
    }
    return properties;
}

void read_style_sheet(const QString& css, StyleSheet& sheet) {
    static const QRegularExpression comments{
        QStringLiteral("/\\*.*?\\*/"), QRegularExpression::DotMatchesEverythingOption};
    QString text = css;
    text.remove(comments);
    for (const QString& rule : text.split(QLatin1Char('}'), Qt::SkipEmptyParts)) {
        const qsizetype brace = rule.indexOf(QLatin1Char('{'));
        if (brace <= 0) {
            continue;
        }
        const Properties body = declarations(rule.mid(brace + 1));
        for (const QString& selector :
             rule.left(brace).split(QLatin1Char(','), Qt::SkipEmptyParts)) {
            Properties& target = sheet[selector.trimmed()];
            for (auto entry = body.cbegin(); entry != body.cend(); ++entry) {
                target.insert(entry.key(), entry.value());
            }
        }
    }
}

/// Every element with an id, and every style sheet, anywhere in the file.
struct Index {
    QHash<QString, const Node*> by_id;
    StyleSheet sheet;
};

void index_nodes(const Node& node, Index& index) {
    const QString id = node.attributes.value(QString{attribute::ID});
    if (!id.isEmpty()) {
        index.by_id.insert(id, &node);
    }
    if (node.name == element_more::STYLE) {
        read_style_sheet(node.text, index.sheet);
    }
    for (const Node& child : node.children) {
        index_nodes(child, index);
    }
}

/// Presentation attributes, then CSS rules (tag, class, id), then the `style` attribute.
Properties properties_of(const Node& node, const Index& index) {
    Properties properties = node.attributes;
    const auto apply = [&](const QString& selector) {
        const auto rule = index.sheet.constFind(selector);
        if (rule == index.sheet.constEnd()) {
            return;
        }
        for (auto entry = rule->cbegin(); entry != rule->cend(); ++entry) {
            properties.insert(entry.key(), entry.value());
        }
    };
    apply(node.name);
    for (const QString& name :
         node.attributes.value(QString{attribute_more::CLASS}).split(u' ', Qt::SkipEmptyParts)) {
        apply(QStringLiteral(".") + name);
    }
    const QString id = node.attributes.value(QString{attribute::ID});
    if (!id.isEmpty()) {
        apply(QStringLiteral("#") + id);
    }
    const Properties inline_style = declarations(node.attributes.value(QString{attribute::STYLE}));
    for (auto entry = inline_style.cbegin(); entry != inline_style.cend(); ++entry) {
        properties.insert(entry.key(), entry.value());
    }
    return properties;
}

/// A fraction or a percentage (`0.5`, `50%`).
std::optional<double> fraction_of(const QString& text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) {
        return std::nullopt;
    }
    bool parsed = false;
    const double value = trimmed.endsWith(QLatin1Char('%'))
                             ? trimmed.chopped(1).toDouble(&parsed) / PERCENT
                             : trimmed.toDouble(&parsed);
    return parsed ? std::optional{value} : std::nullopt;
}

/// The stops of a gradient, following `href` to the gradient they are inherited from.
std::vector<domain::GradientStop> stops_of(const Node& gradient, const Index& index, int depth) {
    std::vector<domain::GradientStop> stops;
    for (const Node& child : gradient.children) {
        if (child.name != element_more::STOP) {
            continue;
        }
        const Properties properties = properties_of(child, index);
        const double offset = std::clamp(
            fraction_of(properties.value(QString{attribute_more::OFFSET})).value_or(0.0),
            0.0,
            FULL);
        const domain::Color colour =
            paint(properties.value(QString{attribute_more::STOP_COLOR}, QStringLiteral("black")))
                .value_or(domain::brand::BLACK);
        const double opacity = number_or(properties, attribute_more::STOP_OPACITY, FULL);
        const double previous = stops.empty() ? 0.0 : stops.back().offset;
        stops.push_back({std::max(offset, previous), colour.with_alpha(alpha_of(opacity))});
    }
    if (stops.empty() && depth < MAX_DEPTH) {
        const auto parent = index.by_id.constFind(referenced_id(QStringLiteral("url(%1)").arg(
            gradient.attributes.value(QString{attribute_more::HREF}))));
        if (parent != index.by_id.constEnd()) {
            return stops_of(**parent, index, depth + 1);
        }
    }
    return stops;
}

/// A gradient of the file in the fractions of `bounds` the document uses.
std::optional<domain::Gradient>
gradient_of(const QString& id, const Index& index, const std::optional<domain::Rect>& bounds) {
    const auto found = index.by_id.constFind(id);
    if (id.isEmpty() || found == index.by_id.constEnd()) {
        return std::nullopt;
    }
    const Node& node = **found;
    const bool linear = node.name == element_more::LINEAR_GRADIENT;
    if (!linear && node.name != element_more::RADIAL_GRADIENT) {
        return std::nullopt;
    }
    domain::Gradient gradient;
    gradient.stops = stops_of(node, index, 0);
    if (gradient.stops.size() == 1) {
        gradient.stops.push_back({FULL, gradient.stops.front().color});
    }
    if (gradient.stops.size() < domain::MIN_GRADIENT_STOPS) {
        return std::nullopt;
    }
    const Properties& at = node.attributes;
    const auto value = [&](QLatin1StringView key, double fallback) {
        return fraction_of(at.value(QString{key})).value_or(fallback);
    };
    domain::Point start;
    domain::Point end;
    if (linear) {
        gradient.kind = domain::GradientKind::Linear;
        start = {value(attribute::X1, 0.0), value(attribute::Y1, 0.0)};
        end = {value(attribute::X2, FULL), value(attribute::Y2, 0.0)};
    } else {
        gradient.kind = domain::GradientKind::Radial;
        start = {value(attribute::CX, HALF), value(attribute::CY, HALF)};
        end = {start.x + value(attribute::R, HALF), start.y};
    }
    const domain::Transform placed = transform_of(
        Properties{
            {QString{attribute::TRANSFORM},
             at.value(QString{attribute_more::GRADIENT_TRANSFORM})}});
    // Gradients in user space are turned into fractions of the shape's own bounds; the others
    // are fractions already, moved by their own transform.
    if (at.value(QString{attribute_more::GRADIENT_UNITS}) != USER_SPACE) {
        start = placed.apply(start);
        end = placed.apply(end);
    } else if (bounds && bounds->width() > 0.0 && bounds->height() > 0.0) {
        const auto fraction = [&](domain::Point point) {
            const domain::Point moved = placed.apply(point);
            return domain::Point{
                (moved.x - bounds->min.x) / bounds->width(),
                (moved.y - bounds->min.y) / bounds->height()};
        };
        start = fraction(start);
        end = fraction(end);
    }
    gradient.start = start;
    gradient.end = end;
    return domain::valid(gradient) ? std::optional{gradient} : std::nullopt;
}

/// Context of the walk over the elements.
struct Walk {
    const Index& index;
    int depth = 0;
};

std::vector<Shape> shapes_of_children(const Node& node, const Inherited& inherited, Walk walk);
std::optional<Shape> shape_of(const Node& node, const Inherited& inherited, Walk walk);

/// The text of a `text` element: one line per `tspan` that sets its own position.
QString text_of(const Node& node) {
    QString text = node.text.simplified();
    for (const Node& child : node.children) {
        if (child.name != element_more::TSPAN) {
            continue;
        }
        const bool new_line = child.attributes.contains(QString{attribute::X}) ||
                              child.attributes.contains(QString{attribute::Y}) ||
                              child.attributes.contains(QString{attribute_more::DY});
        const QString part = text_of(child);
        if (part.isEmpty()) {
            continue;
        }
        if (text.isEmpty()) {
            text = part;
        } else {
            text += new_line ? LINE_BREAK : QChar{u' '};
            text += part;
        }
    }
    return text;
}

std::optional<domain::Geometry> geometry_of(
    QStringView name, const Properties& properties, const Inherited& state, const Node& node) {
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
        const QString content = text_of(node);
        if (content.isEmpty()) {
            return std::nullopt;
        }
        // The first tspan often carries the position instead of the text element.
        Properties placed = properties;
        for (const Node& child : node.children) {
            if (child.name == element_more::TSPAN && !properties.contains(QString{attribute::X})) {
                placed.insert(QString{attribute::X}, child.attributes.value(QString{attribute::X}));
                placed.insert(QString{attribute::Y}, child.attributes.value(QString{attribute::Y}));
                break;
            }
        }
        const Point baseline{
            number_or(placed, attribute::X, 0.0), number_or(placed, attribute::Y, 0.0)};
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
           name == element::SVG || name == element_more::SYMBOL;
}

bool is_shape(QStringView name) {
    return name == element::RECT || name == element::CIRCLE || name == element::ELLIPSE ||
           name == element::LINE || name == element::POLYLINE || name == element::POLYGON ||
           name == element::PATH || name == element::TEXT;
}

std::optional<Shape>
group_of(std::vector<Shape> children, const Properties& properties, domain::Transform transform) {
    if (children.empty()) {
        return std::nullopt;
    }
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
        domain::GroupGeometry{std::move(children), domain::ClipMode::None, std::nullopt},
        transform,
        {},
        {},
        {}};
    group.style.opacity = opacity;
    return group;
}

/// A `use` element: the referenced element drawn again, moved by `x` and `y`.
std::optional<Shape>
used_shape(const Node& node, const Properties& properties, const Inherited& state, Walk walk) {
    const auto target = walk.index.by_id.constFind(referenced_id(
        QStringLiteral("url(%1)").arg(properties.value(QString{attribute_more::HREF}))));
    if (target == walk.index.by_id.constEnd() || walk.depth >= MAX_DEPTH) {
        return std::nullopt;
    }
    ++walk.depth;
    const Node& referenced = **target;
    std::optional<Shape> shape =
        referenced.name == element_more::SYMBOL
            ? group_of(shapes_of_children(referenced, state, walk), referenced.attributes, {})
            : shape_of(referenced, state, walk);
    if (!shape) {
        return std::nullopt;
    }
    const domain::Transform place =
        domain::Transform::translation(
            {number_or(properties, attribute::X, 0.0), number_or(properties, attribute::Y, 0.0)})
            .then(transform_of(properties));
    (void)node;
    return domain::transformed(std::move(*shape), place);
}

/// The element clipped by its `clip-path`: a PowerClip with the clip outline as container.
Shape clipped(Shape shape, const Properties& properties, const Inherited& state, Walk walk) {
    const QString id = referenced_id(properties.value(QString{attribute_more::CLIP_PATH}));
    const auto found = walk.index.by_id.constFind(id);
    if (id.isEmpty() || found == walk.index.by_id.constEnd() || walk.depth >= MAX_DEPTH) {
        return shape;
    }
    ++walk.depth;
    const Node& clip = **found;
    std::vector<Shape> outlines = shapes_of_children(clip, state, walk);
    if (outlines.empty()) {
        return shape;
    }
    Shape container = domain::transformed(
        std::move(outlines.front()), transform_of(properties_of(clip, walk.index)));
    container.style.fill.reset();
    container.style.stroke.reset();
    return Shape{
        {},
        {},
        domain::GroupGeometry{
            {std::move(container), std::move(shape)},
            domain::ClipMode::FirstChildClips,
            std::nullopt},
        {},
        {},
        {},
        {}};
}

std::optional<Shape> shape_of(const Node& node, const Inherited& inherited, Walk walk) {
    const Properties properties = properties_of(node, walk.index);
    if (!displayed(properties)) {
        return std::nullopt;
    }
    const Inherited state = inherit(inherited, properties);
    std::optional<Shape> shape;
    if (node.name == element_more::USE) {
        shape = used_shape(node, properties, state, walk);
    } else if (is_container(node.name)) {
        shape = group_of(shapes_of_children(node, state, walk), properties, {});
    } else if (is_shape(node.name)) {
        std::optional<domain::Geometry> geometry = geometry_of(node.name, properties, state, node);
        if (!geometry) {
            return std::nullopt;
        }
        Shape plain{
            {},
            properties.value(QString{attribute::ID}).toStdString(),
            std::move(*geometry),
            {},
            style_of(state, properties),
            {},
            {}};
        const std::optional<domain::Rect> own_bounds = domain::bounds(plain);
        if (const auto gradient = gradient_of(state.fill_server, walk.index, own_bounds);
            gradient && plain.style.fill) {
            plain.style.fill = *gradient;
        }
        if (const auto gradient = gradient_of(state.stroke_server, walk.index, own_bounds);
            gradient && plain.style.stroke) {
            plain.style.stroke->color = gradient->stops.front().color;
        }
        shape = std::move(plain);
    }
    if (!shape) {
        return std::nullopt;
    }
    if (node.name == element_more::USE) {
        return clipped(std::move(*shape), properties, state, walk);
    }
    // The clip path lives in the element's own user space: clip first, then place both.
    return domain::transformed(
        clipped(std::move(*shape), properties, state, walk), transform_of(properties));
}

std::vector<Shape> shapes_of_children(const Node& node, const Inherited& inherited, Walk walk) {
    std::vector<Shape> shapes;
    for (const Node& child : node.children) {
        // Definitions are drawn only where they are referenced.
        if (child.name == element_more::DEFS || child.name == element_more::SYMBOL ||
            child.name == element_more::CLIP_PATH || child.name == element_more::STYLE ||
            child.name == element_more::LINEAR_GRADIENT ||
            child.name == element_more::RADIAL_GRADIENT) {
            continue;
        }
        if (std::optional<Shape> shape = shape_of(child, inherited, walk)) {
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
    const std::optional<Node> root = read_node(xml, 0);
    if (!root || xml.hasError()) {
        return std::unexpected(FileError::InvalidSvg);
    }
    Index index;
    index_nodes(*root, index);
    const Properties root_properties = properties_of(*root, index);
    const domain::Transform to_mm =
        transform_of(root_properties).then(root_transform(root_properties));
    std::vector<Shape> shapes =
        shapes_of_children(*root, inherit(Inherited{}, root_properties), Walk{index, 0});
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
