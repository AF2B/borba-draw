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
#include <algorithm>
#include <array>
#include <ranges>

#include "borba/draw/domain/arrange.hpp"
#include "borba/draw/domain/excerpt.hpp"
#include "borba/draw/infra/dxf.hpp"
#include "borba/draw/infra/exporter.hpp"
#include "borba/draw/infra/images.hpp"
#include "borba/draw/infra/pdf_import.hpp"
#include "borba/draw/infra/svg_import.hpp"
#include "borba/draw/ui/dialogs.hpp"
#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/messages.hpp"
#include "borba/draw/ui/panels.hpp"
#include "borba/draw/ui/symbols_panel.hpp"
#include "borba/draw/ui/trace_dialog.hpp"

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
/// Added to a recovery copy that could not be read: kept, but no longer offered.
constexpr auto DAMAGED_SUFFIX = ".damaged";
constexpr auto SVGZ_EXTENSION = "svgz";
constexpr auto ILLUSTRATOR_EXTENSION = "ai";
/// Files only Inkscape opens for us: CorelDRAW drawings and exchange files, EPS, PostScript.
constexpr std::array CONVERTED_EXTENSIONS{"cdr", "cmx", "eps", "ps"};
/// Files dropped or imported together land this far apart, in millimetres.
constexpr double CASCADE_MM = 10.0;
/// Margin kept around a selection exported alone, in millimetres.
constexpr double SELECTION_MARGIN_MM = 2.0;
/// Contour distance offered first, in millimetres; and its limits.
constexpr double DEFAULT_CONTOUR_MM = 2.0;
constexpr double MAX_CONTOUR_MM = 500.0;
constexpr int CONTOUR_DECIMALS = 2;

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

bool is_image(const domain::Shape& shape) {
    return domain::kind_of(shape.geometry) == domain::ShapeKind::Image;
}

bool touches(const domain::Shape& shape, const domain::Rect& area) {
    const auto box = domain::bounds(shape);
    return box && box->intersects(area);
}

/// The picture an area was dragged over: the selected one when it is under the area, else the
/// front-most visible picture under it.
std::optional<domain::Shape>
image_under(const application::Editor& editor, const domain::Rect& area) {
    for (const domain::Shape& shape : editor.selected_shapes()) {
        if (is_image(shape) && touches(shape, area)) {
            return shape;
        }
    }
    for (const domain::Layer& layer : std::views::reverse(editor.document().layers())) {
        if (layer.visibility != domain::Visibility::Visible) {
            continue;
        }
        for (const domain::Shape& shape : std::views::reverse(layer.shapes)) {
            if (shape.visibility == domain::Visibility::Visible && is_image(shape) &&
                touches(shape, area)) {
                return shape;
            }
        }
    }
    return std::nullopt;
}

/// The whole pixels an outline covers, within a picture of the given size.
std::optional<domain::PixelRect>
pixel_area(std::span<const domain::Point> outline, int width, int height) {
    const auto box = domain::bounding_rect(outline);
    if (!box) {
        return std::nullopt;
    }
    const int left = std::clamp(static_cast<int>(std::floor(box->min.x)), 0, width);
    const int top = std::clamp(static_cast<int>(std::floor(box->min.y)), 0, height);
    const int right = std::clamp(static_cast<int>(std::ceil(box->max.x)), left, width);
    const int bottom = std::clamp(static_cast<int>(std::ceil(box->max.y)), top, height);
    if (right <= left || bottom <= top) {
        return std::nullopt;
    }
    return domain::PixelRect{left, top, right - left, bottom - top};
}

/// The pieces of a tracing as shapes laid over the image, grouped when asked.
std::vector<domain::Shape>
traced_shapes(const TraceChoice& choice, const domain::Transform& pixels_to_page) {
    std::vector<domain::Shape> pieces;
    for (const domain::TracedPiece& piece : choice.result.pieces) {
        // Styles are built whole: GCC reports false "maybe uninitialized" warnings when the
        // optional fill of a default style is assigned afterwards.
        const domain::Style style =
            piece.style == domain::PieceStyle::Filled
                ? domain::
                      Style{domain::Paint{piece.colour}, std::nullopt, domain::Opacity::opaque()}
                : domain::Style{
                      std::nullopt,
                      domain::Stroke{
                          piece.colour,
                          piece.stroke_width,
                          domain::LineJoin::Round,
                          domain::LineCap::Round},
                      domain::Opacity::opaque()};
        domain::Shape shape;
        shape.geometry = domain::PathGeometry{piece.path};
        shape.transform = pixels_to_page;
        shape.style = style;
        pieces.push_back(std::move(shape));
    }
    if (!choice.grouped || pieces.size() < 2) {
        return pieces;
    }
    domain::Shape group;
    group.geometry = domain::GroupGeometry{std::move(pieces), domain::ClipMode::None, std::nullopt};
    group.style.stroke.reset();
    return {std::move(group)};
}

/// The shapes of a drawing or picture file, by its extension.
std::expected<std::vector<domain::Shape>, infra::FileError> shapes_of_file(const QString& path) {
    const QString suffix = QFileInfo{path}.suffix().toLower();
    if (suffix == QString::fromLatin1(SVG_EXTENSION) ||
        suffix == QString::fromLatin1(SVGZ_EXTENSION)) {
        return infra::import_svg_file(path);
    }
    if (suffix == QString::fromLatin1(DXF_EXTENSION)) {
        return infra::import_dxf_file(path);
    }
    if (suffix == QString::fromLatin1(PDF_EXTENSION) ||
        suffix == QString::fromLatin1(ILLUSTRATOR_EXTENSION)) {
        auto shapes = infra::import_pdf_file(path);
        // Illustrator files older than version 9 are PostScript: Inkscape reads those.
        if (!shapes && shapes.error() == infra::FileError::PostScript) {
            return infra::import_with_inkscape(path);
        }
        return shapes;
    }
    if (std::ranges::any_of(CONVERTED_EXTENSIONS, [&suffix](const char* extension) {
            return suffix == QString::fromLatin1(extension);
        })) {
        return infra::import_with_inkscape(path);
    }
    return infra::load_image(path).transform(
        [](domain::Shape shape) { return std::vector<domain::Shape>{std::move(shape)}; });
}

} // namespace

void MainWindow::add_file_extras(QMenu* file) {
    file->addAction(tr("&Import…"), QKeySequence{tr("Ctrl+I")}, this, &MainWindow::import_files);
    QMenu* more = file->addMenu(tr("Export &More"));
    more->addAction(tr("DXF (plotters and lasers)…"), this, &MainWindow::export_dxf);
    more->addAction(tr("G-code (plasma, laser, CNC)…"), this, &MainWindow::export_gcode);
    selection_actions_ << more->addAction(
        tr("Selection Only…"), this, &MainWindow::export_selection);
    more->addAction(tr("Each Layer as SVG…"), this, &MainWindow::export_layers);
    file->addAction(tr("&Print PDF…"), QKeySequence::Print, this, &MainWindow::print_pdf);
    file->addAction(tr("Print &Life-Size on Sheets…"), this, &MainWindow::print_life_size);
}

void MainWindow::add_object_extras(QMenu* object) {
    auto& editor = controller_.editor();
    object->addSeparator();
    QMenu* clip = object->addMenu(tr("&PowerClip"));
    selection_actions_ << clip->addAction(
        tr("Place Inside the Frontmost Object"), this, [this, &editor] {
            controller_.apply(editor.powerclip_selection());
        });
    selection_actions_ << clip->addAction(tr("Extract Contents"), this, [this, &editor] {
        controller_.apply(editor.ungroup_selection());
    });
    QMenu* symbol = object->addMenu(tr("S&ymbol"));
    selection_actions_ << symbol->addAction(
        tr("Convert to &Symbol"), QKeySequence{tr("Ctrl+F3")}, this, [this] {
            symbols_->make_symbol();
        });
    selection_actions_ << symbol->addAction(tr("&Break Link to Symbol"), this, [this, &editor] {
        controller_.apply(editor.break_symbol_links());
    });
    symbol->addAction(tr("&Finish Editing Symbol"), this, [this] { symbols_->finish_editing(); });
    QMenu* arrays = object->addMenu(tr("A&rrays"));
    selection_actions_ << arrays->addAction(tr("Grid…"), this, &MainWindow::grid_array);
    selection_actions_ << arrays->addAction(
        tr("Around a Centre…"), this, &MainWindow::circular_array);
    selection_actions_ << object->addAction(
        tr("Outli&ne to Object"), QKeySequence{tr("Ctrl+Shift+Q")}, this, [this, &editor] {
            controller_.apply(editor.outline_to_object());
        });
    selection_actions_ << object->addAction(tr("Con&tour…"), this, &MainWindow::contour);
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

void MainWindow::import_files() {
    QStringList patterns = infra::readable_image_patterns();
    QStringList converted;
    for (const char* extension : CONVERTED_EXTENSIONS) {
        converted << QStringLiteral("*.") + QString::fromLatin1(extension);
    }
    patterns << QStringLiteral("*.") + QString::fromLatin1(SVG_EXTENSION)
             << QStringLiteral("*.") + QString::fromLatin1(DXF_EXTENSION)
             << QStringLiteral("*.") + QString::fromLatin1(PDF_EXTENSION)
             << QStringLiteral("*.") + QString::fromLatin1(ILLUSTRATOR_EXTENSION) << converted;
    const QString filters =
        QStringLiteral("%1 (%2);;").arg(tr("Everything BorbaDraw imports"), patterns.join(u' ')) +
        QStringLiteral("%1 (%2);;").arg(tr("Images"), infra::readable_image_patterns().join(u' ')) +
        filter(tr("SVG drawing"), SVG_EXTENSION) + QStringLiteral(";;") +
        filter(tr("DXF drawing"), DXF_EXTENSION) + QStringLiteral(";;") +
        QStringLiteral("%1 (*.%2 *.%3);;")
            .arg(
                tr("PDF and Illustrator"),
                QString::fromLatin1(PDF_EXTENSION),
                QString::fromLatin1(ILLUSTRATOR_EXTENSION)) +
        QStringLiteral("%1 (%2)").arg(
            tr("CorelDRAW and EPS (with Inkscape)"), converted.join(u' '));
    const QStringList paths =
        QFileDialog::getOpenFileNames(this, tr("Import"), last_directory(), filters);
    if (paths.isEmpty()) {
        return;
    }
    remember_directory(paths.front());
    std::vector<PendingPlacement> pending = read_imports(paths);
    if (!pending.empty()) {
        canvas_->begin_placement(std::move(pending));
    }
}

std::vector<PendingPlacement> MainWindow::read_imports(const QStringList& paths) {
    std::vector<PendingPlacement> pending;
    for (const QString& path : paths) {
        auto shapes = shapes_of_file(path);
        if (!shapes) {
            show_failure(QStringLiteral("%1: %2").arg(
                QFileInfo{path}.fileName(), messages::describe(shapes.error())));
            continue;
        }
        if (!shapes->empty()) {
            pending.push_back({QFileInfo{path}.fileName(), std::move(*shapes)});
        }
    }
    return pending;
}

void MainWindow::place_imports(std::vector<PendingPlacement> pending, domain::Point top_left) {
    std::vector<domain::Shape> placed;
    domain::Point corner = top_left;
    for (PendingPlacement& file : pending) {
        std::vector<domain::Rect> boxes;
        for (const domain::Shape& shape : file.shapes) {
            if (const auto box = domain::bounds(shape)) {
                boxes.push_back(*box);
            }
        }
        const auto box = domain::united(boxes);
        const domain::Transform move =
            domain::Transform::translation(box ? corner - box->min : domain::Vector{});
        for (domain::Shape& shape : file.shapes) {
            placed.push_back(domain::transformed(std::move(shape), move));
        }
        corner = corner + domain::Vector{CASCADE_MM, CASCADE_MM};
    }
    if (placed.empty()) {
        return;
    }
    if (controller_.apply(
            controller_.editor().insert(std::move(placed), application::EditAction::Import))) {
        canvas_->set_tool(ToolKind::Select);
    }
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
    const auto choice = TraceDialog::ask(this, infra::raster_of(image.data));
    if (!choice || choice->result.pieces.empty()) {
        return;
    }
    const domain::Transform pixels_to_page = infra::pixels_to_parent(*image_shape, image);
    controller_.apply(controller_.editor().place_over(
        image_shape->id,
        traced_shapes(*choice, pixels_to_page),
        application::EditAction::Trace,
        choice->image));
}

void MainWindow::trace_area(AreaShape shape) {
    const QString prompt =
        shape == AreaShape::Rectangle
            ? tr("Trace an area: drag a rectangle over the part of the picture to trace. Esc "
                 "cancels.")
            : tr("Trace a free area: drag around the part of the picture to trace. Esc cancels.");
    canvas_->begin_area(shape, prompt, [this](const std::vector<domain::Point>& outline) {
        trace_outline(outline);
    });
}

void MainWindow::trace_outline(const std::vector<domain::Point>& outline) {
    const auto area = domain::bounding_rect(outline);
    const auto image_shape = area ? image_under(controller_.editor(), *area) : std::nullopt;
    if (!image_shape) {
        show_failure(tr("Drag the area over a picture."));
        return;
    }
    const auto& image = std::get<domain::ImageGeometry>(image_shape->geometry);
    const domain::Transform pixels_to_page = infra::pixels_to_parent(*image_shape, image);
    const auto page_to_pixels = pixels_to_page.inverted();
    if (!image.data || !page_to_pixels) {
        return;
    }
    std::vector<domain::Point> in_pixels;
    in_pixels.reserve(outline.size());
    for (const domain::Point point : outline) {
        in_pixels.push_back(page_to_pixels->apply(point));
    }
    const domain::Raster whole = infra::raster_of(image.data);
    const auto crop = pixel_area(in_pixels, whole.width, whole.height);
    if (!crop) {
        show_failure(tr("Drag the area over a picture."));
        return;
    }
    // Only what the outline holds is traced: the rest of the crop turns transparent, which
    // every tracing mode takes for backdrop.
    const domain::Vector to_crop{-static_cast<double>(crop->x), -static_cast<double>(crop->y)};
    for (domain::Point& point : in_pixels) {
        point = point + to_crop;
    }
    const domain::Raster part = domain::cleared_outside(domain::cropped(whole, *crop), in_pixels);
    const auto choice = TraceDialog::ask(this, part);
    if (!choice || choice->result.pieces.empty()) {
        return;
    }
    const domain::Transform crop_to_page =
        domain::Transform::translation(to_crop * -1.0).then(pixels_to_page);
    // The picture stays: the other areas of it are still there to trace.
    controller_.apply(controller_.editor().place_over(
        image_shape->id,
        traced_shapes(*choice, crop_to_page),
        application::EditAction::Trace,
        application::AnchorFate::Keep));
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
    // A copy still being written: the next tick catches up.
    if (!controller_.editor().modified() || recovery_job_) {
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
    // The copy shares every shape, so taking it is instant; encoding and writing a large
    // drawing happen off the interface thread, which used to freeze every two minutes.
    recovery_job_.emplace([this, document = controller_.document(), path = recovery_file_] {
        const bool written = infra::save_document(document, path).has_value();
        QMetaObject::invokeMethod(
            this, [this, written] { land_recovery_copy(written); }, Qt::QueuedConnection);
    });
}

void MainWindow::land_recovery_copy(bool written) {
    finish_recovery_copy();
    if (!written) {
        controller_.inform(tr("The recovery copy could not be written."));
    }
}

void MainWindow::finish_recovery_copy() {
    if (recovery_job_) {
        recovery_job_->join();
        recovery_job_.reset();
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
    const QString question =
        found.size() == 1
            ? tr("BorbaDraw closed without saving a drawing. Recover it?")
            : tr("BorbaDraw closed without saving %1 drawings. Recover the latest? The others "
                 "are offered the next times BorbaDraw starts.")
                  .arg(found.size());
    const auto answer = QMessageBox::question(
        this, windowTitle(), question, QMessageBox::Yes | QMessageBox::Discard, QMessageBox::Yes);
    if (answer != QMessageBox::Yes) {
        for (const QString& name : found) {
            QFile::remove(folder.filePath(name));
        }
        return;
    }
    recover_latest(folder, found);
}

void MainWindow::recover_latest(const QDir& folder, const QStringList& copies) {
    // Newest first. One that cannot be read is set aside, never removed: it may still be
    // rescued by hand. Copies older than the one recovered wait for the next start.
    QStringList set_aside;
    qsizetype left = copies.size();
    bool recovered = false;
    for (const QString& name : copies) {
        --left;
        const QString copy = folder.filePath(name);
        auto document = infra::load_document(copy);
        if (!document) {
            const QString aside = copy + QString::fromLatin1(DAMAGED_SUFFIX);
            QFile::remove(aside);
            set_aside << QDir::toNativeSeparators(QFile::rename(copy, aside) ? aside : copy);
            continue;
        }
        controller_.open(std::move(*document), {});
        controller_.editor().mark_unsaved();
        controller_.touch();
        canvas_->fit_page();
        QFile::remove(copy);
        recovered = true;
        break;
    }
    QStringList told;
    if (recovered) {
        told
            << (left == 0 ? tr("Drawing recovered; save it to keep it.")
                          : tr("Drawing recovered; save it to keep it. %1 more will be offered "
                               "the next time BorbaDraw starts.")
                                .arg(left));
    }
    if (set_aside.isEmpty()) {
        controller_.inform(told.join(u' '));
        return;
    }
    told << tr("A recovery copy could not be read; it was kept in %1.").arg(set_aside.join(u' '));
    show_failure(told.join(u' '));
}

void MainWindow::forget_recovery() {
    finish_recovery_copy(); // Else it could write the copy again right after it is removed.
    if (!recovery_file_.isEmpty()) {
        QFile::remove(recovery_file_);
    }
    recovery_lock_.reset();
    recovery_file_.clear();
}

} // namespace borba::draw::ui
