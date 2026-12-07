#pragma once

#include <QWidget>

#include "borba/draw/ui/document_controller.hpp"

class QCheckBox;
class QComboBox;
class QVBoxLayout;
class QDoubleSpinBox;
class QFontComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;
class QTabBar;

namespace borba::draw::ui {

/// Position, size, paint and type-specific values of the selection; page size when nothing
/// is selected.
class PropertiesPanel final : public QWidget {
    Q_OBJECT

public:
    /// @param controller the document edited, outliving the panel
    /// @param parent the owning widget
    explicit PropertiesPanel(DocumentController& controller, QWidget* parent = nullptr);

private:
    QWidget* build_object_page();
    QWidget* build_page_page();
    void refresh();
    void apply_geometry();
    void apply_page();
    void pick_color(bool outline);
    void build_gradient_row(QWidget* page, QVBoxLayout* layout);
    void build_stroke_options(QWidget* page, QVBoxLayout* layout);
    void build_text_layout(QVBoxLayout* layout);
    void apply_gradient();
    void apply_markers();
    void apply_text_layout();
    void refresh_paint(const domain::Shape& front);

    DocumentController& controller_;
    QStackedWidget* pages_ = nullptr;
    QDoubleSpinBox* x_ = nullptr;
    QDoubleSpinBox* y_ = nullptr;
    QDoubleSpinBox* width_ = nullptr;
    QDoubleSpinBox* height_ = nullptr;
    QCheckBox* proportional_ = nullptr;
    QDoubleSpinBox* rotation_ = nullptr;
    QPushButton* fill_ = nullptr;
    QPushButton* stroke_ = nullptr;
    QDoubleSpinBox* stroke_width_ = nullptr;
    QSpinBox* opacity_ = nullptr;
    QWidget* rectangle_box_ = nullptr;
    QDoubleSpinBox* corner_radius_ = nullptr;
    QWidget* polygon_box_ = nullptr;
    QSpinBox* sides_ = nullptr;
    QWidget* text_box_ = nullptr;
    QFontComboBox* font_family_ = nullptr;
    QDoubleSpinBox* font_size_ = nullptr;
    QCheckBox* bold_ = nullptr;
    QCheckBox* italic_ = nullptr;
    QLabel* summary_ = nullptr;
    QComboBox* gradient_kind_ = nullptr;
    QPushButton* gradient_from_ = nullptr;
    QPushButton* gradient_to_ = nullptr;
    QDoubleSpinBox* gradient_angle_ = nullptr;
    domain::Color gradient_from_color_ = domain::brand::MIDNIGHT;
    domain::Color gradient_to_color_ = domain::brand::ELECTRIC_BLUE;
    QComboBox* dash_ = nullptr;
    QComboBox* start_marker_ = nullptr;
    QComboBox* end_marker_ = nullptr;
    QComboBox* alignment_ = nullptr;
    QDoubleSpinBox* letter_spacing_ = nullptr;
    QDoubleSpinBox* line_spacing_ = nullptr;
    QDoubleSpinBox* page_width_ = nullptr;
    QDoubleSpinBox* page_height_ = nullptr;
};

/// The layer stack: front layer on top; checkbox shows or hides, double click renames.
class LayersPanel final : public QWidget {
    Q_OBJECT

public:
    /// @param controller the document edited, outliving the panel
    /// @param parent the owning widget
    explicit LayersPanel(DocumentController& controller, QWidget* parent = nullptr);

private:
    void refresh();
    [[nodiscard]] std::optional<domain::LayerId> current_layer() const;

    DocumentController& controller_;
    std::uint64_t shown_generation_ = DocumentController::NEVER_SEEN;
    QListWidget* list_ = nullptr;
    QPushButton* lock_ = nullptr;
    bool refreshing_ = false;
};

/// Saved styles: save the selection's paint under a name, apply it to other shapes.
class StylesPanel final : public QWidget {
    Q_OBJECT

public:
    /// @param controller the document edited, outliving the panel
    /// @param parent the owning widget
    explicit StylesPanel(DocumentController& controller, QWidget* parent = nullptr);

private:
    void refresh();

    DocumentController& controller_;
    std::uint64_t shown_generation_ = DocumentController::NEVER_SEEN;
    QListWidget* list_ = nullptr;
};

/// Every undoable step, oldest first, with the steps that can be redone after them; a click
/// goes back or forward to that step.
class HistoryPanel final : public QWidget {
    Q_OBJECT

public:
    /// @param controller the document edited, outliving the panel
    /// @param parent the owning widget
    explicit HistoryPanel(DocumentController& controller, QWidget* parent = nullptr);

private:
    void refresh();
    void go_to(int row);

    DocumentController& controller_;
    std::uint64_t shown_generation_ = DocumentController::NEVER_SEEN;
    QListWidget* list_ = nullptr;
    bool refreshing_ = false;
};

/// The pages of the document as tabs under the canvas.
class PagesBar final : public QWidget {
    Q_OBJECT

public:
    /// @param controller the document edited, outliving the bar
    /// @param parent the owning widget
    explicit PagesBar(DocumentController& controller, QWidget* parent = nullptr);

    /// Name shown for a page: its own, or "Page N" when it has none.
    /// @param sheet the page
    /// @param index its position, from 0
    static QString title_of(const domain::Sheet& sheet, std::size_t index);

private:
    void refresh();

    DocumentController& controller_;
    std::uint64_t shown_generation_ = DocumentController::NEVER_SEEN;
    QTabBar* tabs_ = nullptr;
    bool refreshing_ = false;
};

} // namespace borba::draw::ui
