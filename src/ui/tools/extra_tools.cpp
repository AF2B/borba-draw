#include <QCoreApplication>
#include <QKeyEvent>
#include <QLineF>
#include <QSettings>
#include <cmath>
#include <ranges>

#include "borba/draw/domain/trace.hpp"
#include "borba/draw/infra/images.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/tools/tools.hpp"

#include "tools/overlay.hpp"

namespace borba::draw::ui {

namespace {

/// A new dimension line sits this far from the measured points, in millimetres.
constexpr double DIMENSION_OFFSET_MM = 8.0;
/// Width of the eraser on screen until it is resized, in pixels; it keeps its size whatever the
/// zoom.
constexpr double ERASER_PX = 18.0;
/// The eraser grows or shrinks by this factor per key press, between these widths.
constexpr double ERASER_SIZE_STEP = 1.25;
constexpr double MIN_ERASER_PX = 4.0;
constexpr double MAX_ERASER_PX = 240.0;
constexpr auto ERASER_SIZE_KEY = "tools/eraserSizePx";
/// The eraser keeps a sample every this many pixels.
constexpr double ERASER_SAMPLE_PX = 2.0;
/// A drag shorter than this, in pixels, does nothing.
constexpr double MIN_DRAG_PX = 3.0;
/// Fewest points that make a stroke.
constexpr std::size_t MIN_STROKE_POINTS = 2;

std::vector<domain::ShapeId> no_ids() {
    return {};
}

/// Selects what an area touches when nothing is selected, so knife and eraser work at once.
void select_touched(DocumentController& controller, const domain::Rect& area) {
    auto& editor = controller.editor();
    if (editor.selection().empty()) {
        editor.select(editor.index().shapes_in(area, domain::AreaSelection::Touching));
    }
}

} // namespace

// ------------------------------------------------------------------ DimensionTool

void DimensionTool::press(const PointerEvent& event) {
    if (event.button == Qt::LeftButton) {
        start_ = host().snapped(event.document, no_ids());
        current_ = *start_;
    }
}

void DimensionTool::move(const PointerEvent& event) {
    if (!start_) {
        return;
    }
    const domain::Point end = host().snapped(event.document, no_ids());
    current_ = overlay::keeps_straight(event.modifiers) ? overlay::constrained(*start_, end) : end;
    host().refresh();
}

void DimensionTool::release(const PointerEvent& event) {
    move(event);
    if (std::optional<domain::Shape> shape = draft()) {
        auto& controller = host().controller();
        controller.apply(controller.editor().add(std::move(*shape)));
    }
    start_.reset();
    host().refresh();
}

void DimensionTool::paint(QPainter& painter) const {
    if (const std::optional<domain::Shape> shape = draft()) {
        overlay::draft(painter, host().view(), *shape);
    }
}

void DimensionTool::cancel() {
    start_.reset();
}

QString DimensionTool::hint() const {
    return QCoreApplication::translate(
        "Tools",
        "Dimension: drag between two points to measure them. Ctrl or Shift keeps 15° steps.");
}

std::optional<domain::Shape> DimensionTool::draft() const {
    if (!start_ ||
        QLineF{host().view().to_screen(*start_), host().view().to_screen(current_)}.length() <
            MIN_DRAG_PX) {
        return std::nullopt;
    }
    domain::Shape shape;
    shape.geometry = domain::DimensionGeometry{*start_, current_, -DIMENSION_OFFSET_MM};
    shape.style.fill.reset();
    shape.style.stroke = domain::Stroke{};
    return shape;
}

// ------------------------------------------------------------------ EyedropperTool

void EyedropperTool::press(const PointerEvent& event) {
    if (event.button != Qt::LeftButton) {
        return;
    }
    auto& controller = host().controller();
    const auto hit = controller.editor().index().shape_at(event.document, host().pick_tolerance());
    const auto found = hit ? controller.document().find(*hit) : std::nullopt;
    if (!found) {
        return;
    }
    const domain::Style style = found->get().style;
    auto& editor = controller.editor();
    if (editor.selection().empty() ||
        (editor.selection().size() == 1 && editor.selection().contains(*hit))) {
        controller.defaults().style = style;
        controller.inform(
            QCoreApplication::translate("Tools", "New objects will use the picked style."));
        controller.touch();
        return;
    }
    controller.apply(editor.apply_style(style));
}

QString EyedropperTool::hint() const {
    return QCoreApplication::translate(
        "Tools",
        "Eyedropper: click an object to copy its fill and outline to the selection (or to new "
        "objects when nothing is selected).");
}

Qt::CursorShape EyedropperTool::cursor() const {
    return Qt::PointingHandCursor;
}

// ------------------------------------------------------------------ MagicWandTool

namespace {

/// Areas picked by the wand ignore specks of fewer pixels.
constexpr std::size_t WAND_SPECKLE = 16;
constexpr int WAND_TOLERANCE_STEP = 5;
constexpr int WAND_MIN_TOLERANCE = 1;

/// The topmost selectable image whose pixels lie under a point, looking through the shapes
/// above it (an outline traced earlier covers the same area).
std::optional<domain::Shape> image_under(const domain::Document& document, domain::Point point) {
    for (const domain::Layer& layer : std::views::reverse(document.layers())) {
        if (layer.visibility != domain::Visibility::Visible ||
            layer.lock != domain::Lock::Unlocked) {
            continue;
        }
        for (const domain::Shape& shape : std::views::reverse(layer.shapes)) {
            const auto* image = std::get_if<domain::ImageGeometry>(&shape.geometry);
            if (image == nullptr || !image->data ||
                shape.visibility != domain::Visibility::Visible ||
                shape.lock != domain::Lock::Unlocked) {
                continue;
            }
            const auto to_pixels = infra::pixels_to_parent(shape, *image).inverted();
            if (!to_pixels) {
                continue;
            }
            const domain::Point pixel = to_pixels->apply(point);
            if (pixel.x >= 0.0 && pixel.y >= 0.0 && pixel.x < image->data->width &&
                pixel.y < image->data->height) {
                return shape;
            }
        }
    }
    return std::nullopt;
}

} // namespace

void MagicWandTool::press(const PointerEvent& event) {
    if (event.button != Qt::LeftButton) {
        return;
    }
    auto& controller = host().controller();
    const auto picked = image_under(controller.document(), event.document);
    if (!picked) {
        controller.inform(QCoreApplication::translate("Tools", "Click inside an image."));
        return;
    }
    const domain::Shape& shape = *picked;
    const auto& image = std::get<domain::ImageGeometry>(shape.geometry);
    const domain::Transform to_parent = infra::pixels_to_parent(shape, image);
    const auto to_pixels = to_parent.inverted();
    if (!to_pixels) {
        return;
    }
    const domain::Point pixel = to_pixels->apply(event.document);
    const domain::Raster raster = infra::raster_of(image.data);
    const domain::Bitmap region = domain::despeckled(
        domain::majority_smoothed(
            domain::region_at(
                raster,
                static_cast<int>(std::floor(pixel.x)),
                static_cast<int>(std::floor(pixel.y)),
                tolerance_)),
        WAND_SPECKLE);
    const auto outline = domain::trace_outline(region, {}, {});
    const auto colour = domain::mean_colour(raster, region);
    if (!outline || outline->empty() || !colour) {
        controller.inform(QCoreApplication::translate("Tools", "Nothing to outline there."));
        return;
    }
    domain::Shape traced;
    traced.geometry = domain::PathGeometry{*outline};
    traced.transform = to_parent;
    traced.style.fill = domain::Color::rgb(colour->red, colour->green, colour->blue);
    traced.style.stroke.reset();
    controller.apply(controller.editor().place_over(
        shape.id,
        {std::move(traced)},
        application::EditAction::Trace,
        application::AnchorFate::Keep));
}

bool MagicWandTool::key(const QKeyEvent& event) {
    switch (event.key()) {
    case Qt::Key_BracketLeft:
        tolerance_ = std::max(WAND_MIN_TOLERANCE, tolerance_ - WAND_TOLERANCE_STEP);
        break;
    case Qt::Key_BracketRight:
        tolerance_ = std::min(domain::MAX_TOLERANCE_PERCENT, tolerance_ + WAND_TOLERANCE_STEP);
        break;
    default:
        return false;
    }
    host().controller().inform(
        QCoreApplication::translate("Tools", "Magic wand tolerance: %1%").arg(tolerance_));
    return true;
}

QString MagicWandTool::hint() const {
    return QCoreApplication::translate(
               "Tools",
               "Magic wand: click an area of an image to outline it as a vector shape. "
               "[ and ] change the tolerance (now %1%).")
        .arg(tolerance_);
}

Qt::CursorShape MagicWandTool::cursor() const {
    return Qt::CrossCursor;
}

// ------------------------------------------------------------------ KnifeTool

void KnifeTool::press(const PointerEvent& event) {
    if (event.button == Qt::LeftButton) {
        start_ = host().snapped(event.document, no_ids());
        current_ = *start_;
    }
}

void KnifeTool::move(const PointerEvent& event) {
    if (!start_) {
        return;
    }
    const domain::Point end = host().snapped(event.document, no_ids());
    current_ = overlay::keeps_straight(event.modifiers) ? overlay::constrained(*start_, end) : end;
    host().refresh();
}

void KnifeTool::release(const PointerEvent& event) {
    if (!start_) {
        return;
    }
    const domain::Point from = *start_;
    move(event);
    start_.reset();
    host().refresh();
    if (QLineF{host().view().to_screen(from), host().view().to_screen(current_)}.length() <
        MIN_DRAG_PX) {
        return;
    }
    auto& controller = host().controller();
    select_touched(controller, domain::Rect::spanning(from, current_));
    controller.apply(controller.editor().cut_selection(from, current_));
}

void KnifeTool::paint(QPainter& painter) const {
    if (!start_) {
        return;
    }
    painter.setPen(overlay::dashed_pen());
    painter.drawLine(host().view().to_screen(*start_), host().view().to_screen(current_));
}

void KnifeTool::cancel() {
    start_.reset();
}

QString KnifeTool::hint() const {
    return QCoreApplication::translate(
        "Tools",
        "Knife: drag a line across shapes to cut them in two. Ctrl or Shift keeps 15° steps.");
}

// ------------------------------------------------------------------ EraserTool

EraserTool::EraserTool(ToolHost& host)
    : Tool(host)
    , size_px_(
          std::clamp(
              QSettings{}.value(QString::fromLatin1(ERASER_SIZE_KEY), ERASER_PX).toDouble(),
              MIN_ERASER_PX,
              MAX_ERASER_PX)) {}

bool EraserTool::key(const QKeyEvent& event) {
    double factor = 1.0;
    switch (event.key()) {
    case Qt::Key_BracketRight:
        factor = ERASER_SIZE_STEP;
        break;
    case Qt::Key_BracketLeft:
        factor = 1.0 / ERASER_SIZE_STEP;
        break;
    default:
        return false;
    }
    size_px_ = std::clamp(size_px_ * factor, MIN_ERASER_PX, MAX_ERASER_PX);
    QSettings{}.setValue(QString::fromLatin1(ERASER_SIZE_KEY), size_px_);
    host().controller().inform(
        QCoreApplication::translate("Tools", "Eraser size: %1 px").arg(std::lround(size_px_)));
    host().refresh();
    return true;
}

void EraserTool::press(const PointerEvent& event) {
    if (event.button == Qt::LeftButton) {
        points_ = {event.document};
    }
}

void EraserTool::move(const PointerEvent& event) {
    hover_ = event.screen;
    if (!points_.empty() && event.buttons.testFlag(Qt::LeftButton) &&
        domain::distance(points_.back(), event.document) >=
            host().view().to_document_length(ERASER_SAMPLE_PX)) {
        points_.push_back(event.document);
    }
    host().refresh();
}

void EraserTool::release(const PointerEvent& event) {
    if (points_.empty()) {
        return;
    }
    points_.push_back(event.document);
    if (points_.size() >= MIN_STROKE_POINTS) {
        domain::SubPath line{points_.front(), {}, domain::Closure::Open};
        for (std::size_t index = 1; index < points_.size(); ++index) {
            line.segments.emplace_back(domain::LineSegment{points_[index]});
        }
        const domain::Path stroke{{line}};
        auto& controller = host().controller();
        auto& editor = controller.editor();
        const domain::Path area = editor.eraser_area(stroke, width());
        std::vector<domain::ShapeId> pictures = editor.pictures_under_eraser(area);
        const auto erased = editor.erase(stroke, width());
        // Pictures are rubbed out apart from the shapes: their pixels alone are no failure.
        if (erased || pictures.empty()) {
            controller.apply(erased);
        }
        if (!pictures.empty()) {
            host().rub_pictures(std::move(pictures), area);
        }
    }
    points_.clear();
    host().refresh();
}

void EraserTool::paint(QPainter& painter) const {
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setPen(overlay::accent_pen());
    const double radius = size_px_ * domain::HALFWAY;
    painter.drawEllipse(hover_, radius, radius);
    if (points_.size() >= MIN_STROKE_POINTS) {
        QPen trail = overlay::accent_pen();
        trail.setWidthF(size_px_);
        trail.setCapStyle(Qt::RoundCap);
        QColor tint = trail.color();
        constexpr int TRAIL_ALPHA = 60;
        tint.setAlpha(TRAIL_ALPHA);
        trail.setColor(tint);
        painter.setPen(trail);
        QPolygonF line;
        for (const domain::Point point : points_) {
            line << host().view().to_screen(point);
        }
        painter.drawPolyline(line);
    }
    painter.restore();
}

void EraserTool::cancel() {
    points_.clear();
}

QString EraserTool::hint() const {
    return QCoreApplication::translate(
        "Tools",
        "Eraser: drag over shapes and pictures to rub out what it covers; ] makes it bigger, "
        "[ smaller.");
}

double EraserTool::width() const {
    return host().view().to_document_length(size_px_);
}

} // namespace borba::draw::ui
