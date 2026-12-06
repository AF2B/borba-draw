#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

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

    std::optional<domain::NodeRef> dragged_node_;
    std::optional<domain::HandleRef> dragged_handle_;
    std::vector<domain::NodeRef> selected_;
    std::optional<domain::Path> edited_;
    domain::Point last_local_;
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
    struct Node {
        domain::Point anchor;
        domain::Point handle;
    };

    [[nodiscard]] domain::Path path(domain::Closure closure) const;
    void finish(domain::Closure closure);

    std::vector<Node> nodes_;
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
    using Tool::Tool;

    void press(const PointerEvent& event) override;
    void move(const PointerEvent& event) override;
    void release(const PointerEvent& event) override;
    void paint(QPainter& painter) const override;
    void cancel() override;
    [[nodiscard]] QString hint() const override;

private:
    [[nodiscard]] double width() const;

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
