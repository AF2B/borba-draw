#pragma once

#include <QWidget>
#include <optional>

#include "borba/draw/domain/document.hpp"
#include "borba/draw/infra/exporter.hpp"
#include "borba/draw/ui/tools/tool.hpp"

/// Small modal dialogs; each `ask` returns nothing when the user cancels.
namespace borba::draw::ui {

/// Text content and font of a text object.
class TextDialog final {
public:
    /// @param parent the window the dialog belongs to
    /// @param initial the text and font shown first
    static std::optional<TextEntry> ask(QWidget* parent, const TextEntry& initial);
};

/// Page size, from presets or typed.
class PageSetupDialog final {
public:
    /// @param parent the window the dialog belongs to
    /// @param current the page size shown first
    static std::optional<domain::PageSize> ask(QWidget* parent, domain::PageSize current);
};

/// Choices of a PNG export.
struct PngOptions {
    infra::Dpi dpi = infra::Dpi::clamped(infra::Dpi::DEFAULT);
    infra::Background background = infra::Background::Paper;
};

/// Resolution and background of a PNG export.
class PngExportDialog final {
public:
    /// @param parent the window the dialog belongs to
    static std::optional<PngOptions> ask(QWidget* parent);
};

/// Bleed, crop marks and colours of a print PDF.
class PrintDialog final {
public:
    /// @param parent the window the dialog belongs to
    static std::optional<infra::PrintOptions> ask(QWidget* parent);
};

/// A grid of copies.
struct GridArray {
    int rows = 1;
    int columns = 1;
    domain::Vector spacing;
};

/// Rows, columns and spacing of a grid array.
class GridArrayDialog final {
public:
    /// @param parent the window the dialog belongs to
    /// @param cell the size of the selection, proposed as spacing
    static std::optional<GridArray> ask(QWidget* parent, domain::Size cell);
};

/// Copies around a centre.
struct CircularArray {
    int count = 2;
    double sweep_degrees = 0.0;
};

/// Count and angle of a circular array.
class CircularArrayDialog final {
public:
    /// @param parent the window the dialog belongs to
    static std::optional<CircularArray> ask(QWidget* parent);
};

/// Finds and runs any menu command by typing part of its name.
class CommandPalette final {
public:
    /// @param parent the window the palette belongs to
    /// @param actions the commands offered
    static void run(QWidget* parent, const QList<QAction*>& actions);
};

/// About BorbaDraw: logo, version, licence.
class AboutDialog final {
public:
    /// @param parent the window the dialog belongs to
    static void show(QWidget* parent);
};

/// Every keyboard shortcut, in one table.
class ShortcutsDialog final {
public:
    /// @param parent the window the dialog belongs to
    static void show(QWidget* parent);
};

} // namespace borba::draw::ui
