#include "borba/draw/ui/main_window.hpp"

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDir>
#include <QDockWidget>
#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QInputDialog>
#include <QLabel>
#include <QMenuBar>
#include <QMessageBox>
#include <QMimeData>
#include <QScrollArea>
#include <QSettings>
#include <QStatusBar>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QUrl>
#include <algorithm>

#include "borba/draw/infra/document_format.hpp"
#include "borba/draw/infra/exporter.hpp"
#include "borba/draw/infra/images.hpp"
#include "borba/draw/infra/svg_import.hpp"
#include "borba/draw/ui/dialogs.hpp"
#include "borba/draw/ui/messages.hpp"
#include "borba/draw/ui/panels.hpp"
#include "borba/draw/ui/side_widgets.hpp"
#include "borba/draw/ui/symbols_panel.hpp"
#include "borba/draw/ui/theme.hpp"
#include "borba/draw/ui/transform_panel.hpp"
#include "borba/draw/ui/update_checker.hpp"
#include "borba/draw/ui/window_placement.hpp"
#include "borba/draw/ui/wordmark.hpp"

#include "file_paths.hpp"

namespace borba::draw::ui {

using file_paths::filter;
using file_paths::last_directory;
using file_paths::remember_directory;
using file_paths::with_extension;

namespace {

constexpr auto APPLICATION_NAME = "BorbaDraw";
constexpr auto SHAPES_MIME = "application/x-borbadraw-shapes";
constexpr auto SVG_MIME = "image/svg+xml";
constexpr auto SVG_TAG = "<svg";

/// Whether the clipboard holds something Paste can place: shapes, an SVG drawing, a picture
/// or files.
bool can_paste(const QMimeData* mime) {
    if (mime == nullptr) {
        return false;
    }
    const bool has_local_file =
        std::ranges::any_of(mime->urls(), [](const QUrl& url) { return url.isLocalFile(); });
    return mime->hasFormat(QString::fromLatin1(SHAPES_MIME)) ||
           mime->hasFormat(QString::fromLatin1(SVG_MIME)) ||
           mime->text().contains(QLatin1StringView{SVG_TAG}) || mime->hasImage() || has_local_file;
}
constexpr auto SVG_EXTENSION = "svg";
constexpr auto PNG_EXTENSION = "png";
constexpr auto PDF_EXTENSION = "pdf";
constexpr auto RECENT_KEY = "recentFiles";
constexpr auto LANGUAGE_KEY = "language";
constexpr auto GEOMETRY_KEY = "window/geometry";
constexpr auto STATE_KEY = "window/state";
constexpr qsizetype MAX_RECENT = 8;
constexpr int DEFAULT_WIDTH = 1440;
constexpr int DEFAULT_HEIGHT = 900;
constexpr int DOCK_WIDTH = 280;
constexpr int TOOL_ICON_PX = 24;
/// Relative heights of the properties and layers panels.
constexpr int PROPERTIES_DOCK_SHARE = 3;
constexpr int LAYERS_DOCK_SHARE = 1;
constexpr int FAILURE_MESSAGE_MS = 6000;
constexpr double DUPLICATE_OFFSET_MM = 5.0;
constexpr double QUARTER_TURN_DEGREES = 90.0;
constexpr double PERCENT = 100.0;
constexpr double MIN_GRID_MM = 0.1;
constexpr double MAX_GRID_MM = 1000.0;
constexpr int GRID_DECIMALS = 2;
/// A modified drawing is copied aside this often, for recovery after a crash.
constexpr int AUTOSAVE_INTERVAL_MS = 120'000;
constexpr auto THEME_KEY = "theme";
constexpr auto LIGHT_THEME_CODE = "light";
constexpr auto DARK_THEME_CODE = "dark";

/// A tool action: text, shortcuts, tool.
struct ToolEntry {
    ToolKind kind;
    const char* text;
    std::array<const char*, 2> keys;
};

constexpr std::array TOOL_ENTRIES{
    ToolEntry{ToolKind::Select, QT_TRANSLATE_NOOP("MainWindow", "Pick"), {"V", nullptr}},
    ToolEntry{ToolKind::Node, QT_TRANSLATE_NOOP("MainWindow", "Shape (nodes)"), {"N", "F10"}},
    ToolEntry{ToolKind::Bend, QT_TRANSLATE_NOOP("MainWindow", "Bend"), {"G", nullptr}},
    ToolEntry{ToolKind::Rectangle, QT_TRANSLATE_NOOP("MainWindow", "Rectangle"), {"R", "F6"}},
    ToolEntry{ToolKind::Ellipse, QT_TRANSLATE_NOOP("MainWindow", "Ellipse"), {"E", "F7"}},
    ToolEntry{ToolKind::Polygon, QT_TRANSLATE_NOOP("MainWindow", "Polygon"), {"Y", nullptr}},
    ToolEntry{ToolKind::Line, QT_TRANSLATE_NOOP("MainWindow", "2-Point Line"), {"L", nullptr}},
    ToolEntry{ToolKind::Pen, QT_TRANSLATE_NOOP("MainWindow", "Bézier Pen"), {"B", nullptr}},
    ToolEntry{ToolKind::Pencil, QT_TRANSLATE_NOOP("MainWindow", "Freehand"), {"P", "F5"}},
    ToolEntry{ToolKind::Text, QT_TRANSLATE_NOOP("MainWindow", "Text"), {"T", "F8"}},
    ToolEntry{ToolKind::Dimension, QT_TRANSLATE_NOOP("MainWindow", "Dimension"), {"D", nullptr}},
    ToolEntry{ToolKind::Measure, QT_TRANSLATE_NOOP("MainWindow", "Measure"), {"M", nullptr}},
    ToolEntry{ToolKind::Eyedropper, QT_TRANSLATE_NOOP("MainWindow", "Eyedropper"), {"I", nullptr}},
    ToolEntry{ToolKind::MagicWand, QT_TRANSLATE_NOOP("MainWindow", "Magic Wand"), {"W", nullptr}},
    ToolEntry{ToolKind::Knife, QT_TRANSLATE_NOOP("MainWindow", "Knife"), {"K", nullptr}},
    ToolEntry{ToolKind::Eraser, QT_TRANSLATE_NOOP("MainWindow", "Eraser"), {"X", nullptr}},
    ToolEntry{ToolKind::Pan, QT_TRANSLATE_NOOP("MainWindow", "Pan"), {"H", nullptr}},
    ToolEntry{ToolKind::Zoom, QT_TRANSLATE_NOOP("MainWindow", "Zoom"), {"Z", nullptr}},
};

std::size_t index_of(ToolKind kind) {
    return static_cast<std::size_t>(kind);
}

} // namespace

QString language_code(Language language) {
    switch (language) {
    case Language::PortugueseBrazil:
        return QStringLiteral("pt_BR");
    case Language::English:
        return QStringLiteral("en");
    }
    return {};
}

theme::Mode saved_theme() {
    const QString code = QSettings{}.value(QString::fromLatin1(THEME_KEY)).toString();
    return code == QLatin1StringView{LIGHT_THEME_CODE} ? theme::Mode::Light : theme::Mode::Dark;
}

Language saved_language() {
    const QString code = QSettings{}.value(QString::fromLatin1(LANGUAGE_KEY)).toString();
    return code == language_code(Language::English) ? Language::English
                                                    : Language::PortugueseBrazil;
}

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent)
    , controller_(algebra_, text_engine_)
    , canvas_(new Canvas{controller_, this})
    , top_ruler_(new Ruler{domain::Orientation::Horizontal, *canvas_, this})
    , left_ruler_(new Ruler{domain::Orientation::Vertical, *canvas_, this})
    , ruler_corner_(new QWidget{this})
    , autosave_timer_(new QTimer{this}) {
    setWindowIcon(application_icon());
    setAcceptDrops(true);
    resize(DEFAULT_WIDTH, DEFAULT_HEIGHT);

    top_ruler_->setFixedHeight(Ruler::THICKNESS_PX);
    left_ruler_->setFixedWidth(Ruler::THICKNESS_PX);
    ruler_corner_->setFixedSize(Ruler::THICKNESS_PX, Ruler::THICKNESS_PX);
    auto* central = new QWidget{this};
    auto* grid = new QGridLayout{central};
    grid->setContentsMargins(0, 0, 0, 0);
    grid->setSpacing(0);
    grid->addWidget(ruler_corner_, 0, 0);
    grid->addWidget(top_ruler_, 0, 1);
    grid->addWidget(left_ruler_, 1, 0);
    grid->addWidget(canvas_, 1, 1);
    auto* pages = new PagesBar{controller_, this};
    pages->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);
    grid->addWidget(pages, 2, 0, 1, 2);
    grid->setRowStretch(1, 1);
    grid->setColumnStretch(1, 1);
    setCentralWidget(central);

    build_menus();
    build_tools();
    build_docks();
    build_status();
    build_updates();

    connect(&controller_, &DocumentController::changed, this, &MainWindow::refresh);
    // Paste is on only while the clipboard holds something it can place.
    const auto follow_clipboard = [this] {
        context_.paste->setEnabled(can_paste(QApplication::clipboard()->mimeData()));
    };
    connect(QApplication::clipboard(), &QClipboard::dataChanged, this, follow_clipboard);
    follow_clipboard();
    connect(&controller_, &DocumentController::failed, this, &MainWindow::show_failure);
    connect(&controller_, &DocumentController::informed, this, [this](const QString& text) {
        message_->setStyleSheet({});
        message_->setText(text);
    });
    connect(canvas_, &Canvas::pictures_rubbed, this, &MainWindow::rub_pictures);
    connect(canvas_, &Canvas::context_menu_requested, this, &MainWindow::show_context_menu);
    connect(canvas_, &Canvas::tool_changed, this, [this](ToolKind kind) {
        tool_actions_.at(index_of(kind))->setChecked(true);
    });
    connect(canvas_, &Canvas::view_changed, this, [this] {
        zoom_->setText(QStringLiteral("%1 %").arg(std::lround(canvas_->view().zoom() * PERCENT)));
    });
    connect(canvas_, &Canvas::cursor_moved, this, [this] {
        const auto position = canvas_->cursor_position();
        position_->setText(
            position ? QStringLiteral("X %1  Y %2 mm")
                           .arg(position->x, 0, 'f', 2)
                           .arg(position->y, 0, 'f', 2)
                     : QString{});
    });

    const QSettings settings;
    placement_restored_ =
        restoreGeometry(settings.value(QString::fromLatin1(GEOMETRY_KEY)).toByteArray());
    restoreState(settings.value(QString::fromLatin1(STATE_KEY)).toByteArray());
    refresh();
    canvas_->setFocus();
    autosave_timer_->setObjectName(QString::fromLatin1(AUTOSAVE_TIMER_NAME));
    connect(autosave_timer_, &QTimer::timeout, this, &MainWindow::autosave);
    autosave_timer_->start(AUTOSAVE_INTERVAL_MS);
    // The drawing kept by an update comes back first; a crash copy is offered after it.
    QTimer::singleShot(0, this, &MainWindow::resume_after_update);
    QTimer::singleShot(0, this, &MainWindow::offer_recovery);
}

void MainWindow::open_path(const QString& path) {
    if (path.endsWith(
            QStringLiteral(".") + QString::fromLatin1(SVG_EXTENSION), Qt::CaseInsensitive)) {
        import_svg_from(path);
        return;
    }
    if (!QFileInfo::exists(path)) {
        forget_recent(path);
        show_failure(tr("%1 is no longer there; it was taken off the recent files.")
                         .arg(QDir::toNativeSeparators(path)));
        return;
    }
    if (!confirm_discard()) {
        return;
    }
    auto document = infra::load_document(path);
    if (!document) {
        show_failure(messages::describe(document.error()));
        return;
    }
    controller_.open(std::move(*document), path);
    remember_recent(path);
    remember_directory(path);
    canvas_->fit_page();
}

void MainWindow::show_placed() {
    // A window left maximized comes back maximized; one left elsewhere only if it shows whole.
    if (placement_restored_ && (isMaximized() || fits_a_screen(geometry(), available_areas()))) {
        show();
        return;
    }
    showMaximized();
}

void MainWindow::closeEvent(QCloseEvent* event) {
    // Closing for an update asks nothing: the drawing was kept for the next BorbaDraw.
    if (!updating_ && !confirm_discard()) {
        event->ignore();
        return;
    }
    forget_recovery();
    QSettings settings;
    settings.setValue(QString::fromLatin1(GEOMETRY_KEY), saveGeometry());
    settings.setValue(QString::fromLatin1(STATE_KEY), saveState());
    event->accept();
}

void MainWindow::dragEnterEvent(QDragEnterEvent* event) {
    if (event->mimeData()->hasUrls() || event->mimeData()->hasImage()) {
        event->acceptProposedAction();
    }
}

void MainWindow::dropEvent(QDropEvent* event) {
    const QMimeData* mime = event->mimeData();
    const QPoint on_canvas = canvas_->mapFrom(this, event->position().toPoint());
    const domain::Point at = canvas_->rect().contains(on_canvas)
                                 ? canvas_->view().to_document(on_canvas)
                                 : controller_.document().page().rect().center();
    QStringList imports;
    for (const QUrl& url : mime->urls()) {
        if (!url.isLocalFile()) {
            continue;
        }
        const QString path = url.toLocalFile();
        if (path.endsWith(
                QStringLiteral(".") + QString::fromLatin1(infra::FILE_EXTENSION),
                Qt::CaseInsensitive)) {
            open_path(path);
        } else {
            imports << path;
        }
    }
    std::vector<PendingPlacement> pending = read_imports(imports);
    if (pending.empty() && mime->hasImage()) {
        if (auto shape = infra::image_shape(qvariant_cast<QImage>(mime->imageData()))) {
            pending.push_back({tr("Image"), {std::move(*shape)}});
        }
    }
    if (!pending.empty()) {
        place_imports(std::move(pending), at);
        event->acceptProposedAction();
    }
}

void MainWindow::build_menus() {
    auto* logo = new Wordmark{menuBar()};
    connect(logo, &Wordmark::activated, this, [this] { AboutDialog::show(this); });
    menuBar()->setCornerWidget(logo, Qt::TopLeftCorner);
    build_file_menu();
    build_edit_menu();
    build_object_menu();
    build_view_menu();
    build_page_menu();
    build_bitmap_menu();
    build_production_menu();
    build_settings_menu();
    build_help_menu();
}

void MainWindow::build_file_menu() {
    QMenu* file = menuBar()->addMenu(tr("&File"));
    file->addAction(tr("&New"), QKeySequence::New, this, &MainWindow::new_document);
    file->addAction(tr("&Open…"), QKeySequence::Open, this, &MainWindow::open_document);
    recent_menu_ = file->addMenu(tr("Open &Recent"));
    file->addSeparator();
    file->addAction(tr("&Save"), QKeySequence::Save, this, &MainWindow::save_in_background);
    file->addAction(
        tr("Save &As…"), QKeySequence::SaveAs, this, &MainWindow::save_as_in_background);
    file->addSeparator();
    QMenu* exports = file->addMenu(tr("&Export"));
    exports->addAction(tr("SVG…"), this, &MainWindow::export_svg);
    exports->addAction(tr("PNG…"), QKeySequence{tr("Ctrl+E")}, this, &MainWindow::export_png);
    exports->addAction(tr("PDF…"), this, &MainWindow::export_pdf);
    add_file_extras(file);
    file->addSeparator();
    file->addAction(tr("Page Set&up…"), this, &MainWindow::page_setup);
    file->addSeparator();
    file->addAction(tr("&Quit"), this, &QWidget::close);
}

void MainWindow::build_edit_menu() {
    QMenu* edit = menuBar()->addMenu(tr("&Edit"));
    undo_ = edit->addAction(tr("&Undo"), QKeySequence::Undo, this, [this] {
        controller_.editor().undo();
        controller_.touch();
    });
    redo_ = edit->addAction(tr("&Redo"), this, [this] {
        controller_.editor().redo();
        controller_.touch();
    });
    redo_->setShortcuts({QKeySequence{tr("Ctrl+Shift+Z")}, QKeySequence{tr("Ctrl+Y")}});
    edit->addSeparator();
    context_.cut = edit->addAction(tr("Cu&t"), QKeySequence::Cut, this, &MainWindow::cut);
    context_.copy = edit->addAction(tr("&Copy"), QKeySequence::Copy, this, &MainWindow::copy);
    selection_actions_ << context_.cut << context_.copy;
    context_.paste = edit->addAction(tr("&Paste"), QKeySequence::Paste, this, &MainWindow::paste);
    selection_actions_
        << (context_.duplicate =
                edit->addAction(tr("&Duplicate"), QKeySequence{tr("Ctrl+D")}, this, [this] {
                    controller_.apply(controller_.editor().duplicate_selection(
                        {DUPLICATE_OFFSET_MM, DUPLICATE_OFFSET_MM}));
                }));
    selection_actions_
        << (context_.remove = edit->addAction(tr("De&lete"), QKeySequence::Delete, this, [this] {
               controller_.apply(controller_.editor().remove_selection());
           }));
    edit->addSeparator();
    edit->addAction(
        tr("Co&mmand Palette…"), QKeySequence{tr("Ctrl+K")}, this, &MainWindow::command_palette);
    context_.select_all = edit->addAction(tr("Select &All"), QKeySequence::SelectAll, this, [this] {
        canvas_->set_tool(ToolKind::Select);
        controller_.editor().select_all();
        controller_.touch();
    });
    add_select_same(edit);
}

void MainWindow::build_object_menu() {
    QMenu* object = menuBar()->addMenu(tr("&Object"));
    auto& editor = controller_.editor();
    context_.group =
        object->addAction(tr("&Group"), QKeySequence{tr("Ctrl+G")}, this, [this, &editor] {
            controller_.apply(editor.group_selection());
        });
    context_.ungroup =
        object->addAction(tr("&Ungroup"), QKeySequence{tr("Ctrl+U")}, this, [this, &editor] {
            controller_.apply(editor.ungroup_selection());
        });
    context_.curves = object->addAction(
        tr("Convert to &Curves"), QKeySequence{tr("Ctrl+Q")}, this, [this, &editor] {
            controller_.apply(editor.convert_selection_to_curves());
        });
    selection_actions_ << context_.group << context_.ungroup << context_.curves;
    object->addSeparator();

    QMenu* shaping = object->addMenu(tr("&Shaping"));
    context_.shaping = shaping;
    selection_actions_ << shaping->addAction(tr("&Weld (union)"), this, [this, &editor] {
        controller_.apply(editor.combine_selection(domain::BooleanOperation::Union));
    });
    selection_actions_ << shaping->addAction(tr("&Trim (back minus front)"), this, [this, &editor] {
        controller_.apply(editor.combine_selection(domain::BooleanOperation::Subtract));
    });
    selection_actions_ << shaping->addAction(tr("&Intersect"), this, [this, &editor] {
        controller_.apply(editor.combine_selection(domain::BooleanOperation::Intersect));
    });

    QMenu* order = object->addMenu(tr("&Order"));
    context_.order = order;
    const auto add_order =
        [&](const QString& text, const QKeySequence& keys, domain::ZOrder z_order) {
            selection_actions_ << order->addAction(text, keys, this, [this, &editor, z_order] {
                controller_.apply(editor.reorder_selection(z_order));
            });
        };
    add_order(tr("To &Front"), QKeySequence{tr("Shift+PgUp")}, domain::ZOrder::ToFront);
    add_order(tr("Forward &One"), QKeySequence{tr("Ctrl+PgUp")}, domain::ZOrder::Raise);
    add_order(tr("Back O&ne"), QKeySequence{tr("Ctrl+PgDown")}, domain::ZOrder::Lower);
    add_order(tr("To &Back"), QKeySequence{tr("Shift+PgDown")}, domain::ZOrder::ToBack);

    QMenu* align = object->addMenu(tr("&Align and Distribute"));
    context_.align = align;
    const auto add_align = [&](const QString& text, domain::Alignment alignment) {
        selection_actions_ << align->addAction(text, this, [this, &editor, alignment] {
            controller_.apply(editor.align_selection(alignment));
        });
    };
    add_align(tr("Align &Left"), domain::Alignment::Left);
    add_align(tr("Align &Centres Horizontally"), domain::Alignment::CenterHorizontal);
    add_align(tr("Align &Right"), domain::Alignment::Right);
    add_align(tr("Align &Top"), domain::Alignment::Top);
    add_align(tr("Align Centres &Vertically"), domain::Alignment::CenterVertical);
    add_align(tr("Align &Bottom"), domain::Alignment::Bottom);
    align->addSeparator();
    selection_actions_ << align->addAction(tr("Distribute &Horizontally"), this, [this, &editor] {
        controller_.apply(editor.distribute_selection(domain::Axis::Horizontal));
    });
    selection_actions_ << align->addAction(tr("Distribute V&ertically"), this, [this, &editor] {
        controller_.apply(editor.distribute_selection(domain::Axis::Vertical));
    });

    object->addSeparator();
    context_.flip_horizontal = object->addAction(
        tr("Flip &Horizontally"), this, [this] { flip(domain::Axis::Horizontal); });
    context_.flip_vertical =
        object->addAction(tr("Flip &Vertically"), this, [this] { flip(domain::Axis::Vertical); });
    context_.rotate_clockwise = object->addAction(
        tr("Rotate 90° Clock&wise"), this, [this] { rotate_quarter(QUARTER_TURN_DEGREES); });
    context_.rotate_counterclockwise =
        object->addAction(tr("Rotate 90° Count&erclockwise"), this, [this] {
            rotate_quarter(-QUARTER_TURN_DEGREES);
        });
    selection_actions_ << context_.flip_horizontal << context_.flip_vertical
                       << context_.rotate_clockwise << context_.rotate_counterclockwise;
    add_object_extras(object);
    add_path_extras(object);
}

void MainWindow::build_view_menu() {
    QMenu* view = menuBar()->addMenu(tr("&View"));
    view_menu_ = view;
    view->addAction(tr("Zoom &In"), QKeySequence::ZoomIn, canvas_, &Canvas::zoom_in);
    view->addAction(tr("Zoom &Out"), QKeySequence::ZoomOut, canvas_, &Canvas::zoom_out);
    view->addAction(tr("&Actual Size"), QKeySequence{tr("Ctrl+1")}, canvas_, &Canvas::zoom_actual);
    view->addAction(tr("Fit &Page"), QKeySequence{tr("Shift+F4")}, canvas_, &Canvas::fit_page);
    selection_actions_ << view->addAction(
        tr("Fit &Selection"), QKeySequence{tr("Shift+F2")}, canvas_, &Canvas::fit_selection);
    view->addSeparator();
    const auto toggle = [&](const QString& text, bool CanvasSettings::* flag) {
        QAction* action = view->addAction(text);
        action->setCheckable(true);
        action->setChecked(canvas_->settings().*flag);
        connect(action, &QAction::toggled, this, [this, flag](bool value) {
            apply_setting(flag, value);
        });
    };
    toggle(tr("Show &Grid"), &CanvasSettings::show_grid);
    toggle(tr("Show G&uides"), &CanvasSettings::show_guides);
    toggle(tr("S&mart Guides"), &CanvasSettings::smart_guides);
    toggle(tr("&Wireframe"), &CanvasSettings::wireframe);
    view->actions().back()->setShortcut(QKeySequence{tr("Shift+F9")});
    QAction* rulers = view->addAction(tr("Show &Rulers"));
    rulers->setCheckable(true);
    rulers->setChecked(true);
    connect(rulers, &QAction::toggled, this, [this](bool shown) {
        top_ruler_->setVisible(shown);
        left_ruler_->setVisible(shown);
        ruler_corner_->setVisible(shown);
    });
    view->addSeparator();
    toggle(tr("Snap &to Grid"), &CanvasSettings::snap_to_grid);
    toggle(tr("Snap to Gui&des"), &CanvasSettings::snap_to_guides);
    toggle(tr("Snap to O&bjects"), &CanvasSettings::snap_to_objects);
    view->addAction(tr("Grid Spa&cing…"), this, &MainWindow::set_grid_spacing);
}

void MainWindow::build_settings_menu() {
    QMenu* settings = menuBar()->addMenu(tr("&Settings"));
    QMenu* language = settings->addMenu(tr("&Language"));
    auto* group = new QActionGroup{this};
    const auto add = [&](const QString& text, Language choice) {
        QAction* action = language->addAction(text);
        action->setCheckable(true);
        action->setChecked(saved_language() == choice);
        group->addAction(action);
        connect(action, &QAction::triggered, this, [this, choice] { set_language(choice); });
    };
    add(QStringLiteral("Português (Brasil)"), Language::PortugueseBrazil);
    add(QStringLiteral("English"), Language::English);
    QMenu* look = settings->addMenu(tr("&Theme"));
    auto* looks = new QActionGroup{this};
    const auto add_look = [&](const QString& text, theme::Mode choice) {
        QAction* action = look->addAction(text);
        action->setCheckable(true);
        action->setChecked(saved_theme() == choice);
        looks->addAction(action);
        connect(action, &QAction::triggered, this, [this, choice] { set_theme(choice); });
    };
    add_look(tr("Dark"), theme::Mode::Dark);
    add_look(tr("Light"), theme::Mode::Light);
}

void MainWindow::build_help_menu() {
    QMenu* help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("&Keyboard Shortcuts"), QKeySequence::HelpContents, this, [this] {
        ShortcutsDialog::show(this);
    });
    help->addAction(tr("Check for &Updates"), this, &MainWindow::check_for_updates_now);
    QAction* automatic = help->addAction(tr("&Look for Updates Automatically"));
    automatic->setCheckable(true);
    automatic->setChecked(automatic_update_checks());
    connect(automatic, &QAction::toggled, this, [this](bool allowed) {
        set_automatic_update_checks(allowed);
        // Turned on: look now rather than at the next round, hours away.
        if (allowed) {
            updates_->check();
        }
    });
    help->addSeparator();
    help->addAction(tr("&About BorbaDraw"), this, [this] { AboutDialog::show(this); });
}

void MainWindow::build_tools() {
    auto* toolbar = new QToolBar{tr("Tools"), this};
    toolbar->setObjectName(QStringLiteral("tools"));
    toolbar->setMovable(false);
    toolbar->setIconSize(QSize{TOOL_ICON_PX, TOOL_ICON_PX});
    addToolBar(Qt::LeftToolBarArea, toolbar);
    tool_group_ = new QActionGroup{this};
    for (const ToolEntry& entry : TOOL_ENTRIES) {
        const QString name = QCoreApplication::translate("MainWindow", entry.text);
        QAction* action = toolbar->addAction(tool_icon(entry.kind), name);
        action->setCheckable(true);
        QList<QKeySequence> keys;
        for (const char* key : entry.keys) {
            if (key != nullptr) {
                keys << QKeySequence{QString::fromLatin1(key)};
            }
        }
        action->setShortcuts(keys);
        action->setToolTip(
            QStringLiteral("%1  (%2)").arg(name, keys.front().toString(QKeySequence::NativeText)));
        tool_group_->addAction(action);
        tool_actions_.at(index_of(entry.kind)) = action;
        const ToolKind kind = entry.kind;
        connect(action, &QAction::triggered, this, [this, kind] { canvas_->set_tool(kind); });
    }
    tool_actions_.at(index_of(ToolKind::Select))->setChecked(true);

    auto* palette = new QToolBar{tr("Palette"), this};
    palette->setObjectName(QStringLiteral("palette"));
    palette->setMovable(false);
    palette->addWidget(new PaletteBar{controller_, palette});
    addToolBar(Qt::RightToolBarArea, palette);
    // The button Qt adds to a bar that does not fit a short window: in its plain look it
    // vanished into the dark bar; the style sheet paints it in the accent colour.
    for (QToolButton* more :
         findChildren<QToolButton*>(QString::fromLatin1(OVERFLOW_BUTTON_NAME))) {
        more->setIcon(overflow_icon());
        more->setToolTip(tr("Show what this bar has no room for"));
    }
}

void MainWindow::build_docks() {
    auto* properties = new QDockWidget{tr("PROPERTIES"), this};
    properties->setObjectName(QStringLiteral("properties"));
    properties->setFeatures(QDockWidget::DockWidgetMovable);
    auto* scroll = new QScrollArea{properties};
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setWidget(new PropertiesPanel{controller_, scroll});
    properties->setWidget(scroll);
    properties->setMinimumWidth(DOCK_WIDTH);
    addDockWidget(Qt::RightDockWidgetArea, properties);
    auto* layers = new QDockWidget{tr("LAYERS"), this};
    layers->setObjectName(QStringLiteral("layers"));
    layers->setFeatures(QDockWidget::DockWidgetMovable);
    layers->setWidget(new LayersPanel{controller_, layers});
    addDockWidget(Qt::RightDockWidgetArea, layers);
    auto* styles = new QDockWidget{tr("STYLES"), this};
    styles->setObjectName(QStringLiteral("styles"));
    styles->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable);
    styles->setWidget(new StylesPanel{controller_, styles});
    addDockWidget(Qt::RightDockWidgetArea, styles);
    auto* transform = new QDockWidget{tr("TRANSFORM"), this};
    transform->setObjectName(QStringLiteral("transform"));
    transform->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable);
    transform->setWidget(new TransformPanel{controller_, transform});
    addDockWidget(Qt::RightDockWidgetArea, transform);
    auto* symbols = new QDockWidget{tr("SYMBOLS"), this};
    symbols->setObjectName(QStringLiteral("symbols"));
    symbols->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable);
    symbols_ = new SymbolsPanel{controller_, symbols};
    symbols->setWidget(symbols_);
    addDockWidget(Qt::RightDockWidgetArea, symbols);
    auto* history = new QDockWidget{tr("HISTORY"), this};
    history->setObjectName(QStringLiteral("history"));
    history->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable);
    history->setWidget(new HistoryPanel{controller_, history});
    addDockWidget(Qt::RightDockWidgetArea, history);
    tabifyDockWidget(layers, styles);
    tabifyDockWidget(styles, history);
    tabifyDockWidget(history, transform);
    tabifyDockWidget(transform, symbols);
    layers->raise();
    resizeDocks({properties, layers}, {PROPERTIES_DOCK_SHARE, LAYERS_DOCK_SHARE}, Qt::Vertical);
    QMenu* panels = view_menu_->addMenu(tr("Pa&nels"));
    for (const QDockWidget* dock : {properties, layers, styles, history, transform, symbols}) {
        panels->addAction(dock->toggleViewAction());
    }
}

void MainWindow::build_status() {
    message_ = new QLabel{this};
    message_->setObjectName(QString::fromLatin1(MESSAGE_LABEL_NAME));
    position_ = new QLabel{this};
    zoom_ = new QLabel{this};
    statusBar()->addWidget(message_, 1);
    statusBar()->addPermanentWidget(position_);
    statusBar()->addPermanentWidget(zoom_);
    statusBar()->setSizeGripEnabled(false);
}

void MainWindow::refresh() {
    const auto& editor = controller_.editor();
    const auto undo = editor.next_undo();
    const auto redo = editor.next_redo();
    undo_->setEnabled(undo.has_value());
    redo_->setEnabled(redo.has_value());
    undo_->setText(undo ? tr("&Undo %1").arg(messages::describe(*undo)) : tr("&Undo"));
    redo_->setText(redo ? tr("&Redo %1").arg(messages::describe(*redo)) : tr("&Redo"));
    const bool selected = !editor.selection().empty();
    for (QAction* action : selection_actions_) {
        action->setEnabled(selected);
    }
    refresh_title();
    refresh_recent();
}

void MainWindow::refresh_title() {
    const QString& path = controller_.file_path();
    const QString name = path.isEmpty() ? tr("Untitled") : QFileInfo{path}.fileName();
    setWindowTitle(QStringLiteral("%1[*] — %2").arg(name, QString::fromLatin1(APPLICATION_NAME)));
    setWindowModified(controller_.editor().modified());
}

void MainWindow::refresh_recent() {
    const QStringList recent = QSettings{}.value(QString::fromLatin1(RECENT_KEY)).toStringList();
    if (recent == shown_recent_ && !recent_menu_->isEmpty()) {
        return; // Most changes are edits and clicks: the list rarely moves.
    }
    shown_recent_ = recent;
    recent_menu_->clear();
    for (const QString& path : recent) {
        recent_menu_->addAction(path, this, [this, path] { open_path(path); });
    }
    recent_menu_->setEnabled(!recent.isEmpty());
}

void MainWindow::remember_recent(const QString& path) {
    QSettings settings;
    QStringList recent = settings.value(QString::fromLatin1(RECENT_KEY)).toStringList();
    recent.removeAll(path);
    recent.prepend(path);
    while (recent.size() > MAX_RECENT) {
        recent.removeLast();
    }
    settings.setValue(QString::fromLatin1(RECENT_KEY), recent);
    refresh_recent();
}

void MainWindow::forget_recent(const QString& path) {
    QSettings settings;
    QStringList recent = settings.value(QString::fromLatin1(RECENT_KEY)).toStringList();
    recent.removeAll(path);
    settings.setValue(QString::fromLatin1(RECENT_KEY), recent);
    refresh_recent();
}

bool MainWindow::confirm_discard() {
    // A save still being written lands first: it may leave nothing to ask about.
    settle_save();
    if (!controller_.editor().modified()) {
        return true;
    }
    const auto answer = QMessageBox::question(
        this,
        QString::fromLatin1(APPLICATION_NAME),
        tr("The drawing has unsaved changes. Save them?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel,
        QMessageBox::Save);
    if (answer == QMessageBox::Save) {
        return save_document();
    }
    return answer == QMessageBox::Discard;
}

void MainWindow::new_document() {
    if (confirm_discard()) {
        forget_recovery();
        controller_.start_new();
        canvas_->fit_page();
    }
}

void MainWindow::open_document() {
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Open"),
        last_directory(),
        filter(tr("BorbaDraw drawing"), infra::FILE_EXTENSION) + QStringLiteral(";;") +
            filter(tr("SVG drawing"), SVG_EXTENSION));
    if (!path.isEmpty()) {
        open_path(path);
    }
}

bool MainWindow::save_document() {
    if (controller_.file_path().isEmpty()) {
        return save_document_as();
    }
    return save_to(controller_.file_path());
}

bool MainWindow::save_to(const QString& path) {
    finish_save();
    const auto saved = infra::save_document(controller_.document(), path);
    if (!saved) {
        show_failure(messages::describe(saved.error()));
        return false;
    }
    if (controller_.file_path() != path) {
        controller_.set_file_path(path);
        remember_recent(path);
    }
    controller_.editor().mark_saved();
    forget_recovery();
    controller_.inform(tr("Saved %1").arg(path));
    controller_.touch();
    return true;
}

void MainWindow::save_in_background() {
    if (controller_.file_path().isEmpty()) {
        save_as_in_background();
        return;
    }
    start_save(controller_.file_path(), SaveTarget::Current);
}

void MainWindow::save_as_in_background() {
    const QString path = with_extension(
        QFileDialog::getSaveFileName(
            this,
            tr("Save As"),
            suggested_path(QString::fromLatin1(infra::FILE_EXTENSION)),
            filter(tr("BorbaDraw drawing"), infra::FILE_EXTENSION)),
        infra::FILE_EXTENSION);
    if (path.isEmpty()) {
        return;
    }
    remember_directory(path);
    start_save(path, SaveTarget::NewName);
}

void MainWindow::start_save(const QString& path, SaveTarget target) {
    finish_save(); // One save at a time: a second Ctrl+S waits for the first.
    const std::uint64_t revision = controller_.editor().revision();
    // The copy shares every shape, so taking it is instant; encoding and writing happen off
    // the interface thread.
    save_job_.emplace([this, document = controller_.document(), path, target, revision] {
        const auto saved = infra::save_document(document, path);
        const std::optional<infra::FileError> failure =
            saved ? std::nullopt : std::optional{saved.error()};
        QMetaObject::invokeMethod(
            this,
            [this, path, target, revision, failure] { land_save(path, target, revision, failure); },
            Qt::QueuedConnection);
    });
    controller_.inform(tr("Saving %1...").arg(path));
}

void MainWindow::land_save(
    const QString& path,
    SaveTarget target,
    std::uint64_t revision,
    std::optional<infra::FileError> failure) {
    finish_save();
    if (failure) {
        show_failure(messages::describe(*failure));
        return;
    }
    switch (target) {
    case SaveTarget::NewName:
        controller_.set_file_path(path);
        remember_recent(path);
        break;
    case SaveTarget::Current:
        break;
    }
    if (controller_.file_path() == path) {
        controller_.editor().mark_saved_at(revision);
        if (!controller_.editor().modified()) {
            forget_recovery();
        }
    }
    controller_.inform(tr("Saved %1").arg(path));
    controller_.touch();
}

void MainWindow::finish_save() {
    if (save_job_) {
        if (save_job_->joinable()) {
            save_job_->join();
        }
        save_job_.reset();
    }
}

void MainWindow::settle_save() {
    if (save_job_) {
        if (save_job_->joinable()) {
            save_job_->join();
        }
        QCoreApplication::sendPostedEvents(this, QEvent::MetaCall);
    }
}

bool MainWindow::save_document_as() {
    const QString path = with_extension(
        QFileDialog::getSaveFileName(
            this,
            tr("Save As"),
            suggested_path(QString::fromLatin1(infra::FILE_EXTENSION)),
            filter(tr("BorbaDraw drawing"), infra::FILE_EXTENSION)),
        infra::FILE_EXTENSION);
    if (path.isEmpty()) {
        return false;
    }
    remember_directory(path);
    return save_to(path);
}

void MainWindow::import_svg_from(const QString& path) {
    auto shapes = infra::import_svg_file(path);
    if (!shapes) {
        show_failure(messages::describe(shapes.error()));
        return;
    }
    remember_directory(path);
    if (controller_.apply(
            controller_.editor().insert(std::move(*shapes), application::EditAction::Import))) {
        canvas_->set_tool(ToolKind::Select);
        controller_.inform(tr("Imported %1").arg(QFileInfo{path}.fileName()));
    }
}

void MainWindow::export_svg() {
    const QString path = with_extension(
        QFileDialog::getSaveFileName(
            this,
            tr("Export SVG"),
            suggested_path(QString::fromLatin1(SVG_EXTENSION)),
            filter(tr("SVG drawing"), SVG_EXTENSION)),
        SVG_EXTENSION);
    if (path.isEmpty()) {
        return;
    }
    const auto exported = infra::export_svg(controller_.document(), path);
    exported ? controller_.inform(tr("Exported %1").arg(path))
             : show_failure(messages::describe(exported.error()));
}

void MainWindow::export_png() {
    const auto options = PngExportDialog::ask(this);
    if (!options) {
        return;
    }
    const QString path = with_extension(
        QFileDialog::getSaveFileName(
            this,
            tr("Export PNG"),
            suggested_path(QString::fromLatin1(PNG_EXTENSION)),
            filter(tr("PNG image"), PNG_EXTENSION)),
        PNG_EXTENSION);
    if (path.isEmpty()) {
        return;
    }
    const auto exported =
        infra::export_png(controller_.document(), path, options->dpi, options->background);
    exported ? controller_.inform(tr("Exported %1").arg(path))
             : show_failure(messages::describe(exported.error()));
}

void MainWindow::export_pdf() {
    const QString path = with_extension(
        QFileDialog::getSaveFileName(
            this,
            tr("Export PDF"),
            suggested_path(QString::fromLatin1(PDF_EXTENSION)),
            filter(tr("PDF document"), PDF_EXTENSION)),
        PDF_EXTENSION);
    if (path.isEmpty()) {
        return;
    }
    const auto exported = infra::export_pdf(controller_.document(), path);
    exported ? controller_.inform(tr("Exported %1").arg(path))
             : show_failure(messages::describe(exported.error()));
}

void MainWindow::page_setup() {
    if (const auto page = PageSetupDialog::ask(this, controller_.document().page())) {
        if (controller_.apply(controller_.editor().set_page(*page))) {
            canvas_->fit_page();
        }
    }
}

void MainWindow::copy() {
    const std::vector<domain::Shape> shapes = controller_.editor().selected_shapes();
    if (shapes.empty()) {
        return;
    }
    auto* mime = new QMimeData;
    mime->setData(QString::fromLatin1(SHAPES_MIME), infra::encode_shapes(shapes));
    QApplication::clipboard()->setMimeData(mime);
}

void MainWindow::cut() {
    copy();
    controller_.apply(controller_.editor().remove_selection());
}

void MainWindow::paste() {
    const QMimeData* mime = QApplication::clipboard()->mimeData();
    if (!can_paste(mime)) {
        controller_.inform(tr("Nothing to paste: copy shapes, a picture or files first."));
        return;
    }
    if (mime->hasFormat(QString::fromLatin1(SHAPES_MIME))) {
        auto shapes = infra::decode_shapes(mime->data(QString::fromLatin1(SHAPES_MIME)));
        if (!shapes) {
            show_failure(messages::describe(shapes.error()));
            return;
        }
        controller_.apply(
            controller_.editor().insert(std::move(*shapes), application::EditAction::Paste));
        return;
    }
    const QByteArray svg = mime->hasFormat(QString::fromLatin1(SVG_MIME))
                               ? mime->data(QString::fromLatin1(SVG_MIME))
                               : mime->text().toUtf8();
    if (svg.contains(SVG_TAG)) {
        auto shapes = infra::import_svg(svg);
        if (!shapes) {
            show_failure(messages::describe(shapes.error()));
            return;
        }
        controller_.apply(
            controller_.editor().insert(std::move(*shapes), application::EditAction::Paste));
        return;
    }
    // A picture copied from a browser or an image editor, or files copied in a file manager.
    const domain::Point centre = controller_.document().page().rect().center();
    if (mime->hasImage()) {
        if (auto shape = infra::image_shape(qvariant_cast<QImage>(mime->imageData()))) {
            const auto box = domain::bounds(*shape);
            place_imports(
                {{tr("Image"), {std::move(*shape)}}},
                box ? centre - (box->center() - box->min) : centre);
        }
        return;
    }
    QStringList files;
    for (const QUrl& url : mime->urls()) {
        if (url.isLocalFile()) {
            files << url.toLocalFile();
        }
    }
    place_imports(read_imports(files), centre);
}

void MainWindow::flip(domain::Axis axis) {
    const auto bounds = controller_.editor().selection_bounds();
    if (!bounds) {
        return;
    }
    const domain::Scale mirror =
        axis == domain::Axis::Horizontal ? domain::Scale{-1.0, 1.0} : domain::Scale{1.0, -1.0};
    controller_.apply(controller_.editor().transform_selection(
        domain::Transform::scaling(mirror, bounds->center()), application::EditAction::Transform));
}

void MainWindow::rotate_quarter(double degrees) {
    const auto bounds = controller_.editor().selection_bounds();
    if (!bounds) {
        return;
    }
    controller_.apply(controller_.editor().transform_selection(
        domain::Transform::rotation(domain::Angle::from_degrees(degrees), bounds->center()),
        application::EditAction::Transform));
}

void MainWindow::set_grid_spacing() {
    bool accepted = false;
    const double spacing = QInputDialog::getDouble(
        this,
        tr("Grid Spacing"),
        tr("Spacing (mm)"),
        canvas_->settings().grid_spacing,
        MIN_GRID_MM,
        MAX_GRID_MM,
        GRID_DECIMALS,
        &accepted);
    if (accepted) {
        CanvasSettings settings = canvas_->settings();
        settings.grid_spacing = spacing;
        canvas_->set_settings(settings);
    }
}

void MainWindow::apply_setting(bool CanvasSettings::* flag, bool value) {
    CanvasSettings settings = canvas_->settings();
    settings.*flag = value;
    canvas_->set_settings(settings);
}

void MainWindow::set_theme(theme::Mode mode) {
    const char* code = mode == theme::Mode::Light ? LIGHT_THEME_CODE : DARK_THEME_CODE;
    QSettings{}.setValue(QString::fromLatin1(THEME_KEY), QString::fromLatin1(code));
    QMessageBox::information(
        this, QString::fromLatin1(APPLICATION_NAME), tr("Restart BorbaDraw to use the new theme."));
}

void MainWindow::set_language(Language language) {
    QSettings{}.setValue(QString::fromLatin1(LANGUAGE_KEY), language_code(language));
    QMessageBox::information(
        this,
        QString::fromLatin1(APPLICATION_NAME),
        tr("Restart BorbaDraw to use the new language."));
}

void MainWindow::show_failure(const QString& message) {
    message_->setStyleSheet(
        QStringLiteral("color: %1;").arg(theme::qt(domain::brand::DESTRUCTIVE).name()));
    message_->setText(message);
    QTimer::singleShot(
        FAILURE_MESSAGE_MS, message_, [label = message_] { label->setStyleSheet({}); });
}

QString MainWindow::suggested_path(const QString& extension) const {
    const QString& current = controller_.file_path();
    if (current.isEmpty()) {
        return QStringLiteral("%1/%2.%3").arg(last_directory(), tr("drawing"), extension);
    }
    const QFileInfo info{current};
    return QStringLiteral("%1/%2.%3").arg(info.absolutePath(), info.completeBaseName(), extension);
}

} // namespace borba::draw::ui
