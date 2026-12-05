#pragma once

#include <QApplication>
#include <QColor>
#include <QFont>
#include <QString>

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

/// @param color a brand colour
QColor qt(domain::Color color);

/// Registers the bundled fonts and applies palette, fonts and style sheet to the application.
/// @param application the running application
void install(QApplication& application);

/// The mono label font used for technical labels.
QFont mono_font();

/// The style sheet of the whole interface.
QString style_sheet();

} // namespace borba::draw::ui::theme
