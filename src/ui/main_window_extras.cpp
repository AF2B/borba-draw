// Main window commands added with version 2: images, DXF, partial exports, print PDF,
// pages, arrays, contours, tracing, text on paths, command palette and crash recovery.
#include <QApplication>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QInputDialog>
#include <QLockFile>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QStandardPaths>
#include <QTimer>
#include <array>

#include "borba/draw/domain/arrange.hpp"
#include "borba/draw/domain/excerpt.hpp"
#include "borba/draw/domain/trace.hpp"
#include "borba/draw/infra/dxf.hpp"
#include "borba/draw/infra/exporter.hpp"
#include "borba/draw/infra/images.hpp"
#include "borba/draw/ui/dialogs.hpp"
#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/messages.hpp"
#include "borba/draw/ui/panels.hpp"

#include "file_paths.hpp"

namespace borba::draw::ui {

using file_paths::filter;
using file_paths::last_directory;
using file_paths::remember_directory;
using file_paths::with_extension;

namespace {

constexpr auto DXF_EXTENSION = "dxf";
constexpr auto SVG_EXTENSION = "svg";
constexpr auto PNG_EXTENSION = "png";
constexpr auto PDF_EXTENSION = "pdf";
constexpr auto RECOVERY_FOLDER = "recovery";
constexpr auto RECOVERY_SUFFIX = ".recovery.bdraw";
constexpr auto LOCK_SUFFIX = ".lock";
constexpr auto IMAGE_FILTER = "*.png *.jpg *.jpeg *.webp *.bmp *.gif";
/// Margin kept around a selection exported alone, in millimetres.
constexpr double SELECTION_MARGIN_MM = 2.0;
/// Contour distance offered first, in millimetres; and its limits.
constexpr double DEFAULT_CONTOUR_MM = 2.0;
constexpr double MAX_CONTOUR_MM = 500.0;
constexpr int CONTOUR_DECIMALS = 2;
/// Luminance limits of the trace threshold.
constexpr int MAX_THRESHOLD = 255;
/// Traced outlines may stray this many pixels from the pixel edges.
constexpr double TRACE_TOLERANCE_PX = 0.8;
constexpr int MIN_THRESHOLD = 1;

QString recovery_folder() {
    return QStandardPaths::writableLocation(QStandardPaths::AppDataLocation) + QLatin1Char('/') +
           QString::fromLatin1(RECOVERY_FOLDER);
}

/// The path of the file exported for one layer: the folder, then the layer name.
QString layer_file(const QString& folder, const domain::Layer& layer, std::size_t index) {
    QString name = QString::fromStdString(layer.name).trimmed();
    name.replace(QLatin1Char('/'), QLatin1Char('-'));
    if (name.isEmpty()) {
        name = QString::number(index + 1);
    }
    return QStringLiteral("%1/%2.%3").arg(folder, name, QString::fromLatin1(SVG_EXTENSION));
}

} // namespace

void MainWindow::add_file_extras(QMenu* file) {
    file->addAction(
        tr("Import &Image…"), QKeySequence{tr("Ctrl+Shift+I")}, this, &MainWindow::import_image);
    file->addAction(tr("Import &DXF…"), this, &MainWindow::import_dxf);
    QMenu* more = file->addMenu(tr("Export &More"));
    more->addAction(tr("DXF (plotters and lasers)…"), this, &MainWindow::export_dxf);
    selection_actions_ << more->addAction(
        tr("Selection Only…"), this, &MainWindow::export_selection);
    more->addAction(tr("Each Layer as SVG…"), this, &MainWindow::export_layers);
    file->addAction(tr("&Print PDF…"), QKeySequence::Print, this, &MainWindow::print_pdf);
}

void MainWindow::add_object_extras(QMenu* object) {
    auto& editor = controller_.editor();
    object->addSeparator();
    QMenu* clip = object->addMenu(tr("Power&Clip"));
    selection_actions_ << clip->addAction(
        tr("Place Inside the Frontmost Object"), this, [this, &editor] {
            controller_.apply(editor.powerclip_selection());
        });
    selection_actions_ << clip->addAction(tr("Extract Contents"), this, [this, &editor] {
        controller_.apply(editor.ungroup_selection());
    });
    QMenu* arrays = object->addMenu(tr("A&rrays"));
    selection_actions_ << arrays->addAction(tr("Grid…"), this, &MainWindow::grid_array);
    selection_actions_ << arrays->addAction(
        tr("Around a Centre…"), this, &MainWindow::circular_array);
    selection_actions_ << object->addAction(
        tr("Outline to Ob&ject"), QKeySequence{tr("Ctrl+Shift+Q")}, this, [this, &editor] {
            controller_.apply(editor.outline_to_object());
        });
    selection_actions_ << object->addAction(tr("Con&tour…"), this, &MainWindow::contour);
    selection_actions_ << object->addAction(tr("Trace &Bitmap…"), this, &MainWindow::trace_image);
    QMenu* text = object->addMenu(tr("Te&xt"));
    selection_actions_ << text->addAction(
        tr("Fit Text to Path"), this, &MainWindow::fit_text_to_path);
    selection_actions_ << text->addAction(tr("Straighten Text"), this, [this, &editor] {
        for (const domain::ShapeId id : editor.selection().ids()) {
            controller_.apply(editor.straighten_text(id));
        }
    });
}

void MainWindow::build_page_menu() {
    QMenu* page = menuBar()->addMenu(tr("&Page"));
    auto& editor = controller_.editor();
    page->addAction(tr("&Add Page"), this, [this, &editor] {
        controller_.apply(editor.add_sheet({}, messages::layer_name(1).toStdString()));
    });
    page->addAction(tr("&Delete Page"), this, [this, &editor] {
        controller_.apply(editor.remove_sheet(controller_.document().active_sheet()));
    });
    page->addAction(tr("&Rename Page…"), this, [this, &editor] {
        const std::size_t index = controller_.document().active_sheet();
        bool accepted = false;
        const QString name = QInputDialog::getText(
            this,
            tr("Rename Page"),
            tr("Name"),
            QLineEdit::Normal,
            PagesBar::title_of(controller_.document().sheets()[index], index),
            &accepted);
        if (accepted) {
            controller_.apply(editor.rename_sheet(index, name.trimmed().toStdString()));
        }
    });
    page->addSeparator();
    page->addAction(tr("&Next Page"), QKeySequence{tr("Ctrl+Alt+PgDown")}, this, [this, &editor] {
        const std::size_t next = controller_.document().active_sheet() + 1;
        if (next < controller_.document().sheets().size()) {
            controller_.apply(editor.activate_sheet(next));
        }
    });
    page->addAction(tr("&Previous Page"), QKeySequence{tr("Ctrl+Alt+PgUp")}, this, [this, &editor] {
        const std::size_t current = controller_.document().active_sheet();
        if (current > 0) {
            controller_.apply(editor.activate_sheet(current - 1));
        }
    });
    page->addSeparator();
    page->addAction(tr("Page Set&up…"), this, &MainWindow::page_setup);
}

void MainWindow::import_image() {
    const QString path = QFileDialog::getOpenFileName(
        this,
        tr("Import Image"),
        last_directory(),
        QStringLiteral("%1 (%2)").arg(tr("Images"), QString::fromLatin1(IMAGE_FILTER)));
    if (path.isEmpty()) {
        return;
    }
    auto shape = infra::load_image(path);
    if (!shape) {
        show_failure(messages::describe(shape.error()));
        return;
    }
    remember_directory(path);
    const auto box = domain::bounds(*shape);
    const domain::Point page_center = controller_.document().page().rect().center();
    if (box) {
        *shape = domain::transformed(
            std::move(*shape), domain::Transform::translation(page_center - box->center()));
    }
    controller_.apply(
        controller_.editor().insert({std::move(*shape)}, application::EditAction::Import));
}

void MainWindow::import_dxf() {
    const QString path = QFileDialog::getOpenFileName(
        this, tr("Import DXF"), last_directory(), filter(tr("DXF drawing"), DXF_EXTENSION));
    if (path.isEmpty()) {
        return;
    }
    auto shapes = infra::import_dxf_file(path);
    if (!shapes) {
        show_failure(messages::describe(shapes.error()));
        return;
    }
    remember_directory(path);
    controller_.apply(
        controller_.editor().insert(std::move(*shapes), application::EditAction::Import));
}

void MainWindow::export_dxf() {
    const QString path = with_extension(
        QFileDialog::getSaveFileName(
            this,
            tr("Export DXF"),
            suggested_path(QString::fromLatin1(DXF_EXTENSION)),
            filter(tr("DXF drawing"), DXF_EXTENSION)),
        DXF_EXTENSION);
    if (path.isEmpty()) {
        return;
    }
    const auto exported = infra::export_dxf(controller_.document(), path);
    exported ? controller_.inform(tr("Exported %1").arg(path))
             : show_failure(messages::describe(exported.error()));
}

void MainWindow::export_selection() {
    const auto& editor = controller_.editor();
    const std::vector<domain::ShapeId> ids(
        editor.selection().ids().begin(), editor.selection().ids().end());
    const auto excerpt =
        domain::excerpt_of_shapes(controller_.document(), ids, SELECTION_MARGIN_MM);
    if (!excerpt) {
        show_failure(
            messages::describe(application::EditError{application::EditFailure::NothingSelected}));
        return;
    }
    const QString filters = filter(tr("SVG drawing"), SVG_EXTENSION) + QStringLiteral(";;") +
                            filter(tr("PNG image"), PNG_EXTENSION) + QStringLiteral(";;") +
                            filter(tr("PDF document"), PDF_EXTENSION);
    QString chosen_filter;
    QString path = QFileDialog::getSaveFileName(
        this,
        tr("Export Selection"),
        suggested_path(QString::fromLatin1(SVG_EXTENSION)),
        filters,
        &chosen_filter);
    if (path.isEmpty()) {
        return;
    }
    std::expected<void, infra::FileError> exported;
    if (chosen_filter.contains(QLatin1StringView{PNG_EXTENSION})) {
        path = with_extension(path, PNG_EXTENSION);
        exported = infra::export_png(
            *excerpt,
            path,
            infra::Dpi::clamped(infra::Dpi::DEFAULT),
            infra::Background::Transparent);
    } else if (chosen_filter.contains(QLatin1StringView{PDF_EXTENSION})) {
        path = with_extension(path, PDF_EXTENSION);
        exported = infra::export_pdf(*excerpt, path);
    } else {
        path = with_extension(path, SVG_EXTENSION);
        exported = infra::export_svg(*excerpt, path);
    }
    exported ? controller_.inform(tr("Exported %1").arg(path))
             : show_failure(messages::describe(exported.error()));
}

void MainWindow::export_layers() {
    const QString folder =
        QFileDialog::getExistingDirectory(this, tr("Export Each Layer"), last_directory());
    if (folder.isEmpty()) {
        return;
    }
    const auto layers = controller_.document().layers();
    for (std::size_t index = 0; index < layers.size(); ++index) {
        const auto excerpt = domain::excerpt_of_layer(controller_.document(), layers[index].id);
        if (!excerpt) {
            continue;
        }
        const auto exported = infra::export_svg(*excerpt, layer_file(folder, layers[index], index));
        if (!exported) {
            show_failure(messages::describe(exported.error()));
            return;
        }
    }
    controller_.inform(
        tr("Exported %n layer(s) to %1", nullptr, static_cast<int>(layers.size())).arg(folder));
}

void MainWindow::print_pdf() {
    const auto options = PrintDialog::ask(this);
    if (!options) {
        return;
    }
    const QString path = with_extension(
        QFileDialog::getSaveFileName(
            this,
            tr("Print PDF"),
            suggested_path(QString::fromLatin1(PDF_EXTENSION)),
            filter(tr("PDF document"), PDF_EXTENSION)),
        PDF_EXTENSION);
    if (path.isEmpty()) {
        return;
    }
    const auto exported = infra::export_pdf(controller_.document(), path, *options);
    exported ? controller_.inform(tr("Exported %1").arg(path))
             : show_failure(messages::describe(exported.error()));
}

void MainWindow::trace_image() {
    const std::vector<domain::Shape> selected = controller_.editor().selected_shapes();
    const auto image_shape = std::ranges::find_if(selected, [](const domain::Shape& shape) {
        return domain::kind_of(shape.geometry) == domain::ShapeKind::Image;
    });
    if (image_shape == selected.end()) {
        show_failure(tr("Select an image to trace."));
        return;
    }
    const auto& image = std::get<domain::ImageGeometry>(image_shape->geometry);
    if (!image.data || image.data->width <= 0 || image.data->height <= 0) {
        return;
    }
    bool accepted = false;
    const int threshold = QInputDialog::getInt(
        this,
        tr("Trace Bitmap"),
        tr("Darkness threshold (0–255)"),
        infra::DEFAULT_TRACE_THRESHOLD,
        MIN_THRESHOLD,
        MAX_THRESHOLD,
        1,
        &accepted);
    if (!accepted) {
        return;
    }
    const domain::Path traced =
        domain::trace(infra::bitmap_of(image.data, threshold), 1.0, TRACE_TOLERANCE_PX);
    if (traced.empty()) {
        show_failure(tr("Nothing dark enough to trace."));
        return;
    }
    const domain::Transform pixels_to_image =
        domain::Transform::scaling(
            {image.bounds.width() / image.data->width, image.bounds.height() / image.data->height},
            {})
            .then(domain::Transform::translation(image.bounds.min - domain::Point{}))
            .then(image_shape->transform);
    domain::Shape outline;
    outline.geometry = domain::PathGeometry{traced};
    outline.transform = pixels_to_image;
    outline.style.fill = domain::brand::BLACK;
    outline.style.stroke.reset();
    controller_.apply(
        controller_.editor().insert({std::move(outline)}, application::EditAction::Trace));
}

void MainWindow::grid_array() {
    const auto bounds = controller_.editor().selection_bounds();
    if (!bounds) {
        return;
    }
    const auto choice = GridArrayDialog::ask(this, bounds->size());
    if (!choice) {
        return;
    }
    std::vector<domain::Transform> maps;
    for (const domain::Vector offset :
         domain::grid_array(choice->rows, choice->columns, choice->spacing)) {
        maps.push_back(domain::Transform::translation(offset));
    }
    controller_.apply(controller_.editor().array_selection(maps));
}

void MainWindow::circular_array() {
    const auto bounds = controller_.editor().selection_bounds();
    if (!bounds) {
        return;
    }
    const auto choice = CircularArrayDialog::ask(this);
    if (!choice) {
        return;
    }
    const domain::Point center = controller_.document().page().rect().center();
    const auto maps = domain::circular_array(
        choice->count, center, domain::Angle::from_degrees(choice->sweep_degrees));
    controller_.apply(controller_.editor().array_selection(maps));
}

void MainWindow::contour() {
    bool accepted = false;
    const double distance = QInputDialog::getDouble(
        this,
        tr("Contour"),
        tr("Distance in mm (negative goes inside)"),
        DEFAULT_CONTOUR_MM,
        -MAX_CONTOUR_MM,
        MAX_CONTOUR_MM,
        CONTOUR_DECIMALS,
        &accepted);
    if (accepted) {
        controller_.apply(controller_.editor().offset_selection(distance));
    }
}

void MainWindow::fit_text_to_path() {
    const std::vector<domain::Shape> selected = controller_.editor().selected_shapes();
    const auto text = std::ranges::find_if(selected, [](const domain::Shape& shape) {
        return domain::kind_of(shape.geometry) == domain::ShapeKind::Text;
    });
    const auto path = std::ranges::find_if(selected, [](const domain::Shape& shape) {
        return domain::kind_of(shape.geometry) != domain::ShapeKind::Text;
    });
    if (text == selected.end() || path == selected.end()) {
        show_failure(tr("Select a text and the shape it should follow."));
        return;
    }
    controller_.apply(controller_.editor().fit_text_to_path(text->id, path->id));
}

void MainWindow::command_palette() {
    QList<QAction*> actions;
    const std::function<void(const QList<QAction*>&)> collect = [&](const QList<QAction*>& level) {
        for (QAction* action : level) {
            if (const QMenu* submenu = action->menu()) {
                collect(submenu->actions());
            } else if (!action->isSeparator()) {
                actions << action;
            }
        }
    };
    collect(menuBar()->actions());
    for (QAction* tool : tool_actions_) {
        if (tool != nullptr) {
            actions << tool;
        }
    }
    CommandPalette::run(this, actions);
}

void MainWindow::autosave() {
    if (!controller_.editor().modified()) {
        return;
    }
    if (recovery_file_.isEmpty()) {
        QDir{}.mkpath(recovery_folder());
        recovery_file_ = QStringLiteral("%1/%2%3").arg(
            recovery_folder(),
            QString::number(QApplication::applicationPid()),
            QString::fromLatin1(RECOVERY_SUFFIX));
        recovery_lock_ =
            std::make_unique<QLockFile>(recovery_file_ + QString::fromLatin1(LOCK_SUFFIX));
        static_cast<void>(recovery_lock_->tryLock(0));
    }
    if (!infra::save_document(controller_.document(), recovery_file_)) {
        controller_.inform(tr("The recovery copy could not be written."));
    }
}

void MainWindow::offer_recovery() {
    const QDir folder{recovery_folder()};
    QStringList found;
    for (const QString& name : folder.entryList(
             {QStringLiteral("*") + QString::fromLatin1(RECOVERY_SUFFIX)},
             QDir::Files,
             QDir::Time)) {
        // A copy whose lock is still held belongs to another BorbaDraw that is running.
        QLockFile owner{folder.filePath(name) + QString::fromLatin1(LOCK_SUFFIX)};
        if (owner.tryLock(0)) {
            owner.unlock();
            found << name;
        }
    }
    if (found.isEmpty()) {
        return;
    }
    const auto answer = QMessageBox::question(
        this,
        windowTitle(),
        tr("BorbaDraw closed without saving a drawing. Recover it?"),
        QMessageBox::Yes | QMessageBox::Discard,
        QMessageBox::Yes);
    const QString newest = folder.filePath(found.front());
    if (answer == QMessageBox::Yes) {
        auto document = infra::load_document(newest);
        if (document) {
            controller_.open(std::move(*document), {});
            controller_.editor().mark_unsaved();
            controller_.touch();
            canvas_->fit_page();
            controller_.inform(tr("Drawing recovered; save it to keep it."));
        }
    }
    for (const QString& name : found) {
        QFile::remove(folder.filePath(name));
    }
}

void MainWindow::forget_recovery() {
    if (!recovery_file_.isEmpty()) {
        QFile::remove(recovery_file_);
    }
    recovery_lock_.reset();
    recovery_file_.clear();
}

} // namespace borba::draw::ui
