#include "borba/draw/infra/qt_engines.hpp"

#include <QFont>
#include <QFontMetricsF>
#include <QPainterPathStroker>
#include <QString>
#include <QStringList>
#include <algorithm>
#include <cmath>
#include <vector>

#include "borba/draw/infra/qt_geometry.hpp"

namespace borba::draw::infra {

namespace {

/// Texts are laid out at this pixel size, then scaled to their size in millimetres, so that
/// hinting never rounds the outlines of small texts.
constexpr int REFERENCE_PIXEL_SIZE = 100;
/// Variable fonts (Inter is one) only change their outlines through the weight axis; the
/// plain font weight is not enough when text is turned into paths.
constexpr QFont::Tag WEIGHT_AXIS{"wght"};
constexpr float REGULAR_WEIGHT = 400.0F;
constexpr float BOLD_WEIGHT = 700.0F;
/// Dash patterns, in multiples of the stroke width.
constexpr qreal DASH_LENGTH = 4.0;
constexpr qreal DOT_LENGTH = 1.0;
constexpr qreal GAP_LENGTH = 2.0;

QFont reference_font(const domain::Font& font, const domain::TextLayout& layout) {
    QFont qt_font{QString::fromStdString(font.family)};
    qt_font.setPixelSize(REFERENCE_PIXEL_SIZE);
    qt_font.setHintingPreference(QFont::PreferNoHinting);
    qt_font.setLetterSpacing(QFont::PercentageSpacing, layout.letter_spacing);
    switch (font.weight) {
    case domain::FontWeight::Regular:
        qt_font.setWeight(QFont::Normal);
        qt_font.setVariableAxis(WEIGHT_AXIS, REGULAR_WEIGHT);
        break;
    case domain::FontWeight::Bold:
        qt_font.setWeight(QFont::Bold);
        qt_font.setVariableAxis(WEIGHT_AXIS, BOLD_WEIGHT);
        break;
    }
    switch (font.slant) {
    case domain::FontSlant::Upright:
        qt_font.setItalic(false);
        break;
    case domain::FontSlant::Italic:
        qt_font.setItalic(true);
        break;
    }
    return qt_font;
}

/// Millimetres per reference pixel for a font size.
double scale_for(const domain::Font& font) {
    return font.size_pt * domain::MM_PER_POINT / REFERENCE_PIXEL_SIZE;
}

QStringList lines_of(const std::string& content) {
    return QString::fromStdString(content).split(QLatin1Char('\n'));
}

double line_height(const QFontMetricsF& metrics, const domain::TextLayout& layout) {
    return metrics.lineSpacing() * layout.line_spacing;
}

/// Share of the free width put before a line.
double alignment_share(domain::TextAlignment alignment) {
    switch (alignment) {
    case domain::TextAlignment::Left:
        return 0.0;
    case domain::TextAlignment::Center:
        return domain::HALFWAY;
    case domain::TextAlignment::Right:
        return 1.0;
    }
    return 0.0;
}

/// A polyline with the distance travelled at each point.
struct Track {
    std::vector<domain::Point> points;
    std::vector<double> travelled;
};

Track track_of(const domain::Path& path) {
    Track track;
    for (const domain::Polyline& polyline : domain::flatten(path)) {
        for (const domain::Point point : polyline.points) {
            const double before = track.travelled.empty() ? 0.0 : track.travelled.back();
            const double step =
                track.points.empty() ? 0.0 : domain::distance(track.points.back(), point);
            track.points.push_back(point);
            track.travelled.push_back(before + step);
        }
    }
    return track;
}

/// Point and direction at a distance along the track.
std::optional<std::pair<domain::Point, double>> place_on(const Track& track, double at) {
    for (std::size_t index = 1; index < track.points.size(); ++index) {
        if (track.travelled[index] >= at) {
            const double span = track.travelled[index] - track.travelled[index - 1];
            const double t =
                span > domain::LENGTH_EPSILON ? (at - track.travelled[index - 1]) / span : 0.0;
            const domain::Point from = track.points[index - 1];
            const domain::Point to = track.points[index];
            const domain::Vector direction = to - from;
            return std::pair{domain::lerp(from, to, t), std::atan2(direction.dy, direction.dx)};
        }
    }
    return std::nullopt;
}

QPainterPath text_along(const domain::TextGeometry& text, const domain::Path& along) {
    const QFont font = reference_font(text.font, text.layout);
    const QFontMetricsF metrics{font};
    const double scale = scale_for(text.font);
    const Track track = track_of(along);
    QPainterPath result;
    result.setFillRule(Qt::WindingFill);
    double travelled = 0.0;
    const QString content = QString::fromStdString(text.content).simplified();
    for (const QChar character : content) {
        const QString glyph{character};
        const double advance = metrics.horizontalAdvance(glyph) * scale;
        const auto placed = place_on(track, travelled + (advance * domain::HALFWAY));
        if (!placed) {
            break;
        }
        QPainterPath letter;
        letter.addText(QPointF{0.0, 0.0}, font, glyph);
        QTransform placement;
        placement.translate(placed->first.x, placed->first.y);
        placement.rotateRadians(placed->second);
        placement.translate(-advance * domain::HALFWAY, 0.0);
        placement.scale(scale, scale);
        result.addPath(placement.map(letter));
        travelled += advance;
    }
    return result;
}

} // namespace

domain::Path QtPathAlgebra::combine(
    const domain::Path& first,
    const domain::Path& second,
    domain::BooleanOperation operation) const {
    const QPainterPath left = to_qt(first);
    const QPainterPath right = to_qt(second);
    switch (operation) {
    case domain::BooleanOperation::Union:
        return from_qt(left.united(right));
    case domain::BooleanOperation::Subtract:
        return from_qt(left.subtracted(right));
    case domain::BooleanOperation::Intersect:
        return from_qt(left.intersected(right));
    }
    return {};
}

domain::Path QtPathAlgebra::stroked(const domain::Path& path, const domain::Stroke& stroke) const {
    return from_qt(stroke_area(to_qt(path), stroke).simplified());
}

domain::Size QtTextEngine::measure(
    const std::string& content, const domain::Font& font, const domain::TextLayout& layout) const {
    const QFontMetricsF metrics{reference_font(font, layout)};
    const QStringList lines = lines_of(content);
    double widest = 0.0;
    for (const QString& line : lines) {
        widest = std::max(widest, metrics.horizontalAdvance(line));
    }
    const double scale = scale_for(font);
    return {
        widest * scale, line_height(metrics, layout) * static_cast<double>(lines.size()) * scale};
}

domain::Path QtTextEngine::outline(const domain::TextGeometry& text) const {
    return from_qt(text_path(text));
}

QPainterPath text_path(const domain::TextGeometry& text) {
    if (text.along) {
        return text_along(text, *text.along);
    }
    const QFont font = reference_font(text.font, text.layout);
    const QFontMetricsF metrics{font};
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    const QStringList lines = lines_of(text.content);
    double widest = 0.0;
    for (const QString& line : lines) {
        widest = std::max(widest, metrics.horizontalAdvance(line));
    }
    const double share = alignment_share(text.layout.alignment);
    for (qsizetype index = 0; index < lines.size(); ++index) {
        const double baseline =
            metrics.ascent() + (line_height(metrics, text.layout) * static_cast<double>(index));
        const double indent = (widest - metrics.horizontalAdvance(lines.at(index))) * share;
        path.addText(QPointF{indent, baseline}, font, lines.at(index));
    }
    const double scale = scale_for(text.font);
    QTransform placement;
    placement.translate(text.origin.x, text.origin.y);
    placement.scale(scale, scale);
    return placement.map(path);
}

QPainterPath stroke_area(const QPainterPath& path, const domain::Stroke& stroke) {
    QPainterPathStroker stroker;
    stroker.setWidth(stroke.width);
    switch (stroke.join) {
    case domain::LineJoin::Miter:
        stroker.setJoinStyle(Qt::MiterJoin);
        break;
    case domain::LineJoin::Round:
        stroker.setJoinStyle(Qt::RoundJoin);
        break;
    case domain::LineJoin::Bevel:
        stroker.setJoinStyle(Qt::BevelJoin);
        break;
    }
    switch (stroke.cap) {
    case domain::LineCap::Butt:
        stroker.setCapStyle(Qt::FlatCap);
        break;
    case domain::LineCap::Round:
        stroker.setCapStyle(Qt::RoundCap);
        break;
    case domain::LineCap::Square:
        stroker.setCapStyle(Qt::SquareCap);
        break;
    }
    const QList<qreal> dashes = dash_pattern(stroke.dash);
    if (!dashes.isEmpty()) {
        stroker.setDashPattern(dashes);
    }
    return stroker.createStroke(path);
}

QList<qreal> dash_pattern(domain::DashStyle dash) {
    switch (dash) {
    case domain::DashStyle::Solid:
        return {};
    case domain::DashStyle::Dash:
        return {DASH_LENGTH, GAP_LENGTH};
    case domain::DashStyle::Dot:
        return {DOT_LENGTH, GAP_LENGTH};
    case domain::DashStyle::DashDot:
        return {DASH_LENGTH, GAP_LENGTH, DOT_LENGTH, GAP_LENGTH};
    }
    return {};
}

} // namespace borba::draw::infra
