#pragma once

#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "borba/draw/application/history.hpp"
#include "borba/draw/application/selection.hpp"
#include "borba/draw/application/shape_index.hpp"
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
    InvalidGradient,
    InvalidArray,
    NothingToCut,
    NothingToErase, ///< The eraser crossed nothing it could rub out.
    NotAnImage,
    NoHoles,
    NotEditingSymbol,   ///< The page shown is not a symbol being edited.
    SymbolInsideItself, ///< A symbol cannot hold an instance of itself.
    NotASymbol,         ///< Nothing selected is an instance of a symbol.
};

/// What makes two shapes the same for `select_same`.
enum class SameAs : std::uint8_t {
    Fill,    ///< The same fill.
    Outline, ///< The same outline colour and width.
    Kind,    ///< The same kind of object (rectangle, path, text, image…).
};

/// Whether the shape new shapes are placed over stays in the drawing.
enum class AnchorFate : std::uint8_t {
    Keep,
    Remove,
};

/// Every reason a command can fail.
using EditError = std::variant<domain::DocumentError, EditFailure>;

/// Outcome of a command.
template <class Value = void> using EditResult = std::expected<Value, EditError>;

/// Smallest and largest text size accepted, in points.
inline constexpr double MIN_FONT_SIZE_PT = 1.0;
inline constexpr double MAX_FONT_SIZE_PT = 1000.0;

/// A change of one outline, in page coordinates: gets the outline, returns the new one.
using Reshape = std::function<domain::Path(const domain::Path&)>;

/// One selected piece a local reshape changes: a shape that is not a group, found inside the
/// selection at any depth.
struct ReshapedLeaf {
    /// The selected top-level shape holding it (the piece itself when it was selected alone).
    domain::ShapeId top;
    /// The piece as it is now.
    domain::Shape shape;
    /// From the coordinates of the piece's parent to the page.
    domain::Transform parent_to_page;
    /// What the groups holding it multiply its opacity by.
    double inherited_opacity = 1.0;
    /// Its outline, in page coordinates.
    domain::Path page_outline;
};

/// The selected pieces a reshape confined to a disc changes, found once when a drag starts:
/// while it lasts only these are reworked, however large the rest of the selection is.
struct LocalReshape {
    /// The pieces, back to front.
    std::vector<ReshapedLeaf> leaves;
};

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

    /// Changes whenever the document does: a key for caches of anything drawn from it.
    [[nodiscard]] std::uint64_t generation() const {
        return history_.generation();
    }

    /// The shapes of the page being edited with their bounds, rebuilt when the document
    /// changes; use it for clicks, area selection and snapping instead of the document.
    [[nodiscard]] const ShapeIndex& index() const;

    /// Records that the current state is on disk.
    void mark_saved();

    /// The state being edited, as `mark_saved_at` takes it.
    [[nodiscard]] std::uint64_t revision() const;

    /// Records that an earlier state reached the disk: a save that ran in the background while
    /// editing went on. The drawing counts as unsaved unless it is still in that state.
    /// @param revision the state saved, from `revision()` when the save started
    void mark_saved_at(std::uint64_t revision);

    /// Records that the current state is not on disk (a recovered drawing).
    void mark_unsaved();

    /// Starts over with another document (new or opened); history is dropped.
    /// @param document the document now edited
    void reset(domain::Document document);

    [[nodiscard]] std::optional<EditAction> next_undo() const {
        return history_.next_undo();
    }

    [[nodiscard]] std::optional<EditAction> next_redo() const {
        return history_.next_redo();
    }

    /// The steps that can be undone, oldest first.
    [[nodiscard]] std::vector<EditAction> done_steps() const {
        return history_.done();
    }

    /// The steps that can be redone, the next one first.
    [[nodiscard]] std::vector<EditAction> undone_steps() const {
        return history_.undone();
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

    /// @param gradient the new gradient fill of the selection
    EditResult<> set_fill_gradient(const domain::Gradient& gradient);

    /// @param dash the dash pattern of the selection's outlines
    EditResult<> set_stroke_dash(domain::DashStyle dash);

    /// @param start the marker at the start of open outlines
    /// @param end the marker at the end of open outlines
    EditResult<> set_markers(domain::Marker start, domain::Marker end);

    /// Gives every selected shape the same paint (eyedropper).
    /// @param style the paint copied
    EditResult<> apply_style(const domain::Style& style);

    /// Saves the style of the frontmost selected shape under a name.
    /// @param name the style name
    EditResult<> save_style(std::string name);

    /// @param index the saved style applied to the selection
    EditResult<> apply_saved_style(std::size_t index);

    /// @param index the saved style forgotten
    EditResult<> remove_style(std::size_t index);

    /// Puts the selection inside its frontmost shape (PowerClip).
    EditResult<> powerclip_selection();

    /// Copies the selection once per map (grid and circular arrays).
    /// @param maps where each copy goes
    EditResult<> array_selection(std::span<const domain::Transform> maps);

    /// Cuts the selected shapes along the line through two points (knife).
    /// @param from a point of the cut
    /// @param to another point of the cut
    EditResult<> cut_selection(domain::Point from, domain::Point to);

    /// Erases what a round pen sweeps (eraser): from the selected shapes it crosses or, when it
    /// crosses none of them, from every shape it crosses. A filled shape loses the area; a shape
    /// with only an outline loses the stretches of line, as a pencil line rubbed out; a group,
    /// each of its members. A shape of one piece cut in two becomes two shapes, as the knife
    /// leaves them (inside a group they stay members of it); one already made of several pieces
    /// stays one shape. Selected shapes cut in pieces stay selected, every piece of them. Fails
    /// with `NothingToErase` when nothing changes.
    /// @param stroke the line the eraser followed, in page coordinates
    /// @param width the eraser width, in millimetres
    EditResult<> erase(const domain::Path& stroke, double width);

    /// The area a round pen sweeps along a line: what `erase` rubs out.
    /// @param stroke the line the eraser followed, in page coordinates
    /// @param width the eraser width, in millimetres
    [[nodiscard]] domain::Path eraser_area(const domain::Path& stroke, double width) const;

    /// The pictures on the page that an eraser sweeping `area` reaches, by the same rule as
    /// `erase`: their pixels are for the caller to rub out, since the editor holds no decoder.
    /// @param area the area swept, as `eraser_area` gives it
    [[nodiscard]] std::vector<domain::ShapeId>
    pictures_under_eraser(const domain::Path& area) const;

    /// Puts shapes just above another one as one step and selects them; the other shape goes
    /// away when `fate` says so (a traced image replaced by its tracing).
    /// @param anchor the shape the new ones are stacked above
    /// @param shapes the new shapes, bottom first
    /// @param action what the step is called
    /// @param fate whether the anchor stays
    EditResult<> place_over(
        domain::ShapeId anchor,
        std::vector<domain::Shape> shapes,
        EditAction action,
        AnchorFate fate);

    /// Replaces the pixels and the bounds of an image shape.
    /// @param id an image shape
    /// @param image its new pixels and bounds, in its own coordinates
    EditResult<> set_image(domain::ShapeId id, domain::ImageGeometry image);

    /// Moves and turns several shapes at once, each by its own map, as one step.
    /// @param moves the shapes and where each goes
    /// @param action what the step is called
    EditResult<> transform_each(
        std::span<const std::pair<domain::ShapeId, domain::Transform>> moves, EditAction action);

    /// Cuts a bar of `width` across every hole of the selected shapes, so the islands of a
    /// stencil stay attached to the sheet.
    /// @param width bar width, in millimetres
    EditResult<> add_bridges(double width);

    /// Simplifies the selected outlines for a cutting table (see `domain::cleaned_for_cutting`);
    /// shapes become free paths.
    /// @param tolerance how far the result may stray, in millimetres
    EditResult<> clean_up_for_cutting(double tolerance);

    /// Replaces the outline of each shape with a new one in page coordinates, as one step;
    /// the shapes become free paths without a transform.
    /// @param outlines the shapes and their new outlines
    /// @param action what the step is called
    EditResult<> replace_outlines(
        std::span<const std::pair<domain::ShapeId, domain::Path>> outlines, EditAction action);

    /// Reshapes every outline of the selection, as one step: `reshape` gets each outline in page
    /// coordinates and returns the new one. Groups keep their children, each with its own style;
    /// shapes become free paths.
    /// @param reshape the change, in page coordinates
    /// @param action what the step is called
    EditResult<> reshape_selection(
        const std::function<domain::Path(const domain::Path&)>& reshape, EditAction action);

    /// The selected pieces a reshape held at `centre` changes, prepared for a drag: the pieces
    /// whose outline (with its control points) comes within `reach` of it, groups opened at any
    /// depth. Pictures are left out, as `reshape_selection` leaves them.
    /// @param centre where the reshape is held, in page coordinates
    /// @param reach how far from it the reshape changes anything
    /// @return the pieces, none when nothing selected is within reach
    [[nodiscard]] LocalReshape prepare_local_reshape(domain::Point centre, double reach) const;

    /// The prepared pieces reshaped, in page coordinates and with their own ids, the rest left
    /// out: the preview of a reshaping drag, painted over the drawing with those ids hidden.
    /// @param local the pieces, from `prepare_local_reshape`
    /// @param reshape the change, applied to each outline in page coordinates; it must leave
    ///        everything beyond the reach the pieces were prepared with as it is
    [[nodiscard]] static std::vector<domain::Shape>
    reshaped_leaves(const LocalReshape& local, const Reshape& reshape);

    /// Reshapes the prepared pieces as one step, as `reshape_selection` would; every other
    /// shape, and every other piece of their groups, is left exactly as it is.
    /// @param local the pieces, from `prepare_local_reshape` on the current document
    /// @param reshape the change, as for `reshaped_leaves`
    /// @param action what the step is called
    /// @return `NothingSelected` when no piece was prepared
    EditResult<>
    apply_local_reshape(const LocalReshape& local, const Reshape& reshape, EditAction action);

    /// Joins the outlines of the selection into the backmost shape (combine): holes cut where
    /// outlines overlap with opposite directions; the other shapes go away.
    EditResult<> merge_selection();

    /// Splits each selected outline into pieces: every outer loop with its holes (break apart).
    EditResult<> break_apart_selection();

    /// Merges the selection and joins open curves whose ends lie within `tolerance`, closing
    /// those whose ends meet.
    /// @param tolerance largest gap bridged, in millimetres
    EditResult<> join_curves(double tolerance);

    /// Selects every shape of the active page that matches the selected one.
    /// @param match what must be the same
    EditResult<> select_same(SameAs match);

    /// Adds engraving lines inside each selected outline, as a line shape above it.
    /// @param spacing distance between lines, in millimetres
    /// @param angle_degrees direction of the lines
    EditResult<> hatch_selection(double spacing, double angle_degrees);

    /// Shapes stepping from the backmost selected shape to the frontmost one, their colours
    /// mixed along the way, grouped between the two.
    /// @param steps shapes in between
    EditResult<> blend_selection(int steps);

    /// Each selected shape with its outline in page coordinates.
    [[nodiscard]] std::vector<std::pair<domain::ShapeId, domain::Path>> selected_outlines() const;

    /// The outlines of the selection (or of the whole page when nothing is selected), in page
    /// coordinates, grown by half `kerf` so that the cut part keeps its size.
    /// @param kerf width of the cut, in millimetres; 0 leaves the outlines as drawn
    [[nodiscard]] std::vector<domain::Path> cutting_outlines(double kerf) const;

    /// Turns the outline of each selected shape into a filled shape of its own.
    EditResult<> outline_to_object();

    /// Adds a contour around each selected shape: outside for positive distances.
    /// @param distance how far the contour runs from the outline, in millimetres
    EditResult<> offset_selection(double distance);

    /// @param text a text shape
    /// @param layout its alignment and spacing
    EditResult<> set_text_layout(domain::ShapeId text, domain::TextLayout layout);

    /// Sets a text on the outline of another shape.
    /// @param text the text shape
    /// @param path the shape whose outline the text follows
    EditResult<> fit_text_to_path(domain::ShapeId text, domain::ShapeId path);

    /// @param text a text shape set on a path, put back on straight lines
    EditResult<> straighten_text(domain::ShapeId text);

    /// @param name the page name; empty for numbered
    /// @param layer_name the name of its first layer
    EditResult<> add_sheet(std::string name, std::string layer_name);

    /// @param index the page removed with its shapes
    EditResult<> remove_sheet(std::size_t index);

    /// @param index the page renamed
    /// @param name its new name
    EditResult<> rename_sheet(std::size_t index, std::string name);

    /// Switches pages; not an undoable step.
    /// @param index the page to edit
    EditResult<> activate_sheet(std::size_t index);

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

    /// Gives a path shape a new outline and takes another shape's outline into it, joining the
    /// open ends that meet: a node of one line dragged onto the end of another connects them.
    /// The shape keeps its style and stays selected; the other shape goes. Fails with
    /// `NotAPath` when `id` is not a path, `EmptyResult` when `path` is empty, and
    /// `ShapeNotFound` when either shape is missing or `other` has no outline.
    /// @param id the path shape whose node was dragged
    /// @param path its new outline, in its own coordinates
    /// @param other the shape whose end the node reached
    /// @param tolerance largest gap between two ends that still join, in the shape's own units
    EditResult<>
    join_path_with(domain::ShapeId id, domain::Path path, domain::ShapeId other, double tolerance);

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

    /// Turns the selection into a new symbol and puts an instance of it in its place.
    /// @param name the symbol's name
    EditResult<domain::SymbolId> make_symbol(std::string name);

    /// Places an instance of a symbol on the active layer, centred on a point, and selects it.
    /// @param id the symbol placed
    /// @param centre where the middle of the instance goes
    EditResult<> place_symbol(domain::SymbolId id, domain::Point centre);

    /// Opens a page holding the symbol's shapes, where they are edited with every tool.
    /// @param id the symbol edited
    /// @param page_name name of the page
    /// @param layer_name name of its layer
    EditResult<> edit_symbol(domain::SymbolId id, std::string page_name, std::string layer_name);

    /// Saves what the symbol page holds as the symbol, refreshes every instance and closes the
    /// page.
    EditResult<> finish_symbol_edit();

    /// @param id the symbol renamed
    /// @param name its new name
    EditResult<> rename_symbol(domain::SymbolId id, std::string name);

    /// Forgets a symbol; its instances stay as plain groups.
    /// @param id the symbol removed
    EditResult<> remove_symbol(domain::SymbolId id);

    /// Turns the selected instances into plain groups that no longer follow their symbol.
    EditResult<> break_symbol_links();

private:
    using Change = std::function<EditResult<>(domain::Document&)>;

    EditResult<> commit(EditAction action, const Change& change);
    EditResult<>
    restyle_selection(EditAction action, const std::function<void(domain::Style&)>& edit);
    [[nodiscard]] std::optional<domain::Path> outline_in_parent(const domain::Shape& shape) const;
    /// The shape with every leaf outline reshaped in page coordinates (see `reshape_selection`).
    [[nodiscard]] domain::Shape reshaped(
        const domain::Shape& shape,
        const domain::Transform& parent_to_page,
        const std::function<domain::Path(const domain::Path&)>& reshape) const;
    [[nodiscard]] domain::Shape as_curves(domain::Shape shape) const;

    /// The shapes an eraser sweeping `area` reaches: the selected ones it crosses or, when it
    /// crosses none of them, every one it crosses.
    [[nodiscard]] std::vector<domain::ShapeId> eraser_targets(const domain::Path& area) const;
    /// Nothing of the shape was rubbed out.
    struct Untouched {};
    /// The whole shape was rubbed out.
    struct RubbedAway {};
    /// What is left of a shape, in pieces: the first keeps the shape's id, the others have
    /// ids of their own. Never empty.
    struct RubbedInto {
        std::vector<domain::Shape> pieces;
    };
    /// What rubbing out leaves of a shape: nothing changed, nothing left, or what is left.
    using Rubbed = std::variant<Untouched, RubbedAway, RubbedInto>;
    /// What the eraser leaves of a shape (see `erase`).
    /// @param shape the shape rubbed
    /// @param cutter the area rubbed out, in the coordinates of the shape's parent
    /// @param step how finely lines are followed across the cutter's edge, in those coordinates
    /// @param ids the document the pieces will join, which hands out their ids
    [[nodiscard]] Rubbed rubbed(
        const domain::Shape& shape,
        const domain::Path& cutter,
        double step,
        domain::Document& ids) const;
    /// What the eraser leaves of a group: each member rubbed in the group's own coordinates,
    /// the pieces of a member staying in the group.
    [[nodiscard]] Rubbed rubbed_group(
        const domain::Shape& group,
        const domain::Path& cutter,
        double step,
        domain::Document& ids) const;

    const domain::PathAlgebra& algebra_;
    const domain::TextEngine& text_;
    History history_;
    Selection selection_;
    std::uint64_t saved_revision_;
    /// The index of the current document, built when first asked for.
    mutable std::optional<ShapeIndex> index_;
    mutable std::uint64_t index_generation_ = 0;
};

} // namespace borba::draw::application
