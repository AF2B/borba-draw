#include "borba/draw/ui/symbols_panel.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>

#include "borba/draw/infra/qt_geometry.hpp"
#include "borba/draw/infra/renderer.hpp"
#include "borba/draw/ui/messages.hpp"

namespace borba::draw::ui {

namespace {

constexpr int THUMBNAIL_PX = 40;
constexpr int THUMBNAIL_MARGIN_PX = 3;
constexpr int SYMBOL_ID_ROLE = Qt::UserRole + 1;
constexpr double HALF = 0.5;

/// The shapes of a symbol drawn to fit a small square.
QPixmap thumbnail(const domain::Symbol& symbol) {
    QPixmap pixmap{THUMBNAIL_PX, THUMBNAIL_PX};
    pixmap.fill(infra::to_qt(domain::brand::WHITE));
    std::vector<domain::Rect> boxes;
    for (const domain::Shape& shape : symbol.shapes) {
        if (const auto box = domain::bounds(shape)) {
            boxes.push_back(*box);
        }
    }
    const auto box = domain::united(boxes);
    if (!box || box->width() <= 0.0 || box->height() <= 0.0) {
        return pixmap;
    }
    const double room = THUMBNAIL_PX - (2.0 * THUMBNAIL_MARGIN_PX);
    const double scale = room / std::max(box->width(), box->height());
    QPainter painter{&pixmap};
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(
        THUMBNAIL_MARGIN_PX + ((room - (box->width() * scale)) * HALF),
        THUMBNAIL_MARGIN_PX + ((room - (box->height() * scale)) * HALF));
    painter.scale(scale, scale);
    painter.translate(-box->min.x, -box->min.y);
    for (const domain::Shape& shape : symbol.shapes) {
        infra::paint_shape(painter, shape);
    }
    return pixmap;
}

} // namespace

SymbolsPanel::SymbolsPanel(DocumentController& controller, QWidget* parent)
    : QWidget(parent)
    , controller_(controller)
    , editing_bar_(new QWidget{this})
    , editing_label_(new QLabel{editing_bar_})
    , list_(new QListWidget{this}) {
    auto* finish = new QPushButton{tr("Finish Editing"), editing_bar_};
    auto* bar = new QHBoxLayout{editing_bar_};
    bar->setContentsMargins({});
    bar->addWidget(editing_label_, 1);
    bar->addWidget(finish);
    editing_label_->setWordWrap(true);

    list_->setIconSize({THUMBNAIL_PX, THUMBNAIL_PX});
    list_->setEditTriggers(QAbstractItemView::EditKeyPressed);
    list_->setToolTip(tr("Double click places the symbol; F2 renames it."));

    auto* make = new QPushButton{tr("New"), this};
    make->setToolTip(tr("Turn the selection into a symbol"));
    auto* place = new QPushButton{tr("Place"), this};
    auto* edit = new QPushButton{tr("Edit"), this};
    auto* remove = new QPushButton{tr("Delete"), this};
    auto* buttons = new QHBoxLayout;
    for (QPushButton* button : {make, place, edit, remove}) {
        buttons->addWidget(button);
    }

    auto* layout = new QVBoxLayout{this};
    layout->setContentsMargins({});
    layout->addWidget(editing_bar_);
    layout->addWidget(list_);
    layout->addLayout(buttons);

    connect(finish, &QPushButton::clicked, this, &SymbolsPanel::finish_editing);
    connect(make, &QPushButton::clicked, this, &SymbolsPanel::make_symbol);
    connect(place, &QPushButton::clicked, this, &SymbolsPanel::place_current);
    connect(edit, &QPushButton::clicked, this, &SymbolsPanel::edit_current);
    connect(remove, &QPushButton::clicked, this, &SymbolsPanel::remove_current);
    connect(list_, &QListWidget::itemDoubleClicked, this, &SymbolsPanel::place_current);
    connect(list_, &QListWidget::itemChanged, this, [this](QListWidgetItem* item) {
        renamed(list_->row(item));
    });
    connect(&controller_, &DocumentController::changed, this, [this] {
        if (controller_.document_changed_since(shown_generation_)) {
            refresh();
        }
    });
    refresh();
}

void SymbolsPanel::refresh() {
    refreshing_ = true;
    const int row = list_->currentRow();
    list_->clear();
    const domain::Document& document = controller_.document();
    for (const domain::Symbol& symbol : document.symbols()) {
        auto& cached = thumbnails_[symbol.id.value];
        if (cached.second.isNull() || cached.first != symbol.shapes) {
            cached = {symbol.shapes, QIcon{thumbnail(symbol)}};
        }
        auto* item = new QListWidgetItem{cached.second, QString::fromStdString(symbol.name), list_};
        item->setData(SYMBOL_ID_ROLE, QVariant::fromValue(symbol.id.value));
        item->setFlags(item->flags() | Qt::ItemIsEditable);
        item->setToolTip(
            tr("Placed %n time(s)", nullptr, static_cast<int>(document.instance_count(symbol.id))));
    }
    list_->setCurrentRow(std::min(row, list_->count() - 1));
    const auto& sheet = document.sheets()[document.active_sheet()];
    const auto edited = sheet.editing ? document.find_symbol(*sheet.editing) : std::nullopt;
    editing_bar_->setVisible(sheet.editing.has_value());
    editing_label_->setText(
        edited ? tr("Editing “%1”").arg(QString::fromStdString(edited->get().name))
               : tr("Editing a symbol"));
    refreshing_ = false;
}

std::optional<domain::SymbolId> SymbolsPanel::current() const {
    const QListWidgetItem* item = list_->currentItem();
    if (item == nullptr) {
        return std::nullopt;
    }
    return domain::SymbolId{item->data(SYMBOL_ID_ROLE).value<std::uint64_t>()};
}

void SymbolsPanel::make_symbol() {
    const auto count = controller_.document().symbols().size() + 1;
    controller_.apply(controller_.editor().make_symbol(tr("Symbol %1").arg(count).toStdString()));
}

void SymbolsPanel::place_current() {
    const auto id = current();
    if (!id) {
        controller_.inform(tr("Pick a symbol in the list."));
        return;
    }
    controller_.apply(
        controller_.editor().place_symbol(*id, controller_.document().page().rect().center()));
}

void SymbolsPanel::edit_current() {
    const auto id = current();
    const auto symbol = id ? controller_.document().find_symbol(*id) : std::nullopt;
    if (!symbol) {
        controller_.inform(tr("Pick a symbol in the list."));
        return;
    }
    const QString name = QString::fromStdString(symbol->get().name);
    controller_.apply(controller_.editor().edit_symbol(
        *id, tr("Symbol: %1").arg(name).toStdString(), messages::layer_name(1).toStdString()));
}

void SymbolsPanel::finish_editing() {
    controller_.apply(controller_.editor().finish_symbol_edit());
}

void SymbolsPanel::remove_current() {
    const auto id = current();
    if (!id) {
        controller_.inform(tr("Pick a symbol in the list."));
        return;
    }
    const auto answer = QMessageBox::question(
        this,
        tr("Delete Symbol"),
        tr("Delete the symbol? Its instances stay in the drawing as plain groups."));
    if (answer == QMessageBox::Yes) {
        controller_.apply(controller_.editor().remove_symbol(*id));
    }
}

void SymbolsPanel::renamed(int row) {
    if (refreshing_ || row < 0) {
        return;
    }
    const QListWidgetItem* item = list_->item(row);
    const auto id = current();
    if (item == nullptr || !id || item->text().trimmed().isEmpty()) {
        refresh();
        return;
    }
    controller_.apply(
        controller_.editor().rename_symbol(*id, item->text().trimmed().toStdString()));
}

} // namespace borba::draw::ui
