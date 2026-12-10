#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include "borba/draw/domain/reshape.hpp"
#include "borba/draw/domain/warp.hpp"
#include "borba/draw/ui/tools/tool.hpp"

namespace borba::draw::ui {

/// Creates a tool.
/// @param kind which tool
/// @param host the canvas it runs in
std::unique_ptr<Tool> make_tool(ToolKind kind, ToolHost& host);

/// Picks, moves, scales and rotates; drags guides; selects by area.
class SelectTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    void double_click(const PointerEvent& event) override;
    bool key(const QKeyEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;

    /// A handle of the selection box: eight to scale, one to rotate.
    enum class Handle : std::uint8_t {
        TopLeft,
        Top,
        TopRight,
        Right,
        BottomRight,
        Bottom,
        BottomLeft,
        Left,
        Rotate,
    };

private:
    enum class Drag : std::uint8_t {
        None,
        Move,
        Scale,
        Rotate,
        Area,
        Guide,
    };

    [[nodiscard]] std::optional<Handle> handle_at(QPointF screen) const;
    [[nodiscard]] domain::Transform drag_transform(const PointerEvent& event) const;
    [[nodiscard]] domain::Transform scale_transform(const PointerEvent& event) const;
    [[nodiscard]] domain::Transform rotate_transform(const PointerEvent& event) const;
    void preview(const domain::Transform& transform);
    void finish_area(const PointerEvent& event);
    void nudge(domain::Vector offset);

    Drag drag_ = Drag::None;
    Handle handle_ = Handle::TopLeft;
    domain::Point start_;
    domain::Point current_;
    QPointF start_screen_;
    QPointF current_screen_;
    std::optional<domain::Rect> start_bounds_;
    std::size_t guide_ = 0;
    bool additive_ = false;
    PointerEvent last_event_;
};

/// Edits the nodes and Bézier handles of a free path.
class NodeTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void double_click(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    bool key(const QKeyEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;

private:
    struct Target {
        std::reference_wrapper<const domain::Shape> shape;
        std::reference_wrapper<const domain::Path> path;
    };

    [[nodiscard]] std::optional<Target> target() const;
    void preview_path(const domain::Path& path);
    void show_node_menu();
    void apply_to_selected(
        const std::function<std::optional<domain::Path>(domain::Path, domain::NodeRef)>& change);

    /// A segment held between its nodes, bent as the pointer pulls it.
    struct HeldSegment {
        domain::PathLocation location;
        domain::Point grab;  ///< Where it was held, in the shape's own coordinates.
        domain::Path before; ///< The path as it was when held.
    };

    /// The segment under a screen point, when no node or handle is there.
    [[nodiscard]] std::optional<HeldSegment>
    segment_at(const Target& current, domain::Point document) const;

    /// An open end that the end being dragged reaches, and joins once released.
    struct JoinTarget {
        /// The shape whose end it is; none for an end of the outline being edited.
        std::optional<domain::ShapeId> other;
        domain::Point at; ///< Where that end lies, in page coordinates.
    };

    /// The open end near a screen point, when the node dragged is itself an open end: one of
    /// the outline being edited (not the dragged one) or of another path.
    [[nodiscard]] std::optional<JoinTarget>
    end_near(const Target& current, domain::NodeRef dragged, QPointF screen) const;

    /// Where a straight drag (Ctrl held) is measured from, in page coordinates: the neighbour of
    /// a lone dragged node, so the segment between them stays straight, or else where the drag
    /// started.
    /// @param current the outline being edited
    /// @param dragged the node under the pointer
    [[nodiscard]] domain::Point straight_from(const Target& current, domain::NodeRef dragged) const;

    std::optional<domain::NodeRef> dragged_node_;
    std::optional<domain::HandleRef> dragged_handle_;
    std::optional<HeldSegment> held_segment_;
    std::optional<JoinTarget> join_;
    std::vector<domain::NodeRef> selected_;
    std::optional<domain::Path> edited_;
    domain::Point last_local_;
    domain::Point grabbed_at_; ///< Where the node drag started, in page coordinates.
};

/// Draws rectangles, ellipses or regular polygons by dragging a box.
class BoxShapeTool final : public Tool {
public:
    /// @param host the canvas
    /// @param kind Rectangle, Ellipse or Polygon
    BoxShapeTool(ToolHost& host, domain::ShapeKind kind);

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;

private:
    [[nodiscard]] std::optional<domain::Shape> draft() const;

    domain::ShapeKind kind_;
    std::optional<domain::Point> start_;
    domain::Point current_;
    Qt::KeyboardModifiers modifiers_ = Qt::NoModifier;
};

/// Draws straight lines from two points.
class LineTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;

private:
    [[nodiscard]] std::optional<domain::Shape> draft() const;

    std::optional<domain::Point> start_;
    domain::Point current_;
};

/// Draws Bézier paths node by node: click for corners, drag for smooth nodes.
class PenTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    void double_click(const PointerEvent& event) override;
    bool key(const QKeyEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;

private:
    /// A node placed so far, in page coordinates.
    struct Node {
        domain::Point anchor;
        domain::Point out; ///< The handle toward the next node; the anchor on a corner.
        domain::Point in;  ///< The handle toward the previous node; the anchor on a corner.
    };

    /// An open line of the drawing the pen picked up at one of its ends.
    struct Continuation {
        domain::ShapeId shape;
        std::size_t subpath = 0;
        domain::PathEnd end = domain::PathEnd::Finish;
        domain::Transform to_local; ///< From the page into the shape's own coordinates.
    };

    /// The open line end under a screen point, if any, and where it is on the page.
    [[nodiscard]] std::optional<std::pair<Continuation, domain::Point>>
    open_end_at(QPointF screen) const;
    /// Where a click places the next anchor: snapped, and on a 15° step with Shift.
    [[nodiscard]] domain::Point anchor_for(const PointerEvent& event) const;
    [[nodiscard]] static domain::Path path(const std::vector<Node>& nodes, domain::Closure closure);
    void finish(domain::Closure closure);
    /// Joins the nodes placed to the open line they started on.
    void draw_on(DocumentController& controller, const Continuation& continuation) const;

    std::vector<Node> nodes_;
    std::optional<Continuation> continuation_;
    bool dragging_ = false;
    domain::Point hover_;
};

/// Draws freehand, smoothed into Bézier curves.
class PencilTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;

private:
    std::vector<domain::Point> points_;
};

/// Places and edits texts.
class TextTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;
};

/// Measures a distance with a dimension line and its length label.
class DimensionTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;

private:
    [[nodiscard]] std::optional<domain::Shape> draft() const;

    std::optional<domain::Point> start_;
    domain::Point current_;
};

/// Copies the paint of a clicked shape onto the selection, or onto new shapes.
class EyedropperTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;
};

/// Places imported files one after the other: each click puts the next file's top-left
/// corner under the mouse; Enter centres it on the page; Escape drops what is left.
class PlaceTool final : public Tool {
public:
    /// @param host the canvas
    /// @param pending the files to place, first first; none is ignored
    PlaceTool(ToolHost& host, std::vector<PendingPlacement> pending);

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    bool key(const QKeyEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;

private:
    void place(domain::Point top_left);

    std::vector<PendingPlacement> pending_;
    std::optional<domain::Point> cursor_;
};

/// Measures between two points while dragging: length, horizontal and vertical distances and
/// angle, shown by the mouse and in the status bar. Shift keeps the angle to 15° steps.
class MeasureTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;

private:
    [[nodiscard]] QString reading() const;

    std::optional<domain::Point> from_;
    domain::Point to_;
    bool dragging_ = false;
};

/// Bends lines like a hot bar: drag a point of the selected shapes (or of the shape under the
/// mouse) and the part within reach follows, fading out with distance; `[` and `]` change the
/// reach, shown as a circle around the mouse.
class BendTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    bool key(const QKeyEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;

private:
    [[nodiscard]] application::Reshape bend_to(domain::Point to) const;

    /// Reach of a new bend tool, in millimetres.
    static constexpr double DEFAULT_REACH_MM = 20.0;

    std::optional<domain::Point> grab_;
    std::optional<domain::Point> cursor_;
    double reach_mm_ = DEFAULT_REACH_MM; ///< How far a bend spreads.
    /// The pieces within reach of the grab, prepared on press: only they move while dragging.
    application::LocalReshape bending_;
};

/// Picks a few points with clicks (for real-size and perspective commands), then hands
/// them over and gives the mouse back to the pick tool; Escape cancels.
class PickPointsTool final : public Tool {
public:
    /// @param host the canvas
    /// @param count points to pick
    /// @param prompt the status text; `%1` is the number of the next point
    /// @param picked what happens with the points
    PickPointsTool(ToolHost& host, std::size_t count, QString prompt, PointsPicked picked);

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    bool key(const QKeyEvent& event) override;
    void paint(QPainter& painter) const override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;

private:
    std::size_t count_;
    QString prompt_;
    PointsPicked picked_;
    std::vector<domain::Point> points_;
    std::optional<domain::Point> cursor_;
};

/// Drags an area (a rectangle or a free lasso), hands its outline over in page coordinates
/// and gives the mouse back to the pick tool; Escape cancels.
class PickAreaTool final : public Tool {
public:
    /// @param host the canvas
    /// @param shape rectangle or lasso
    /// @param prompt the status text
    /// @param picked what happens with the outline
    PickAreaTool(ToolHost& host, AreaShape shape, QString prompt, PointsPicked picked);

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    bool key(const QKeyEvent& event) override;
    void paint(QPainter& painter) const override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;

private:
    /// The outline dragged so far, in page coordinates.
    [[nodiscard]] std::vector<domain::Point> outline() const;

    AreaShape shape_;
    QString prompt_;
    PointsPicked picked_;
    /// Lasso: every point kept. Rectangle: the corner pressed and the one under the mouse.
    std::vector<domain::Point> points_;
    QPointF last_screen_;
};

/// Bends the selected shapes with a frame of eight handles (corners and middles of the
/// sides); Enter applies, Escape cancels.
class EnvelopeTool final : public Tool {
public:
    /// @param host the canvas; the selection is enveloped as it is when the tool starts
    explicit EnvelopeTool(ToolHost& host);

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    bool key(const QKeyEvent& event) override;
    void paint(QPainter& painter) const override;
    [[nodiscard]] QString hint() const override;

private:
    [[nodiscard]] std::vector<domain::Point> handles() const;
    void set_handle(std::size_t index, domain::Point point);
    void apply();

    std::vector<std::pair<domain::ShapeId, domain::Path>> originals_;
    std::optional<domain::Rect> box_;
    domain::Envelope envelope_;
    std::optional<std::size_t> dragged_;
};

/// Clicking an image outlines the connected area of similar colour under the mouse as a
/// filled shape of its average colour; `[` and `]` change how similar.
class MagicWandTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    bool key(const QKeyEvent& event) override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;

    /// Colour tolerance used first, in percent.
    static constexpr int DEFAULT_TOLERANCE = 15;

private:
    int tolerance_ = DEFAULT_TOLERANCE;
};

/// Cuts shapes in two along a dragged line.
class KnifeTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;

private:
    std::optional<domain::Point> start_;
    domain::Point current_;
};

/// Erases the area swept by a round pen from shapes.
class EraserTool final : public Tool {
public:
    /// @param host the canvas; the eraser keeps the size it was last given
    explicit EraserTool(ToolHost& host);

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    /// `]` makes the eraser bigger and `[` smaller; the size is kept for the next time.
    bool key(const QKeyEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;

    /// The eraser's width on screen, in pixels.
    [[nodiscard]] double size_px() const {
        return size_px_;
    }

private:
    [[nodiscard]] double width() const;

    double size_px_;
    std::vector<domain::Point> points_;
    QPointF hover_;
};

/// Moves the view.
class PanTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    [[nodiscard]] QString hint() const override;
    [[nodiscard]] Qt::CursorShape cursor() const override;

private:
    std::optional<QPointF> last_;
};

/// Zooms in on a click or an area, out with the right button.
class ZoomTool final : public Tool {
public:
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;

private:
    std::optional<QPointF> start_;
    QPointF current_;
};

} // namespace borba::draw::ui
