#pragma once

#include <QApplication>
#include <QColor>
#include <QFont>
#include <QString>
#include <cstdint>

#include "borba/draw/domain/color.hpp"

/// The BORBA look (Borba Design System): midnight background, white text, Electric Blue
/// accents, square corners, 1 px borders, no shadows and no gradients.
namespace borba::draw::ui::theme {

/// Family of the interface text (Inter).
inline constexpr auto SANS_FAMILY = "Inter";
/// Family of technical labels, coordinates and data (JetBrains Mono).
inline constexpr auto MONO_FAMILY = "JetBrains Mono";
/// Size of the interface text, in points.
inline constexpr int UI_POINT_SIZE = 10;
/// Size of mono labels, in points.
inline constexpr int LABEL_POINT_SIZE = 8;

/// Light or dark interface, both in BORBA colours.
enum class Mode : std::uint8_t {
    Dark,  ///< Midnight background, white text (the design system default).
    Light, ///< White background, midnight text.
};

/// @param color a brand colour
QColor qt(domain::Color color);

/// Registers the bundled fonts and applies palette, fonts and style sheet to the application.
/// @param application the running application
/// @param mode light or dark
void install(QApplication& application, Mode mode = Mode::Dark);

/// The mode installed last.
Mode mode();

/// Colour of text and icons in the current mode.
domain::Color ink();

/// Colour of the area around the page in the current mode.
domain::Color desk();

/// The mono label font used for technical labels.
QFont mono_font();

/// The style sheet of the whole interface.
/// @param mode light or dark
QString style_sheet(Mode mode);

} // namespace borba::draw::ui::theme
