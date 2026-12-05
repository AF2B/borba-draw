#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "borba/draw/application/history.hpp"
#include "borba/draw/application/selection.hpp"
#include "borba/draw/domain/arrange.hpp"
#include "borba/draw/domain/document.hpp"
#include "borba/draw/domain/ports.hpp"

/// Use cases of the editor: every user command is one method, one undoable step.
namespace borba::draw::application {

/// Why a command was refused, beyond what the document itself refuses.
enum class EditFailure : std::uint8_t {
    NothingSelected,
    NeedsTwoShapes,
    NotAGroup,
    NotAPath,
    NotAText,
    EmptyResult,
    InvalidStyle,
    InvalidFontSize,
    EmptyText,
};

/// Every reason a command can fail.
using EditError = std::variant<domain::DocumentError, EditFailure>;

/// Outcome of a command.
template <class Value = void> using EditResult = std::expected<Value, EditError>;

/// Smallest and largest text size accepted, in points.
inline constexpr double MIN_FONT_SIZE_PT = 1.0;
inline constexpr double MAX_FONT_SIZE_PT = 1000.0;

/// The application service behind the interface: owns the document history and the
/// selection, and turns each command into exactly one undoable step.
class Editor {
public:
    /// @param algebra the boolean operations engine
    /// @param text the typesetting engine
    /// @param document the starting document
    Editor(
        const domain::PathAlgebra& algebra,
        const domain::TextEngine& text,
        domain::Document document);

    [[nodiscard]] const domain::Document& document() const {
        return history_.current();
    }

    [[nodiscard]] const Selection& selection() const {
        return selection_;
    }

    /// Whether the document changed since it was last saved or opened.
    [[nodiscard]] bool modified() const;

    /// Records that the current state is on disk.
    void mark_saved();

    /// Starts over with another document (new or opened); history is dropped.
    /// @param document the document now edited
    void reset(domain::Document document);

    [[nodiscard]] std::optional<EditAction> next_undo() const {
        return history_.next_undo();
    }

    [[nodiscard]] std::optional<EditAction> next_redo() const {
        return history_.next_redo();
    }

    /// @return the action undone, if any
    std::optional<EditAction> undo();

    /// @return the action redone, if any
    std::optional<EditAction> redo();

    /// @param ids the new selection
    void select(std::vector<domain::ShapeId> ids);

    /// @param id the shape added to or removed from the selection
    void toggle(domain::ShapeId id);

    void select_all();

    void clear_selection();

    /// Bounds of everything selected, or nothing when nothing is.
    [[nodiscard]] std::optional<domain::Rect> selection_bounds() const;

    /// Copies of the selected shapes, back to front.
    [[nodiscard]] std::vector<domain::Shape> selected_shapes() const;

    /// Adds a new shape and selects it; its id is assigned here and texts are measured.
    /// @param draft the shape, any id
    EditResult<domain::ShapeId> add(domain::Shape draft);

    /// Adds shapes from outside (paste, import) with fresh ids and selects them.
    /// @param shapes the shapes, any ids
    /// @param action Paste or Import
    EditResult<> insert(std::vector<domain::Shape> shapes, EditAction action);

    /// @param transform the map applied to every selected shape
    /// @param action Move or Transform
    EditResult<> transform_selection(const domain::Transform& transform, EditAction action);

    /// @param fill the new fill; nothing removes it
    EditResult<> set_fill(std::optional<domain::Color> fill);

    /// @param color the new stroke colour; nothing removes the stroke
    EditResult<> set_stroke_color(std::optional<domain::Color> color);

    /// @param width the new stroke width, in millimetres
    EditResult<> set_stroke_width(double width);

    /// @param opacity the new opacity
    EditResult<> set_opacity(domain::Opacity opacity);

    EditResult<> remove_selection();

    /// Copies the selection, moved by `offset`, and selects the copies.
    /// @param offset where the copies go relative to the originals
    EditResult<> duplicate_selection(domain::Vector offset);

    EditResult<> group_selection();

    EditResult<> ungroup_selection();

    /// @param order where the selection goes in the stack
    EditResult<> reorder_selection(domain::ZOrder order);

    /// @param alignment the line the selection is aligned on
    EditResult<> align_selection(domain::Alignment alignment);

    /// @param axis the direction of the spread
    EditResult<> distribute_selection(domain::Axis axis);

    /// Combines the selected outlines into the backmost shape.
    /// @param operation union, subtract (back minus the others) or intersect
    EditResult<> combine_selection(domain::BooleanOperation operation);

    /// Turns rectangles, ellipses, polygons and texts into free paths.
    EditResult<> convert_selection_to_curves();

    /// @param id a path shape
    /// @param path its new outline, in its own coordinates
    EditResult<> set_path(domain::ShapeId id, domain::Path path);

    /// @param id a text shape
    /// @param content the new lines
    /// @param font the new typeface
    EditResult<> set_text(domain::ShapeId id, std::string content, domain::Font font);

    /// @param radius the corner radius of every selected rectangle, in millimetres
    EditResult<> set_corner_radius(double radius);

    /// @param sides the side count of every selected polygon
    EditResult<> set_polygon_sides(domain::PolygonSides sides);

    /// @param layer the layer the selection moves to
    EditResult<> move_selection_to_layer(domain::LayerId layer);

    /// @param name the name of the new layer
    EditResult<domain::LayerId> add_layer(std::string name);

    /// @param layer the layer removed with its shapes
    EditResult<> remove_layer(domain::LayerId layer);

    /// @param layer the layer renamed
    /// @param name its new name
    EditResult<> rename_layer(domain::LayerId layer, std::string name);

    /// @param layer the layer shown or hidden
    /// @param visibility the new state
    EditResult<> set_layer_visibility(domain::LayerId layer, domain::Visibility visibility);

    /// @param layer the layer locked or unlocked
    /// @param lock the new state
    EditResult<> set_layer_lock(domain::LayerId layer, domain::Lock lock);

    /// @param layer the layer new shapes go to
    EditResult<> activate_layer(domain::LayerId layer);

    /// @param layer the layer moved in the stack
    /// @param order where it goes
    EditResult<> reorder_layer(domain::LayerId layer, domain::ZOrder order);

    /// @param guide the guide added
    EditResult<> add_guide(domain::Guide guide);

    /// @param index the guide moved
    /// @param position its new position
    EditResult<> move_guide(std::size_t index, double position);

    /// @param index the guide removed
    EditResult<> remove_guide(std::size_t index);

    /// @param page the new page size
    EditResult<> set_page(domain::PageSize page);

private:
    using Change = std::function<EditResult<>(domain::Document&)>;

    EditResult<> commit(EditAction action, const Change& change);
    EditResult<>
    restyle_selection(EditAction action, const std::function<void(domain::Style&)>& edit);
    [[nodiscard]] std::optional<domain::Path> outline_in_parent(const domain::Shape& shape) const;
    [[nodiscard]] domain::Shape as_curves(domain::Shape shape) const;

    const domain::PathAlgebra& algebra_;
    const domain::TextEngine& text_;
    History history_;
    Selection selection_;
    std::uint64_t saved_revision_;
};

} // namespace borba::draw::application
