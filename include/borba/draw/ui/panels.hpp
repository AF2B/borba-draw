#pragma once

#include <QWidget>

#include "borba/draw/ui/document_controller.hpp"

class QCheckBox;
class QDoubleSpinBox;
class QFontComboBox;
class QLabel;
class QListWidget;
class QPushButton;
class QSpinBox;
class QStackedWidget;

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
    QListWidget* list_ = nullptr;
    QPushButton* lock_ = nullptr;
    bool refreshing_ = false;
};

} // namespace borba::draw::ui
