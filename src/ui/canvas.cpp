#include "borba/draw/ui/canvas.hpp"

#include <QCursor>
#include <QMenu>
#include <QMouseEvent>
#include <QPainter>
#include <QRegion>
#include <QWheelEvent>
#include <cmath>

#include "borba/draw/application/scene_changes.hpp"
#include "borba/draw/domain/snap.hpp"
#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/infra/renderer.hpp"
#include "borba/draw/ui/dialogs.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/tools/tools.hpp"

namespace borba::draw::ui {

namespace {

/// Empty pixels kept around the page when it is fitted to the window.
constexpr double FIT_MARGIN_PX = 40.0;
/// A click this close to an outline, in pixels, picks it.
constexpr double PICK_PX = 4.0;
/// Points within this many pixels of a snap line jump onto it.
constexpr double SNAP_PX = 8.0;
/// Outline widths a shape may stick out of its bounds by, markers included.
constexpr double SCENE_REACH_FACTOR = 4.0;
/// Pixels added around every shape's bounds when deciding whether it is in sight.
constexpr double SCENE_PIXEL_MARGIN = 2.0;
/// More changed areas than this after an edit, and the scene is painted afresh.
constexpr std::size_t MAX_PATCHED_AREAS = 512;
/// A patch covering more than this share of the view is painted afresh instead.
constexpr double MAX_PATCHED_SHARE = 0.5;
/// The zoom counts as settled once it has not changed for this long; the scene is then painted
/// sharp. Until then each wheel notch only scales the picture already painted.
constexpr int ZOOM_SETTLE_MS = 150;
/// A pan this close to whole device pixels slides the painted scene instead of repainting it.
constexpr double WHOLE_PIXEL_SLACK = 1e-6;
/// Coordinates closer than this many pixels count as lined up for the dynamic guides.
constexpr double ALIGNED_PX = 0.5;
/// A guide this close to the mouse, in pixels, can be grabbed.
constexpr double GUIDE_PICK_PX = 4.0;
/// Each wheel notch zooms by this factor.
constexpr double WHEEL_ZOOM_STEP = 1.2;
/// Angle delta of one wheel notch, in eighths of a degree.
constexpr double WHEEL_NOTCH = 120.0;
/// Menu and button zoom steps.
constexpr double BUTTON_ZOOM_STEP = 1.5;
/// Grid lines closer than this on screen are thinned out.
constexpr double MIN_GRID_GAP_PX = 8.0;
constexpr double GRID_THINNING_FACTOR = 2.0;
constexpr int GRID_ALPHA = 70;
/// Smallest font of the on-canvas text editor, in pixels, so tiny texts stay legible.
constexpr int MIN_EDITOR_FONT_PX = 6;
/// Room left around the typed text, in pixels.
constexpr int EDITOR_SLACK_PX = 8;

std::size_t index_of(ToolKind kind) {
    return static_cast<std::size_t>(kind);
}

void add_box_lines(domain::SnapField& field, const domain::Rect& box) {
    field.xs.insert(field.xs.end(), {box.min.x, box.center().x, box.max.x});
    field.ys.insert(field.ys.end(), {box.min.y, box.center().y, box.max.y});
}

/// Whether the page shows any lettering (texts, dimension labels): fonts are not safe to use
/// on several threads at once, so such a page is painted on one.
bool has_lettering(const domain::Document& document) {
    const auto lettered = [](this const auto& self, const domain::Shape& shape) -> bool {
        switch (domain::kind_of(shape.geometry)) {
        case domain::ShapeKind::Text:
        case domain::ShapeKind::Dimension:
            return true;
        case domain::ShapeKind::Group:
            return std::ranges::any_of(
                std::get<domain::GroupGeometry>(shape.geometry).children, self);
        case domain::ShapeKind::Rectangle:
        case domain::ShapeKind::Ellipse:
        case domain::ShapeKind::Polygon:
        case domain::ShapeKind::Path:
        case domain::ShapeKind::Image:
            return false;
        }
        return false;
    };
    return std::ranges::any_of(document.layers(), [&lettered](const domain::Layer& layer) {
        return std::ranges::any_of(layer.shapes, lettered);
    });
}

} // namespace

Canvas::Canvas(DocumentController& controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller)
    , zoom_settled_(new QTimer{this})
    , text_editor_(new QPlainTextEdit{this}) {
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    setAttribute(Qt::WA_OpaquePaintEvent);
    setMinimumSize(1, 1);
    for (const ToolKind kind : ALL_TOOLS) {
        tools_.at(index_of(kind)) = make_tool(kind, *this);
    }
    setCursor(active_tool().cursor());
    connect(&controller_, &DocumentController::changed, this, [this] { update(); });
    zoom_settled_->setSingleShot(true);
    zoom_settled_->setInterval(ZOOM_SETTLE_MS);
    connect(zoom_settled_, &QTimer::timeout, this, [this] {
        sharpen_ = true;
        update();
    });
    text_editor_->hide();
    text_editor_->setFrameShape(QFrame::NoFrame);
    text_editor_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    text_editor_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    text_editor_->setLineWrapMode(QPlainTextEdit::NoWrap);
    text_editor_->document()->setDocumentMargin(0);
    text_editor_->setStyleSheet(QStringLiteral(
                                    "QPlainTextEdit { background: transparent; color: %1; border: "
                                    "1px dashed %2; padding: 0px; }")
                                    .arg(
                                        theme::qt(domain::brand::MIDNIGHT).name(),
                                        theme::qt(domain::brand::ELECTRIC_BLUE).name()));
    text_editor_->installEventFilter(this);
    connect(text_editor_, &QPlainTextEdit::textChanged, this, &Canvas::fit_text_editor);
}

Canvas::~Canvas() = default;

void Canvas::set_tool(ToolKind kind) {
    if (kind == active_ && !placement_) {
        return;
    }
    active_tool().cancel();
    retired_placement_ = std::move(placement_);
    clear_preview();
    active_ = kind;
    setCursor(active_tool().cursor());
    controller_.inform(active_tool().hint());
    Q_EMIT tool_changed(kind);
    update();
}

void Canvas::begin_placement(std::vector<PendingPlacement> pending) {
    if (pending.empty()) {
        return;
    }
    begin_override(std::make_unique<PlaceTool>(*this, std::move(pending)));
}

void Canvas::begin_points(std::size_t count, QString prompt, PointsPicked picked) {
    begin_override(
        std::make_unique<PickPointsTool>(*this, count, std::move(prompt), std::move(picked)));
}

void Canvas::begin_area(AreaShape shape, QString prompt, PointsPicked picked) {
    begin_override(
        std::make_unique<PickAreaTool>(*this, shape, std::move(prompt), std::move(picked)));
}

void Canvas::begin_envelope() {
    begin_override(std::make_unique<EnvelopeTool>(*this));
}

void Canvas::begin_override(std::unique_ptr<Tool> tool) {
    active_tool().cancel();
    clear_preview();
    retired_placement_ = std::move(placement_);
    placement_ = std::move(tool);
    setCursor(active_tool().cursor());
    controller_.inform(active_tool().hint());
    setFocus();
    update();
}

void Canvas::set_settings(const CanvasSettings& settings) {
    settings_ = settings;
    update();
}

void Canvas::fit_page() {
    set_view(ViewTransform::fitting(controller_.document().page().rect(), size(), FIT_MARGIN_PX));
}

void Canvas::fit_selection() {
    if (const auto bounds = controller_.editor().selection_bounds()) {
        zoom_to(*bounds);
    }
}

void Canvas::zoom_in() {
    set_view(view_.zoomed(rect().center(), BUTTON_ZOOM_STEP));
}

void Canvas::zoom_out() {
    set_view(view_.zoomed(rect().center(), 1.0 / BUTTON_ZOOM_STEP));
}

void Canvas::zoom_actual() {
    set_view(view_.zoomed(rect().center(), 1.0 / view_.zoom()));
}

void Canvas::drag_guide(domain::Orientation orientation, QPoint global) {
    const domain::Point point = snapped(view_.to_document(mapFromGlobal(global)), {});
    const double position = orientation == domain::Orientation::Horizontal ? point.y : point.x;
    pending_guide_ = domain::Guide{orientation, position};
    update();
}

void Canvas::drop_guide(QPoint global) {
    if (pending_guide_ && inside(mapFromGlobal(global))) {
        controller_.apply(controller_.editor().add_guide(*pending_guide_));
    }
    pending_guide_.reset();
    update();
}

DocumentController& Canvas::controller() {
    return controller_;
}

const ViewTransform& Canvas::view() const {
    return view_;
}

void Canvas::set_view(const ViewTransform& view) {
    view_ = view;
    update();
    Q_EMIT view_changed();
}

void Canvas::show_preview(domain::Document preview) {
    shapes_preview_.clear();
    preview_ = std::move(preview);
    update();
}

void Canvas::show_shapes_preview(std::vector<domain::Shape> replacements) {
    preview_.reset();
    shapes_preview_ = std::move(replacements);
    update();
}

void Canvas::rub_pictures(std::vector<domain::ShapeId> pictures, domain::Path area) {
    Q_EMIT pictures_rubbed(std::move(pictures), std::move(area));
}

void Canvas::show_guide_preview(std::size_t index, domain::Guide guide) {
    moved_guide_ = {index, guide};
    update();
}

void Canvas::clear_preview() {
    preview_.reset();
    shapes_preview_.clear();
    moved_guide_.reset();
    update();
}

void Canvas::refresh() {
    update();
}

domain::Point Canvas::snapped(domain::Point point, std::span<const domain::ShapeId> ignored) const {
    const domain::Point result =
        domain::snap_point(point, snap_targets(ignored).field, snap_threshold());
    track_alignment(domain::Rect{result, result}, ignored);
    return result;
}

domain::Vector Canvas::snapped_offset(
    const domain::Rect& box,
    domain::Vector offset,
    std::span<const domain::ShapeId> ignored) const {
    const domain::Vector result =
        domain::snap_offset(box, offset, snap_targets(ignored).field, snap_threshold());
    track_alignment(domain::Rect{box.min + result, box.max + result}, ignored);
    return result;
}

void Canvas::track_alignment(
    const domain::Rect& box, std::span<const domain::ShapeId> ignored) const {
    alignment_.clear();
    if (settings_.smart_guides) {
        alignment_ = domain::alignment_lines(
            box, snap_targets(ignored).boxes, view_.to_document_length(ALIGNED_PX));
    }
}

double Canvas::pick_tolerance() const {
    return view_.to_document_length(PICK_PX);
}

std::optional<std::size_t> Canvas::guide_at(QPointF screen) const {
    if (!settings_.show_guides) {
        return std::nullopt;
    }
    const auto guides = controller_.document().guides();
    for (std::size_t index = 0; index < guides.size(); ++index) {
        const domain::Guide& guide = guides[index];
        const domain::Point on_line{guide.position, guide.position};
        const QPointF line = view_.to_screen(on_line);
        const double gap = guide.orientation == domain::Orientation::Horizontal
                               ? std::abs(line.y() - screen.y())
                               : std::abs(line.x() - screen.x());
        if (gap <= GUIDE_PICK_PX) {
            return index;
        }
    }
    return std::nullopt;
}

bool Canvas::inside(QPointF screen) const {
    return QRectF{rect()}.contains(screen);
}

std::optional<TextEntry> Canvas::ask_text(const TextEntry& initial) {
    return TextDialog::ask(this, initial);
}

void Canvas::set_cursor(Qt::CursorShape cursor) {
    setCursor(cursor);
}

void Canvas::activate_tool(ToolKind kind) {
    set_tool(kind);
}

void Canvas::popup(std::vector<MenuEntry> entries) {
    QMenu menu{this};
    for (MenuEntry& entry : entries) {
        const QAction* action = menu.addAction(entry.text);
        connect(action, &QAction::triggered, this, std::move(entry.action));
    }
    menu.exec(QCursor::pos());
}

void Canvas::edit_text(std::optional<domain::ShapeId> existing, domain::Point origin) {
    commit_text();
    TextSession session{existing, origin, controller_.defaults().font, {}};
    QString content;
    if (existing) {
        const auto found = controller_.document().find(*existing);
        if (!found) {
            return;
        }
        const auto* text = std::get_if<domain::TextGeometry>(&found->get().geometry);
        if (text == nullptr) {
            return;
        }
        session.origin = found->get().transform.apply(text->origin);
        session.font = text->font;
        session.layout = text->layout;
        content = QString::fromStdString(text->content);
        // The text being typed is left out of the painted drawing, which is otherwise reused:
        // every key and every blink of the caret repaints under the editor.
        typing_over_ = *existing;
        update();
    }
    QFont font{QString::fromStdString(session.font.family)};
    font.setPixelSize(
        std::max(
            MIN_EDITOR_FONT_PX,
            static_cast<int>(
                std::lround(session.font.size_pt * domain::MM_PER_POINT * view_.scale()))));
    font.setBold(session.font.weight == domain::FontWeight::Bold);
    font.setItalic(session.font.slant == domain::FontSlant::Italic);
    text_session_ = session;
    text_editor_->setFont(font);
    text_editor_->setPlainText(content);
    text_editor_->move(view_.to_screen(session.origin).toPoint());
    fit_text_editor();
    text_editor_->show();
    text_editor_->setFocus();
    text_editor_->selectAll();
    controller_.inform(tr("Type the text; Ctrl+Enter or a click outside finishes, Esc cancels."));
}

void Canvas::commit_text() {
    finish_text(TextOutcome::Keep);
}

void Canvas::finish_text(TextOutcome outcome) {
    if (!text_session_) {
        return;
    }
    const TextSession session = *text_session_;
    text_session_.reset();
    const QString content = text_editor_->toPlainText();
    text_editor_->hide();
    typing_over_.reset();
    clear_preview();
    setFocus();
    switch (outcome) {
    case TextOutcome::Discard:
        return;
    case TextOutcome::Keep:
        break;
    }
    auto& editor = controller_.editor();
    if (session.id) {
        if (content.trimmed().isEmpty()) {
            editor.select({*session.id});
            controller_.apply(editor.remove_selection());
            return;
        }
        controller_.apply(editor.set_text(*session.id, content.toStdString(), session.font));
        return;
    }
    if (content.trimmed().isEmpty()) {
        return;
    }
    domain::Shape shape;
    shape.geometry = domain::TextGeometry{
        session.origin, content.toStdString(), session.font, {}, session.layout, std::nullopt};
    shape.style.fill =
        controller_.defaults().style.fill.value_or(domain::Paint{domain::brand::BLACK});
    shape.style.stroke.reset();
    controller_.apply(editor.add(std::move(shape)));
}

void Canvas::fit_text_editor() {
    const QFontMetrics metrics{text_editor_->font()};
    const QStringList lines = text_editor_->toPlainText().split(QLatin1Char('\n'));
    int widest = metrics.horizontalAdvance(QStringLiteral("M"));
    for (const QString& line : lines) {
        widest = std::max(widest, metrics.horizontalAdvance(line));
    }
    text_editor_->resize(
        widest + EDITOR_SLACK_PX,
        (metrics.lineSpacing() * static_cast<int>(lines.size())) + EDITOR_SLACK_PX);
}

bool Canvas::eventFilter(QObject* watched, QEvent* event) {
    if (watched != text_editor_) {
        return QWidget::eventFilter(watched, event);
    }
    if (event->type() == QEvent::FocusOut) {
        commit_text();
        return false;
    }
    if (event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        if (key->key() == Qt::Key_Escape) {
            finish_text(TextOutcome::Discard);
            return true;
        }
        const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
        if (enter && key->modifiers().testFlag(Qt::ControlModifier)) {
            commit_text();
            return true;
        }
    }
    return QWidget::eventFilter(watched, event);
}

void Canvas::zoom_to(const domain::Rect& area) {
    set_view(ViewTransform::fitting(area, size(), FIT_MARGIN_PX));
}

void Canvas::paintEvent(QPaintEvent* /*event*/) {
    QPainter painter{this};
    painter.fillRect(rect(), theme::qt(theme::desk()));
    const domain::Document& document = shown();

    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(view_.qt());
    infra::paint_paper(painter, document.page());
    painter.restore();

    paint_grid(painter);

    if (preview_) {
        painter.save();
        painter.setRenderHint(QPainter::Antialiasing);
        painter.setTransform(view_.qt());
        if (settings_.wireframe) {
            infra::paint_wireframe(painter, document);
        } else {
            infra::paint_layers(painter, document);
        }
        painter.restore();
    } else {
        paint_scene(painter);
    }

    QPen border{theme::qt(domain::brand::MUTED)};
    border.setCosmetic(true);
    painter.setPen(border);
    painter.setBrush(Qt::NoBrush);
    painter.drawRect(
        QRectF{
            view_.to_screen({}),
            view_.to_screen({document.page().width(), document.page().height()})});

    paint_guides(painter);
    paint_alignment(painter);
    active_tool().paint(painter);
}

void Canvas::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (!fitted_ && isVisible()) {
        fit_page();
        fitted_ = true;
    }
    Q_EMIT view_changed();
}

void Canvas::showEvent(QShowEvent* event) {
    QWidget::showEvent(event);
    if (!fitted_) {
        fit_page();
        fitted_ = true;
    }
}

void Canvas::mousePressEvent(QMouseEvent* event) {
    setFocus();
    if (event->button() == Qt::MiddleButton || (space_held_ && event->button() == Qt::LeftButton)) {
        pan_from_ = event->position();
        setCursor(Qt::ClosedHandCursor);
        return;
    }
    active_tool().press(pointer(*event));
}

void Canvas::contextMenuEvent(QContextMenuEvent* event) {
    // Only the Pick tool: the others give the right button a job of their own.
    if (placement_ || active_ != ToolKind::Select || text_session_) {
        return;
    }
    // The menu is about what was clicked: a shape outside the selection becomes the
    // selection, and empty space outside it clears it.
    if (event->reason() == QContextMenuEvent::Mouse) {
        auto& editor = controller_.editor();
        const domain::Point point = view_.to_document(QPointF{event->pos()});
        const auto hit = editor.index().shape_at(point, pick_tolerance());
        const std::optional<domain::Rect> area = editor.selection_bounds();
        if (hit && !editor.selection().contains(*hit)) {
            editor.select({*hit});
            controller_.touch();
        } else if (!hit && (!area || !area->contains(point))) {
            editor.clear_selection();
            controller_.touch();
        }
    }
    Q_EMIT context_menu_requested(event->globalPos());
}

void Canvas::mouseMoveEvent(QMouseEvent* event) {
    alignment_.clear();
    cursor_position_ = view_.to_document(event->position());
    Q_EMIT cursor_moved();
    if (pan_from_) {
        set_view(view_.panned(event->position() - *pan_from_));
        pan_from_ = event->position();
        return;
    }
    active_tool().move(pointer(*event));
}

void Canvas::mouseReleaseEvent(QMouseEvent* event) {
    if (pan_from_) {
        pan_from_.reset();
        setCursor(space_held_ ? Qt::OpenHandCursor : active_tool().cursor());
        return;
    }
    active_tool().release(pointer(*event));
    alignment_.clear();
    update();
}

void Canvas::mouseDoubleClickEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        active_tool().double_click(pointer(*event));
    }
}

void Canvas::wheelEvent(QWheelEvent* event) {
    const QPointF notches = QPointF{event->angleDelta()} / WHEEL_NOTCH;
    if (event->modifiers().testFlag(Qt::ShiftModifier)) {
        // Some systems turn Shift+wheel into a sideways turn of their own: either way, sideways.
        set_view(view_.panned({(notches.y() + notches.x()) * WHEEL_NOTCH, 0.0}));
    } else if (event->modifiers().testFlag(Qt::ControlModifier)) {
        set_view(view_.panned({notches.x() * WHEEL_NOTCH, notches.y() * WHEEL_NOTCH}));
    } else {
        // A tilted wheel or a sideways swipe on a touchpad scrolls sideways; up and down zooms.
        ViewTransform next = view_.panned({notches.x() * WHEEL_NOTCH, 0.0});
        if (notches.y() != 0.0) {
            next = next.zoomed(event->position(), std::pow(WHEEL_ZOOM_STEP, notches.y()));
        }
        set_view(next);
    }
    event->accept();
}

void Canvas::keyPressEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        space_held_ = true;
        setCursor(Qt::OpenHandCursor);
        return;
    }
    if (!active_tool().key(*event)) {
        QWidget::keyPressEvent(event);
    }
}

void Canvas::keyReleaseEvent(QKeyEvent* event) {
    if (event->key() == Qt::Key_Space && !event->isAutoRepeat()) {
        space_held_ = false;
        setCursor(active_tool().cursor());
        return;
    }
    QWidget::keyReleaseEvent(event);
}

void Canvas::focusOutEvent(QFocusEvent* event) {
    // Space let go in another window never reaches the canvas: without this the left button
    // would go on panning instead of drawing.
    if (space_held_) {
        space_held_ = false;
        setCursor(active_tool().cursor());
    }
    QWidget::focusOutEvent(event);
}

void Canvas::leaveEvent(QEvent* event) {
    alignment_.clear();
    update();
    cursor_position_.reset();
    Q_EMIT cursor_moved();
    QWidget::leaveEvent(event);
}

PointerEvent Canvas::pointer(const QMouseEvent& event) const {
    return PointerEvent{
        view_.to_document(event.position()),
        event.position(),
        event.button(),
        event.buttons(),
        event.modifiers()};
}

Tool& Canvas::active_tool() const {
    if (placement_) {
        return *placement_;
    }
    return *tools_.at(index_of(active_));
}

const Canvas::SnapTargets& Canvas::snap_targets(std::span<const domain::ShapeId> ignored) const {
    std::vector<std::uint64_t> moving;
    moving.reserve(ignored.size());
    for (const domain::ShapeId id : ignored) {
        moving.push_back(id.value);
    }
    std::ranges::sort(moving);
    const std::uint64_t generation = controller_.editor().generation();
    if (snap_targets_ && snap_targets_->generation == generation &&
        snap_targets_->ignored == moving && snap_targets_->settings == settings_) {
        return *snap_targets_;
    }

    SnapTargets targets{generation, std::move(moving), settings_, {}, {}};
    const domain::Document& document = controller_.document();
    const auto entries = controller_.editor().index().entries();
    targets.boxes.reserve(entries.size());
    for (const application::ShapeIndex::Entry& entry : entries) {
        if (!std::ranges::binary_search(targets.ignored, entry.id.value)) {
            targets.boxes.push_back(entry.bounds);
        }
    }
    domain::SnapField& field = targets.field;
    if (settings_.snap_to_grid) {
        field.grid_spacing = settings_.grid_spacing;
    }
    if (settings_.snap_to_guides && settings_.show_guides) {
        for (const domain::Guide& guide : document.guides()) {
            auto& lines =
                guide.orientation == domain::Orientation::Horizontal ? field.ys : field.xs;
            lines.push_back(guide.position);
        }
    }
    if (settings_.snap_to_objects || settings_.smart_guides) {
        add_box_lines(field, document.page().rect());
        for (const domain::Rect& box : targets.boxes) {
            add_box_lines(field, box);
        }
    }
    snap_targets_ = std::move(targets);
    return *snap_targets_;
}

void Canvas::paint_scene(QPainter& painter) {
    std::vector<std::uint64_t> excluded;
    excluded.reserve(shapes_preview_.size() + 1);
    for (const domain::Shape& shape : shapes_preview_) {
        excluded.push_back(shape.id.value);
    }
    if (typing_over_) {
        excluded.push_back(typing_over_->value);
    }
    std::ranges::sort(excluded);
    SceneKey key{
        controller_.editor().generation(),
        view_.qt(),
        size(),
        devicePixelRatioF(),
        settings_.wireframe,
        std::move(excluded)};
    if (!scene_key_ || *scene_key_ != key) {
        if (preview_zoom(painter, key)) {
            paint_dragged(painter);
            return;
        }
        sharpen_ = false;
        if (!scroll_scene(key) && !patch_scene(key)) {
            render_scene(key.excluded);
        }
        scene_key_ = std::move(key);
        scene_document_ = controller_.document();
    }
    painter.drawImage(QPointF{}, scene_);
    paint_dragged(painter);
}

void Canvas::paint_dragged(QPainter& painter) const {
    if (shapes_preview_.empty()) {
        return;
    }
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.setTransform(view_.qt());
    for (const domain::Shape& shape : shapes_preview_) {
        if (settings_.wireframe) {
            infra::paint_wireframe_shape(painter, shape);
        } else {
            infra::paint_shape(painter, shape);
        }
    }
    painter.restore();
}

void Canvas::render_scene(const std::vector<std::uint64_t>& excluded) {
    const qreal ratio = devicePixelRatioF();
    scene_ = QImage{(QSizeF{size()} * ratio).toSize(), QImage::Format_ARGB32_Premultiplied};
    scene_.setDevicePixelRatio(ratio);
    scene_.fill(Qt::transparent);
    // Built here, on this thread: the painting threads only read it.
    const application::ShapeIndex& index = controller_.editor().index();
    const int threads = has_lettering(controller_.document()) ? 1 : infra::painting_threads();
    infra::paint_in_strips(scene_, threads, [&](QPainter& painter, const QRegion& strip) {
        paint_scene_shapes(painter, index, excluded, strip);
    });
}

bool Canvas::preview_zoom(QPainter& painter, const SceneKey& key) {
    if (sharpen_ || !scene_key_ || scene_key_->generation != key.generation ||
        scene_key_->size != key.size || scene_key_->ratio != key.ratio ||
        scene_key_->wireframe != key.wireframe || scene_key_->excluded != key.excluded ||
        (scene_key_->view.m11() == key.view.m11() && scene_key_->view.m22() == key.view.m22())) {
        return false;
    }
    bool invertible = false;
    const QTransform painted_to_page = scene_key_->view.inverted(&invertible);
    if (!invertible) {
        return false;
    }
    // The scene stays as painted (its key too): every further notch scales the same picture.
    painter.save();
    painter.setTransform(painted_to_page * key.view);
    painter.drawImage(QPointF{}, scene_);
    painter.restore();
    zoom_settled_->start();
    return true;
}

bool Canvas::scroll_scene(const SceneKey& key) {
    if (!scene_key_ || scene_key_->generation != key.generation || scene_key_->size != key.size ||
        scene_key_->ratio != key.ratio || scene_key_->wireframe != key.wireframe ||
        scene_key_->excluded != key.excluded) {
        return false;
    }
    const QTransform& before = scene_key_->view;
    const QTransform& after = key.view;
    if (before.m11() != after.m11() || before.m12() != after.m12() || before.m21() != after.m21() ||
        before.m22() != after.m22()) {
        return false;
    }
    // Whole device pixels only: sliding by a fraction would resample, and blur, the picture.
    const QPointF shift{
        (after.dx() - before.dx()) * key.ratio, (after.dy() - before.dy()) * key.ratio};
    const QPoint pixels = shift.toPoint();
    if (std::abs(shift.x() - pixels.x()) > WHOLE_PIXEL_SLACK ||
        std::abs(shift.y() - pixels.y()) > WHOLE_PIXEL_SLACK ||
        std::abs(pixels.x()) >= scene_.width() || std::abs(pixels.y()) >= scene_.height()) {
        return false;
    }
    const QImage previous = std::exchange(scene_, QImage{scene_.size(), scene_.format()});
    scene_.setDevicePixelRatio(key.ratio);
    scene_.fill(Qt::transparent);
    QPainter scene{&scene_};
    scene.setCompositionMode(QPainter::CompositionMode_Source);
    const QPointF slide = QPointF{pixels} / key.ratio;
    scene.drawImage(slide, previous);
    scene.setCompositionMode(QPainter::CompositionMode_SourceOver);
    const QRegion uncovered = QRegion{rect()} - QRegion{rect().translated(slide.toPoint())};
    if (!uncovered.isEmpty()) {
        scene.setClipRegion(uncovered);
        paint_scene_shapes(scene, controller_.editor().index(), key.excluded, uncovered);
    }
    return true;
}

bool Canvas::patch_scene(const SceneKey& key) {
    if (!scene_key_ || !scene_document_ || scene_key_->view != key.view ||
        scene_key_->size != key.size || scene_key_->ratio != key.ratio ||
        scene_key_->wireframe != key.wireframe) {
        return false;
    }
    const auto areas = application::repainted_areas(
        *scene_document_, scene_key_->excluded, controller_.document(), key.excluded);
    if (!areas || areas->size() > MAX_PATCHED_AREAS) {
        return false;
    }
    const double pixel = view_.to_document_length(1.0);
    QRegion damaged;
    for (const application::PaintedArea& area : *areas) {
        const domain::Rect grown =
            area.bounds.inflated((SCENE_REACH_FACTOR * area.reach) + (SCENE_PIXEL_MARGIN * pixel));
        damaged += view_.qt().mapRect(infra::to_qt(grown)).toAlignedRect();
    }
    damaged &= rect();
    const QRect box = damaged.boundingRect();
    // Past this share of the view, one full repaint costs about the same and is simpler.
    if (static_cast<double>(box.width()) * box.height() > MAX_PATCHED_SHARE * width() * height()) {
        return false;
    }
    if (damaged.isEmpty()) {
        return true;
    }
    QPainter scene{&scene_};
    scene.setClipRegion(damaged);
    scene.setCompositionMode(QPainter::CompositionMode_Source);
    scene.fillRect(box, Qt::transparent);
    scene.setCompositionMode(QPainter::CompositionMode_SourceOver);
    paint_scene_shapes(scene, controller_.editor().index(), key.excluded, damaged);
    return true;
}

void Canvas::paint_scene_shapes(
    QPainter& scene,
    const application::ShapeIndex& index,
    const std::vector<std::uint64_t>& excluded,
    const QRegion& areas) const {
    // Dragged (shown by the preview) or landing outside `areas`: not painted. Markers and
    // outlines stick out of the bounds, hence the generous margin.
    const auto include = [&](const domain::Shape& shape, const QTransform& to_device) {
        if (std::ranges::binary_search(excluded, shape.id.value)) {
            return false;
        }
        const application::ShapeIndex::Measure* measure = index.measure_of(shape);
        if (measure == nullptr) {
            return true;
        }
        const double margin =
            (SCENE_REACH_FACTOR * measure->reach * std::sqrt(std::abs(to_device.determinant()))) +
            SCENE_PIXEL_MARGIN;
        const QRectF box = to_device.mapRect(infra::to_qt(measure->bounds))
                               .adjusted(-margin, -margin, margin, margin);
        return areas.intersects(box.toAlignedRect());
    };
    scene.setRenderHint(QPainter::Antialiasing);
    scene.setTransform(view_.qt(), true);
    if (settings_.wireframe) {
        infra::paint_wireframe(scene, controller_.document(), include);
    } else {
        infra::paint_layers(scene, controller_.document(), include);
    }
}

void Canvas::paint_alignment(QPainter& painter) const {
    if (alignment_.empty()) {
        return;
    }
    QPen pen{theme::qt(domain::brand::ELECTRIC_BLUE)};
    pen.setCosmetic(true);
    pen.setStyle(Qt::DashLine);
    painter.save();
    painter.setPen(pen);
    for (const domain::AlignmentLine& line : alignment_) {
        painter.drawLine(view_.to_screen(line.from), view_.to_screen(line.to));
    }
    painter.restore();
}

double Canvas::snap_threshold() const {
    return view_.to_document_length(SNAP_PX);
}

const domain::Document& Canvas::shown() const {
    return preview_ ? *preview_ : controller_.document();
}

void Canvas::paint_grid(QPainter& painter) const {
    if (!settings_.show_grid || settings_.grid_spacing <= 0.0) {
        return;
    }
    double spacing = settings_.grid_spacing;
    while (spacing * view_.scale() < MIN_GRID_GAP_PX) {
        spacing *= GRID_THINNING_FACTOR;
    }
    const domain::Point top_left = view_.to_document(QPointF{0.0, 0.0});
    const domain::Point bottom_right =
        view_.to_document(QPointF{static_cast<double>(width()), static_cast<double>(height())});
    QColor line = theme::qt(domain::brand::GREY);
    line.setAlpha(GRID_ALPHA);
    QPen pen{line};
    pen.setCosmetic(true);
    painter.setPen(pen);
    const auto first_column = static_cast<long>(std::floor(top_left.x / spacing));
    const auto last_column = static_cast<long>(std::ceil(bottom_right.x / spacing));
    for (long column = first_column; column <= last_column; ++column) {
        const double screen_x = view_.to_screen({static_cast<double>(column) * spacing, 0.0}).x();
        painter.drawLine(QPointF{screen_x, 0.0}, QPointF{screen_x, static_cast<double>(height())});
    }
    const auto first_row = static_cast<long>(std::floor(top_left.y / spacing));
    const auto last_row = static_cast<long>(std::ceil(bottom_right.y / spacing));
    for (long row = first_row; row <= last_row; ++row) {
        const double screen_y = view_.to_screen({0.0, static_cast<double>(row) * spacing}).y();
        painter.drawLine(QPointF{0.0, screen_y}, QPointF{static_cast<double>(width()), screen_y});
    }
}

void Canvas::paint_guides(QPainter& painter) const {
    QPen pen{theme::qt(domain::brand::ELECTRIC_BLUE)};
    pen.setCosmetic(true);
    painter.setPen(pen);
    const auto draw = [&](const domain::Guide& guide) {
        const QPointF line = view_.to_screen({guide.position, guide.position});
        switch (guide.orientation) {
        case domain::Orientation::Horizontal:
            painter.drawLine(
                QPointF{0.0, line.y()}, QPointF{static_cast<double>(width()), line.y()});
            break;
        case domain::Orientation::Vertical:
            painter.drawLine(
                QPointF{line.x(), 0.0}, QPointF{line.x(), static_cast<double>(height())});
            break;
        }
    };
    if (settings_.show_guides) {
        const auto guides = shown().guides();
        for (std::size_t index = 0; index < guides.size(); ++index) {
            draw(
                moved_guide_ && moved_guide_->first == index ? moved_guide_->second
                                                             : guides[index]);
        }
    }
    if (pending_guide_) {
        draw(*pending_guide_);
    }
}

} // namespace borba::draw::ui
