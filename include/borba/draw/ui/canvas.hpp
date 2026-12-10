#pragma once

#include <QImage>
#include <QPlainTextEdit>
#include <QRegion>
#include <QTimer>
#include <QTransform>
#include <QWidget>
#include <array>
#include <memory>
#include <optional>

#include "borba/draw/domain/snap.hpp"
#include "borba/draw/ui/document_controller.hpp"
#include "borba/draw/ui/tools/tool.hpp"
#include "borba/draw/ui/view.hpp"

namespace borba::draw::ui {

/// What the canvas shows and what new points snap to.
struct CanvasSettings {
    /// Spacing of a new document grid, in millimetres.
    static constexpr double DEFAULT_GRID_MM = 5.0;

    bool show_grid = false;
    bool show_guides = true;
    bool snap_to_grid = false;
    bool snap_to_guides = true;
    bool snap_to_objects = true;
    /// Shows dynamic guides where the moving or drawn object lines up with others, and snaps
    /// to them.
    bool smart_guides = true;
    /// Shows outlines only: no fills, strokes or pictures.
    bool wireframe = false;
    double grid_spacing = DEFAULT_GRID_MM;

    friend bool operator==(const CanvasSettings&, const CanvasSettings&) = default;
};

/// The drawing area: paints the page and the document, routes input to the active tool.
class Canvas final : public QWidget, public ToolHost {
    Q_OBJECT

public:
    /// @param controller the document shown, outliving the canvas
    /// @param parent the owning widget
    explicit Canvas(DocumentController& controller, QWidget* parent = nullptr);

    ~Canvas() override;
    Canvas(const Canvas&) = delete;
    Canvas& operator=(const Canvas&) = delete;
    Canvas(Canvas&&) = delete;
    Canvas& operator=(Canvas&&) = delete;

    [[nodiscard]] ToolKind tool() const {
        return active_;
    }

    /// @param kind the tool that takes over
    void set_tool(ToolKind kind);

    /// Hands the mouse to a placement of imported files until they are all placed.
    /// @param pending the files to place
    void begin_placement(std::vector<PendingPlacement> pending);

    /// Hands the mouse to the picking of `count` points; `picked` gets them, in page
    /// coordinates, once the last one is clicked.
    /// @param count points to pick
    /// @param prompt what the status bar asks for; `%1` is the number of the next point
    /// @param picked what happens with the points
    void begin_points(std::size_t count, QString prompt, PointsPicked picked);

    /// Hands the mouse to the dragging of an area; `picked` gets its outline, in page
    /// coordinates, once the mouse is let go.
    /// @param shape rectangle or lasso
    /// @param prompt what the status bar asks for
    /// @param picked what happens with the outline
    void begin_area(AreaShape shape, QString prompt, PointsPicked picked);

    /// Hands the mouse to an envelope around the selection.
    void begin_envelope();

    [[nodiscard]] const CanvasSettings& settings() const {
        return settings_;
    }

    /// @param settings what to show and snap to
    void set_settings(const CanvasSettings& settings);

    void fit_page();
    void fit_selection();
    void zoom_in();
    void zoom_out();
    void zoom_actual();

    /// Where the mouse last was, in document coordinates.
    [[nodiscard]] std::optional<domain::Point> cursor_position() const {
        return cursor_position_;
    }

    /// A guide is being dragged out of a ruler.
    /// @param orientation horizontal from the top ruler, vertical from the left one
    /// @param global the mouse, in global coordinates
    void drag_guide(domain::Orientation orientation, QPoint global);

    /// The guide dragged out of a ruler was let go.
    /// @param global the mouse, in global coordinates
    void drop_guide(QPoint global);

    // ToolHost
    DocumentController& controller() override;
    [[nodiscard]] const ViewTransform& view() const override;
    void set_view(const ViewTransform& view) override;
    void show_preview(domain::Document preview) override;
    void show_shapes_preview(std::vector<domain::Shape> replacements) override;
    void show_guide_preview(std::size_t index, domain::Guide guide) override;
    void rub_pictures(std::vector<domain::ShapeId> pictures, domain::Path area) override;
    void clear_preview() override;
    void refresh() override;
    [[nodiscard]] domain::Point
    snapped(domain::Point point, std::span<const domain::ShapeId> ignored) const override;
    [[nodiscard]] domain::Vector snapped_offset(
        const domain::Rect& box,
        domain::Vector offset,
        std::span<const domain::ShapeId> ignored) const override;
    [[nodiscard]] double pick_tolerance() const override;
    [[nodiscard]] std::optional<std::size_t> guide_at(QPointF screen) const override;
    [[nodiscard]] bool inside(QPointF screen) const override;
    std::optional<TextEntry> ask_text(const TextEntry& initial) override;
    void set_cursor(Qt::CursorShape cursor) override;
    void activate_tool(ToolKind kind) override;
    void zoom_to(const domain::Rect& area) override;
    void popup(std::vector<MenuEntry> entries) override;
    void edit_text(std::optional<domain::ShapeId> existing, domain::Point origin) override;

    /// Ends typing on the canvas, keeping what was typed.
    void commit_text();

    /// Finishes typing on Ctrl+Enter, focus loss or Esc.
    /// @param watched the object the event is for
    /// @param event the event
    bool eventFilter(QObject* watched, QEvent* event) override;

Q_SIGNALS:
    /// Zoom or scroll changed.
    void view_changed();
    /// The mouse moved over the canvas.
    void cursor_moved();
    /// Another tool took over.
    void tool_changed(ToolKind kind);
    /// The eraser swept pictures, whose pixels are to be rubbed out.
    /// @param pictures the image shapes reached
    /// @param area the area swept, in page coordinates
    void pictures_rubbed(std::vector<domain::ShapeId> pictures, domain::Path area);
    /// A right click with the Pick tool, on a shape or on empty space, once the selection
    /// follows it: the window shows what can be done with the selection.
    /// @param global where the menu goes, on screen
    void context_menu_requested(QPoint global);

protected:
    void paintEvent(QPaintEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void showEvent(QShowEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;
    void keyReleaseEvent(QKeyEvent* event) override;
    void leaveEvent(QEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void contextMenuEvent(QContextMenuEvent* event) override;

private:
    [[nodiscard]] PointerEvent pointer(const QMouseEvent& event) const;
    [[nodiscard]] Tool& active_tool() const;
    /// What a drag snaps to, worked out once per drawing state and set of moving shapes.
    struct SnapTargets {
        std::uint64_t generation = 0;
        std::vector<std::uint64_t> ignored; ///< Sorted ids of the moving shapes.
        CanvasSettings settings;
        domain::SnapField field;
        std::vector<domain::Rect> boxes; ///< Every other shape's bounds, for smart guides.
    };
    /// The snap targets of a drag; worked out again only when the drawing, the moving shapes or
    /// the settings change, not on every mouse move.
    /// @param ignored the shapes moving
    [[nodiscard]] const SnapTargets& snap_targets(std::span<const domain::ShapeId> ignored) const;
    [[nodiscard]] double snap_threshold() const;
    /// Works out the dynamic guides of a box that just snapped.
    /// @param box where the box ends up
    /// @param ignored the shapes moving with it
    void track_alignment(const domain::Rect& box, std::span<const domain::ShapeId> ignored) const;
    void paint_alignment(QPainter& painter) const;
    /// Paints the drawing from the scene cache, redrawing the cache first when the document,
    /// the view or the shapes being dragged changed; dragged shapes are painted on top.
    struct SceneKey;
    void paint_scene(QPainter& painter);
    /// Paints the shapes being dragged over the scene.
    void paint_dragged(QPainter& painter) const;
    /// Paints the scene afresh.
    void render_scene(const std::vector<std::uint64_t>& excluded);
    /// While the zoom keeps changing (the wheel turning), shows the scene already painted,
    /// scaled to the new view, and asks for a sharp one once the zoom settles; false when the
    /// view changed some other way or the zoom has settled.
    bool preview_zoom(QPainter& painter, const SceneKey& key);
    /// Follows a pan by sliding the painted scene and painting only the strip it uncovers, when
    /// nothing but the scroll position changed by whole pixels; false otherwise.
    bool scroll_scene(const SceneKey& key);
    /// Brings the scene up to date by repainting only what changed since it was painted, when
    /// the view is the same; false when the whole scene has to be painted again instead.
    bool patch_scene(const SceneKey& key);
    /// Paints, into the scene, the shapes landing on `areas` (the painter's device pixels);
    /// safe to run on several threads at once.
    void paint_scene_shapes(
        QPainter& scene,
        const application::ShapeIndex& index,
        const std::vector<std::uint64_t>& excluded,
        const QRegion& areas) const;
    [[nodiscard]] const domain::Document& shown() const;
    void paint_grid(QPainter& painter) const;
    void paint_guides(QPainter& painter) const;

    /// What happens to the text typed on the canvas when typing ends.
    enum class TextOutcome : std::uint8_t {
        Keep,
        Discard,
    };

    /// The text being typed on the canvas.
    struct TextSession {
        std::optional<domain::ShapeId> id;
        domain::Point origin;
        domain::Font font;
        domain::TextLayout layout;
    };

    void finish_text(TextOutcome outcome);
    void begin_override(std::unique_ptr<Tool> tool);
    void fit_text_editor();

    DocumentController& controller_;
    ViewTransform view_;
    CanvasSettings settings_;
    std::array<std::unique_ptr<Tool>, ALL_TOOLS.size()> tools_;
    /// A placement under way; it runs instead of the toolbox tool.
    std::unique_ptr<Tool> placement_;
    /// A finished placement, kept until the next one: it may still be on the call stack.
    std::unique_ptr<Tool> retired_placement_;
    ToolKind active_ = ToolKind::Select;
    std::optional<domain::Document> preview_;
    /// Shapes standing in for others while they are dragged.
    std::vector<domain::Shape> shapes_preview_;

    /// What the scene cache shows; it is redrawn when any of it changes.
    struct SceneKey {
        std::uint64_t generation = 0;
        QTransform view;
        QSize size;
        qreal ratio = 1.0;
        bool wireframe = false;
        std::vector<std::uint64_t> excluded; ///< Ids being dragged, left out.

        friend bool operator==(const SceneKey&, const SceneKey&) = default;
    };
    /// The drawing painted once at the current view, transparent around the shapes.
    QImage scene_;
    std::optional<SceneKey> scene_key_;
    /// The drawing the scene shows (a shared, cheap copy): what the next edit changed is told
    /// by comparing against it.
    std::optional<domain::Document> scene_document_;
    /// Fires once the zoom has stopped changing for a moment: the scene is then painted sharp.
    QTimer* zoom_settled_ = nullptr;
    /// The zoom settled: the next paint draws the scene afresh instead of scaling it.
    bool sharpen_ = false;
    std::optional<domain::Point> cursor_position_;
    std::optional<QPointF> pan_from_;
    std::optional<domain::Guide> pending_guide_;
    /// A guide being dragged: its index and where it is shown.
    std::optional<std::pair<std::size_t, domain::Guide>> moved_guide_;
    /// The snap targets of the drag under way; a cache, hence mutable.
    mutable std::optional<SnapTargets> snap_targets_;
    /// Dynamic guides of the last snap; worked out while snapping, which is a query.
    mutable std::vector<domain::AlignmentLine> alignment_;
    QPlainTextEdit* text_editor_ = nullptr;
    std::optional<TextSession> text_session_;
    /// The text being typed again, hidden from the painted drawing while its editor shows.
    std::optional<domain::ShapeId> typing_over_;
    bool space_held_ = false;
    bool fitted_ = false;
};

} // namespace borba::draw::ui
