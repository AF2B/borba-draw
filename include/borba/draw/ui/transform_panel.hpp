#pragma once

#include <QWidget>
#include <array>

#include "borba/draw/domain/arrange.hpp"
#include "borba/draw/ui/document_controller.hpp"

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QSpinBox;

namespace borba::draw::ui {

/// Moves, turns, scales, resizes or slants the selection by typed numbers, around one of
/// nine reference points, optionally making successive copies instead.
class TransformPanel final : public QWidget {
    Q_OBJECT

public:
    /// @param controller the document edited, outliving the panel
    /// @param parent the owning widget
    explicit TransformPanel(DocumentController& controller, QWidget* parent = nullptr);

    /// The transformation the panel describes right now.
    [[nodiscard]] domain::NumericTransform request() const;

    /// Applies the transformation to the selection, or to that many copies of it.
    void apply();

private:
    void kind_changed();
    void fill_defaults();
    [[nodiscard]] domain::TransformKind kind() const;

    DocumentController& controller_;
    QComboBox* kind_ = nullptr;
    QLabel* first_label_ = nullptr;
    QLabel* second_label_ = nullptr;
    QDoubleSpinBox* first_ = nullptr;
    QDoubleSpinBox* second_ = nullptr;
    QCheckBox* relative_ = nullptr;
    QButtonGroup* reference_ = nullptr;
    QSpinBox* copies_ = nullptr;
};

} // namespace borba::draw::ui
