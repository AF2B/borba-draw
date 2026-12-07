#pragma once

#include <compare>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

#include "borba/draw/domain/shape.hpp"

namespace borba::draw::domain {

/// Identity of a layer, unique inside its document.
struct LayerId {
    std::uint64_t value = 0;

    friend constexpr auto operator<=>(const LayerId&, const LayerId&) = default;
};

/// A sheet of shapes, painted in list order: the last shape is in front.
struct Layer {
    LayerId id;
    std::string name;
    Visibility visibility = Visibility::Visible;
    Lock lock = Lock::Unlocked;
    Shapes shapes;

    friend bool operator==(const Layer&, const Layer&) = default;
};

/// Direction of a guide line.
enum class Orientation : std::uint8_t {
    Horizontal, ///< Constant y.
    Vertical,   ///< Constant x.
};

/// A guide line across the whole drawing, used to snap.
struct Guide {
    Orientation orientation = Orientation::Vertical;
    double position = 0.0;

    friend constexpr bool operator==(const Guide&, const Guide&) = default;
};

/// Why a document edit was refused.
enum class DocumentError : std::uint8_t {
    ShapeNotFound,
    LayerNotFound,
    GuideNotFound,
    LayerLocked,
    LastLayer,
    DuplicateId,
    NoLayers,
    InvalidPageSize,
    NotAGroup,
    NothingToGroup,
    SheetNotFound,
    LastSheet,
    StyleNotFound,
    SymbolNotFound,
};

/// Size of the printable page, in millimetres.
class PageSize {
public:
    static constexpr double MIN_MM = 1.0;
    static constexpr double MAX_MM = 10'000.0;

    /// @param width between MIN_MM and MAX_MM
    /// @param height between MIN_MM and MAX_MM
    static std::expected<PageSize, DocumentError> of(double width, double height);

    /// ISO A4 portrait, 210 × 297 mm.
    static PageSize a4();

    [[nodiscard]] double width() const {
        return width_;
    }

    [[nodiscard]] double height() const {
        return height_;
    }

    [[nodiscard]] Rect rect() const {
        return Rect{{}, {width_, height_}};
    }

    friend constexpr bool operator==(const PageSize&, const PageSize&) = default;

private:
    PageSize(double width, double height)
        : width_(width)
        , height_(height) {}

    double width_;
    double height_;
};

/// Change in stacking order.
enum class ZOrder : std::uint8_t {
    Raise,   ///< One step towards the front.
    Lower,   ///< One step towards the back.
    ToFront, ///< In front of everything in the layer.
    ToBack,  ///< Behind everything in the layer.
};

/// How an area selects shapes.
enum class AreaSelection : std::uint8_t {
    Enclosed, ///< Only shapes wholly inside.
    Touching, ///< Any shape the area reaches.
};

/// Read-only view of a shape inside a document.
using ShapeView = std::reference_wrapper<const Shape>;

/// One page of a multi-page document: its own layers, all pages share the page size. A page
/// with `editing` is a temporary one where that symbol's shapes are being edited.
struct Sheet {
    std::string name;
    std::vector<Layer> layers;
    LayerId active_layer;
    std::optional<SymbolId> editing;

    friend bool operator==(const Sheet&, const Sheet&) = default;
};

/// A style saved under a name, to apply again to other shapes.
struct NamedStyle {
    std::string name;
    Style style;

    friend bool operator==(const NamedStyle&, const NamedStyle&) = default;
};

/// Shapes saved once under a name and placed many times: every instance follows the symbol.
/// Its shapes keep the coordinates they had when the symbol was made.
struct Symbol {
    SymbolId id;
    std::string name;
    Shapes shapes;

    friend bool operator==(const Symbol&, const Symbol&) = default;
};

/// Whether any of the shapes, or anything inside them, is an instance of the symbol.
/// @param shapes the shapes searched, groups included
/// @param symbol the symbol looked for
bool contains_instance(const Shapes& shapes, SymbolId symbol);

/// The drawing: pages of layered shapes, guides and named styles. Every edit keeps four
/// invariants: at least one page, at least one layer per page, an active page and layer that
/// exist, and ids unique across all shapes of all pages. Layer and shape operations act on the
/// active page.
class Document {
public:
    /// A blank document with one page holding one empty layer.
    /// @param page the page size
    /// @param layer_name name of the first layer
    static Document create(PageSize page, std::string layer_name);

    /// Rebuilds a single-page document read from somewhere else, checking its invariants.
    /// @param page the page size
    /// @param layers layers, back to front
    /// @param guides guide lines
    /// @param active the active layer
    static std::expected<Document, DocumentError>
    restore(PageSize page, std::vector<Layer> layers, std::vector<Guide> guides, LayerId active);

    /// Everything a stored document holds.
    struct Contents {
        PageSize page;
        std::vector<Sheet> sheets;
        std::size_t active_sheet = 0;
        std::vector<Guide> guides;
        std::vector<NamedStyle> styles;
        std::vector<Symbol> symbols;
    };

    /// Rebuilds a multi-page document, checking its invariants.
    /// @param contents pages, guides and styles
    static std::expected<Document, DocumentError> restore(Contents contents);

    /// Every page, in order.
    [[nodiscard]] std::span<const Sheet> sheets() const {
        return sheets_;
    }

    /// Index of the page being edited.
    [[nodiscard]] std::size_t active_sheet() const {
        return active_sheet_;
    }

    /// Adds a page after the active one and makes it active.
    /// @param name the page name; empty means "numbered"
    /// @param layer_name name of its first layer
    std::size_t add_sheet(std::string name, std::string layer_name);

    /// Removes a page and its shapes; the last page cannot go.
    /// @param index the page removed
    std::expected<void, DocumentError> remove_sheet(std::size_t index);

    /// @param index the page to edit
    std::expected<void, DocumentError> activate_sheet(std::size_t index);

    /// @param index the page renamed
    /// @param name its new name
    std::expected<void, DocumentError> rename_sheet(std::size_t index, std::string name);

    /// Saved styles, in the order they were added.
    [[nodiscard]] std::span<const NamedStyle> styles() const {
        return styles_;
    }

    /// Saves a style; a style with the same name is replaced.
    /// @param style the named style
    void save_style(NamedStyle style);

    /// @param index the style removed
    std::expected<void, DocumentError> remove_style(std::size_t index);

    /// Every symbol, in the order they were made.
    [[nodiscard]] std::span<const Symbol> symbols() const {
        return symbols_;
    }

    /// @param id the symbol looked up
    [[nodiscard]] std::optional<std::reference_wrapper<const Symbol>>
    find_symbol(SymbolId id) const;

    /// Saves shapes as a new symbol.
    /// @param name the symbol's name
    /// @param shapes its shapes, in page coordinates
    SymbolId add_symbol(std::string name, std::vector<Shape> shapes);

    /// @param id the symbol renamed
    /// @param name its new name
    std::expected<void, DocumentError> rename_symbol(SymbolId id, std::string name);

    /// Gives a symbol new shapes and refreshes every instance of it, on every page and inside
    /// other symbols; each instance keeps its own place, size and turn.
    /// @param id the symbol changed
    /// @param shapes its new shapes
    std::expected<void, DocumentError> redefine_symbol(SymbolId id, std::vector<Shape> shapes);

    /// Forgets a symbol; its instances stay as plain groups.
    /// @param id the symbol removed
    std::expected<void, DocumentError> remove_symbol(SymbolId id);

    /// How many instances of a symbol there are, on every page.
    /// @param id the symbol counted
    [[nodiscard]] std::size_t instance_count(SymbolId id) const;

    /// Adds a page after the active one holding a copy of a symbol's shapes, marked as the
    /// page where that symbol is edited, and makes it active.
    /// @param id the symbol edited
    /// @param name the page name
    /// @param layer_name name of its layer
    std::expected<std::size_t, DocumentError>
    add_symbol_sheet(SymbolId id, std::string name, std::string layer_name);

    [[nodiscard]] PageSize page() const {
        return page_;
    }

    /// @param page the new page size
    void set_page(PageSize page);

    /// Layers of the active page, back to front.
    [[nodiscard]] std::span<const Layer> layers() const {
        return sheets_[active_sheet_].layers;
    }

    [[nodiscard]] LayerId active_layer() const {
        return sheets_[active_sheet_].active_layer;
    }

    /// @param layer the layer new shapes go to
    std::expected<void, DocumentError> activate_layer(LayerId layer);

    /// Adds a layer in front of the others and makes it active.
    /// @param name the layer name
    LayerId add_layer(std::string name);

    /// Removes a layer and its shapes; the last layer cannot go.
    /// @param layer the layer removed
    std::expected<void, DocumentError> remove_layer(LayerId layer);

    /// @param layer the layer renamed
    /// @param name its new name
    std::expected<void, DocumentError> rename_layer(LayerId layer, std::string name);

    /// @param layer the layer changed
    /// @param visibility shown or hidden
    std::expected<void, DocumentError> set_layer_visibility(LayerId layer, Visibility visibility);

    /// @param layer the layer changed
    /// @param lock locked or not
    std::expected<void, DocumentError> set_layer_lock(LayerId layer, Lock lock);

    /// @param layer the layer moved
    /// @param order where it goes in the layer stack
    std::expected<void, DocumentError> reorder_layer(LayerId layer, ZOrder order);

    /// A fresh id, never handed out before by this document.
    ShapeId allocate_id();

    /// The shape and, recursively, its children with fresh ids.
    /// @param shape the shape renumbered
    Shape with_fresh_ids(Shape shape);

    /// Puts a shape in front of the active layer.
    /// @param shape the shape, with an id not used yet
    std::expected<void, DocumentError> insert(Shape shape);

    /// Puts a shape just in front of another one, in the same layer.
    /// @param anchor the shape it goes in front of
    /// @param shape the shape, with an id not used yet
    std::expected<void, DocumentError> insert_after(ShapeId anchor, Shape shape);

    /// @param id the shape looked up among top-level shapes
    [[nodiscard]] std::optional<ShapeView> find(ShapeId id) const;

    /// @param id the shape located
    [[nodiscard]] std::optional<LayerId> layer_of(ShapeId id) const;

    /// Edits a shape in place; the edit must not change its id.
    /// @param id the shape edited
    /// @param edit the change
    std::expected<void, DocumentError> update(ShapeId id, const std::function<void(Shape&)>& edit);

    /// Swaps a shape for another one at the same place in the stack.
    /// @param id the shape replaced
    /// @param replacement the new shape, with its own id
    std::expected<void, DocumentError> replace(ShapeId id, Shape replacement);

    /// @param ids the shapes removed
    std::expected<void, DocumentError> remove(std::span<const ShapeId> ids);

    /// @param ids the shapes moved in their layers
    /// @param order where they go
    std::expected<void, DocumentError> reorder(std::span<const ShapeId> ids, ZOrder order);

    /// @param ids the shapes moved
    /// @param layer the layer they go to, in front
    std::expected<void, DocumentError> move_to_layer(std::span<const ShapeId> ids, LayerId layer);

    /// Groups shapes into a new group placed where the frontmost of them was.
    /// @param ids at least two shapes
    /// @param group_id the id of the new group
    std::expected<void, DocumentError> group(std::span<const ShapeId> ids, ShapeId group_id);

    /// Replaces a group with its children, their transforms combined with the group's.
    /// @param id the group dissolved
    /// @return the ids of the children, back to front
    std::expected<std::vector<ShapeId>, DocumentError> ungroup(ShapeId id);

    /// The ids sorted back to front; unknown ids are dropped.
    /// @param ids the shapes sorted
    [[nodiscard]] std::vector<ShapeId> back_to_front(std::span<const ShapeId> ids) const;

    /// The frontmost visible, unlocked shape under a point.
    /// @param point where the click lands
    /// @param tolerance how far from an outline still counts, in millimetres
    [[nodiscard]] std::optional<ShapeId> shape_at(Point point, double tolerance) const;

    /// Visible, unlocked shapes selected by an area.
    /// @param area the area
    /// @param mode enclosed or touching
    [[nodiscard]] std::vector<ShapeId> shapes_in(const Rect& area, AreaSelection mode) const;

    /// Every visible, unlocked shape, back to front.
    [[nodiscard]] std::vector<ShapeId> selectable() const;

    [[nodiscard]] std::span<const Guide> guides() const {
        return guides_;
    }

    /// @param guide the guide added
    void add_guide(Guide guide);

    /// @param index the guide moved
    /// @param position its new position
    std::expected<void, DocumentError> move_guide(std::size_t index, double position);

    /// @param index the guide removed
    std::expected<void, DocumentError> remove_guide(std::size_t index);

    friend bool operator==(const Document&, const Document&) = default;

private:
    explicit Document(Contents contents);

    [[nodiscard]] std::vector<Layer>& current_layers() {
        return sheets_[active_sheet_].layers;
    }

    [[nodiscard]] const std::vector<Layer>& current_layers() const {
        return sheets_[active_sheet_].layers;
    }

    void refresh_instances(Shapes& shapes, const Symbol& symbol);

    [[nodiscard]] LayerId& current_active_layer() {
        return sheets_[active_sheet_].active_layer;
    }

    struct Location {
        std::size_t layer;
        std::size_t index;
    };

    [[nodiscard]] std::optional<Location> locate(ShapeId id) const;

    /// Where each top-level shape of the active page sits, filled when first needed. Every hit
    /// is checked against the page, and a stale or missing entry refills it, so no edit has to
    /// remember to clear it. Copies start empty; it never takes part in comparisons.
    struct LocationCache {
        std::unordered_map<std::uint64_t, Location> places;

        LocationCache() = default;
        LocationCache(const LocationCache& /*other*/) {}
        LocationCache& operator=(const LocationCache& other) {
            if (this != &other) {
                places.clear();
            }
            return *this;
        }
        LocationCache(LocationCache&&) noexcept = default;
        LocationCache& operator=(LocationCache&&) noexcept = default;
        ~LocationCache() = default;

        friend bool operator==(const LocationCache& /*left*/, const LocationCache& /*right*/) {
            return true;
        }
    };
    mutable LocationCache locations_;
    [[nodiscard]] std::optional<std::size_t> layer_index(LayerId layer) const;
    [[nodiscard]] bool id_in_use(ShapeId id) const;
    std::expected<void, DocumentError> check_editable(Location location) const;

    PageSize page_;
    std::vector<Sheet> sheets_;
    std::size_t active_sheet_ = 0;
    std::vector<Guide> guides_;
    std::vector<NamedStyle> styles_;
    std::vector<Symbol> symbols_;
    std::uint64_t next_shape_id_ = 1;
    /// No shape of the pages has an id above this: a fresh id is known free at once instead of
    /// being looked for among every shape (which made adding thousands of shapes quadratic).
    /// A bound kept for speed, raised as ids arrive and never lowered; equal documents may hold
    /// different bounds.
    struct IdCeiling {
        std::uint64_t highest = 0;

        friend bool operator==(const IdCeiling& /*left*/, const IdCeiling& /*right*/) {
            return true;
        }
    };
    IdCeiling id_ceiling_;
    /// Raises the next id and the ceiling over ids now in the pages.
    /// @param ids ids that arrived
    void note_ids(std::span<const ShapeId> ids);
    /// A shape about to enter the pages, its ids noted.
    /// @param shape the shape
    Shape noted(Shape shape);
    std::uint64_t next_symbol_id_ = 1;
    std::uint64_t next_layer_id_ = 1;
};

} // namespace borba::draw::domain
