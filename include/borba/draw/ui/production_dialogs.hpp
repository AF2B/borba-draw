#pragma once

#include <QWidget>
#include <cstdint>
#include <optional>
#include <string>

#include "borba/draw/domain/fabrication.hpp"
#include "borba/draw/domain/parts.hpp"
#include "borba/draw/domain/qr.hpp"

/// Dialogs of the Production menu; each `ask` returns nothing when the user cancels.
namespace borba::draw::ui {

/// Cut length, area, weight and cost of the selection, recalculated as material, thickness and
/// prices change; the last values are remembered.
class ProductionSheetDialog final {
public:
    /// @param parent the window the dialog belongs to
    /// @param figures the measurements of the parts
    static void show(QWidget* parent, const domain::ProductionFigures& figures);
};

/// Where the machine origin sits.
enum class MachineOrigin : std::uint8_t {
    Parts, ///< Bottom-left corner of the parts' box.
    Page,  ///< Bottom-left corner of the page.
};

/// Choices of a G-code export.
struct GcodeChoice {
    domain::GcodeOptions options;
    double kerf = 0.0; ///< Width of the cut, compensated by growing the parts by half of it.
    MachineOrigin origin = MachineOrigin::Parts;
};

/// Speeds, kerf, lead-ins, tool commands and origin of a G-code export; remembered.
class GcodeDialog final {
public:
    /// @param parent the window the dialog belongs to
    static std::optional<GcodeChoice> ask(QWidget* parent);
};

/// Choices of nesting.
struct NestChoice {
    domain::Size sheet;
    double gap = 0.0;
    bool may_turn = true;
    bool draw_sheet = true; ///< Adds the sheet's outline to the drawing.
};

/// Sheet size, gap and turning of nesting; remembered.
class NestDialog final {
public:
    /// @param parent the window the dialog belongs to
    static std::optional<NestChoice> ask(QWidget* parent);
};

/// Kind and dimensions of a generated part, with a preview.
class PartDialog final {
public:
    /// @param parent the window the dialog belongs to
    static std::optional<domain::PartSettings> ask(QWidget* parent);
};

/// Choices of a QR code.
struct QrChoice {
    std::string text; ///< What the code says, UTF-8.
    domain::QrCorrection correction = domain::QrCorrection::Medium;
    double size = 0.0; ///< Side of the code, quiet zone left out, in millimetres.
};

/// Text, correction level and size of a QR code, with its module count; size and level are
/// remembered.
class QrDialog final {
public:
    /// @param parent the window the dialog belongs to
    static std::optional<QrChoice> ask(QWidget* parent);
};

} // namespace borba::draw::ui
