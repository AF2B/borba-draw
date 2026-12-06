#pragma once

#include <QIcon>
#include <QWidget>
#include <map>
#include <utility>
#include <vector>

#include "borba/draw/ui/document_controller.hpp"

class QLabel;
class QListWidget;
class QPushButton;
class QWidget;

namespace borba::draw::ui {

/// The symbols of the document with a thumbnail and how often each is placed: make one from
/// the selection, place, edit, rename (F2) or delete it. While a symbol page is open, a bar
/// offers to finish editing.
class SymbolsPanel final : public QWidget {
    Q_OBJECT

public:
    /// @param controller the document edited, outliving the panel
    /// @param parent the owning widget
    explicit SymbolsPanel(DocumentController& controller, QWidget* parent = nullptr);

    /// Turns the selection into a new symbol, named in sequence.
    void make_symbol();

    /// Saves the open symbol page into its symbol and closes it.
    void finish_editing();

private:
    void refresh();
    void place_current();
    void edit_current();
    void remove_current();
    void renamed(int row);
    [[nodiscard]] std::optional<domain::SymbolId> current() const;

    DocumentController& controller_;
    std::uint64_t shown_generation_ = DocumentController::NEVER_SEEN;
    /// Thumbnails by symbol, kept while the symbol's shapes stay the same.
    std::map<std::uint64_t, std::pair<std::vector<domain::Shape>, QIcon>> thumbnails_;
    QWidget* editing_bar_ = nullptr;
    QLabel* editing_label_ = nullptr;
    QListWidget* list_ = nullptr;
    bool refreshing_ = false;
};

} // namespace borba::draw::ui
