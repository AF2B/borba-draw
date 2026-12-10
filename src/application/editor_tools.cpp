// Editor commands added with version 2: paint, styles, PowerClip, arrays, knife, eraser,
// outlines, contours, text on paths and pages.
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <utility>

#include "borba/draw/application/editor.hpp"
#include "borba/draw/domain/fabrication.hpp"
#include "borba/draw/domain/reshape.hpp"
#include "borba/draw/domain/warp.hpp"

namespace borba::draw::application {

namespace {

using domain::Document;
using domain::DocumentError;
using domain::Shape;
using domain::ShapeId;

/// Engraving lines are drawn this thin.
constexpr double HATCH_LINE_MM = 0.1;
/// A blend runs between exactly two shapes; combining needs at least two.
constexpr std::size_t MIN_BLENDED = 2;
/// Fewest shapes a PowerClip needs: a container and something inside it.
constexpr std::size_t MIN_POWERCLIP = 2;
/// The knife cuts with two half-planes this far across, in millimetres.
constexpr double KNIFE_REACH_MM = 100'000.0;
// Lines are followed across the eraser's edge in steps of this share of its width, so a line
// that only grazes the eraser still loses what it covers.
constexpr double RUB_STEP_SHARE = 0.25;
/// A contour band is twice the contour distance wide.
constexpr double BAND_PER_DISTANCE = 2.0;

EditResult<> lift(std::expected<void, DocumentError> outcome) {
    if (!outcome) {
        return std::unexpected(EditError{outcome.error()});
    }
    return {};
}

std::unexpected<EditError> fail(EditFailure failure) {
    return std::unexpected(EditError{failure});
}

/// Puts what is left of a shape in its place: the first piece replaces it, the others go
/// right above it, in order.
/// @return the ids of the pieces added above it
EditResult<std::vector<ShapeId>>
place_pieces(Document& next, ShapeId id, std::vector<Shape> pieces) {
    std::vector<ShapeId> added;
    ShapeId below = id;
    for (Shape& piece : pieces) {
        const ShapeId piece_id = piece.id;
        const auto placed = piece_id == id ? next.replace(id, std::move(piece))
                                           : next.insert_after(below, std::move(piece));
        if (!placed) {
            return std::unexpected(EditError{placed.error()});
        }
        if (piece_id != id) {
            added.push_back(piece_id);
        }
        below = piece_id;
    }
    return added;
}

std::vector<ShapeId> ids_of(const Selection& selection) {
    return {selection.ids().begin(), selection.ids().end()};
}

domain::Path closed_polygon(std::span<const domain::Point> corners) {
    domain::SubPath subpath{corners.front(), {}, domain::Closure::Closed};
    for (std::size_t index = 1; index < corners.size(); ++index) {
        subpath.segments.emplace_back(domain::LineSegment{corners[index]});
    }
    return domain::Path{{subpath}};
}

/// The two halves of the plane on either side of the line through `from` and `to`.
std::array<domain::Path, 2> half_planes(domain::Point from, domain::Point to) {
    const domain::Vector along = to - from;
    const double reach = std::max(domain::length(along), domain::LENGTH_EPSILON);
    const domain::Vector direction = along * (KNIFE_REACH_MM / reach);
    const domain::Vector normal{-direction.dy, direction.dx};
    const domain::Point back = from - direction;
    const domain::Point front = to + direction;
    const std::array left{back, front, front + normal, back + normal};
    const std::array right{back, front, front - normal, back - normal};
    return {closed_polygon(left), closed_polygon(right)};
}

Shape path_shape(domain::Path path, const Shape& source) {
    Shape shape{{}, source.name, domain::PathGeometry{std::move(path)}, {}, source.style, {}, {}};
    if (domain::kind_of(source.geometry) == domain::ShapeKind::Group) {
        shape.style = Shape{}.style;
    }
    return shape;
}

domain::Stroke round_pen(double width) {
    return domain::Stroke{
        domain::brand::BLACK, width, domain::LineJoin::Round, domain::LineCap::Round};
}

/// The colour a share of the way from one colour to another.
domain::Color mixed(domain::Color from, domain::Color to, double share) {
    const auto channel = [share](std::uint8_t a, std::uint8_t b) {
        return static_cast<std::uint8_t>(std::lround(a + ((b - a) * share)));
    };
    return domain::Color::rgba(
        channel(from.red(), to.red()),
        channel(from.green(), to.green()),
        channel(from.blue(), to.blue()),
        channel(from.alpha(), to.alpha()));
}

/// The colour that stands for a shape's paint: its fill, else its outline, else black.
domain::Color colour_of(const domain::Style& style) {
    if (style.fill) {
        return domain::representative(*style.fill);
    }
    return style.stroke ? style.stroke->color : domain::brand::BLACK;
}

} // namespace

EditResult<> Editor::set_fill_gradient(const domain::Gradient& gradient) {
    if (!domain::valid(gradient)) {
        return fail(EditFailure::InvalidGradient);
    }
    return restyle_selection(
        EditAction::Fill, [&gradient](domain::Style& style) { style.fill = gradient; });
}

EditResult<> Editor::set_stroke_dash(domain::DashStyle dash) {
    return restyle_selection(EditAction::Stroke, [dash](domain::Style& style) {
        domain::Stroke stroke = style.stroke.value_or(domain::Stroke{});
        stroke.dash = dash;
        style.stroke = stroke;
    });
}

EditResult<> Editor::set_markers(domain::Marker start, domain::Marker end) {
    return restyle_selection(EditAction::Stroke, [start, end](domain::Style& style) {
        domain::Stroke stroke = style.stroke.value_or(domain::Stroke{});
        stroke.start_marker = start;
        stroke.end_marker = end;
        style.stroke = stroke;
    });
}

EditResult<> Editor::apply_style(const domain::Style& style) {
    return restyle_selection(
        EditAction::Styles, [&style](domain::Style& target) { target = style; });
}

EditResult<> Editor::save_style(std::string name) {
    const std::vector<Shape> shapes = selected_shapes();
    if (shapes.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const domain::Style style = shapes.back().style;
    return commit(EditAction::Styles, [&](Document& next) -> EditResult<> {
        next.save_style({std::move(name), style});
        return {};
    });
}

EditResult<> Editor::apply_saved_style(std::size_t index) {
    const auto styles = document().styles();
    if (index >= styles.size()) {
        return std::unexpected(EditError{DocumentError::StyleNotFound});
    }
    return apply_style(styles[index].style);
}

EditResult<> Editor::remove_style(std::size_t index) {
    return commit(
        EditAction::Styles, [index](Document& next) { return lift(next.remove_style(index)); });
}

EditResult<> Editor::powerclip_selection() {
    const std::vector<ShapeId> ordered = document().back_to_front(selection_.ids());
    if (ordered.size() < MIN_POWERCLIP) {
        return fail(EditFailure::NeedsTwoShapes);
    }
    ShapeId group_id{};
    auto outcome = commit(EditAction::PowerClip, [&](Document& next) -> EditResult<> {
        group_id = next.allocate_id();
        if (const auto grouped = next.group(ordered, group_id); !grouped) {
            return lift(grouped);
        }
        return lift(next.update(group_id, [](Shape& shape) {
            if (auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
                group->children.move_to(group->children.size() - 1, 0);
                group->clip = domain::ClipMode::FirstChildClips;
            }
        }));
    });
    if (outcome) {
        selection_.set(std::array{group_id});
    }
    return outcome;
}

EditResult<> Editor::array_selection(std::span<const domain::Transform> maps) {
    const std::vector<Shape> originals = selected_shapes();
    if (originals.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    if (maps.empty()) {
        return fail(EditFailure::InvalidArray);
    }
    std::vector<Shape> copies;
    copies.reserve(originals.size() * maps.size());
    for (const domain::Transform& map : maps) {
        for (const Shape& original : originals) {
            copies.push_back(domain::transformed(original, map));
        }
    }
    return insert(std::move(copies), EditAction::Array);
}

EditResult<> Editor::cut_selection(domain::Point from, domain::Point to) {
    const std::vector<ShapeId> ids = ids_of(selection_);
    if (ids.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const auto [left_side, right_side] = half_planes(from, to);
    std::vector<ShapeId> pieces;
    auto outcome = commit(EditAction::Knife, [&](Document& next) -> EditResult<> {
        bool cut_any = false;
        for (const ShapeId id : ids) {
            const auto found = next.find(id);
            const std::optional<domain::Path> outline =
                found ? outline_in_parent(found->get()) : std::nullopt;
            if (!outline) {
                continue;
            }
            const domain::Path left =
                algebra_.combine(*outline, left_side, domain::BooleanOperation::Intersect);
            const domain::Path right =
                algebra_.combine(*outline, right_side, domain::BooleanOperation::Intersect);
            if (left.empty() || right.empty()) {
                pieces.push_back(id);
                continue;
            }
            const Shape source = found->get();
            Shape first = path_shape(left, source);
            first.id = id;
            if (const auto replaced = next.replace(id, std::move(first)); !replaced) {
                return lift(replaced);
            }
            Shape second = next.with_fresh_ids(path_shape(right, source));
            const ShapeId second_id = second.id;
            if (const auto inserted = next.insert_after(id, std::move(second)); !inserted) {
                return lift(inserted);
            }
            pieces.push_back(id);
            pieces.push_back(second_id);
            cut_any = true;
        }
        if (!cut_any) {
            return fail(EditFailure::NothingToCut);
        }
        return {};
    });
    if (outcome) {
        selection_.set(pieces);
    }
    return outcome;
}

EditResult<> Editor::erase(const domain::Path& stroke, double width) {
    const domain::Path cutter = eraser_area(stroke, width);
    const std::vector<ShapeId> targets = eraser_targets(cutter);
    const double step = width * RUB_STEP_SHARE;
    std::vector<ShapeId> chosen = ids_of(selection_);
    auto outcome = commit(EditAction::Erase, [&](Document& next) -> EditResult<> {
        bool changed = false;
        for (const ShapeId id : targets) {
            const auto found = next.find(id);
            if (!found) {
                continue;
            }
            Rubbed rest = rubbed(found->get(), cutter, step, next);
            if (std::holds_alternative<Untouched>(rest)) {
                continue;
            }
            changed = true;
            if (std::holds_alternative<RubbedAway>(rest)) {
                const std::array gone{id};
                if (const auto removed = next.remove(gone); !removed) {
                    return lift(removed);
                }
                continue;
            }
            if (auto* left = std::get_if<RubbedInto>(&rest)) {
                const auto added = place_pieces(next, id, std::move(left->pieces));
                if (!added) {
                    return std::unexpected(added.error());
                }
                if (std::ranges::find(chosen, id) != chosen.end()) {
                    chosen.insert(chosen.end(), added->begin(), added->end());
                }
            }
        }
        if (!changed) {
            return fail(EditFailure::NothingToErase);
        }
        return {};
    });
    if (outcome) {
        std::erase_if(chosen, [this](ShapeId id) { return !document().find(id); });
        selection_.set(chosen);
    }
    return outcome;
}

domain::Path Editor::eraser_area(const domain::Path& stroke, double width) const {
    return algebra_.stroked(stroke, round_pen(width));
}

std::vector<ShapeId> Editor::eraser_targets(const domain::Path& area) const {
    const std::optional<domain::Rect> reach = domain::bounds(area);
    if (!reach) {
        return {};
    }
    std::vector<ShapeId> targets;
    for (const ShapeId id : ids_of(selection_)) {
        const auto found = document().find(id);
        const std::optional<domain::Rect> box = found ? domain::bounds(found->get()) : std::nullopt;
        if (box && box->intersects(*reach)) {
            targets.push_back(id);
        }
    }
    if (targets.empty()) {
        targets = index().shapes_in(*reach, domain::AreaSelection::Touching);
    }
    return targets;
}

std::vector<ShapeId> Editor::pictures_under_eraser(const domain::Path& area) const {
    std::vector<ShapeId> pictures;
    for (const ShapeId id : eraser_targets(area)) {
        const auto found = document().find(id);
        if (found && domain::kind_of(found->get().geometry) == domain::ShapeKind::Image) {
            pictures.push_back(id);
        }
    }
    return pictures;
}

Editor::Rubbed
Editor::rubbed(const Shape& shape, const domain::Path& cutter, double step, Document& ids) const {
    const std::optional<domain::Rect> box = domain::bounds(shape);
    const std::optional<domain::Rect> reach = domain::bounds(cutter);
    if (!box || !reach || !box->intersects(*reach)) {
        return Untouched{};
    }
    if (domain::kind_of(shape.geometry) == domain::ShapeKind::Group) {
        return rubbed_group(shape, cutter, step, ids);
    }
    const std::optional<domain::Path> outline = outline_in_parent(shape);
    if (!outline) {
        return Untouched{};
    }
    domain::Path rest;
    if (shape.style.fill) {
        if (algebra_.combine(*outline, cutter, domain::BooleanOperation::Intersect).empty()) {
            return Untouched{};
        }
        rest = algebra_.combine(*outline, cutter, domain::BooleanOperation::Subtract);
    } else {
        rest = domain::rubbed_out(*outline, cutter, step);
        if (rest == *outline) {
            return Untouched{};
        }
    }
    if (rest.empty()) {
        return RubbedAway{};
    }
    // A shape of one piece cut apart falls into separate shapes, as the knife leaves them; one
    // already made of several pieces (a traced drawing, a combination) stays one.
    std::vector<domain::Path> parts;
    if (domain::pieces_of(*outline).size() == 1) {
        parts = domain::pieces_of(rest);
    }
    if (parts.size() < 2) {
        parts = {std::move(rest)};
    }
    RubbedInto left;
    left.pieces.reserve(parts.size());
    for (domain::Path& part : parts) {
        Shape piece = path_shape(std::move(part), shape);
        piece.id = left.pieces.empty() ? shape.id : ids.allocate_id();
        left.pieces.push_back(std::move(piece));
    }
    return left;
}

Editor::Rubbed Editor::rubbed_group(
    const Shape& group, const domain::Path& cutter, double step, Document& ids) const {
    const std::optional<domain::Transform> to_group = group.transform.inverted();
    if (!to_group) {
        return Untouched{};
    }
    const domain::Path local_cutter = domain::transformed(cutter, *to_group);
    const double local_step = step / std::max(group.transform.mean_scale(), domain::LENGTH_EPSILON);
    Shape result = group;
    auto* geometry = std::get_if<domain::GroupGeometry>(&result.geometry);
    if (geometry == nullptr) {
        return Untouched{};
    }
    domain::Shapes& members = geometry->children;
    std::vector<ShapeId> gone;
    bool changed = false;
    for (std::size_t index = 0; index < members.size(); ++index) {
        Rubbed rest = rubbed(members[index], local_cutter, local_step, ids);
        if (std::holds_alternative<Untouched>(rest)) {
            continue;
        }
        changed = true;
        if (std::holds_alternative<RubbedAway>(rest)) {
            gone.push_back(members[index].id);
        } else if (auto* left = std::get_if<RubbedInto>(&rest)) {
            std::vector<Shape>& pieces = left->pieces;
            members.set(index, std::move(pieces.front()));
            // The other pieces go right above, and are not rubbed again.
            for (std::size_t extra = 1; extra < pieces.size(); ++extra) {
                ++index;
                members.insert(
                    members.begin() + static_cast<std::ptrdiff_t>(index), std::move(pieces[extra]));
            }
        }
    }
    if (!changed) {
        return Untouched{};
    }
    members.erase_if(
        [&gone](const Shape& member) { return std::ranges::find(gone, member.id) != gone.end(); });
    if (members.empty()) {
        return RubbedAway{};
    }
    return RubbedInto{{std::move(result)}};
}

EditResult<>
Editor::place_over(ShapeId anchor, std::vector<Shape> shapes, EditAction action, AnchorFate fate) {
    if (shapes.empty()) {
        return fail(EditFailure::EmptyResult);
    }
    std::vector<ShapeId> added;
    auto outcome = commit(action, [&](Document& next) -> EditResult<> {
        ShapeId below = anchor;
        for (Shape& draft : shapes) {
            Shape shape = next.with_fresh_ids(std::move(draft));
            const ShapeId id = shape.id;
            if (const auto inserted = next.insert_after(below, std::move(shape)); !inserted) {
                return lift(inserted);
            }
            added.push_back(id);
            below = id;
        }
        switch (fate) {
        case AnchorFate::Keep:
            return {};
        case AnchorFate::Remove: {
            const std::array removed{anchor};
            return lift(next.remove(removed));
        }
        }
        return {};
    });
    if (outcome) {
        selection_.set(added);
    }
    return outcome;
}

EditResult<> Editor::set_image(ShapeId id, domain::ImageGeometry image) {
    const auto found = document().find(id);
    if (!found || domain::kind_of(found->get().geometry) != domain::ShapeKind::Image) {
        return fail(EditFailure::NotAnImage);
    }
    return commit(EditAction::EditImage, [&](Document& next) {
        return lift(next.update(id, [&image](Shape& shape) { shape.geometry = image; }));
    });
}

EditResult<> Editor::outline_to_object() {
    const std::vector<ShapeId> ids = ids_of(selection_);
    if (ids.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    std::vector<ShapeId> created;
    auto outcome = commit(EditAction::OutlineToObject, [&](Document& next) -> EditResult<> {
        for (const ShapeId id : ids) {
            const auto found = next.find(id);
            if (!found || !found->get().style.stroke ||
                domain::kind_of(found->get().geometry) == domain::ShapeKind::Group) {
                continue;
            }
            const Shape source = found->get();
            const std::optional<domain::Path> outline = outline_in_parent(source);
            if (!outline) {
                continue;
            }
            domain::Stroke pen = *source.style.stroke;
            pen.width *= source.transform.mean_scale();
            Shape band = path_shape(algebra_.stroked(*outline, pen), source);
            band.style.fill = pen.color;
            band.style.stroke.reset();
            band = next.with_fresh_ids(std::move(band));
            created.push_back(band.id);
            if (const auto inserted = next.insert_after(id, std::move(band)); !inserted) {
                return lift(inserted);
            }
            if (const auto plain =
                    next.update(id, [](Shape& shape) { shape.style.stroke.reset(); });
                !plain) {
                return lift(plain);
            }
        }
        if (created.empty()) {
            return fail(EditFailure::InvalidStyle);
        }
        return {};
    });
    if (outcome) {
        selection_.set(created);
    }
    return outcome;
}

EditResult<> Editor::offset_selection(double distance) {
    const std::vector<ShapeId> ids = ids_of(selection_);
    if (ids.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    if (std::abs(distance) < domain::LENGTH_EPSILON) {
        return fail(EditFailure::InvalidStyle);
    }
    const auto operation =
        distance > 0.0 ? domain::BooleanOperation::Union : domain::BooleanOperation::Subtract;
    std::vector<ShapeId> created;
    auto outcome = commit(EditAction::Offset, [&](Document& next) -> EditResult<> {
        for (const ShapeId id : ids) {
            const auto found = next.find(id);
            const std::optional<domain::Path> outline =
                found ? outline_in_parent(found->get()) : std::nullopt;
            if (!outline) {
                continue;
            }
            const domain::Path band =
                algebra_.stroked(*outline, round_pen(std::abs(distance) * BAND_PER_DISTANCE));
            domain::Path contour = algebra_.combine(*outline, band, operation);
            if (contour.empty()) {
                continue;
            }
            Shape shape = next.with_fresh_ids(path_shape(std::move(contour), found->get()));
            created.push_back(shape.id);
            if (const auto inserted = next.insert_after(id, std::move(shape)); !inserted) {
                return lift(inserted);
            }
            if (distance > 0.0) {
                const std::array original{id};
                if (const auto raised = next.reorder(original, domain::ZOrder::Raise); !raised) {
                    return lift(raised);
                }
            }
        }
        if (created.empty()) {
            return fail(EditFailure::EmptyResult);
        }
        return {};
    });
    if (outcome) {
        selection_.set(created);
    }
    return outcome;
}

EditResult<> Editor::set_text_layout(domain::ShapeId text, domain::TextLayout layout) {
    const auto found = document().find(text);
    const auto* geometry =
        found ? std::get_if<domain::TextGeometry>(&found->get().geometry) : nullptr;
    if (geometry == nullptr) {
        return fail(EditFailure::NotAText);
    }
    const domain::Size extent = text_.measure(geometry->content, geometry->font, layout);
    return commit(EditAction::EditText, [&](Document& next) {
        return lift(next.update(text, [&](Shape& shape) {
            if (auto* edited = std::get_if<domain::TextGeometry>(&shape.geometry)) {
                edited->layout = layout;
                edited->extent = extent;
            }
        }));
    });
}

EditResult<> Editor::fit_text_to_path(domain::ShapeId text, domain::ShapeId path) {
    const auto text_shape = document().find(text);
    const auto path_shape_view = document().find(path);
    if (!text_shape || !path_shape_view) {
        return std::unexpected(EditError{DocumentError::ShapeNotFound});
    }
    if (domain::kind_of(text_shape->get().geometry) != domain::ShapeKind::Text) {
        return fail(EditFailure::NotAText);
    }
    const std::optional<domain::Path> outline = outline_in_parent(path_shape_view->get());
    const std::optional<domain::Transform> inverse = text_shape->get().transform.inverted();
    if (!outline || !inverse || outline->empty()) {
        return fail(EditFailure::NotAPath);
    }
    const domain::Path along = domain::transformed(*outline, *inverse);
    return commit(EditAction::EditText, [&](Document& next) {
        return lift(next.update(text, [&along](Shape& shape) {
            if (auto* edited = std::get_if<domain::TextGeometry>(&shape.geometry)) {
                edited->along = along;
            }
        }));
    });
}

EditResult<> Editor::straighten_text(domain::ShapeId text) {
    return commit(EditAction::EditText, [text](Document& next) {
        return lift(next.update(text, [](Shape& shape) {
            if (auto* edited = std::get_if<domain::TextGeometry>(&shape.geometry)) {
                edited->along.reset();
            }
        }));
    });
}

EditResult<> Editor::add_sheet(std::string name, std::string layer_name) {
    auto outcome = commit(EditAction::Pages, [&](Document& next) -> EditResult<> {
        next.add_sheet(std::move(name), std::move(layer_name));
        return {};
    });
    selection_.clear();
    return outcome;
}

EditResult<> Editor::remove_sheet(std::size_t index) {
    auto outcome = commit(
        EditAction::Pages, [index](Document& next) { return lift(next.remove_sheet(index)); });
    selection_.clear();
    return outcome;
}

EditResult<> Editor::rename_sheet(std::size_t index, std::string name) {
    return commit(EditAction::Pages, [&](Document& next) {
        return lift(next.rename_sheet(index, std::move(name)));
    });
}

EditResult<> Editor::activate_sheet(std::size_t index) {
    Document next = document();
    if (const auto activated = next.activate_sheet(index); !activated) {
        return lift(activated);
    }
    history_.amend(std::move(next));
    selection_.clear();
    return {};
}

EditResult<> Editor::transform_each(
    std::span<const std::pair<ShapeId, domain::Transform>> moves, EditAction action) {
    if (moves.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    return commit(action, [&](Document& next) -> EditResult<> {
        for (const auto& [id, map] : moves) {
            if (const auto moved = next.update(
                    id, [&map](Shape& shape) { shape = domain::transformed(shape, map); });
                !moved) {
                return lift(moved);
            }
        }
        return {};
    });
}

EditResult<> Editor::replace_outlines(
    std::span<const std::pair<ShapeId, domain::Path>> outlines, EditAction action) {
    if (outlines.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    return commit(action, [&](Document& next) -> EditResult<> {
        for (const auto& [id, outline] : outlines) {
            const auto found = next.find(id);
            if (!found) {
                continue;
            }
            const Shape replacement = path_shape(outline, found->get());
            if (const auto changed = next.update(
                    id,
                    [&replacement](Shape& shape) {
                        shape.geometry = replacement.geometry;
                        shape.transform = {};
                        shape.style = replacement.style;
                    });
                !changed) {
                return lift(changed);
            }
        }
        return {};
    });
}

EditResult<> Editor::add_bridges(double width) {
    const std::vector<ShapeId> ids = ids_of(selection_);
    if (ids.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    std::vector<std::pair<ShapeId, domain::Path>> bridged;
    for (const ShapeId id : ids) {
        const auto found = document().find(id);
        const auto outline = found ? outline_in_parent(found->get()) : std::nullopt;
        if (!outline) {
            continue;
        }
        domain::Path bars;
        for (const domain::Rect& bar : domain::bridge_bars(*outline, width)) {
            bars = domain::concatenated(
                std::move(bars),
                domain::Path{{domain::SubPath{
                    bar.min,
                    {domain::LineSegment{{bar.max.x, bar.min.y}},
                     domain::LineSegment{bar.max},
                     domain::LineSegment{{bar.min.x, bar.max.y}}},
                    domain::Closure::Closed}}});
        }
        if (!bars.empty()) {
            bridged.emplace_back(
                id, algebra_.combine(*outline, bars, domain::BooleanOperation::Subtract));
        }
    }
    if (bridged.empty()) {
        return fail(EditFailure::NoHoles);
    }
    return replace_outlines(bridged, EditAction::Bridges);
}

EditResult<> Editor::clean_up_for_cutting(double tolerance) {
    return reshape_selection(
        [tolerance](const domain::Path& outline) {
            return domain::cleaned_for_cutting(outline, tolerance);
        },
        EditAction::CleanUp);
}

Shape Editor::reshaped(
    const Shape& shape,
    const domain::Transform& parent_to_page,
    const std::function<domain::Path(const domain::Path&)>& reshape) const {
    if (const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
        Shape result = shape;
        auto& children = std::get<domain::GroupGeometry>(result.geometry).children;
        const domain::Transform own = shape.transform.then(parent_to_page);
        for (std::size_t index = 0; index < group->children.size(); ++index) {
            children.set(index, reshaped(group->children[index], own, reshape));
        }
        return result;
    }
    // Images (and anything else without an outline of its own) are left as they are.
    if (domain::kind_of(shape.geometry) == domain::ShapeKind::Image) {
        return shape;
    }
    const auto outline = outline_in_parent(shape);
    const auto to_parent = parent_to_page.inverted();
    if (!outline || !to_parent) {
        return shape;
    }
    const domain::Path page = domain::transformed(*outline, parent_to_page);
    Shape result = path_shape(domain::transformed(reshape(page), *to_parent), shape);
    result.id = shape.id;
    result.visibility = shape.visibility;
    result.lock = shape.lock;
    return result;
}

LocalReshape Editor::prepare_local_reshape(domain::Point centre, double reach) const {
    LocalReshape local;
    for (const ShapeId top : document().back_to_front(selection_.ids())) {
        const auto found = document().find(top);
        if (!found) {
            continue;
        }
        // Mirrors `reshaped`: groups are opened, pictures stay, every other piece is a leaf.
        const auto collect = [&](this const auto& self,
                                 const Shape& shape,
                                 const domain::Transform& parent_to_page,
                                 double inherited_opacity) -> void {
            if (const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry)) {
                const domain::Transform own = shape.transform.then(parent_to_page);
                const double opacity = inherited_opacity * shape.style.opacity.value();
                for (const Shape& child : group->children) {
                    self(child, own, opacity);
                }
                return;
            }
            if (domain::kind_of(shape.geometry) == domain::ShapeKind::Image) {
                return;
            }
            const auto outline = outline_in_parent(shape);
            if (!outline) {
                return;
            }
            domain::Path page = domain::transformed(*outline, parent_to_page);
            if (domain::within_bend(page, centre, reach)) {
                local.leaves.push_back(
                    ReshapedLeaf{top, shape, parent_to_page, inherited_opacity, std::move(page)});
            }
        };
        collect(found->get(), {}, 1.0);
    }
    return local;
}

std::vector<Shape> Editor::reshaped_leaves(const LocalReshape& local, const Reshape& reshape) {
    std::vector<Shape> shapes;
    shapes.reserve(local.leaves.size());
    for (const ReshapedLeaf& leaf : local.leaves) {
        Shape shape = path_shape(reshape(leaf.page_outline), leaf.shape);
        shape.id = leaf.shape.id;
        shape.visibility = leaf.shape.visibility;
        shape.style.opacity =
            domain::Opacity::of(leaf.inherited_opacity * leaf.shape.style.opacity.value())
                .value_or(leaf.shape.style.opacity);
        shapes.push_back(std::move(shape));
    }
    return shapes;
}

EditResult<>
Editor::apply_local_reshape(const LocalReshape& local, const Reshape& reshape, EditAction action) {
    if (local.leaves.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    std::unordered_map<std::uint64_t, Shape> replacements;
    replacements.reserve(local.leaves.size());
    std::vector<ShapeId> tops;
    for (const ReshapedLeaf& leaf : local.leaves) {
        const auto to_parent = leaf.parent_to_page.inverted();
        if (!to_parent) {
            continue;
        }
        Shape replacement =
            path_shape(domain::transformed(reshape(leaf.page_outline), *to_parent), leaf.shape);
        replacement.id = leaf.shape.id;
        replacement.visibility = leaf.shape.visibility;
        replacement.lock = leaf.shape.lock;
        replacements.insert_or_assign(leaf.shape.id.value, std::move(replacement));
        if (std::ranges::find(tops, leaf.top) == tops.end()) {
            tops.push_back(leaf.top);
        }
    }
    // `shape` with each prepared piece inside it swapped for its replacement, or nothing when
    // none is inside: groups are copied only along the way to a replaced piece, so every
    // other piece stays shared with the previous step.
    const auto replaced =
        [&replacements](this const auto& self, const Shape& shape) -> std::optional<Shape> {
        if (const auto found = replacements.find(shape.id.value); found != replacements.end()) {
            return found->second;
        }
        const auto* group = std::get_if<domain::GroupGeometry>(&shape.geometry);
        if (group == nullptr) {
            return std::nullopt;
        }
        std::optional<Shape> result;
        for (std::size_t index = 0; index < group->children.size(); ++index) {
            if (auto child = self(group->children[index])) {
                if (!result) {
                    result = shape;
                }
                std::get<domain::GroupGeometry>(result->geometry)
                    .children.set(index, std::move(*child));
            }
        }
        return result;
    };
    return commit(action, [&](Document& next) -> EditResult<> {
        for (const ShapeId top : tops) {
            const auto changed = next.update(top, [&replaced](Shape& target) {
                if (auto replacement = replaced(target)) {
                    target = std::move(*replacement);
                }
            });
            if (!changed) {
                return lift(changed);
            }
        }
        return {};
    });
}

EditResult<> Editor::reshape_selection(
    const std::function<domain::Path(const domain::Path&)>& reshape, EditAction action) {
    const std::vector<Shape> selected = selected_shapes();
    if (selected.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    return commit(action, [&](Document& next) -> EditResult<> {
        for (const Shape& shape : selected) {
            const Shape replacement = reshaped(shape, {}, reshape);
            if (const auto changed =
                    next.update(shape.id, [&replacement](Shape& target) { target = replacement; });
                !changed) {
                return lift(changed);
            }
        }
        return {};
    });
}

EditResult<> Editor::blend_selection(int steps) {
    const std::vector<Shape> selected = selected_shapes();
    if (selected.size() != MIN_BLENDED) {
        return fail(EditFailure::NeedsTwoShapes);
    }
    const Shape& back = selected.front();
    const Shape& front = selected.back();
    const auto from = outline_in_parent(back);
    const auto to = outline_in_parent(front);
    if (!from || !to) {
        return fail(EditFailure::NotAPath);
    }
    const std::vector<domain::Path> outlines = domain::blended(*from, *to, steps);
    if (outlines.empty()) {
        return fail(EditFailure::EmptyResult);
    }
    std::vector<Shape> children;
    for (std::size_t index = 0; index < outlines.size(); ++index) {
        const double share =
            static_cast<double>(index + 1) / static_cast<double>(outlines.size() + 1);
        Shape step = path_shape(outlines[index], back);
        if (step.style.fill) {
            step.style.fill = mixed(colour_of(back.style), colour_of(front.style), share);
        }
        if (step.style.stroke && back.style.stroke && front.style.stroke) {
            step.style.stroke->color =
                mixed(back.style.stroke->color, front.style.stroke->color, share);
            step.style.stroke->width =
                back.style.stroke->width +
                ((front.style.stroke->width - back.style.stroke->width) * share);
        }
        children.push_back(std::move(step));
    }
    Shape group;
    group.geometry =
        domain::GroupGeometry{std::move(children), domain::ClipMode::None, std::nullopt};
    group.style.stroke.reset();
    return place_over(back.id, {std::move(group)}, EditAction::Blend, AnchorFate::Keep);
}

std::vector<std::pair<ShapeId, domain::Path>> Editor::selected_outlines() const {
    std::vector<std::pair<ShapeId, domain::Path>> outlines;
    for (const Shape& shape : selected_shapes()) {
        // An image's box is not an outline: commands that reshape outlines leave it alone.
        if (domain::kind_of(shape.geometry) == domain::ShapeKind::Image) {
            continue;
        }
        if (auto outline = outline_in_parent(shape)) {
            outlines.emplace_back(shape.id, std::move(*outline));
        }
    }
    return outlines;
}

std::vector<domain::Path> Editor::cutting_outlines(double kerf) const {
    std::vector<Shape> shapes = selected_shapes();
    if (shapes.empty()) {
        // Locked layers hold references (a sheet outline, a photo): they are not cut.
        for (const domain::Layer& layer : document().layers()) {
            if (layer.visibility == domain::Visibility::Visible &&
                layer.lock == domain::Lock::Unlocked) {
                shapes.insert(shapes.end(), layer.shapes.begin(), layer.shapes.end());
            }
        }
    }
    std::vector<domain::Path> outlines;
    for (const Shape& shape : shapes) {
        const auto outline = outline_in_parent(shape);
        if (!outline || outline->empty()) {
            continue;
        }
        if (kerf <= 0.0) {
            outlines.push_back(*outline);
            continue;
        }
        // Growing the filled area by half the kerf moves outer edges out and holes in; open
        // lines are cut along, as drawn.
        domain::Path closed;
        domain::Path open;
        for (const domain::SubPath& subpath : outline->subpaths) {
            (subpath.closure == domain::Closure::Closed ? closed : open)
                .subpaths.push_back(subpath);
        }
        domain::Path compensated = closed.empty() ? closed
                                                  : algebra_.combine(
                                                        closed,
                                                        algebra_.stroked(closed, round_pen(kerf)),
                                                        domain::BooleanOperation::Union);
        outlines.push_back(domain::concatenated(std::move(compensated), open));
    }
    return outlines;
}

namespace {

/// One path made of the outlines of every shape, in page coordinates.
domain::Path joined_outlines(const std::vector<std::pair<ShapeId, domain::Path>>& outlines) {
    domain::Path all;
    for (const auto& [id, outline] : outlines) {
        all = domain::concatenated(std::move(all), outline);
    }
    return all;
}

} // namespace

EditResult<> Editor::merge_selection() {
    return join_curves(-1.0);
}

EditResult<> Editor::join_curves(double tolerance) {
    const auto outlines = selected_outlines();
    if (outlines.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const bool joining = tolerance >= 0.0;
    if (!joining && outlines.size() < MIN_BLENDED) {
        return fail(EditFailure::NeedsTwoShapes);
    }
    domain::Path merged = joined_outlines(outlines);
    if (joining) {
        merged = domain::joined(merged, tolerance);
    }
    const ShapeId keep = outlines.front().first;
    std::vector<ShapeId> gone;
    for (std::size_t index = 1; index < outlines.size(); ++index) {
        gone.push_back(outlines[index].first);
    }
    auto outcome = commit(
        joining ? EditAction::JoinCurves : EditAction::Merge, [&](Document& next) -> EditResult<> {
            const auto found = next.find(keep);
            if (!found) {
                return fail(EditFailure::NothingSelected);
            }
            const Shape replacement = path_shape(merged, found->get());
            if (const auto changed = next.update(
                    keep,
                    [&replacement](Shape& shape) {
                        shape.geometry = replacement.geometry;
                        shape.transform = {};
                        shape.style = replacement.style;
                    });
                !changed) {
                return lift(changed);
            }
            return gone.empty() ? EditResult<>{} : lift(next.remove(gone));
        });
    if (outcome) {
        const std::array kept{keep};
        selection_.set(kept);
    }
    return outcome;
}

EditResult<>
Editor::join_path_with(ShapeId id, domain::Path path, ShapeId other, double tolerance) {
    const auto kept = document().find(id);
    const auto absorbed = document().find(other);
    if (!kept || !absorbed || id == other) {
        return std::unexpected(EditError{DocumentError::ShapeNotFound});
    }
    if (domain::kind_of(kept->get().geometry) != domain::ShapeKind::Path) {
        return fail(EditFailure::NotAPath);
    }
    if (path.empty()) {
        return fail(EditFailure::EmptyResult);
    }
    const std::optional<domain::Path> outline = outline_in_parent(absorbed->get());
    const std::optional<domain::Transform> to_kept = kept->get().transform.inverted();
    if (!outline || !to_kept) {
        return std::unexpected(EditError{DocumentError::ShapeNotFound});
    }
    domain::Path merged = domain::joined(
        domain::concatenated(std::move(path), domain::transformed(*outline, *to_kept)), tolerance);
    auto outcome = commit(EditAction::JoinCurves, [&](Document& next) -> EditResult<> {
        if (const auto changed = next.update(
                id,
                [&merged](Shape& shape) {
                    shape.geometry = domain::PathGeometry{std::move(merged)};
                });
            !changed) {
            return lift(changed);
        }
        const std::array gone{other};
        return lift(next.remove(gone));
    });
    if (outcome) {
        const std::array chosen{id};
        selection_.set(chosen);
    }
    return outcome;
}

EditResult<> Editor::break_apart_selection() {
    const auto outlines = selected_outlines();
    if (outlines.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    std::vector<ShapeId> created;
    auto outcome = commit(EditAction::BreakApart, [&](Document& next) -> EditResult<> {
        for (const auto& [id, outline] : outlines) {
            const std::vector<domain::Path> pieces = domain::pieces_of(outline);
            const auto found = next.find(id);
            if (pieces.size() < 2 || !found) {
                continue;
            }
            const Shape source = found->get();
            ShapeId below = id;
            for (const domain::Path& piece : pieces) {
                Shape shape = next.with_fresh_ids(path_shape(piece, source));
                const ShapeId added = shape.id;
                if (const auto inserted = next.insert_after(below, std::move(shape)); !inserted) {
                    return lift(inserted);
                }
                created.push_back(added);
                below = added;
            }
            const std::array removed{id};
            if (const auto gone = next.remove(removed); !gone) {
                return lift(gone);
            }
        }
        return created.empty() ? fail(EditFailure::EmptyResult) : EditResult<>{};
    });
    if (outcome) {
        selection_.set(created);
    }
    return outcome;
}

EditResult<> Editor::select_same(SameAs match) {
    const std::vector<Shape> selected = selected_shapes();
    if (selected.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    const Shape& model = selected.front();
    const auto same = [&](const Shape& shape) {
        switch (match) {
        case SameAs::Fill:
            return shape.style.fill == model.style.fill;
        case SameAs::Outline:
            return shape.style.stroke == model.style.stroke;
        case SameAs::Kind:
            return domain::kind_of(shape.geometry) == domain::kind_of(model.geometry);
        }
        return false;
    };
    std::vector<ShapeId> found;
    for (const domain::Layer& layer : document().layers()) {
        if (layer.visibility != domain::Visibility::Visible ||
            layer.lock != domain::Lock::Unlocked) {
            continue;
        }
        for (const Shape& shape : layer.shapes) {
            if (shape.visibility == domain::Visibility::Visible &&
                shape.lock == domain::Lock::Unlocked && same(shape)) {
                found.push_back(shape.id);
            }
        }
    }
    selection_.set(found);
    return {};
}

EditResult<> Editor::hatch_selection(double spacing, double angle_degrees) {
    const auto outlines = selected_outlines();
    if (outlines.empty()) {
        return fail(EditFailure::NothingSelected);
    }
    std::vector<ShapeId> created;
    auto outcome = commit(EditAction::Hatch, [&](Document& next) -> EditResult<> {
        for (const auto& [id, outline] : outlines) {
            const domain::Path lines = domain::hatch(outline, spacing, angle_degrees);
            if (lines.empty()) {
                continue;
            }
            Shape shape;
            shape.geometry = domain::PathGeometry{lines};
            shape.style.fill.reset();
            shape.style.stroke = round_pen(HATCH_LINE_MM);
            shape = next.with_fresh_ids(std::move(shape));
            created.push_back(shape.id);
            if (const auto inserted = next.insert_after(id, std::move(shape)); !inserted) {
                return lift(inserted);
            }
        }
        return created.empty() ? fail(EditFailure::EmptyResult) : EditResult<>{};
    });
    if (outcome) {
        selection_.set(created);
    }
    return outcome;
}

} // namespace borba::draw::application
