#pragma once

#include <QList>
#include <QRect>
#include <span>

namespace borba::draw::ui {

/// Whether a window lies whole on the part of one screen left to windows: across two screens,
/// past an edge or on a monitor no longer connected, it does not.
/// @param window the window's place on the desktop
/// @param areas the part of each screen left to windows, as `available_areas` gives them
/// @return true when one area holds the whole window
[[nodiscard]] bool fits_a_screen(const QRect& window, std::span<const QRect> areas);

/// The part of each connected screen left to windows: the taskbar and docks excluded.
/// @return one area per screen, the primary screen first
[[nodiscard]] QList<QRect> available_areas();

} // namespace borba::draw::ui
