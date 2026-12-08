#pragma once

#include <cstdint>
#include <optional>
#include <vector>

#include "borba/draw/domain/path.hpp"
#include "borba/draw/domain/raster.hpp"

/// Everyday path surgery: splitting and joining outlines, fewer nodes, shaped corners and
/// engraving hatches.
namespace borba::draw::domain {

/// The pieces of an outline: each outer loop with the holes directly inside it (an island
/// inside a hole is a piece of its own). Open sub-paths are pieces of their own.
/// @param path the outline
std::vector<Path> pieces_of(const Path& path);

/// Open sub-paths joined end to end where their ends lie within `tolerance` (reversing them
/// when needed); a sub-path whose two ends meet is closed.
/// @param path the outline
/// @param tolerance largest gap bridged
Path joined(const Path& path, double tolerance);

/// The outline redrawn with as few nodes as fit within `tolerance`; nodes where the outline
/// turns sharply stay corners.
/// @param path the outline
/// @param tolerance how far the result may stray
Path simplified(const Path& path, double tolerance);

/// How a corner between two straight sides is reshaped.
enum class CornerStyle : std::uint8_t {
    Fillet,  ///< Rounded with an arc tangent to both sides.
    Chamfer, ///< Cut off with a straight bevel.
    Scallop, ///< Cut with an arc bowing inwards.
};

/// Every corner between two straight sides reshaped; corners touching curves stay as they
/// are, and sides too short for the radius take what room they have.
/// @param path the outline
/// @param radius fillet radius, or the length cut back from the corner along each side
/// @param style fillet, chamfer or scallop
Path with_corners(const Path& path, double radius, CornerStyle style);

/// Parallel lines `spacing` apart, at `angle_degrees`, filling the inside of a closed outline
/// (non-zero rule): the passes of a laser engraving. Empty when it would take more than
/// 20 000 rows.
/// @param outline the filled outline
/// @param spacing distance between lines
/// @param angle_degrees direction of the lines, counter-clockwise from horizontal
Path hatch(const Path& outline, double spacing, double angle_degrees);

/// The outline pulled at `grab` by `pull`, like a hot bar on the anvil: every point within
/// `reach` of the grab follows by a share that fades smoothly from all of the pull at the grab
/// to nothing at `reach`, and points beyond stay put. Straight sides and long curves near the
/// grab are first split into short curves, so they bend into arcs instead of shearing. Pulling
/// at an end bends the end; pulling in the middle draws an arc.
/// @param path the outline, in the coordinates of `grab`
/// @param grab where it is held
/// @param pull how far that point moves
/// @param reach how far the bend spreads; nothing changes when it is not positive
Path bent(const Path& path, Point grab, Vector pull, double reach);

/// Whether `bent` with this grab and reach changes the path at all: some point of it, or of the
/// box around one of its segments, lies within `reach` of the grab. Whatever it is false for
/// can be left out of a bend.
/// @param path the outline, in the coordinates of `grab`
/// @param grab where it is held
/// @param reach how far the bend spreads; nothing is within it when it is not positive
bool within_bend(const Path& path, Point grab, double reach);

/// One end of an open sub-path.
enum class PathEnd : std::uint8_t {
    Start,  ///< Where the sub-path begins.
    Finish, ///< Where the sub-path ends.
};

/// The path with one open sub-path drawn on from one of its ends, as a pen picks up a line
/// where it stopped: `extension` starts at that end and its segments join the sub-path there.
/// @param path the path continued
/// @param subpath the position of the open sub-path in `path`
/// @param end the end drawn on from
/// @param extension the new stretch, starting at that end
/// @return the path continued, or nothing when there is no such open sub-path
std::optional<Path>
continued(Path path, std::size_t subpath, PathEnd end, const SubPath& extension);

/// The lines of `path` with the stretches inside `cutter` taken out, as an eraser rubs a pencil
/// line: what is left keeps its exact curves, a closed sub-path cut somewhere opens there, and a
/// sub-path wholly inside goes. The path is read as lines, not as a filled area.
/// @param path the lines rubbed, in the coordinates of `cutter`
/// @param cutter the area rubbed out
/// @param step the longest stretch of line that may dip into the cutter unnoticed: a fraction
///   of the narrowest part of the cutter; nothing changes when it is not positive
Path rubbed_out(const Path& path, const Path& cutter, double step);

/// The part of a picture that is not margin: transparent pixels and the border colour within
/// `tolerance_percent` count as margin. Nothing when everything is margin.
/// @param raster the picture
/// @param tolerance_percent how far a margin pixel may stray from the border colour
std::optional<PixelRect> content_rect(const Raster& raster, int tolerance_percent);

} // namespace borba::draw::domain
