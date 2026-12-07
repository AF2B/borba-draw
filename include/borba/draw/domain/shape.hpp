#pragma once

#include <compare>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <functional>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

#include "borba/draw/domain/color.hpp"
#include "borba/draw/domain/geometry.hpp"
#include "borba/draw/domain/path.hpp"

namespace borba::draw::domain {

/// Identity of a shape, unique inside its document.
struct ShapeId {
    std::uint64_t value = 0;

    friend constexpr auto operator<=>(const ShapeId&, const ShapeId&) = default;
};

/// Whether a shape or layer is drawn.
enum class Visibility : std::uint8_t {
    Visible,
    Hidden,
};

/// Whether a shape or layer accepts edits.
enum class Lock : std::uint8_t {
    Unlocked,
    Locked,
};

/// How two stroked segments meet.
enum class LineJoin : std::uint8_t {
    Miter,
    Round,
    Bevel,
};

/// How an open stroke ends.
enum class LineCap : std::uint8_t {
    Butt,
    Round,
    Square,
};

/// Stroke width of a new shape, in millimetres (a fine pen).
inline constexpr double DEFAULT_STROKE_WIDTH_MM = 0.35;

/// Pattern of dashes along a stroke, scaled by the stroke width.
enum class DashStyle : std::uint8_t {
    Solid,
    Dash,
    Dot,
    DashDot,
};

/// What is drawn at an end of an open stroke.
enum class Marker : std::uint8_t {
    None,
    Arrow,
    Circle,
};

/// The outline drawn along a shape.
struct Stroke {
    Color color = brand::BLACK;
    double width = DEFAULT_STROKE_WIDTH_MM;
    LineJoin join = LineJoin::Miter;
    LineCap cap = LineCap::Butt;
    DashStyle dash = DashStyle::Solid;
    Marker start_marker = Marker::None;
    Marker end_marker = Marker::None;

    friend bool operator==(const Stroke&, const Stroke&) = default;
};

/// Why a style value was refused.
enum class StyleError : std::uint8_t {
    OpacityOutOfRange,     ///< Opacity outside [0, 1].
    StrokeWidthOutOfRange, ///< Stroke width negative or absurdly large.
};

/// How opaque a whole shape is, from 0 (invisible) to 1 (solid).
class Opacity {
public:
    static constexpr double TRANSPARENT = 0.0;
    static constexpr double OPAQUE = 1.0;

    /// @param value between TRANSPARENT and OPAQUE
    static std::expected<Opacity, StyleError> of(double value);

    static constexpr Opacity opaque() {
        return Opacity{OPAQUE};
    }

    [[nodiscard]] constexpr double value() const {
        return value_;
    }

    friend constexpr bool operator==(const Opacity&, const Opacity&) = default;

private:
    constexpr explicit Opacity(double value)
        : value_(value) {}

    double value_;
};

/// Widest stroke accepted, in millimetres.
inline constexpr double MAX_STROKE_WIDTH_MM = 1000.0;

/// Checks a stroke width before it reaches a shape.
/// @param width the width, in millimetres
std::expected<double, StyleError> checked_stroke_width(double width);

/// How colours blend across a gradient.
enum class GradientKind : std::uint8_t {
    Linear, ///< Along the line from `start` to `end`.
    Radial, ///< Outwards from `start`, reaching the last colour at the distance to `end`.
};

/// A colour at a position along a gradient, from 0 (start) to 1 (end).
struct GradientStop {
    double offset = 0.0;
    Color color = brand::BLACK;

    friend bool operator==(const GradientStop&, const GradientStop&) = default;
};

/// Fewest stops a gradient needs.
inline constexpr std::size_t MIN_GRADIENT_STOPS = 2;

/// A gradient fill. `start` and `end` are fractions of the shape's own bounds (0,0 top-left,
/// 1,1 bottom-right), so the gradient follows the shape when it is resized.
struct Gradient {
    GradientKind kind = GradientKind::Linear;
    Point start{0.0, HALFWAY};
    Point end{1.0, HALFWAY};
    std::vector<GradientStop> stops{{0.0, brand::MIDNIGHT}, {1.0, brand::ELECTRIC_BLUE}};

    friend bool operator==(const Gradient&, const Gradient&) = default;
};

/// Whether a gradient can be painted: enough stops, offsets in [0, 1] and in order.
/// @param gradient the gradient checked
bool valid(const Gradient& gradient);

/// What fills a shape: a flat colour or a gradient.
using Paint = std::variant<Color, Gradient>;

/// The colour that best stands for a paint: itself, or the first stop of a gradient.
/// @param paint the paint
Color representative(const Paint& paint);

/// The flat colour of a fill, or nothing for no fill or a gradient.
/// @param fill the fill
std::optional<Color> solid_color(const std::optional<Paint>& fill);

/// Paint of a shape: an absent fill or stroke is not painted.
struct Style {
    std::optional<Paint> fill;
    std::optional<Stroke> stroke = Stroke{};
    Opacity opacity = Opacity::opaque();

    friend bool operator==(const Style&, const Style&) = default;
};

/// Rectangle with optionally rounded corners.
struct RectangleGeometry {
    Rect bounds;
    double corner_radius = 0.0;

    friend bool operator==(const RectangleGeometry&, const RectangleGeometry&) = default;
};

/// Ellipse inscribed in its bounds.
struct EllipseGeometry {
    Rect bounds;

    friend bool operator==(const EllipseGeometry&, const EllipseGeometry&) = default;
};

/// Why a polygon side count was refused.
enum class PolygonError : std::uint8_t {
    TooFewSides,
    TooManySides,
};

/// Number of sides of a regular polygon.
class PolygonSides {
public:
    static constexpr int MIN = 3;
    static constexpr int MAX = 64;
    static constexpr int DEFAULT = 5;

    /// @param count between MIN and MAX
    static std::expected<PolygonSides, PolygonError> of(int count);

    static constexpr PolygonSides standard() {
        return PolygonSides{DEFAULT};
    }

    [[nodiscard]] constexpr int count() const {
        return count_;
    }

    friend constexpr bool operator==(const PolygonSides&, const PolygonSides&) = default;

private:
    constexpr explicit PolygonSides(int count)
        : count_(count) {}

    int count_;
};

/// Regular polygon inscribed in the ellipse of its bounds, first vertex on top.
struct PolygonGeometry {
    Rect bounds;
    PolygonSides sides = PolygonSides::standard();

    friend bool operator==(const PolygonGeometry&, const PolygonGeometry&) = default;
};

/// Free outline made of lines and Bézier curves.
struct PathGeometry {
    Path path;

    friend bool operator==(const PathGeometry&, const PathGeometry&) = default;
};

/// Weight of a typeface.
enum class FontWeight : std::uint8_t {
    Regular,
    Bold,
};

/// Slant of a typeface.
enum class FontSlant : std::uint8_t {
    Upright,
    Italic,
};

/// Typeface of a text, sized in typographic points.
struct Font {
    std::string family;
    double size_pt = 0.0;
    FontWeight weight = FontWeight::Regular;
    FontSlant slant = FontSlant::Upright;

    friend bool operator==(const Font&, const Font&) = default;
};

/// Millimetres in one typographic point (1/72 inch).
inline constexpr double MM_PER_POINT = 25.4 / 72.0;

/// How the lines of a text line up.
enum class TextAlignment : std::uint8_t {
    Left,
    Center,
    Right,
};

/// Neutral letter spacing, in percent of the font's own spacing.
inline constexpr double NORMAL_LETTER_SPACING = 100.0;
/// Neutral line spacing, as a factor of the font's own line height.
inline constexpr double NORMAL_LINE_SPACING = 1.0;

/// Paragraph settings of a text.
struct TextLayout {
    TextAlignment alignment = TextAlignment::Left;
    double letter_spacing = NORMAL_LETTER_SPACING;
    double line_spacing = NORMAL_LINE_SPACING;

    friend bool operator==(const TextLayout&, const TextLayout&) = default;
};

/// Lines of text whose block starts at `origin` (top-left); `extent` is its measured size.
/// With `along`, the text is set on that path instead, starting at its first point.
struct TextGeometry {
    Point origin;
    std::string content;
    Font font;
    Size extent;
    TextLayout layout;
    std::optional<Path> along;

    friend bool operator==(const TextGeometry&, const TextGeometry&) = default;
};

/// Encoded pixels of an image (PNG or JPEG bytes) and their size; shared, never edited.
struct ImageData {
    std::vector<std::uint8_t> encoded;
    int width = 0;
    int height = 0;
};

/// A raster image stretched over its bounds.
struct ImageGeometry {
    Rect bounds;
    std::shared_ptr<const ImageData> data;

    /// Same bounds and same pixels; shared data compares without reading the bytes.
    friend bool operator==(const ImageGeometry& left, const ImageGeometry& right);
};

/// A measured distance: two points, a dimension line `offset` away, and the length as a label.
struct DimensionGeometry {
    Point from;
    Point to;
    double offset = 0.0;

    friend bool operator==(const DimensionGeometry&, const DimensionGeometry&) = default;
};

struct Shape;

/// Identity of a symbol, unique inside its document.
struct SymbolId {
    std::uint64_t value = 0;

    friend constexpr auto operator<=>(const SymbolId&, const SymbolId&) = default;
};

/// Whether a group clips its contents.
enum class ClipMode : std::uint8_t {
    None,            ///< A plain group.
    FirstChildClips, ///< PowerClip: the first child is the container, the others show inside it.
};

/// An ordered list of shapes with value semantics whose copies share every shape until it is
/// changed (copy on write, shape by shape). A copy of a document, such as each undo step, costs a
/// pointer per shape instead of the shapes, and a shape left alone by an edit stays the very same
/// object in both versions, so `&list[index]` tells at once whether it changed.
///
/// Reading is free; `edit` gives write access to one shape and copies it first only when another
/// list still shares it. There is no writable iteration: change shapes one at a time with `edit`
/// or `set`, so an edit never copies shapes it leaves alone.
class Shapes {
public:
    /// Reads the shapes in order.
    class ConstIterator {
    public:
        using iterator_category = std::random_access_iterator_tag;
        using iterator_concept = std::random_access_iterator_tag;
        using value_type = Shape;
        using difference_type = std::ptrdiff_t;
        using pointer = const Shape*;
        using reference = const Shape&;

        ConstIterator() = default;

        reference operator*() const {
            return **at_;
        }
        pointer operator->() const {
            return at_->get();
        }
        reference operator[](difference_type offset) const {
            return *at_[offset];
        }
        ConstIterator& operator++() {
            ++at_;
            return *this;
        }
        ConstIterator operator++(int) {
            ConstIterator before = *this;
            ++at_;
            return before;
        }
        ConstIterator& operator--() {
            --at_;
            return *this;
        }
        ConstIterator operator--(int) {
            ConstIterator before = *this;
            --at_;
            return before;
        }
        ConstIterator& operator+=(difference_type offset) {
            at_ += offset;
            return *this;
        }
        ConstIterator& operator-=(difference_type offset) {
            at_ -= offset;
            return *this;
        }
        friend ConstIterator operator+(ConstIterator iterator, difference_type offset) {
            return iterator += offset;
        }
        friend ConstIterator operator+(difference_type offset, ConstIterator iterator) {
            return iterator += offset;
        }
        friend ConstIterator operator-(ConstIterator iterator, difference_type offset) {
            return iterator -= offset;
        }
        friend difference_type operator-(const ConstIterator& left, const ConstIterator& right) {
            return left.at_ - right.at_;
        }
        friend bool operator==(const ConstIterator&, const ConstIterator&) = default;
        friend auto operator<=>(const ConstIterator&, const ConstIterator&) = default;

    private:
        friend class Shapes;
        explicit ConstIterator(std::vector<std::shared_ptr<Shape>>::const_iterator at)
            : at_(at) {}

        std::vector<std::shared_ptr<Shape>>::const_iterator at_;
    };
    using const_iterator = ConstIterator;
    using iterator = ConstIterator;
    using value_type = Shape;
    using size_type = std::size_t;

    Shapes() = default;
    /// @param shapes the shapes, in order
    Shapes(std::initializer_list<Shape> shapes);
    /// @param shapes the shapes, in order
    // Implicit on purpose: a plain list of shapes is a `Shapes`, wherever one is expected.
    Shapes(std::vector<Shape> shapes); // NOLINT(*-explicit-constructor)

    [[nodiscard]] std::size_t size() const {
        return handles_.size();
    }
    [[nodiscard]] bool empty() const {
        return handles_.empty();
    }
    [[nodiscard]] const_iterator begin() const {
        return const_iterator{handles_.cbegin()};
    }
    [[nodiscard]] const_iterator end() const {
        return const_iterator{handles_.cend()};
    }
    [[nodiscard]] const_iterator cbegin() const {
        return begin();
    }
    [[nodiscard]] const_iterator cend() const {
        return end();
    }
    /// @param index the position read; it must be below `size()`
    [[nodiscard]] const Shape& operator[](std::size_t index) const {
        return *handles_[index];
    }
    [[nodiscard]] const Shape& front() const {
        return *handles_.front();
    }
    [[nodiscard]] const Shape& back() const {
        return *handles_.back();
    }

    /// Write access to one shape, copied first when another list still shares it.
    /// @param index the position changed; it must be below `size()`
    Shape& edit(std::size_t index);

    /// Replaces one shape.
    /// @param index the position replaced; it must be below `size()`
    /// @param shape the new shape
    void set(std::size_t index, Shape shape);

    /// Changes every shape in turn, each copied first when shared: for edits that touch them
    /// all anyway.
    /// @param change what is done to each shape
    void edit_each(const std::function<void(Shape&)>& change);

    /// @param shape the shape added at the end
    void push_back(Shape shape);
    /// Adds a shape of another list at the end, shared rather than copied.
    /// @param source the list holding it
    /// @param index its position there; it must be below `source.size()`
    void push_back_shared(const Shapes& source, std::size_t index);
    /// @param position where the shape goes, from `begin()` to `end()`
    /// @param shape the shape inserted
    void insert(const_iterator position, Shape shape);
    /// @param position the shape removed
    void erase(const_iterator position);
    /// @param first the first shape removed
    /// @param last past the last shape removed
    void erase(const_iterator first, const_iterator last);
    /// Removes the shapes `remove` picks.
    /// @param remove whether a shape goes
    /// @return how many shapes went
    std::size_t erase_if(const std::function<bool(const Shape&)>& remove);
    void pop_back() {
        handles_.pop_back();
    }
    void clear() {
        handles_.clear();
    }
    /// @param capacity shapes room is made for
    void reserve(std::size_t capacity) {
        handles_.reserve(capacity);
    }
    /// @param count the new size; shapes past it are dropped
    void truncate(std::size_t count);
    /// The order reversed; the shapes themselves stay shared.
    void reverse();
    /// Moves one shape to another position, the ones between shifting over; none is copied.
    /// @param from where the shape is; it must be below `size()`
    /// @param to where it goes; it must be below `size()`
    void move_to(std::size_t from, std::size_t to);
    /// Swaps two shapes; neither is copied.
    /// @param first one position; it must be below `size()`
    /// @param second the other; it must be below `size()`
    void swap_at(std::size_t first, std::size_t second);
    /// Moves the shapes `ahead` picks before the others, keeping the order within each part;
    /// no shape is copied.
    /// @param ahead whether a shape goes first
    void stable_partition(const std::function<bool(const Shape&)>& ahead);

    /// The shapes, copied out.
    [[nodiscard]] std::vector<Shape> to_vector() const;

    /// Same shapes in the same order; shared shapes compare without being read.
    friend bool operator==(const Shapes& left, const Shapes& right);

private:
    std::vector<std::shared_ptr<Shape>> handles_;
};

/// Shapes moved and styled as one. With `symbol`, the group is an instance of that symbol:
/// its children are a copy of the symbol's shapes, refreshed whenever the symbol changes.
struct GroupGeometry {
    Shapes children;
    ClipMode clip = ClipMode::None;
    std::optional<SymbolId> symbol;

    friend bool operator==(const GroupGeometry& left, const GroupGeometry& right);
};

/// What a shape is, in its own coordinates.
using Geometry = std::variant<
    RectangleGeometry,
    EllipseGeometry,
    PolygonGeometry,
    PathGeometry,
    TextGeometry,
    GroupGeometry,
    ImageGeometry,
    DimensionGeometry>;

/// Kind of a shape, one per alternative of `Geometry`.
enum class ShapeKind : std::uint8_t {
    Rectangle,
    Ellipse,
    Polygon,
    Path,
    Text,
    Group,
    Image,
    Dimension,
};

/// An object of the drawing: geometry in its own coordinates, mapped to the page by `transform`.
struct Shape {
    ShapeId id;
    std::string name;
    Geometry geometry;
    Transform transform;
    Style style;
    Visibility visibility = Visibility::Visible;
    Lock lock = Lock::Unlocked;

    friend bool operator==(const Shape&, const Shape&) = default;
};

/// @param geometry the geometry classified
ShapeKind kind_of(const Geometry& geometry);

/// Outline of a geometric shape in its own coordinates; nothing for text and groups.
/// @param geometry the geometry outlined
std::optional<Path> primitive_outline(const Geometry& geometry);

/// Bounds of the geometry in the shape's own coordinates.
/// @param geometry the geometry measured
std::optional<Rect> local_bounds(const Geometry& geometry);

/// Bounds of the shape in its parent's coordinates (the page for a top-level shape).
/// @param shape the shape measured
std::optional<Rect> bounds(const Shape& shape);

/// Whether a click at `point` (parent coordinates) lands on the shape.
/// @param shape the shape tested
/// @param point where the click lands
/// @param tolerance how far from the outline still counts, in millimetres
bool hits(const Shape& shape, Point point, double tolerance);

/// The shape with `extra` applied after its own transform.
/// @param shape the shape moved
/// @param extra the map applied on top
Shape transformed(Shape shape, const Transform& extra);

} // namespace borba::draw::domain
