#include "borba/draw/infra/qt_geometry.hpp"

#include <cmath>
#include <variant>

#include "borba/draw/domain/overloaded.hpp"

namespace borba::draw::infra {

namespace {

/// Qt stores a cubic as one CurveTo element followed by two CurveToData elements.
constexpr int CUBIC_ELEMENT_COUNT = 3;

std::uint8_t channel(int value) {
    return static_cast<std::uint8_t>(value);
}

void close_if_back_at_start(domain::SubPath& subpath) {
    if (!subpath.segments.empty() &&
        domain::distance(domain::end_of(subpath.segments.back()), subpath.start) <
            domain::LENGTH_EPSILON) {
        subpath.closure = domain::Closure::Closed;
    }
}

} // namespace

QPointF to_qt(domain::Point point) {
    return {point.x, point.y};
}

QRectF to_qt(const domain::Rect& rect) {
    return QRectF{to_qt(rect.min), to_qt(rect.max)};
}

QTransform to_qt(const domain::Transform& transform) {
    const auto [a, b, c, d, e, f] = transform.matrix();
    return QTransform{a, b, c, d, e, f};
}

QColor to_qt(domain::Color color) {
    return QColor{color.red(), color.green(), color.blue(), color.alpha()};
}

QPainterPath to_qt(const domain::Path& path) {
    QPainterPath result;
    result.setFillRule(Qt::WindingFill);
    for (const domain::SubPath& subpath : path.subpaths) {
        result.moveTo(to_qt(subpath.start));
        for (const domain::Segment& segment : subpath.segments) {
            std::visit(
                domain::Overloaded{
                    [&result](const domain::LineSegment& line) { result.lineTo(to_qt(line.to)); },
                    [&result](const domain::CubicSegment& cubic) {
                        result.cubicTo(
                            to_qt(cubic.control1), to_qt(cubic.control2), to_qt(cubic.to));
                    }},
                segment);
        }
        if (subpath.closure == domain::Closure::Closed) {
            result.closeSubpath();
        }
    }
    return result;
}

domain::Point from_qt(QPointF point) {
    return {point.x(), point.y()};
}

domain::Rect from_qt(const QRectF& rect) {
    return domain::Rect::spanning(from_qt(rect.topLeft()), from_qt(rect.bottomRight()));
}

domain::Color from_qt(const QColor& color) {
    const QColor rgb = color.toRgb();
    return domain::Color::rgba(
        channel(rgb.red()), channel(rgb.green()), channel(rgb.blue()), channel(rgb.alpha()));
}

domain::Path from_qt(const QPainterPath& path) {
    domain::Path result;
    const int count = path.elementCount();
    int index = 0;
    while (index < count) {
        const QPainterPath::Element element = path.elementAt(index);
        switch (element.type) {
        case QPainterPath::MoveToElement:
            if (!result.subpaths.empty()) {
                close_if_back_at_start(result.subpaths.back());
            }
            result.subpaths.push_back(
                domain::SubPath{{element.x, element.y}, {}, domain::Closure::Open});
            ++index;
            break;
        case QPainterPath::LineToElement:
            if (!result.subpaths.empty()) {
                result.subpaths.back().segments.emplace_back(
                    domain::LineSegment{{element.x, element.y}});
            }
            ++index;
            break;
        case QPainterPath::CurveToElement:
            if (index + CUBIC_ELEMENT_COUNT - 1 < count && !result.subpaths.empty()) {
                const QPainterPath::Element second = path.elementAt(index + 1);
                const QPainterPath::Element end = path.elementAt(index + 2);
                result.subpaths.back().segments.emplace_back(
                    domain::CubicSegment{
                        {element.x, element.y}, {second.x, second.y}, {end.x, end.y}});
            }
            index += CUBIC_ELEMENT_COUNT;
            break;
        case QPainterPath::CurveToDataElement:
            ++index;
            break;
        }
    }
    if (!result.subpaths.empty()) {
        close_if_back_at_start(result.subpaths.back());
    }
    std::erase_if(
        result.subpaths, [](const domain::SubPath& subpath) { return subpath.segments.empty(); });
    return result;
}

} // namespace borba::draw::infra
