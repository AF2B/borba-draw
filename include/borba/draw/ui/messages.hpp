#pragma once

#include <QString>

#include "borba/draw/application/editor.hpp"
#include "borba/draw/domain/color.hpp"
#include "borba/draw/infra/document_format.hpp"

/// Every domain value the interface names, translated in one place.
namespace borba::draw::ui::messages {

/// @param error why a command was refused
QString describe(const application::EditError& error);

/// @param error why a file operation failed
QString describe(infra::FileError error);

/// Name of an undoable step, as in "Undo Move".
/// @param action the step
QString describe(application::EditAction action);

/// @param name a brand swatch
QString describe(domain::brand::SwatchName name);

/// "Layer 3".
/// @param number the layer number
QString layer_name(int number);

} // namespace borba::draw::ui::messages
