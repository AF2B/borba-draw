#include "borba/draw/infra/renderer.hpp"

#include <QHash>
#include <QLinearGradient>
#include <QPen>
#include <QRadialGradient>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <mutex>
#include <numbers>
#include <thread>

#include "borba/draw/domain/overloaded.hpp"
#include "borba/draw/infra/qt_engines.hpp"
#include "borba/draw/infra/qt_geometry.hpp"

namespace borba::draw::infra {

namespace {

/// Markers grow with the stroke: an arrow is this many widths long, a dot this many wide.
constexpr double ARROW_LENGTH_WIDTHS = 5.0;
constexpr double ARROW_HALF_WIDTH_WIDTHS = 2.0;
constexpr double DOT_DIAMETER_WIDTHS = 3.0;
/// Markers never get smaller than this, in millimetres.
constexpr double MIN_MARKER_MM = 1.0;
/// Dimensions: arrow size, label size and the gap between label and line, in millimetres.
constexpr double DIMENSION_ARROW_MM = 2.0;
constexpr double DIMENSION_LABEL_PT = 8.0;
constexpr double DIMENSION_LABEL_GAP_MM = 1.0;
constexpr double DIMENSION_LINE_MM = 0.2;
constexpr auto DIMENSION_FONT = "Inter";
constexpr int LABEL_DECIMALS = 1;
/// Memory decoded pictures may hold, in bytes: past it, the least recently painted go first.
/// The undo history keeps every edited version of a photo alive, so a count limit is not
/// enough: twenty edits of a 48-megapixel photo would hold 4 GB.
constexpr qsizetype IMAGE_CACHE_BUDGET = qsizetype{512} * 1024 * 1024;
/// Most threads painting uses, however many cores there are.
constexpr int MAX_PAINTING_THREADS = 8;
/// Strips per painting thread, so the work spreads evenly.
constexpr int STRIPS_PER_THREAD = 4;

/// Decoded pictures by the encoded data they come from. Painting may run on several threads at
/// once (the canvas paints its scene in strips), so every use holds `lock`.
struct DecodedImages {
    struct Entry {
        std::weak_ptr<const domain::ImageData> owner;
        QImage image;
        std::uint64_t last_use = 0;
    };

    std::mutex lock;
    QHash<const domain::ImageData*, Entry> entries;
    qsizetype bytes = 0;
    std::uint64_t clock = 0;

    void forget(QHash<const domain::ImageData*, Entry>::iterator entry) {
        bytes -= entry->image.sizeInBytes();
        entries.erase(entry);
    }

    /// Drops pictures whose data is gone, then the least recently used ones while over budget;
    /// the newest one always stays, however large.
    void trim() {
        for (auto entry = entries.begin(); entry != entries.end();) {
            if (entry->owner.expired()) {
                bytes -= entry->image.sizeInBytes();
                entry = entries.erase(entry);
            } else {
                ++entry;
            }
        }
        while (bytes > IMAGE_CACHE_BUDGET && entries.size() > 1) {
            const auto oldest = std::ranges::min_element(entries, {}, &Entry::last_use);
            forget(oldest);
        }
    }
};

DecodedImages& decoded_images() {
    static DecodedImages cache;
    return cache;
}

Qt::PenJoinStyle qt_join(domain::LineJoin join) {
    switch (join) {
    case domain::LineJoin::Miter:
        return Qt::MiterJoin;
    case domain::LineJoin::Round:
        return Qt::RoundJoin;
    case domain::LineJoin::Bevel:
        return Qt::BevelJoin;
    }
    return Qt::MiterJoin;
}

Qt::PenCapStyle qt_cap(domain::LineCap cap) {
    switch (cap) {
    case domain::LineCap::Butt:
        return Qt::FlatCap;
    case domain::LineCap::Round:
        return Qt::RoundCap;
    case domain::LineCap::Square:
        return Qt::SquareCap;
    }
    return Qt::FlatCap;
}

QPen pen_for(const domain::Style& style) {
    if (!style.stroke) {
        return QPen{Qt::NoPen};
    }
    QPen pen{infra::to_qt(style.stroke->color)};
    pen.setWidthF(style.stroke->width);
    pen.setJoinStyle(qt_join(style.stroke->join));
    pen.setCapStyle(qt_cap(style.stroke->cap));
    const QList<qreal> dashes = dash_pattern(style.stroke->dash);
    if (!dashes.isEmpty()) {
        pen.setDashPattern(dashes);
    }
    return pen;
}

QPointF fraction_of(const QRectF& box, domain::Point fraction) {
    return {box.left() + (box.width() * fraction.x), box.top() + (box.height() * fraction.y)};
}

QBrush gradient_brush(const domain::Gradient& gradient, const QRectF& box) {
    const QPointF start = fraction_of(box, gradient.start);
    const QPointF end = fraction_of(box, gradient.end);
    QGradientStops stops;
    for (const domain::GradientStop& stop : gradient.stops) {
        stops.append({stop.offset, infra::to_qt(stop.color)});
    }
    switch (gradient.kind) {
    case domain::GradientKind::Linear: {
        QLinearGradient linear{start, end};
        linear.setStops(stops);
        return QBrush{linear};
    }
    case domain::GradientKind::Radial: {
        QRadialGradient radial{start, QLineF{start, end}.length()};
        radial.setStops(stops);
        return QBrush{radial};
    }
    }
    return QBrush{Qt::NoBrush};
}

QBrush brush_for(const domain::Style& style, const QRectF& box) {
    if (!style.fill) {
        return QBrush{Qt::NoBrush};
    }
    return std::visit(
        domain::Overloaded{
            [](const domain::Color& color) { return QBrush{infra::to_qt(color)}; },
            [&box](const domain::Gradient& gradient) { return gradient_brush(gradient, box); }},
        *style.fill);
}

QPainterPath local_outline(const domain::Shape& shape) {
    if (const auto* text = std::get_if<domain::TextGeometry>(&shape.geometry)) {
        return text_path(*text);
    }
    const std::optional<domain::Path> outline = domain::primitive_outline(shape.geometry);
    return outline ? infra::to_qt(*outline) : QPainterPath{};
}

/// End point and direction (pointing outwards) of the open ends of a path.
struct PathEnd {
    QPointF tip;
    QPointF from;
};

void paint_marker(QPainter& painter, domain::Marker marker, const PathEnd& end, double width) {
    const QLineF axis{end.from, end.tip};
    if (axis.length() < domain::LENGTH_EPSILON) {
        return;
    }
    const QPointF direction = (end.tip - end.from) / axis.length();
    const QPointF normal{-direction.y(), direction.x()};
    switch (marker) {
    case domain::Marker::None:
        return;
    case domain::Marker::Arrow: {
        const double reach = std::max(width * ARROW_LENGTH_WIDTHS, MIN_MARKER_MM);
        const double half =
            std::max(width * ARROW_HALF_WIDTH_WIDTHS, MIN_MARKER_MM * domain::HALFWAY);
        const QPointF base = end.tip - (direction * reach);
        painter.drawPolygon(QPolygonF{{end.tip, base + (normal * half), base - (normal * half)}});
        return;
    }
    case domain::Marker::Circle: {
        const double radius =
            std::max(width * DOT_DIAMETER_WIDTHS, MIN_MARKER_MM) * domain::HALFWAY;
        painter.drawEllipse(end.tip, radius, radius);
        return;
    }
    }
}

void paint_markers(QPainter& painter, const domain::Shape& shape) {
    const auto& stroke = shape.style.stroke;
    if (!stroke || (stroke->start_marker == domain::Marker::None &&
                    stroke->end_marker == domain::Marker::None)) {
        return;
    }
    const std::optional<domain::Path> outline = domain::primitive_outline(shape.geometry);
    if (!outline) {
        return;
    }
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(infra::to_qt(stroke->color));
    for (const domain::Polyline& line : domain::flatten(*outline)) {
        if (line.closure == domain::Closure::Closed || line.points.size() < 2) {
            continue;
        }
        const auto& points = line.points;
        paint_marker(
            painter,
            stroke->start_marker,
            {to_qt(points.front()), to_qt(points[1])},
            stroke->width);
        paint_marker(
            painter,
            stroke->end_marker,
            {to_qt(points.back()), to_qt(points[points.size() - 2])},
            stroke->width);
    }
    painter.restore();
}

void paint_dimension(
    QPainter& painter, const domain::DimensionGeometry& dimension, const domain::Style& style) {
    const domain::Vector along = dimension.to - dimension.from;
    const double reach = std::max(domain::length(along), domain::LENGTH_EPSILON);
    const domain::Vector normal{-along.dy / reach, along.dx / reach};
    const domain::Point start = dimension.from + (normal * dimension.offset);
    const domain::Point end = dimension.to + (normal * dimension.offset);
    const domain::Color color = style.stroke ? style.stroke->color : domain::brand::BLACK;
    QPen pen{infra::to_qt(color)};
    pen.setWidthF(style.stroke ? style.stroke->width : DIMENSION_LINE_MM);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawLine(to_qt(dimension.from), to_qt(start));
    painter.drawLine(to_qt(dimension.to), to_qt(end));
    painter.drawLine(to_qt(start), to_qt(end));
    painter.setPen(Qt::NoPen);
    painter.setBrush(infra::to_qt(color));
    paint_marker(
        painter,
        domain::Marker::Arrow,
        {to_qt(start), to_qt(end)},
        DIMENSION_ARROW_MM / ARROW_LENGTH_WIDTHS);
    paint_marker(
        painter,
        domain::Marker::Arrow,
        {to_qt(end), to_qt(start)},
        DIMENSION_ARROW_MM / ARROW_LENGTH_WIDTHS);
    const domain::TextGeometry label{
        {},
        dimension_label(dimension).toStdString(),
        {DIMENSION_FONT, DIMENSION_LABEL_PT, {}, {}},
        {},
        {},
        {}};
    const QPainterPath text = text_path(label);
    const QPointF middle = to_qt(domain::lerp(start, end, domain::HALFWAY));
    QTransform placement;
    placement.translate(middle.x(), middle.y());
    double angle = std::atan2(along.dy, along.dx);
    if (std::abs(angle) > std::numbers::pi * domain::HALFWAY) {
        angle += std::numbers::pi;
    }
    placement.rotateRadians(angle);
    placement.translate(
        -text.boundingRect().width() * domain::HALFWAY,
        -text.boundingRect().height() - DIMENSION_LABEL_GAP_MM);
    painter.drawPath(placement.map(text));
}

void paint_filtered(QPainter& painter, const domain::Shape& shape, const ShapeFilter& include);

void paint_group(
    QPainter& painter, const domain::GroupGeometry& group, const ShapeFilter& include) {
    if (group.clip == domain::ClipMode::None || group.children.empty()) {
        for (const domain::Shape& child : group.children) {
            paint_filtered(painter, child, include);
        }
        return;
    }
    // A container left out still clips its contents: only its own paint is skipped.
    const domain::Shape& container = group.children.front();
    paint_filtered(painter, container, include);
    painter.save();
    painter.setClipPath(shape_outline(container), Qt::IntersectClip);
    for (std::size_t index = 1; index < group.children.size(); ++index) {
        paint_filtered(painter, group.children[index], include);
    }
    painter.restore();
}

void paint_geometry(QPainter& painter, const domain::Shape& shape, const ShapeFilter& include) {
    std::visit(
        domain::Overloaded{
            [&](const domain::GroupGeometry& group) { paint_group(painter, group, include); },
            [&](const domain::ImageGeometry& image) {
                if (image.data) {
                    painter.drawImage(infra::to_qt(image.bounds), decoded(image.data));
                }
            },
            [&](const domain::DimensionGeometry& dimension) {
                paint_dimension(painter, dimension, shape.style);
            },
            [&](const auto&) {
                const QPainterPath outline = local_outline(shape);
                painter.setPen(pen_for(shape.style));
                painter.setBrush(brush_for(shape.style, outline.boundingRect()));
                painter.drawPath(outline);
                paint_markers(painter, shape);
            }},
        shape.geometry);
}

void paint_filtered(QPainter& painter, const domain::Shape& shape, const ShapeFilter& include) {
    if (shape.visibility == domain::Visibility::Hidden || !include(shape, painter.transform())) {
        return;
    }
    painter.save();
    painter.setTransform(infra::to_qt(shape.transform), true);
    painter.setOpacity(painter.opacity() * shape.style.opacity.value());
    paint_geometry(painter, shape, include);
    painter.restore();
}

bool every_shape(const domain::Shape& /*shape*/, const QTransform& /*parent_to_device*/) {
    return true;
}

} // namespace

void paint_shape(QPainter& painter, const domain::Shape& shape) {
    paint_filtered(painter, shape, every_shape);
}

void paint_sheet(QPainter& painter, const domain::Sheet& sheet) {
    for (const domain::Layer& layer : sheet.layers) {
        if (layer.visibility == domain::Visibility::Hidden) {
            continue;
        }
        for (const domain::Shape& shape : layer.shapes) {
            paint_shape(painter, shape);
        }
    }
}

void paint_layers(QPainter& painter, const domain::Document& document) {
    paint_sheet(painter, document.sheets()[document.active_sheet()]);
}

void paint_layers(QPainter& painter, const domain::Document& document, const ShapeFilter& include) {
    for (const domain::Layer& layer : document.layers()) {
        if (layer.visibility == domain::Visibility::Hidden) {
            continue;
        }
        for (const domain::Shape& shape : layer.shapes) {
            paint_filtered(painter, shape, include);
        }
    }
}

namespace {

void paint_wireframe_filtered(
    QPainter& painter,
    const domain::Shape& shape,
    const QTransform& parent_to_painter,
    const ShapeFilter& include) {
    if (shape.visibility == domain::Visibility::Hidden || !include(shape, parent_to_painter)) {
        return;
    }
    if (const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        const QTransform own = infra::to_qt(shape.transform) * parent_to_painter;
        for (const domain::Shape& child : group->children) {
            paint_wireframe_filtered(painter, child, own, include);
        }
        return;
    }
    painter.setTransform(parent_to_painter);
    painter.drawPath(shape_outline(shape));
}

} // namespace

void paint_wireframe_shape(QPainter& painter, const domain::Shape& shape) {
    paint_wireframe_shape(painter, shape, every_shape);
}

void paint_wireframe_shape(
    QPainter& painter, const domain::Shape& shape, const ShapeFilter& include) {
    painter.save();
    QPen hairline{infra::to_qt(domain::brand::BLACK)};
    hairline.setCosmetic(true);
    painter.setPen(hairline);
    painter.setBrush(Qt::NoBrush);
    paint_wireframe_filtered(painter, shape, painter.transform(), include);
    painter.restore();
}

void paint_wireframe(
    QPainter& painter, const domain::Document& document, const ShapeFilter& include) {
    for (const domain::Layer& layer : document.layers()) {
        if (layer.visibility == domain::Visibility::Hidden) {
            continue;
        }
        for (const domain::Shape& shape : layer.shapes) {
            paint_wireframe_shape(painter, shape, include);
        }
    }
}

void paint_wireframe(QPainter& painter, const domain::Document& document) {
    paint_wireframe(painter, document, every_shape);
}

void paint_paper(QPainter& painter, domain::PageSize page) {
    painter.save();
    painter.setPen(Qt::NoPen);
    painter.setBrush(infra::to_qt(domain::brand::WHITE));
    painter.drawRect(infra::to_qt(page.rect()));
    painter.restore();
}

QPainterPath shape_outline(const domain::Shape& shape) {
    QPainterPath outline;
    if (const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        for (const domain::Shape& child : group->children) {
            outline.addPath(shape_outline(child));
        }
    } else if (
        const auto box = domain::local_bounds(shape.geometry);
        box && (domain::kind_of(shape.geometry) == domain::ShapeKind::Image ||
                domain::kind_of(shape.geometry) == domain::ShapeKind::Dimension)) {
        outline.addRect(infra::to_qt(*box));
    } else {
        outline = local_outline(shape);
    }
    return infra::to_qt(shape.transform).map(outline);
}

QImage decoded(const std::shared_ptr<const domain::ImageData>& data) {
    if (!data) {
        return {};
    }
    DecodedImages& cache = decoded_images();
    const std::scoped_lock hold{cache.lock};
    if (const auto found = cache.entries.find(data.get());
        found != cache.entries.end() && found->owner.lock() == data) {
        found->last_use = ++cache.clock;
        return found->image;
    }
    if (const auto stale = cache.entries.find(data.get()); stale != cache.entries.end()) {
        cache.forget(stale); // Same address, new data: the old pixels are someone else's.
    }
    QImage image;
    image.loadFromData(data->encoded.data(), static_cast<int>(data->encoded.size()));
    cache.entries.insert(data.get(), DecodedImages::Entry{data, image, ++cache.clock});
    cache.bytes += image.sizeInBytes();
    cache.trim();
    return image;
}

qsizetype decoded_image_bytes() {
    DecodedImages& cache = decoded_images();
    const std::scoped_lock hold{cache.lock};
    return cache.bytes;
}

QString dimension_label(const domain::DimensionGeometry& dimension) {
    return QStringLiteral("%1 mm").arg(
        domain::distance(dimension.from, dimension.to), 0, 'f', LABEL_DECIMALS);
}

int painting_threads() {
    const unsigned cores = std::thread::hardware_concurrency();
    return std::clamp(static_cast<int>(cores / 2), 1, MAX_PAINTING_THREADS);
}

void paint_in_strips(
    QImage& image,
    int threads,
    const std::function<void(QPainter& painter, const QRegion& strip)>& paint) {
    const qreal ratio = image.devicePixelRatio();
    const int rows = image.height();
    if (threads <= 1 || rows < threads) {
        QPainter painter{&image};
        paint(painter, QRegion{QRect{QPoint{}, image.deviceIndependentSize().toSize()}});
        return;
    }
    // More strips than threads, handed out one at a time: a strip crowded with shapes does not
    // leave the other threads idle.
    const int strips = threads * STRIPS_PER_THREAD;
    const int strip_rows = (rows + strips - 1) / strips;
    // The first row of each strip, found here: asking the image from the threads would race on
    // its bookkeeping, and this detaches it once, before any thread writes.
    std::vector<uchar*> firsts;
    firsts.reserve(static_cast<std::size_t>(strips));
    for (int strip = 0; strip < strips; ++strip) {
        firsts.push_back(strip * strip_rows < rows ? image.scanLine(strip * strip_rows) : nullptr);
    }
    const qsizetype stride = image.bytesPerLine();
    std::atomic<int> next{0};
    const auto work = [&] {
        for (int strip = next.fetch_add(1); strip < strips; strip = next.fetch_add(1)) {
            const int top = strip * strip_rows;
            const int height = std::min(strip_rows, rows - top);
            uchar* const first = firsts[static_cast<std::size_t>(strip)];
            if (height <= 0 || first == nullptr) {
                continue;
            }
            QImage band{first, image.width(), height, stride, image.format()};
            band.setDevicePixelRatio(ratio);
            QPainter painter{&band};
            painter.translate(0.0, -top / ratio);
            const QRectF logical{0.0, top / ratio, image.width() / ratio, height / ratio};
            paint(painter, QRegion{painter.transform().mapRect(logical).toAlignedRect()});
        }
    };
    {
        std::vector<std::jthread> helpers;
        helpers.reserve(static_cast<std::size_t>(threads - 1));
        for (int helper = 1; helper < threads; ++helper) {
            helpers.emplace_back(work);
        }
        work();
    }
}

} // namespace borba::draw::infra
