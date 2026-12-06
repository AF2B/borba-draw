#include "borba/draw/infra/pdf_import.hpp"

#include <QDir>
#include <QFile>
#include <QImage>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <algorithm>
#include <array>
#include <cmath>
#include <set>

#include "borba/draw/infra/images.hpp"
#include "borba/draw/infra/svg_import.hpp"

#include "pdf_objects.hpp"

namespace borba::draw::infra {

namespace {

using pdf::Array;
using pdf::Dictionary;
using pdf::Object;
using pdf::ObjectTable;

/// Millimetres in one PDF unit (a point, 1/72 inch).
constexpr double MM_PER_UNIT = 25.4 / 72.0;
/// US Letter, the size the standard assumes for a page without a media box, in points.
constexpr std::array<double, 4> LETTER_BOX{0.0, 0.0, 612.0, 792.0};
constexpr std::size_t BOX_VALUES = 4;
constexpr std::size_t MATRIX_VALUES = 6;
/// Operands of one, two and three points.
constexpr std::size_t ONE_POINT = 2;
constexpr std::size_t TWO_POINTS = 4;
constexpr std::size_t THREE_POINTS = 6;
// Components of a CMYK colour, in order.
constexpr std::size_t CYAN = 0;
constexpr std::size_t MAGENTA = 1;
constexpr std::size_t YELLOW = 2;
constexpr std::size_t KEY = 3;
// Entries of an /Indexed colour space array: [/Indexed base highest lookup].
constexpr std::size_t INDEXED_BASE = 1;
constexpr std::size_t INDEXED_LOOKUP = 3;
/// The header may be preceded by junk, within the first kilobyte.
constexpr qsizetype HEADER_WINDOW = 1024;
constexpr QByteArrayView PDF_HEADER{"%PDF"};
constexpr QByteArrayView POSTSCRIPT_HEADER{"%!PS"};
/// Page trees and forms nested deeper than this are broken or hostile.
constexpr int MAX_NESTING = 32;
/// Operators run per page at most: enough for any real drawing, a guard against bombs.
constexpr std::size_t MAX_OPERATORS = 20'000'000;
/// Shortest outline width kept: PDF's 0 means "thinnest the device can draw".
constexpr double HAIRLINE_MM = 0.1;
constexpr double FULL_CHANNEL = 255.0;
constexpr int BITS_PER_COMPONENT = 8;
constexpr std::size_t GREY_COMPONENTS = 1;
constexpr std::size_t RGB_COMPONENTS = 3;
constexpr std::size_t CMYK_COMPONENTS = 4;
/// Inkscape gets this long to convert one file.
constexpr int CONVERSION_TIMEOUT_MS = 120'000;

/// How colour operands are read.
enum class SpaceKind : std::uint8_t {
    Grey,
    Rgb,
    Cmyk,
    Tint,    ///< Separation or DeviceN: one tint, read as a shade of grey.
    Indexed, ///< One index into a palette.
    Pattern, ///< A pattern: drawn in a neutral grey.
};

struct ColourSpace {
    SpaceKind kind = SpaceKind::Grey;
    SpaceKind base = SpaceKind::Rgb; ///< Palette colours, for Indexed.
    QByteArray palette;              ///< For Indexed: base colours one after another.
};

struct GraphicsState {
    domain::Transform matrix; ///< User space to page millimetres.
    domain::Color fill = domain::brand::BLACK;
    domain::Color stroke = domain::brand::BLACK;
    ColourSpace fill_space;
    ColourSpace stroke_space;
    double line_width = 1.0;
    domain::LineJoin join = domain::LineJoin::Miter;
    domain::LineCap cap = domain::LineCap::Butt;
};

std::uint8_t channel(double value) {
    return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0, 1.0) * FULL_CHANNEL));
}

domain::Color grey(double value) {
    const std::uint8_t level = channel(value);
    return domain::Color::rgb(level, level, level);
}

/// A CMYK colour on screen, the simple way: each ink takes away its share of light.
/// @param values cyan, magenta, yellow and black, 0 to 1
domain::Color from_cmyk(std::span<const double, CMYK_COMPONENTS> values) {
    const double light = 1.0 - std::clamp(values[KEY], 0.0, 1.0);
    return domain::Color::rgb(
        channel((1.0 - values[CYAN]) * light),
        channel((1.0 - values[MAGENTA]) * light),
        channel((1.0 - values[YELLOW]) * light));
}

/// Numbers per colour in a space; one for grey, tints, indices and patterns.
std::size_t components_of(SpaceKind kind) {
    switch (kind) {
    case SpaceKind::Rgb:
        return RGB_COMPONENTS;
    case SpaceKind::Cmyk:
        return CMYK_COMPONENTS;
    case SpaceKind::Grey:
    case SpaceKind::Tint:
    case SpaceKind::Indexed:
    case SpaceKind::Pattern:
        return GREY_COMPONENTS;
    }
    return GREY_COMPONENTS;
}

/// The device space with that many numbers per colour.
SpaceKind kind_of_components(std::size_t components) {
    switch (components) {
    case CMYK_COMPONENTS:
        return SpaceKind::Cmyk;
    case RGB_COMPONENTS:
        return SpaceKind::Rgb;
    default:
        return SpaceKind::Grey;
    }
}

std::vector<double> numbers_of(std::span<const Object> operands) {
    std::vector<double> numbers;
    for (const Object& operand : operands) {
        if (const auto value = operand.number()) {
            numbers.push_back(*value);
        }
    }
    return numbers;
}

std::optional<domain::Rect> box_of(const Object& object, const ObjectTable& table) {
    const Array* values = table.resolve(object).array();
    if (values == nullptr || values->size() != BOX_VALUES) {
        return std::nullopt;
    }
    std::array<double, BOX_VALUES> numbers{};
    for (std::size_t index = 0; index < BOX_VALUES; ++index) {
        const auto value = table.resolve((*values)[index]).number();
        if (!value) {
            return std::nullopt;
        }
        numbers.at(index) = *value;
    }
    const domain::Rect box =
        domain::Rect::spanning({numbers[0], numbers[1]}, {numbers[2], numbers[3]});
    if (box.width() <= 0.0 || box.height() <= 0.0) {
        return std::nullopt;
    }
    return box;
}

std::optional<domain::Transform> matrix_of(const Object& object, const ObjectTable& table) {
    const Array* values = table.resolve(object).array();
    if (values == nullptr || values->size() != MATRIX_VALUES) {
        return std::nullopt;
    }
    domain::AffineMatrix matrix{};
    for (std::size_t index = 0; index < MATRIX_VALUES; ++index) {
        const auto value = table.resolve((*values)[index]).number();
        if (!value || !std::isfinite(*value)) {
            return std::nullopt;
        }
        matrix.at(index) = *value;
    }
    return domain::Transform::from_matrix(matrix);
}

/// The entry a numeric code picks, the first one for codes out of range.
template <class Value, std::size_t Count>
Value coded(const std::array<Value, Count>& table, double code) {
    const auto index = code >= 0.0 && code < static_cast<double>(Count)
                           ? static_cast<std::size_t>(code)
                           : std::size_t{0};
    return table.at(index);
}

/// A page with what it inherits from the page tree.
struct Page {
    const Dictionary* dictionary = nullptr;
    const Dictionary* resources = nullptr;
    domain::Rect box;
};

void collect_pages(
    const Dictionary& node,
    const ObjectTable& table,
    Page inherited,
    int depth,
    std::set<const Dictionary*>& seen,
    std::vector<Page>& pages) {
    if (depth > MAX_NESTING || !seen.insert(&node).second) {
        return;
    }
    if (const Dictionary* resources = table.resolve(node.get("Resources")).dictionary()) {
        inherited.resources = resources;
    }
    if (const auto box = box_of(node.get("CropBox"), table).or_else([&] {
            return box_of(node.get("MediaBox"), table);
        })) {
        inherited.box = *box;
    }
    const Array* kids = table.resolve(node.get("Kids")).array();
    if (kids == nullptr) {
        inherited.dictionary = &node;
        pages.push_back(inherited);
        return;
    }
    for (const Object& kid : *kids) {
        if (const Dictionary* child = table.resolve(kid).dictionary()) {
            collect_pages(*child, table, inherited, depth + 1, seen, pages);
        }
    }
}

/// Runs the content of a page or form and collects what it paints.
class Painter {
public:
    Painter(const ObjectTable& table, std::vector<domain::Shape>& shapes)
        : table_(table)
        , shapes_(shapes) {}

    void
    run(const QByteArray& content, const Dictionary* resources, GraphicsState state, int depth) {
        if (depth > MAX_NESTING) {
            return;
        }
        state_ = std::move(state);
        stack_.clear();
        path_ = {};
        pdf::Lexer lexer{content, 0};
        std::vector<Object> operands;
        while (operators_ < MAX_OPERATORS) {
            auto token = lexer.next();
            if (!token) {
                break;
            }
            const pdf::Keyword* keyword = token->keyword();
            if (keyword == nullptr) {
                operands.push_back(std::move(*token));
                continue;
            }
            ++operators_;
            if (keyword->text == "BI") {
                skip_inline_image(content, lexer);
            } else {
                execute(keyword->text, operands, resources, depth);
            }
            operands.clear();
        }
    }

private:
    static void skip_inline_image(const QByteArray& content, pdf::Lexer& lexer) {
        const qsizetype data = content.indexOf("ID", lexer.position());
        qsizetype end = data < 0 ? -1 : content.indexOf("EI", data + 2);
        while (end > 0) {
            const auto blank = [&](qsizetype index) {
                const char letter = index < content.size() ? content.at(index) : ' ';
                return letter == ' ' || letter == '\n' || letter == '\r' || letter == '\t';
            };
            if (blank(end - 1) && blank(end + 2)) {
                break;
            }
            end = content.indexOf("EI", end + 2);
        }
        lexer.set_position(end < 0 ? content.size() : end + 2);
    }

    void execute(
        const QByteArray& op,
        std::span<const Object> operands,
        const Dictionary* resources,
        int depth) {
        const std::vector<double> values = numbers_of(operands);
        if (!std::ranges::all_of(values, [](double number) { return std::isfinite(number); })) {
            return; // Damaged numbers would throw shapes to infinity.
        }
        const auto value = [&values](std::size_t index) {
            return index < values.size() ? values[index] : 0.0;
        };
        // The n-th point of the operands: x and y one after the other.
        const auto point = [&value](std::size_t pair) {
            return domain::Point{value(2 * pair), value((2 * pair) + 1)};
        };
        if (op == "q") {
            stack_.push_back(state_);
        } else if (op == "Q") {
            if (!stack_.empty()) {
                state_ = stack_.back();
                stack_.pop_back();
            }
        } else if (op == "cm" && values.size() == MATRIX_VALUES) {
            domain::AffineMatrix matrix{};
            std::ranges::copy(values, matrix.begin());
            state_.matrix = domain::Transform::from_matrix(matrix).then(state_.matrix);
        } else if (op == "w" && !values.empty()) {
            state_.line_width = std::abs(value(0));
        } else if (op == "J" && !values.empty()) {
            constexpr std::array CAPS{
                domain::LineCap::Butt, domain::LineCap::Round, domain::LineCap::Square};
            state_.cap = coded(CAPS, value(0));
        } else if (op == "j" && !values.empty()) {
            constexpr std::array JOINS{
                domain::LineJoin::Miter, domain::LineJoin::Round, domain::LineJoin::Bevel};
            state_.join = coded(JOINS, value(0));
        } else if (op == "g" || op == "G") {
            set_space(op == "G", ColourSpace{SpaceKind::Grey, {}, {}}, values);
        } else if (op == "rg" || op == "RG") {
            set_space(op == "RG", ColourSpace{SpaceKind::Rgb, {}, {}}, values);
        } else if (op == "k" || op == "K") {
            set_space(op == "K", ColourSpace{SpaceKind::Cmyk, {}, {}}, values);
        } else if (
            (op == "cs" || op == "CS") && !operands.empty() && operands[0].name() != nullptr) {
            set_space(op == "CS", space_named(*operands[0].name(), resources), {});
        } else if (op == "sc" || op == "scn" || op == "SC" || op == "SCN") {
            const bool stroking = op == "SC" || op == "SCN";
            const ColourSpace& space = stroking ? state_.stroke_space : state_.fill_space;
            (stroking ? state_.stroke : state_.fill) = colour_in(space, values);
        } else if (op == "m" && values.size() >= ONE_POINT) {
            start_subpath(point(0));
        } else if (op == "l" && values.size() >= ONE_POINT) {
            line_to(point(0));
        } else if (op == "c" && values.size() >= THREE_POINTS) {
            curve_to(point(0), point(1), point(2));
        } else if (op == "v" && values.size() >= TWO_POINTS) {
            curve_to(std::nullopt, point(0), point(1));
        } else if (op == "y" && values.size() >= TWO_POINTS) {
            curve_to(point(0), point(1), point(1));
        } else if (op == "h") {
            close_subpath();
        } else if (op == "re" && values.size() >= TWO_POINTS) {
            const domain::Point corner = point(0);
            const domain::Point extent = point(1);
            start_subpath(corner);
            line_to({corner.x + extent.x, corner.y});
            line_to({corner.x + extent.x, corner.y + extent.y});
            line_to({corner.x, corner.y + extent.y});
            close_subpath();
        } else if (op == "S" || op == "s") {
            if (op == "s") {
                close_subpath();
            }
            paint(false, true);
        } else if (op == "f" || op == "F" || op == "f*") {
            paint(true, false);
        } else if (op == "B" || op == "B*" || op == "b" || op == "b*") {
            if (op == "b" || op == "b*") {
                close_subpath();
            }
            paint(true, true);
        } else if (op == "n") {
            path_ = {};
        } else if (op == "Do" && !operands.empty() && operands[0].name() != nullptr) {
            draw_object(*operands[0].name(), resources, depth);
        }
    }

    [[nodiscard]] domain::Point mapped(domain::Point point) const {
        return state_.matrix.apply(point);
    }

    void start_subpath(domain::Point point) {
        if (!path_.subpaths.empty() && path_.subpaths.back().segments.empty()) {
            path_.subpaths.back().start = mapped(point);
        } else {
            path_.subpaths.push_back(domain::SubPath{mapped(point), {}, domain::Closure::Open});
        }
        current_ = point;
    }

    void line_to(domain::Point point) {
        if (path_.subpaths.empty()) {
            start_subpath(point);
            return;
        }
        path_.subpaths.back().segments.emplace_back(domain::LineSegment{mapped(point)});
        current_ = point;
    }

    void curve_to(std::optional<domain::Point> first, domain::Point second, domain::Point end) {
        if (path_.subpaths.empty()) {
            start_subpath(current_);
        }
        path_.subpaths.back().segments.emplace_back(
            domain::CubicSegment{mapped(first.value_or(current_)), mapped(second), mapped(end)});
        current_ = end;
    }

    void close_subpath() {
        if (!path_.subpaths.empty()) {
            path_.subpaths.back().closure = domain::Closure::Closed;
            current_ = state_.matrix.inverted()
                           .value_or(domain::Transform{})
                           .apply(path_.subpaths.back().start);
        }
    }

    void paint(bool fill, bool stroke) {
        std::erase_if(path_.subpaths, [](const domain::SubPath& subpath) {
            return subpath.segments.empty();
        });
        if (path_.subpaths.empty()) {
            path_ = {};
            return;
        }
        domain::Shape shape;
        shape.geometry = domain::PathGeometry{std::move(path_)};
        if (fill) {
            shape.style.fill = domain::Paint{state_.fill};
        }
        if (stroke) {
            const double width =
                std::max(state_.line_width * state_.matrix.mean_scale(), HAIRLINE_MM);
            shape.style.stroke = domain::Stroke{state_.stroke, width, state_.join, state_.cap};
        } else {
            shape.style.stroke.reset();
        }
        shapes_.push_back(std::move(shape));
        path_ = {};
    }

    void set_space(bool stroking, const ColourSpace& space, const std::vector<double>& values) {
        (stroking ? state_.stroke_space : state_.fill_space) = space;
        (stroking ? state_.stroke : state_.fill) =
            values.empty() ? initial_colour(space) : colour_in(space, values);
    }

    static domain::Color initial_colour(const ColourSpace& space) {
        switch (space.kind) {
        case SpaceKind::Grey:
        case SpaceKind::Rgb:
        case SpaceKind::Cmyk:
        case SpaceKind::Indexed:
        case SpaceKind::Tint: // Full tint: the ink itself.
            return domain::brand::BLACK;
        case SpaceKind::Pattern:
            return domain::brand::GREY;
        }
        return domain::brand::BLACK;
    }

    static domain::Color base_colour(SpaceKind kind, std::span<const double> values) {
        std::array<double, CMYK_COMPONENTS> padded{};
        std::ranges::copy(values.first(std::min(values.size(), padded.size())), padded.begin());
        switch (kind) {
        case SpaceKind::Rgb:
            return domain::Color::rgb(
                channel(padded[0]), channel(padded[1]), channel(padded[YELLOW]));
        case SpaceKind::Cmyk:
            return from_cmyk(padded);
        case SpaceKind::Grey:
        case SpaceKind::Tint:
        case SpaceKind::Indexed:
        case SpaceKind::Pattern:
            return grey(padded[0]);
        }
        return domain::brand::BLACK;
    }

    static domain::Color colour_in(const ColourSpace& space, const std::vector<double>& values) {
        switch (space.kind) {
        case SpaceKind::Tint:
            return grey(1.0 - (values.empty() ? 1.0 : values.front()));
        case SpaceKind::Pattern:
            return domain::brand::GREY;
        case SpaceKind::Indexed:
            return palette_colour(space, values.empty() ? 0.0 : values.front());
        case SpaceKind::Grey:
        case SpaceKind::Rgb:
        case SpaceKind::Cmyk:
            break;
        }
        // Device spaces, and anything mis-declared: the operand count tells.
        return base_colour(kind_of_components(values.size()), values);
    }

    static domain::Color palette_colour(const ColourSpace& space, double entry) {
        const auto per_colour = static_cast<qsizetype>(components_of(space.base));
        const auto index = static_cast<qsizetype>(entry);
        const qsizetype start = index * per_colour;
        if (index < 0 || start + per_colour > space.palette.size()) {
            return domain::brand::BLACK;
        }
        std::vector<double> components;
        components.reserve(static_cast<std::size_t>(per_colour));
        for (qsizetype component = 0; component < per_colour; ++component) {
            components.push_back(
                static_cast<unsigned char>(space.palette.at(start + component)) / FULL_CHANNEL);
        }
        return base_colour(space.base, components);
    }

    [[nodiscard]] ColourSpace space_of(const Object& definition, int depth) const {
        const Object& resolved = table_.resolve(definition);
        if (const QByteArray* name = resolved.name()) {
            if (*name == "DeviceRGB" || *name == "CalRGB" || *name == "RGB") {
                return {SpaceKind::Rgb, {}, {}};
            }
            if (*name == "DeviceCMYK" || *name == "CMYK") {
                return {SpaceKind::Cmyk, {}, {}};
            }
            if (*name == "Pattern") {
                return {SpaceKind::Pattern, {}, {}};
            }
            return {SpaceKind::Grey, {}, {}};
        }
        const Array* array = resolved.array();
        if (array == nullptr || array->empty() || depth > MAX_NESTING) {
            return {SpaceKind::Grey, {}, {}};
        }
        const QByteArray* family = table_.resolve(array->front()).name();
        if (family == nullptr) {
            return {SpaceKind::Grey, {}, {}};
        }
        if (*family == "ICCBased" && array->size() > 1) {
            const Dictionary* profile = table_.resolve((*array)[1]).dictionary();
            const auto components =
                profile != nullptr ? table_.resolve(profile->get("N")).number() : std::nullopt;
            return {
                kind_of_components(
                    static_cast<std::size_t>(
                        std::max(components.value_or(static_cast<double>(RGB_COMPONENTS)), 0.0))),
                {},
                {}};
        }
        if (*family == "Separation" || *family == "DeviceN") {
            return {SpaceKind::Tint, {}, {}};
        }
        if (*family == "Pattern") {
            return {SpaceKind::Pattern, {}, {}};
        }
        if ((*family == "Indexed" || *family == "I") && array->size() > INDEXED_LOOKUP) {
            const ColourSpace base = space_of((*array)[INDEXED_BASE], depth + 1);
            const Object& lookup = table_.resolve((*array)[INDEXED_LOOKUP]);
            QByteArray palette;
            if (const auto* text = std::get_if<pdf::Text>(&lookup.value)) {
                palette = text->bytes;
            } else if (const pdf::Stream* stream = lookup.stream()) {
                palette = pdf::decoded(*stream, table_).value_or(QByteArray{});
            }
            return {SpaceKind::Indexed, base.kind, palette};
        }
        if (*family == "CalRGB" || *family == "Lab") {
            return {SpaceKind::Rgb, {}, {}};
        }
        return {SpaceKind::Grey, {}, {}};
    }

    [[nodiscard]] ColourSpace
    space_named(const QByteArray& name, const Dictionary* resources) const {
        if (resources != nullptr) {
            if (const Dictionary* spaces =
                    table_.resolve(resources->get("ColorSpace")).dictionary()) {
                const Object& definition = spaces->get(name);
                if (!std::holds_alternative<std::monostate>(definition.value)) {
                    return space_of(definition, 0);
                }
            }
        }
        return space_of(Object{pdf::Name{name}}, 0);
    }

    void draw_object(const QByteArray& name, const Dictionary* resources, int depth) {
        if (resources == nullptr) {
            return;
        }
        const Dictionary* objects = table_.resolve(resources->get("XObject")).dictionary();
        const pdf::Stream* stream =
            objects != nullptr ? table_.resolve(objects->get(name)).stream() : nullptr;
        if (stream == nullptr || !open_.insert(stream).second) {
            return;
        }
        const QByteArray* subtype = table_.resolve(stream->dictionary.get("Subtype")).name();
        if (subtype != nullptr && *subtype == "Form") {
            draw_form(*stream, resources, depth);
        } else if (subtype != nullptr && *subtype == "Image") {
            draw_image(*stream);
        }
        open_.erase(stream);
    }

    void draw_form(const pdf::Stream& form, const Dictionary* resources, int depth) {
        const auto content = pdf::decoded(form, table_);
        if (!content) {
            return;
        }
        const Dictionary* own = table_.resolve(form.dictionary.get("Resources")).dictionary();
        GraphicsState inner = state_;
        inner.matrix = matrix_of(form.dictionary.get("Matrix"), table_)
                           .value_or(domain::Transform{})
                           .then(state_.matrix);
        const GraphicsState saved = state_;
        const std::vector<GraphicsState> saved_stack = stack_;
        const domain::Path saved_path = path_;
        run(*content, own != nullptr ? own : resources, inner, depth + 1);
        state_ = saved;
        stack_ = saved_stack;
        path_ = saved_path;
    }

    void draw_image(const pdf::Stream& image) {
        const Dictionary& info = image.dictionary;
        const auto* mask = std::get_if<bool>(&table_.resolve(info.get("ImageMask")).value);
        if (mask != nullptr && *mask) {
            return; // A stencil painted in the fill colour: not a picture.
        }
        const auto width = table_.resolve(info.get("Width")).number();
        const auto height = table_.resolve(info.get("Height")).number();
        const auto bits = table_.resolve(info.get("BitsPerComponent")).number();
        if (!width || !height || *width < 1.0 || *height < 1.0) {
            return;
        }
        const std::vector<QByteArray> filters = pdf::filters_of(image, table_);
        const auto data = pdf::decoded(image, table_);
        if (!data) {
            return;
        }
        std::shared_ptr<const domain::ImageData> pixels;
        if (!filters.empty() && (filters.back() == "DCTDecode" || filters.back() == "DCT")) {
            auto jpeg = std::make_shared<domain::ImageData>();
            jpeg->encoded.assign(data->begin(), data->end());
            jpeg->width = static_cast<int>(*width);
            jpeg->height = static_cast<int>(*height);
            pixels = std::move(jpeg);
        } else if (bits.value_or(BITS_PER_COMPONENT) == BITS_PER_COMPONENT) {
            pixels = raw_pixels(
                *data,
                static_cast<int>(*width),
                static_cast<int>(*height),
                space_of(info.get("ColorSpace"), 0));
        }
        if (!pixels) {
            return;
        }
        // The image fills the unit square, its first row at the top (y = 1).
        const domain::Transform flip = domain::Transform::from_matrix({1, 0, 0, -1, 0, 1});
        domain::Shape shape;
        shape.geometry = domain::ImageGeometry{domain::Rect{{0, 0}, {1, 1}}, std::move(pixels)};
        shape.transform = flip.then(state_.matrix);
        shape.style.stroke.reset();
        shapes_.push_back(std::move(shape));
    }

    static std::shared_ptr<const domain::ImageData>
    raw_pixels(const QByteArray& data, int width, int height, const ColourSpace& space) {
        const std::size_t components = components_of(space.kind);
        const qsizetype needed =
            static_cast<qsizetype>(width) * height * static_cast<qsizetype>(components);
        if (needed <= 0 || data.size() < needed) {
            return nullptr;
        }
        QImage picture{width, height, QImage::Format_RGB32};
        qsizetype at = 0;
        std::vector<double> values;
        values.reserve(components);
        for (int y = 0; y < height; ++y) {
            for (int x = 0; x < width; ++x) {
                values.clear();
                for (std::size_t component = 0; component < components; ++component) {
                    values.push_back(static_cast<unsigned char>(data.at(at++)) / FULL_CHANNEL);
                }
                if (space.kind == SpaceKind::Indexed) {
                    values.front() *= FULL_CHANNEL; // Indices are bytes, not fractions.
                }
                const domain::Color colour = colour_in(space, values);
                picture.setPixel(x, y, qRgb(colour.red(), colour.green(), colour.blue()));
            }
        }
        return encoded(picture, ImageEncoding::Png, 0);
    }

    const ObjectTable& table_;
    std::vector<domain::Shape>& shapes_;
    GraphicsState state_;
    std::vector<GraphicsState> stack_;
    domain::Path path_;
    domain::Point current_;
    std::set<const pdf::Stream*> open_;
    std::size_t operators_ = 0;
};

QByteArray page_content(const Dictionary& page, const ObjectTable& table) {
    const Object& contents = table.resolve(page.get("Contents"));
    QByteArray content;
    const auto add = [&](const Object& part) {
        if (const pdf::Stream* stream = table.resolve(part).stream()) {
            content.append(pdf::decoded(*stream, table).value_or(QByteArray{}));
            content.append('\n');
        }
    };
    if (const Array* parts = contents.array()) {
        for (const Object& part : *parts) {
            add(part);
        }
    } else {
        add(contents);
    }
    return content;
}

} // namespace

std::expected<std::vector<domain::Shape>, FileError> import_pdf(const QByteArray& bytes) {
    const QByteArray head = bytes.left(HEADER_WINDOW);
    if (!head.contains(PDF_HEADER)) {
        return std::unexpected(
            head.startsWith(POSTSCRIPT_HEADER) ? FileError::PostScript : FileError::NotPdf);
    }
    const ObjectTable table{bytes};
    if (table.encrypted()) {
        return std::unexpected(FileError::EncryptedPdf);
    }
    const Dictionary* catalog = table.catalog();
    const Dictionary* root =
        catalog != nullptr ? table.resolve(catalog->get("Pages")).dictionary() : nullptr;
    if (root == nullptr) {
        return std::unexpected(FileError::EmptyPdf);
    }
    std::vector<Page> pages;
    std::set<const Dictionary*> seen;
    const domain::Rect letter =
        domain::Rect::spanning({LETTER_BOX[0], LETTER_BOX[1]}, {LETTER_BOX[2], LETTER_BOX[3]});
    collect_pages(*root, table, Page{nullptr, nullptr, letter}, 0, seen, pages);
    if (pages.empty()) {
        return std::unexpected(FileError::EmptyPdf);
    }
    const Page& first = pages.front();
    // PDF space has y going up from the bottom of the page; the drawing has it going down.
    GraphicsState state;
    state.matrix = domain::Transform::from_matrix(
        {MM_PER_UNIT,
         0.0,
         0.0,
         -MM_PER_UNIT,
         -first.box.min.x * MM_PER_UNIT,
         first.box.max.y * MM_PER_UNIT});
    std::vector<domain::Shape> shapes;
    Painter painter{table, shapes};
    painter.run(page_content(*first.dictionary, table), first.resources, state, 0);
    if (shapes.empty()) {
        return std::unexpected(FileError::EmptyPdf);
    }
    if (shapes.size() == 1) {
        return shapes;
    }
    domain::Shape group;
    group.name = "PDF";
    group.geometry = domain::GroupGeometry{std::move(shapes), domain::ClipMode::None, std::nullopt};
    group.style.stroke.reset();
    return std::vector<domain::Shape>{std::move(group)};
}

std::expected<std::vector<domain::Shape>, FileError> import_pdf_file(const QString& path) {
    QFile file{path};
    if (!file.open(QIODevice::ReadOnly)) {
        return std::unexpected(FileError::CannotRead);
    }
    return import_pdf(file.readAll());
}

std::optional<QString> inkscape_program() {
    QString found = QStandardPaths::findExecutable(QStringLiteral("inkscape"));
    if (!found.isEmpty()) {
        return found;
    }
    for (const char* folder :
         {"C:/Program Files/Inkscape/bin", "C:/Program Files (x86)/Inkscape/bin"}) {
        QString candidate =
            QDir{QString::fromLatin1(folder)}.filePath(QStringLiteral("inkscape.exe"));
        if (QFile::exists(candidate)) {
            return candidate;
        }
    }
    return std::nullopt;
}

std::expected<std::vector<domain::Shape>, FileError> import_with_inkscape(const QString& path) {
    if (!QFile::exists(path)) {
        return std::unexpected(FileError::CannotRead);
    }
    const auto program = inkscape_program();
    if (!program) {
        return std::unexpected(FileError::ConverterMissing);
    }
    const QTemporaryDir folder;
    if (!folder.isValid()) {
        return std::unexpected(FileError::CannotWrite);
    }
    const QString output = folder.filePath(QStringLiteral("converted.svg"));
    QProcess inkscape;
    inkscape.start(
        *program,
        {QStringLiteral("--export-type=svg"),
         QStringLiteral("--export-plain-svg"),
         QStringLiteral("--export-filename=") + output,
         path});
    if (!inkscape.waitForFinished(CONVERSION_TIMEOUT_MS) || inkscape.exitCode() != 0 ||
        !QFile::exists(output)) {
        inkscape.kill();
        return std::unexpected(FileError::ConversionFailed);
    }
    return import_svg_file(output);
}

} // namespace borba::draw::infra
