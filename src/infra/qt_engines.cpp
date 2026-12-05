#include "borba/draw/infra/qt_engines.hpp"

#include <QFont>
#include <QFontMetricsF>
#include <QString>
#include <QStringList>
#include <algorithm>

#include "borba/draw/infra/qt_geometry.hpp"

namespace borba::draw::infra {

namespace {

/// Texts are laid out at this pixel size, then scaled to their size in millimetres, so that
/// hinting never rounds the outlines of small texts.
constexpr int REFERENCE_PIXEL_SIZE = 100;

QFont reference_font(const domain::Font& font) {
    QFont qt_font{QString::fromStdString(font.family)};
    qt_font.setPixelSize(REFERENCE_PIXEL_SIZE);
    qt_font.setHintingPreference(QFont::PreferNoHinting);
    switch (font.weight) {
    case domain::FontWeight::Regular:
        qt_font.setWeight(QFont::Normal);
        break;
    case domain::FontWeight::Bold:
        qt_font.setWeight(QFont::Bold);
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

domain::Size QtTextEngine::measure(const std::string& content, const domain::Font& font) const {
    const QFontMetricsF metrics{reference_font(font)};
    const QStringList lines = lines_of(content);
    double widest = 0.0;
    for (const QString& line : lines) {
        widest = std::max(widest, metrics.horizontalAdvance(line));
    }
    const double scale = scale_for(font);
    return {widest * scale, metrics.lineSpacing() * static_cast<double>(lines.size()) * scale};
}

domain::Path QtTextEngine::outline(const domain::TextGeometry& text) const {
    return from_qt(text_path(text));
}

QPainterPath text_path(const domain::TextGeometry& text) {
    const QFont font = reference_font(text.font);
    const QFontMetricsF metrics{font};
    QPainterPath path;
    path.setFillRule(Qt::WindingFill);
    const QStringList lines = lines_of(text.content);
    for (qsizetype index = 0; index < lines.size(); ++index) {
        const double baseline =
            metrics.ascent() + (metrics.lineSpacing() * static_cast<double>(index));
        path.addText(QPointF{0.0, baseline}, font, lines.at(index));
    }
    const double scale = scale_for(text.font);
    QTransform placement;
    placement.translate(text.origin.x, text.origin.y);
    placement.scale(scale, scale);
    return placement.map(path);
}

} // namespace borba::draw::infra
