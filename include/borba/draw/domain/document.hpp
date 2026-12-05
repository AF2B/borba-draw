#pragma once

#include <compare>
#include <cstdint>
#include <expected>
#include <functional>
#include <optional>
#include <span>
#include <string>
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
    std::vector<Shape> shapes;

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

/// The drawing: page, layers of shapes and guides. Every edit keeps three invariants:
/// at least one layer, an active layer that exists, and ids unique across all shapes.
class Document {
public:
    /// A blank document with one empty layer.
    /// @param page the page size
    /// @param layer_name name of the first layer
    static Document create(PageSize page, std::string layer_name);

    /// Rebuilds a document read from somewhere else, checking its invariants.
    /// @param page the page size
    /// @param layers layers, back to front
    /// @param guides guide lines
    /// @param active the active layer
    static std::expected<Document, DocumentError>
    restore(PageSize page, std::vector<Layer> layers, std::vector<Guide> guides, LayerId active);

    [[nodiscard]] PageSize page() const {
        return page_;
    }

    /// @param page the new page size
    void set_page(PageSize page);

    /// Layers, back to front.
    [[nodiscard]] std::span<const Layer> layers() const {
        return layers_;
    }

    [[nodiscard]] LayerId active_layer() const {
        return active_layer_;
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
    Document(PageSize page, std::vector<Layer> layers, std::vector<Guide> guides, LayerId active);

    struct Location {
        std::size_t layer;
        std::size_t index;
    };

    [[nodiscard]] std::optional<Location> locate(ShapeId id) const;
    [[nodiscard]] std::optional<std::size_t> layer_index(LayerId layer) const;
    [[nodiscard]] bool id_in_use(ShapeId id) const;
    std::expected<void, DocumentError> check_editable(Location location) const;

    PageSize page_;
    std::vector<Layer> layers_;
    std::vector<Guide> guides_;
    LayerId active_layer_;
    std::uint64_t next_shape_id_ = 1;
    std::uint64_t next_layer_id_ = 1;
};

} // namespace borba::draw::domain
