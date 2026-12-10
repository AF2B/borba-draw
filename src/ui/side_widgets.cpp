#include "borba/draw/ui/side_widgets.hpp"

#include <QColorDialog>
#include <QCoreApplication>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QVBoxLayout>
#include <array>
#include <cmath>

#include "borba/draw/domain/usage.hpp"
#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/infra/svg_path_data.hpp"
#include "borba/draw/ui/messages.hpp"
#include "borba/draw/ui/theme.hpp"

namespace borba::draw::ui {

namespace {

/// Ruler steps tried in order; the first whose labels are far enough apart wins.
constexpr std::array RULER_STEPS_MM{
    1.0, 2.0, 5.0, 10.0, 20.0, 50.0, 100.0, 200.0, 500.0, 1000.0, 2000.0, 5000.0};
constexpr double MIN_LABEL_GAP_PX = 60.0;
constexpr int MINOR_TICKS_PER_STEP = 10;
constexpr double MAJOR_TICK_SHARE = 0.55;
constexpr double MINOR_TICK_SHARE = 0.25;
constexpr int LABEL_OFFSET_PX = 3;
constexpr double QUARTER_TURN_DEGREES = 90.0;
constexpr int SWATCH_PX = 22;
/// The overflow chevrons: drawn on a square this wide, in strokes this thick, with this share
/// of the side left free at each edge, and their tips this far down.
constexpr int OVERFLOW_ICON_PX = 16;
constexpr double OVERFLOW_STROKE_PX = 2.0;
constexpr double OVERFLOW_MARGIN_SHARE = 0.2;
constexpr double OVERFLOW_FIRST_CHEVRON_SHARE = 0.15;
constexpr double OVERFLOW_SECOND_CHEVRON_SHARE = 0.45;
constexpr int PALETTE_SPACING_PX = 4;
constexpr int PALETTE_MARGIN_PX = 6;
constexpr int ICON_PX = 32;
/// Colours of the drawing shown under the brand palette, at most.
constexpr std::size_t DOCUMENT_COLOR_LIMIT = 12;
constexpr double ICON_STROKE_PX = 2.0;
constexpr int APP_ICON_PX = 256;
constexpr double APP_ICON_FONT_SHARE = 0.62;
constexpr double APP_ICON_DOT_SHARE = 0.11;

/// A swatch button that tells which mouse button clicked it.
class Swatch final : public QToolButton {
public:
    Swatch(std::optional<domain::Color> color, const QString& name, QWidget* parent)
        : QToolButton(parent)
        , color_(color) {
        setFixedSize(SWATCH_PX, SWATCH_PX);
        const QString hex = color ? QString::fromStdString(color->to_hex()) : QString{};
        setToolTip(hex.isEmpty() ? name : QStringLiteral("%1  %2").arg(name, hex));
    }

    std::function<void(std::optional<domain::Color>, Qt::MouseButton)> on_pick;

protected:
    void paintEvent(QPaintEvent* /*event*/) override {
        QPainter painter{this};
        const QRectF box = QRectF{rect()}.adjusted(0.5, 0.5, -0.5, -0.5);
        painter.fillRect(box, color_ ? theme::qt(*color_) : theme::qt(domain::brand::WHITE));
        if (!color_) {
            QPen cross{theme::qt(domain::brand::DESTRUCTIVE)};
            cross.setWidthF(ICON_STROKE_PX);
            painter.setPen(cross);
            painter.drawLine(box.topLeft(), box.bottomRight());
        }
        painter.setPen(theme::qt(underMouse() ? domain::brand::WHITE : domain::brand::MUTED));
        painter.drawRect(box);
    }

    void mouseReleaseEvent(QMouseEvent* event) override {
        if (rect().contains(event->position().toPoint()) && on_pick) {
            on_pick(color_, event->button());
        }
    }

private:
    std::optional<domain::Color> color_;
};

double ruler_step(double scale) {
    for (const double step : RULER_STEPS_MM) {
        if (step * scale >= MIN_LABEL_GAP_PX) {
            return step;
        }
    }
    return RULER_STEPS_MM.back();
}

/// Tool icons as SVG path data on a 32 × 32 grid: drawing data, kept in one table.
std::string_view icon_path_data(ToolKind kind) {
    switch (kind) {
    case ToolKind::Select:
        return "M9 5 V25 L14 20 L18 28 L21 27 L17 19 H24 Z";
    case ToolKind::Node:
        return "M6 26 C6 16 26 16 26 6 M4 24 h4 v4 h-4 Z M24 4 h4 v4 h-4 Z";
    case ToolKind::Rectangle:
        return "M6 9 H26 V23 H6 Z";
    case ToolKind::Ellipse:
        return "M6 16 A10 7 0 1 0 26 16 A10 7 0 1 0 6 16 Z";
    case ToolKind::Polygon:
        return "M16 5 L27 13 L23 26 H9 L5 13 Z";
    case ToolKind::Line:
        return "M6 26 L26 6";
    case ToolKind::Pen:
        return "M6 26 C6 6 26 26 26 6 M6 6 L26 26";
    case ToolKind::Pencil:
        return "M5 22 C10 8 14 28 18 16 C20 10 24 10 27 14";
    case ToolKind::Text:
        return "M8 8 H24 M16 8 V26";
    case ToolKind::Dimension:
        return "M5 22 H27 M5 18 V26 M27 18 V26 M9 19 L5 22 L9 25 M23 19 L27 22 L23 25 M12 12 H20";
    case ToolKind::Bend:
        return "M4 26 C10 26 12 8 20 8 C24 8 27 11 28 14 M17 5 L20 8 L17 11";
    case ToolKind::Measure:
        return "M4 20 L20 4 L28 12 L12 28 Z M9 15 L12 18 M13 11 L15 13 M17 7 L20 10";
    case ToolKind::Eyedropper:
        return "M22 4 L28 10 L24 14 L18 8 Z M20 12 L8 24 L6 28 L10 26 L22 14";
    case ToolKind::MagicWand:
        return "M5 27 L19 13 M23 3 V9 M20 6 H26 M26 12 L28 14 M16 4 L18 6";
    case ToolKind::Knife:
        return "M5 27 L24 8 L28 4 L27 10 L9 27 Z";
    case ToolKind::Eraser:
        return "M6 22 L18 10 L26 18 L18 26 H10 Z M12 16 L20 24";
    case ToolKind::Pan:
        return "M16 4 V28 M4 16 H28 M12 8 L16 4 L20 8 M12 24 L16 28 L20 24";
    case ToolKind::Zoom:
        return "M5 13 A8 8 0 1 0 21 13 A8 8 0 1 0 5 13 Z M19 19 L27 27";
    }
    return {};
}

QPainterPath icon_shape(ToolKind kind) {
    const auto path = infra::parse_path_data(icon_path_data(kind));
    return path ? infra::to_qt(*path) : QPainterPath{};
}

QPixmap icon_pixmap(ToolKind kind, domain::Color color) {
    QPixmap pixmap{ICON_PX, ICON_PX};
    pixmap.fill(Qt::transparent);
    QPainter painter{&pixmap};
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen{theme::qt(color)};
    pen.setWidthF(ICON_STROKE_PX);
    pen.setJoinStyle(Qt::MiterJoin);
    painter.setPen(pen);
    painter.setBrush(Qt::NoBrush);
    painter.drawPath(icon_shape(kind));
    return pixmap;
}

} // namespace

Ruler::Ruler(domain::Orientation orientation, Canvas& canvas, QWidget* parent)
    : QWidget(parent)
    , orientation_(orientation)
    , canvas_(canvas) {
    setFont(theme::mono_font());
    setCursor(
        orientation_ == domain::Orientation::Horizontal ? Qt::SplitVCursor : Qt::SplitHCursor);
    setToolTip(QCoreApplication::translate("Ruler", "Drag out of the ruler to add a guide"));
    connect(&canvas_, &Canvas::view_changed, this, qOverload<>(&QWidget::update));
    connect(&canvas_, &Canvas::cursor_moved, this, qOverload<>(&QWidget::update));
}

QSize Ruler::sizeHint() const {
    return QSize{THICKNESS_PX, THICKNESS_PX};
}

void Ruler::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter{this};
    painter.fillRect(rect(), theme::qt(domain::brand::POPOVER));
    const bool horizontal = orientation_ == domain::Orientation::Horizontal;
    const ViewTransform& view = canvas_.view();
    const QPoint origin = mapFromGlobal(canvas_.mapToGlobal(QPoint{0, 0}));
    const double length = horizontal ? width() : height();
    const double thickness = horizontal ? height() : width();
    const double shift = horizontal ? origin.x() : origin.y();
    const double step = ruler_step(view.scale());
    const double minor = step / MINOR_TICKS_PER_STEP;
    const auto to_screen = [&](double millimetres) {
        const QPointF point = view.to_screen({millimetres, millimetres});
        return (horizontal ? point.x() : point.y()) + shift;
    };
    const auto to_document = [&](double pixels) {
        const domain::Point point = view.to_document(QPointF{pixels - shift, pixels - shift});
        return horizontal ? point.x : point.y;
    };

    QPen tick{theme::qt(domain::brand::GREY)};
    tick.setCosmetic(true);
    painter.setPen(tick);
    const auto first = static_cast<long>(std::floor(to_document(0.0) / minor));
    const auto last = static_cast<long>(std::ceil(to_document(length) / minor));
    for (long index = first; index <= last; ++index) {
        const double millimetres = static_cast<double>(index) * minor;
        const double position = to_screen(millimetres);
        const bool major = index % MINOR_TICKS_PER_STEP == 0;
        const double reach = thickness * (major ? MAJOR_TICK_SHARE : MINOR_TICK_SHARE);
        if (horizontal) {
            painter.drawLine(QPointF{position, thickness}, QPointF{position, thickness - reach});
        } else {
            painter.drawLine(QPointF{thickness, position}, QPointF{thickness - reach, position});
        }
        if (major) {
            const QString label = QString::number(std::lround(millimetres));
            if (horizontal) {
                painter.drawText(
                    QPointF{
                        position + LABEL_OFFSET_PX,
                        static_cast<double>(painter.fontMetrics().ascent())},
                    label);
            } else {
                painter.save();
                painter.translate(painter.fontMetrics().ascent(), position + LABEL_OFFSET_PX);
                painter.rotate(-QUARTER_TURN_DEGREES);
                painter.translate(-painter.fontMetrics().horizontalAdvance(label), 0);
                painter.drawText(QPointF{}, label);
                painter.restore();
            }
        }
    }
    if (const auto cursor = canvas_.cursor_position()) {
        const double position = to_screen(horizontal ? cursor->x : cursor->y);
        painter.setPen(theme::qt(domain::brand::ELECTRIC_BLUE));
        if (horizontal) {
            painter.drawLine(QPointF{position, 0.0}, QPointF{position, thickness});
        } else {
            painter.drawLine(QPointF{0.0, position}, QPointF{thickness, position});
        }
    }
    painter.setPen(theme::qt(domain::brand::MUTED));
    if (horizontal) {
        painter.drawLine(QPointF{0.0, thickness - 1}, QPointF{length, thickness - 1});
    } else {
        painter.drawLine(QPointF{thickness - 1, 0.0}, QPointF{thickness - 1, length});
    }
}

void Ruler::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        dragging_ = true;
    }
}

void Ruler::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        canvas_.drag_guide(orientation_, event->globalPosition().toPoint());
    }
}

void Ruler::mouseReleaseEvent(QMouseEvent* event) {
    if (dragging_) {
        dragging_ = false;
        canvas_.drop_guide(event->globalPosition().toPoint());
    }
}

PaletteBar::PaletteBar(DocumentController& controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller)
    , document_colors_(new QWidget{this}) {
    setObjectName(QStringLiteral("palette"));
    auto* layout = new QVBoxLayout{this};
    layout->setContentsMargins(
        PALETTE_MARGIN_PX, PALETTE_MARGIN_PX, PALETTE_MARGIN_PX, PALETTE_MARGIN_PX);
    layout->setSpacing(PALETTE_SPACING_PX);
    const auto add = [&](std::optional<domain::Color> color, const QString& name) {
        auto* swatch = new Swatch{color, name, this};
        swatch->on_pick = [this](std::optional<domain::Color> picked, Qt::MouseButton button) {
            apply(picked, button);
        };
        layout->addWidget(swatch);
    };
    add(std::nullopt, QCoreApplication::translate("Palette", "None"));
    for (const domain::brand::Swatch& swatch : domain::brand::SWATCHES) {
        add(swatch.color, messages::describe(swatch.name));
    }
    auto* custom = new QToolButton{this};
    custom->setText(QStringLiteral("+"));
    custom->setFixedSize(SWATCH_PX, SWATCH_PX);
    custom->setToolTip(QCoreApplication::translate("Palette", "Other colour…"));
    connect(custom, &QToolButton::clicked, this, [this] {
        const QColor picked = QColorDialog::getColor(
            Qt::black,
            this,
            QCoreApplication::translate("Palette", "Fill colour"),
            QColorDialog::ShowAlphaChannel);
        if (picked.isValid()) {
            apply(
                domain::Color::rgba(
                    static_cast<std::uint8_t>(picked.red()),
                    static_cast<std::uint8_t>(picked.green()),
                    static_cast<std::uint8_t>(picked.blue()),
                    static_cast<std::uint8_t>(picked.alpha())),
                Qt::LeftButton);
        }
    });
    layout->addWidget(custom);
    auto* used = new QLabel{QCoreApplication::translate("Palette", "DOC"), this};
    used->setFont(theme::mono_font());
    used->setToolTip(QCoreApplication::translate("Palette", "Colours used in this drawing"));
    layout->addWidget(used);
    auto* used_layout = new QVBoxLayout{document_colors_};
    used_layout->setContentsMargins(0, 0, 0, 0);
    used_layout->setSpacing(PALETTE_SPACING_PX);
    layout->addWidget(document_colors_);
    layout->addStretch();
    connect(&controller_, &DocumentController::changed, this, [this] {
        if (controller_.document_changed_since(shown_generation_)) {
            refresh_document_colors();
        }
    });
    refresh_document_colors();
    setToolTip(QCoreApplication::translate("Palette", "Left click: fill · Right click: outline"));
}

void PaletteBar::apply(std::optional<domain::Color> color, Qt::MouseButton button) {
    auto& editor = controller_.editor();
    const bool outline = button == Qt::RightButton;
    if (editor.selection().empty()) {
        auto& style = controller_.defaults().style;
        if (outline) {
            style.stroke = color ? std::optional{domain::Stroke{
                                       *color, style.stroke.value_or(domain::Stroke{}).width}}
                                 : std::nullopt;
        } else {
            style.fill = color;
        }
        controller_.inform(
            QCoreApplication::translate("Palette", "New objects will use this colour."));
        controller_.touch();
        return;
    }
    controller_.apply(outline ? editor.set_stroke_color(color) : editor.set_fill(color));
}

void PaletteBar::refresh_document_colors() {
    const std::vector<domain::Color> colors =
        domain::colors_used(controller_.document(), DOCUMENT_COLOR_LIMIT);
    QLayout* layout = document_colors_->layout();
    while (const QLayoutItem* item = layout->takeAt(0)) {
        delete item->widget();
        delete item;
    }
    for (const domain::Color color : colors) {
        auto* swatch = new Swatch{color, QString{}, document_colors_};
        swatch->on_pick = [this](std::optional<domain::Color> picked, Qt::MouseButton button) {
            apply(picked, button);
        };
        layout->addWidget(swatch);
    }
}

QIcon tool_icon(ToolKind kind) {
    QIcon icon;
    icon.addPixmap(icon_pixmap(kind, theme::ink()), QIcon::Normal);
    icon.addPixmap(icon_pixmap(kind, theme::ink()), QIcon::Active);
    icon.addPixmap(icon_pixmap(kind, domain::brand::WHITE), QIcon::Normal, QIcon::On);
    icon.addPixmap(icon_pixmap(kind, domain::brand::GREY), QIcon::Disabled);
    return icon;
}

QIcon overflow_icon() {
    QPixmap pixmap{OVERFLOW_ICON_PX, OVERFLOW_ICON_PX};
    pixmap.fill(Qt::transparent);
    QPainter painter{&pixmap};
    painter.setRenderHint(QPainter::Antialiasing);
    QPen pen{theme::qt(domain::brand::WHITE), OVERFLOW_STROKE_PX};
    pen.setCapStyle(Qt::SquareCap);
    pen.setJoinStyle(Qt::MiterJoin);
    painter.setPen(pen);
    const double side = OVERFLOW_ICON_PX;
    const double left = side * OVERFLOW_MARGIN_SHARE;
    const double right = side - left;
    const double middle = side / 2.0;
    for (const double top :
         {side * OVERFLOW_FIRST_CHEVRON_SHARE, side * OVERFLOW_SECOND_CHEVRON_SHARE}) {
        const std::array chevron{
            QPointF{left, top}, QPointF{middle, top + (middle - left)}, QPointF{right, top}};
        painter.drawPolyline(chevron.data(), static_cast<int>(chevron.size()));
    }
    painter.end();
    return QIcon{pixmap};
}

QIcon application_icon() {
    QPixmap pixmap{APP_ICON_PX, APP_ICON_PX};
    pixmap.fill(theme::qt(domain::brand::MIDNIGHT));
    QPainter painter{&pixmap};
    painter.setRenderHint(QPainter::Antialiasing);
    QFont font{QString::fromLatin1(theme::SANS_FAMILY)};
    font.setPixelSize(static_cast<int>(APP_ICON_PX * APP_ICON_FONT_SHARE));
    font.setWeight(QFont::Black);
    painter.setFont(font);
    painter.setPen(theme::qt(domain::brand::WHITE));
    painter.drawText(QRect{0, 0, APP_ICON_PX, APP_ICON_PX}, Qt::AlignCenter, QStringLiteral("B"));
    const double dot = APP_ICON_PX * APP_ICON_DOT_SHARE;
    painter.fillRect(
        QRectF{APP_ICON_PX - (2 * dot), APP_ICON_PX - (2 * dot), dot, dot},
        theme::qt(domain::brand::ELECTRIC_BLUE));
    painter.end();
    return QIcon{pixmap};
}

} // namespace borba::draw::ui
