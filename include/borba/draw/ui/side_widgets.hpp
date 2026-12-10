#pragma once

#include <QIcon>
#include <QWidget>

#include "borba/draw/domain/document.hpp"
#include "borba/draw/ui/canvas.hpp"
#include "borba/draw/ui/tools/tool.hpp"

namespace borba::draw::ui {

/// Millimetre ruler along one edge of the canvas; dragging out of it creates a guide.
class Ruler final : public QWidget {
    Q_OBJECT

public:
    /// Thickness of a ruler, in pixels.
    static constexpr int THICKNESS_PX = 22;

    /// @param orientation Horizontal runs along the top, Vertical along the left
    /// @param canvas the canvas measured, outliving the ruler
    /// @param parent the owning widget
    Ruler(domain::Orientation orientation, Canvas& canvas, QWidget* parent = nullptr);

    [[nodiscard]] QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

private:
    domain::Orientation orientation_;
    Canvas& canvas_;
    bool dragging_ = false;
};

/// The colour palette: left click fills, right click outlines; the first swatch is "none".
class PaletteBar final : public QWidget {
    Q_OBJECT

public:
    /// @param controller the document coloured, outliving the bar
    /// @param parent the owning widget
    explicit PaletteBar(DocumentController& controller, QWidget* parent = nullptr);

private:
    void apply(std::optional<domain::Color> color, Qt::MouseButton button);
    void refresh_document_colors();

    DocumentController& controller_;
    std::uint64_t shown_generation_ = DocumentController::NEVER_SEEN;
    QWidget* document_colors_ = nullptr;
};

/// Icon of a tool, drawn in code: white on the canvas colour, midnight when hovered.
/// @param kind the tool
QIcon tool_icon(ToolKind kind);

/// Icon of the button that shows the tools a short window has no room for: a white double
/// chevron pointing down, drawn to sit on Electric Blue.
QIcon overflow_icon();

/// The application icon: the B of the logo with its blue dot.
QIcon application_icon();

} // namespace borba::draw::ui
