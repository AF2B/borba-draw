#pragma once

#include <QKeyEvent>
#include <QPainter>
#include <QPointF>
#include <QString>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <vector>

#include "borba/draw/domain/document.hpp"
#include "borba/draw/ui/document_controller.hpp"
#include "borba/draw/ui/view.hpp"

namespace borba::draw::ui {

/// Every tool of the toolbox.
enum class ToolKind : std::uint8_t {
    Select,
    Node,
    Bend,
    Rectangle,
    Ellipse,
    Polygon,
    Line,
    Pen,
    Pencil,
    Text,
    Dimension,
    Measure,
    Eyedropper,
    MagicWand,
    Knife,
    Eraser,
    Pan,
    Zoom,
};

/// Every tool, in toolbox order.
inline constexpr std::array ALL_TOOLS{
    ToolKind::Select,
    ToolKind::Node,
    ToolKind::Bend,
    ToolKind::Rectangle,
    ToolKind::Ellipse,
    ToolKind::Polygon,
    ToolKind::Line,
    ToolKind::Pen,
    ToolKind::Pencil,
    ToolKind::Text,
    ToolKind::Dimension,
    ToolKind::Measure,
    ToolKind::Eyedropper,
    ToolKind::MagicWand,
    ToolKind::Knife,
    ToolKind::Eraser,
    ToolKind::Pan,
    ToolKind::Zoom,
};

/// A mouse event, already in document coordinates.
struct PointerEvent {
    domain::Point document;
    QPointF screen;
    Qt::MouseButton button = Qt::NoButton;
    Qt::MouseButtons buttons = Qt::NoButton;
    Qt::KeyboardModifiers modifiers = Qt::NoModifier;
};

/// An entry of a context menu shown by a tool.
struct MenuEntry {
    QString text;
    std::function<void()> action;
};

/// The shapes of one imported file, waiting to be placed.
struct PendingPlacement {
    QString name;                      ///< The file name, shown in the hint.
    std::vector<domain::Shape> shapes; ///< In page millimetres, anywhere.
};

/// What is done with points picked on the canvas, in page coordinates.
using PointsPicked = std::function<void(std::vector<domain::Point>)>;

/// How an area is dragged on the canvas.
enum class AreaShape : std::uint8_t {
    Rectangle, ///< From one corner to the opposite one.
    Lasso,     ///< A free outline, closed when the mouse is let go.
};

/// What a text dialog returns.
struct TextEntry {
    QString content;
    domain::Font font;
};

/// What tools may ask of the canvas they run in.
class ToolHost {
public:
    ToolHost() = default;
    ToolHost(const ToolHost&) = delete;
    ToolHost& operator=(const ToolHost&) = delete;
    ToolHost(ToolHost&&) = delete;
    ToolHost& operator=(ToolHost&&) = delete;
    virtual ~ToolHost() = default;

    virtual DocumentController& controller() = 0;

    [[nodiscard]] virtual const ViewTransform& view() const = 0;

    /// @param view the new view
    virtual void set_view(const ViewTransform& view) = 0;

    /// Shows this document instead of the real one until the preview is cleared.
    /// @param preview the document shown
    virtual void show_preview(domain::Document preview) = 0;

    /// Shows these shapes in place of the shapes with the same ids, painted in front, until the
    /// preview is cleared. Much cheaper than a whole document while dragging: the rest of the
    /// drawing is painted once and reused.
    /// @param replacements the shapes as they would be after the drag
    virtual void show_shapes_preview(std::vector<domain::Shape> replacements) = 0;

    /// Shows one guide somewhere else until the preview is cleared; the drawing is not
    /// painted again while the guide is dragged.
    /// @param index the guide, as the document lists them
    /// @param guide where it is shown
    virtual void show_guide_preview(std::size_t index, domain::Guide guide) = 0;

    /// Rubs out the pixels of pictures an eraser swept, in the background.
    /// @param pictures the image shapes reached
    /// @param area the area swept, in page coordinates
    virtual void rub_pictures(std::vector<domain::ShapeId> pictures, domain::Path area) = 0;

    virtual void clear_preview() = 0;

    /// Repaints the tool overlay.
    virtual void refresh() = 0;

    /// A point moved onto grid, guides or object lines when snapping is on.
    /// @param point the point
    /// @param ignored shapes that do not attract (the ones moving)
    [[nodiscard]] virtual domain::Point
    snapped(domain::Point point, std::span<const domain::ShapeId> ignored) const = 0;

    /// An offset adjusted so that a moving box lands on grid, guides or object lines.
    /// @param box the box before it moves
    /// @param offset how far it is about to move
    /// @param ignored shapes that do not attract (the ones moving)
    [[nodiscard]] virtual domain::Vector snapped_offset(
        const domain::Rect& box,
        domain::Vector offset,
        std::span<const domain::ShapeId> ignored) const = 0;

    /// How far from an outline a click still picks it, in millimetres.
    [[nodiscard]] virtual double pick_tolerance() const = 0;

    /// The guide under a screen point, if any.
    /// @param screen the screen point
    [[nodiscard]] virtual std::optional<std::size_t> guide_at(QPointF screen) const = 0;

    /// Whether a screen point is inside the canvas.
    /// @param screen the screen point
    [[nodiscard]] virtual bool inside(QPointF screen) const = 0;

    /// Asks for a text and its font.
    /// @param initial what the dialog starts with
    virtual std::optional<TextEntry> ask_text(const TextEntry& initial) = 0;

    /// @param cursor the mouse cursor shown over the canvas
    virtual void set_cursor(Qt::CursorShape cursor) = 0;

    /// @param kind the tool that takes over
    virtual void activate_tool(ToolKind kind) = 0;

    /// @param area the document area brought into view
    virtual void zoom_to(const domain::Rect& area) = 0;

    /// Shows a context menu at the mouse.
    /// @param entries the commands offered
    virtual void popup(std::vector<MenuEntry> entries) = 0;

    /// Starts typing a text directly on the canvas.
    /// @param existing the text edited, or nothing for a new text
    /// @param origin where a new text starts, in page millimetres
    virtual void edit_text(std::optional<domain::ShapeId> existing, domain::Point origin) = 0;
};

/// A tool: turns pointer and keyboard events into commands.
class Tool {
public:
    /// @param host the canvas the tool runs in, outliving the tool
    explicit Tool(ToolHost& host)
        : host_(host) {}

    Tool(const Tool&) = delete;
    Tool& operator=(const Tool&) = delete;
    Tool(Tool&&) = delete;
    Tool& operator=(Tool&&) = delete;
    virtual ~Tool() = default;

    /// @param event the press
    virtual void press(const PointerEvent& event);

    /// @param event the move, with or without buttons held
    virtual void move(const PointerEvent& event);

    /// @param event the release
    virtual void release(const PointerEvent& event);

    /// @param event the double click
    virtual void double_click(const PointerEvent& event);

    /// @param event the key press
    /// @return whether the tool used the key
    virtual bool key(const QKeyEvent& event);

    /// Paints the tool feedback in screen coordinates.
    /// @param painter the canvas painter
    virtual void paint(QPainter& painter) const;

    /// Drops whatever the tool was doing.
    virtual void cancel();

    /// One line telling what the mouse and modifiers do.
    [[nodiscard]] virtual QString hint() const = 0;

    [[nodiscard]] virtual Qt::CursorShape cursor() const;

protected:
    [[nodiscard]] ToolHost& host() const {
        return host_;
    }

private:
    ToolHost& host_;
};

} // namespace borba::draw::ui
