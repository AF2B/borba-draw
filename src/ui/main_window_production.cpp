// The Production menu (production sheet, G-code, nesting, bridges, clean-up, parts), the
// effects (blend, envelope) and the commands that measure pictures (real size, perspective).
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDoubleSpinBox>
#include <QFile>
#include <QFileDialog>
#include <QFormLayout>
#include <QInputDialog>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSaveFile>
#include <QVBoxLayout>
#include <cmath>
#include <numbers>

#include "borba/draw/domain/fabrication.hpp"
#include "borba/draw/domain/parts.hpp"
#include "borba/draw/domain/qr.hpp"
#include "borba/draw/domain/reshape.hpp"
#include "borba/draw/domain/trace.hpp"
#include "borba/draw/domain/warp.hpp"
#include "borba/draw/infra/exporter.hpp"
#include "borba/draw/infra/images.hpp"
#include "borba/draw/ui/main_window.hpp"
#include "borba/draw/ui/messages.hpp"
#include "borba/draw/ui/production_dialogs.hpp"

#include "file_paths.hpp"

namespace borba::draw::ui {

using file_paths::last_directory;
using file_paths::remember_directory;
using file_paths::with_extension;

namespace {

constexpr auto GCODE_EXTENSION = "nc";
constexpr double DEFAULT_BRIDGE_MM = 3.0;
constexpr double MAX_BRIDGE_MM = 100.0;
constexpr double DEFAULT_CLEAN_UP_MM = 0.1;
constexpr double MAX_CLEAN_UP_MM = 10.0;
constexpr int LENGTH_DECIMALS = 2;
constexpr int DEFAULT_BLEND_STEPS = 8;
constexpr int MAX_BLEND_STEPS = 200;
constexpr double MAX_REAL_LENGTH_MM = 100'000.0;
/// Straightened pictures are kept under this many pixels on their longer side.
constexpr int MAX_STRAIGHTENED_SIDE = 6000;
constexpr double QUARTER_TURN_DEGREES = 90.0;
constexpr double PERCENT = 100.0;
constexpr std::size_t PERSPECTIVE_CORNERS = 4;
constexpr std::size_t CALIBRATION_POINTS = 2;
constexpr double DEFAULT_JOIN_MM = 0.5;
constexpr double DEFAULT_REDUCE_MM = 0.2;
constexpr double DEFAULT_CORNER_MM = 5.0;
constexpr double MIN_CORNER_MM = 0.01;
constexpr double DEFAULT_HATCH_MM = 0.5;
constexpr double DEFAULT_HATCH_DEGREES = 45.0;
constexpr double MAX_ANGLE_DEGREES = 180.0;
constexpr double MIN_HATCH_MM = 0.05;
constexpr int DEFAULT_TRIM_TOLERANCE = 8;
constexpr double LIFE_SIZE_MARGIN_MM = 8.0;
constexpr double DEFAULT_OVERLAP_MM = 10.0;
constexpr double MAX_OVERLAP_MM = 50.0;
constexpr auto PDF_EXTENSION = "pdf";
/// Papers offered for life-size printing, portrait, in millimetres.
struct Paper {
    const char* name = nullptr;
    domain::Size size;
};
constexpr std::array PAPERS{
    Paper{"A4", {210.0, 297.0}},
    Paper{"A3", {297.0, 420.0}},
    Paper{"Letter", {215.9, 279.4}},
};
constexpr std::array CORNER_STYLES{
    domain::CornerStyle::Fillet, domain::CornerStyle::Chamfer, domain::CornerStyle::Scallop};

/// The outline of the sheet is drawn this thin and grey.
constexpr double SHEET_LINE_MM = 0.5;

std::optional<domain::Rect> bounds_of(std::span<const domain::Path> outlines) {
    std::vector<domain::Rect> boxes;
    for (const domain::Path& outline : outlines) {
        if (const auto box = domain::bounds(outline)) {
            boxes.push_back(*box);
        }
    }
    return domain::united(boxes);
}

} // namespace

void MainWindow::build_production_menu() {
    QMenu* production = menuBar()->addMenu(tr("P&roduction"));
    production->addAction(tr("Production &Sheet…"), this, &MainWindow::production_sheet);
    production->addAction(tr("Export &G-code…"), this, &MainWindow::export_gcode);
    production->addSeparator();
    selection_actions_ << production->addAction(
        tr("&Nest on a Sheet…"), this, &MainWindow::nest_selection);
    selection_actions_ << production->addAction(
        tr("Add &Bridges…"), this, &MainWindow::add_bridges);
    selection_actions_ << production->addAction(
        tr("&Clean Up for Cutting…"), this, &MainWindow::clean_up_for_cutting);
    selection_actions_ << production->addAction(
        tr("Engraving &Hatch…"), this, &MainWindow::hatch_selection);
    production->addSeparator();
    production->addAction(tr("Generate &Part…"), this, &MainWindow::generate_part);
    production->addAction(tr("&QR Code…"), this, &MainWindow::insert_qr_code);
    production->addSeparator();
    selection_actions_ << production->addAction(tr("B&lend…"), this, &MainWindow::blend_selection);
    selection_actions_ << production->addAction(
        tr("&Envelope"), this, [this] { canvas_->begin_envelope(); });
}

void MainWindow::set_real_size() {
    if (controller_.editor().selection().empty()) {
        show_failure(tr("Select the image (and anything traced from it) first."));
        return;
    }
    canvas_->begin_points(
        CALIBRATION_POINTS,
        tr("Real size: click point %1 of 2 — the two ends of something whose length you know."),
        [this](std::vector<domain::Point> points) {
            bool accepted = false;
            const double length = QInputDialog::getDouble(
                this,
                tr("Real Size"),
                tr("Real distance between the two points (mm)"),
                domain::distance(points.at(0), points.at(1)),
                0.0,
                MAX_REAL_LENGTH_MM,
                LENGTH_DECIMALS,
                &accepted);
            if (!accepted) {
                return;
            }
            const auto scale = domain::calibration(points.at(0), points.at(1), length);
            if (!scale) {
                show_failure(tr("Pick two different points."));
                return;
            }
            controller_.apply(controller_.editor().transform_selection(
                *scale, application::EditAction::Transform));
        });
}

void MainWindow::correct_perspective() {
    const std::vector<domain::Shape> selected = controller_.editor().selected_shapes();
    const auto image_shape = std::ranges::find_if(selected, [](const domain::Shape& shape) {
        return domain::kind_of(shape.geometry) == domain::ShapeKind::Image;
    });
    if (image_shape == selected.end()) {
        show_failure(tr("Select an image."));
        return;
    }
    const domain::Shape& shape = *image_shape;
    canvas_->begin_points(
        PERSPECTIVE_CORNERS,
        tr("Perspective: click corner %1 of 4 of something rectangular — top-left, top-right, "
           "bottom-right, bottom-left."),
        [this, shape](std::vector<domain::Point> corners) {
            const auto& image = std::get<domain::ImageGeometry>(shape.geometry);
            const auto to_pixels = infra::pixels_to_parent(shape, image).inverted();
            if (!to_pixels || !image.data) {
                return;
            }
            const domain::Quad quad{corners.at(0), corners.at(1), corners.at(2), corners.at(3)};
            const double measured_width =
                (domain::distance(quad[0], quad[1]) + domain::distance(quad[3], quad[2])) / 2.0;
            const double measured_height =
                (domain::distance(quad[0], quad[3]) + domain::distance(quad[1], quad[2])) / 2.0;
            bool accepted = false;
            const double width = QInputDialog::getDouble(
                this,
                tr("Correct Perspective"),
                tr("Real width of the rectangle (mm)"),
                measured_width,
                0.0,
                MAX_REAL_LENGTH_MM,
                LENGTH_DECIMALS,
                &accepted);
            if (!accepted) {
                return;
            }
            const double height = QInputDialog::getDouble(
                this,
                tr("Correct Perspective"),
                tr("Real height of the rectangle (mm)"),
                measured_height,
                0.0,
                MAX_REAL_LENGTH_MM,
                LENGTH_DECIMALS,
                &accepted);
            if (!accepted || width <= 0.0 || height <= 0.0) {
                return;
            }
            domain::Quad in_pixels{};
            for (std::size_t corner = 0; corner < quad.size(); ++corner) {
                in_pixels.at(corner) = to_pixels->apply(quad.at(corner));
            }
            // Keep about the picture's own resolution: pixels per millimetre along the top.
            const double density =
                domain::distance(in_pixels[0], in_pixels[1]) / std::max(measured_width, 1.0);
            const double pixels = std::max(width, height) * density;
            const double limit =
                pixels > MAX_STRAIGHTENED_SIDE ? MAX_STRAIGHTENED_SIDE / pixels : 1.0;
            const int columns = std::max(1, static_cast<int>(std::lround(width * density * limit)));
            const int rows = std::max(1, static_cast<int>(std::lround(height * density * limit)));
            const domain::Raster flat =
                domain::straightened(infra::raster_of(image.data), in_pixels, columns, rows);
            const auto to_local = shape.transform.inverted();
            const domain::Point corner = to_local ? to_local->apply(quad[0]) : quad[0];
            const double scale = shape.transform.mean_scale();
            const domain::Rect bounds{
                corner, corner + domain::Vector{width / scale, height / scale}};
            controller_.apply(controller_.editor().set_image(
                shape.id, domain::ImageGeometry{bounds, infra::encoded_like(flat, image.data)}));
        });
}

void MainWindow::production_sheet() {
    const std::vector<domain::Path> outlines = controller_.editor().cutting_outlines(0.0);
    if (outlines.empty()) {
        show_failure(tr("There is nothing to measure."));
        return;
    }
    ProductionSheetDialog::show(this, domain::production_figures(outlines));
}

void MainWindow::export_gcode() {
    const auto choice = GcodeDialog::ask(this);
    if (!choice) {
        return;
    }
    const std::vector<domain::Path> outlines = controller_.editor().cutting_outlines(choice->kerf);
    const auto parts = bounds_of(outlines);
    if (!parts) {
        show_failure(tr("There is nothing to cut."));
        return;
    }
    const domain::Rect area =
        choice->origin == MachineOrigin::Page ? controller_.document().page().rect() : *parts;
    const QString path = with_extension(
        QFileDialog::getSaveFileName(
            this,
            tr("Export G-code"),
            last_directory(),
            QStringLiteral("%1 (*.nc *.gcode *.tap)").arg(tr("G-code program"))),
        GCODE_EXTENSION);
    if (path.isEmpty()) {
        return;
    }
    QSaveFile file{path};
    const std::string program = domain::gcode(outlines, area, choice->options);
    if (!file.open(QIODevice::WriteOnly) ||
        file.write(program.data(), static_cast<qint64>(program.size())) < 0 || !file.commit()) {
        show_failure(tr("Could not write %1").arg(path));
        return;
    }
    remember_directory(path);
    controller_.inform(tr("Exported %1").arg(path));
}

void MainWindow::nest_selection() {
    const std::vector<domain::Shape> selected = controller_.editor().selected_shapes();
    if (selected.empty()) {
        show_failure(tr("Select the parts to nest."));
        return;
    }
    const auto choice = NestDialog::ask(this);
    if (!choice) {
        return;
    }
    std::vector<domain::Size> boxes;
    std::vector<domain::Rect> rects;
    for (const domain::Shape& shape : selected) {
        const auto box = domain::bounds(shape).value_or(domain::Rect{});
        rects.push_back(box);
        boxes.push_back(box.size());
    }
    const domain::NestResult result =
        domain::nest(boxes, choice->sheet, choice->gap, choice->may_turn);
    const domain::Point origin = controller_.document().page().rect().min;
    std::vector<std::pair<domain::ShapeId, domain::Transform>> moves;
    for (const domain::NestPlacement& placement : result.placed) {
        const domain::Shape& shape = selected.at(placement.item);
        const domain::Rect& box = rects.at(placement.item);
        domain::Transform map =
            placement.turned ? domain::Transform::rotation(
                                   domain::Angle::from_degrees(QUARTER_TURN_DEGREES), box.center())
                             : domain::Transform{};
        const auto turned = domain::bounds(domain::transformed(shape, map)).value_or(box);
        const domain::Point target = origin + (placement.corner - domain::Point{});
        map = map.then(domain::Transform::translation(target - turned.min));
        moves.emplace_back(shape.id, map);
    }
    controller_.apply(controller_.editor().transform_each(moves, application::EditAction::Nest));
    if (choice->draw_sheet) {
        domain::Shape sheet;
        sheet.name = tr("Sheet").toStdString();
        sheet.geometry = domain::RectangleGeometry{
            {origin, origin + domain::Vector{choice->sheet.width, choice->sheet.height}}, 0.0};
        sheet.style.fill.reset();
        sheet.style.stroke = domain::Stroke{domain::brand::GREY, SHEET_LINE_MM};
        // The sheet goes on a locked layer of its own: a reference, never cut nor costed.
        auto& editor = controller_.editor();
        const domain::LayerId parts_layer = controller_.document().active_layer();
        if (controller_.apply(editor.insert({std::move(sheet)}, application::EditAction::Nest))) {
            if (const auto layer = editor.add_layer(tr("Sheet").toStdString())) {
                controller_.apply(editor.move_selection_to_layer(*layer));
                controller_.apply(editor.set_layer_lock(*layer, domain::Lock::Locked));
                controller_.apply(editor.activate_layer(parts_layer));
                controller_.touch();
            }
        }
    }
    controller_.inform(tr("%1 of %2 parts on the sheet, %3% of it used.")
                           .arg(result.placed.size())
                           .arg(selected.size())
                           .arg(static_cast<int>(std::lround(result.usage * PERCENT))));
    if (!result.left_out.empty()) {
        QMessageBox::information(
            this,
            tr("Nest on a Sheet"),
            tr("%1 parts did not fit and stayed where they were.").arg(result.left_out.size()));
    }
}

void MainWindow::add_bridges() {
    bool accepted = false;
    const double width = QInputDialog::getDouble(
        this,
        tr("Add Bridges"),
        tr("Bridge width (mm)"),
        DEFAULT_BRIDGE_MM,
        0.1,
        MAX_BRIDGE_MM,
        LENGTH_DECIMALS,
        &accepted);
    if (accepted) {
        controller_.apply(controller_.editor().add_bridges(width));
    }
}

void MainWindow::clean_up_for_cutting() {
    const auto before = controller_.editor().selected_outlines();
    std::size_t nodes_before = 0;
    for (const auto& [id, outline] : before) {
        nodes_before += domain::node_count(outline);
    }
    bool accepted = false;
    const double tolerance = QInputDialog::getDouble(
        this,
        tr("Clean Up for Cutting"),
        tr("Largest change allowed (mm)"),
        DEFAULT_CLEAN_UP_MM,
        0.0,
        MAX_CLEAN_UP_MM,
        LENGTH_DECIMALS,
        &accepted);
    if (!accepted || !controller_.apply(controller_.editor().clean_up_for_cutting(tolerance))) {
        return;
    }
    std::size_t nodes_after = 0;
    for (const auto& [id, outline] : controller_.editor().selected_outlines()) {
        nodes_after += domain::node_count(outline);
    }
    controller_.inform(tr("Nodes: %1 before, %2 now.").arg(nodes_before).arg(nodes_after));
}

void MainWindow::generate_part() {
    const auto settings = PartDialog::ask(this);
    if (!settings) {
        return;
    }
    const domain::Part part = domain::generate_part(*settings);
    domain::Shape shape;
    shape.name = tr("Part").toStdString();
    shape.geometry = domain::PathGeometry{part.path};
    shape.transform = domain::Transform::translation(
        controller_.document().page().rect().center() - domain::Point{});
    switch (part.paint) {
    case domain::PartPaint::Filled:
        shape.style.fill = domain::Paint{domain::brand::MIDNIGHT};
        shape.style.stroke.reset();
        break;
    case domain::PartPaint::Stroked:
        shape.style.fill.reset();
        shape.style.stroke = domain::Stroke{
            domain::brand::MIDNIGHT,
            part.stroke_width,
            domain::LineJoin::Round,
            domain::LineCap::Round};
        break;
    }
    controller_.apply(
        controller_.editor().insert({std::move(shape)}, application::EditAction::Draw));
}

void MainWindow::insert_qr_code() {
    const auto choice = QrDialog::ask(this);
    if (!choice) {
        return;
    }
    const auto code = domain::qr_encode(choice->text, choice->correction);
    if (!code) {
        show_failure(tr("Too long for a QR code."));
        return;
    }
    const double module = choice->size / code->size;
    const domain::Point centre = controller_.document().page().rect().center();
    const domain::Point corner{centre.x - (choice->size / 2.0), centre.y - (choice->size / 2.0)};
    domain::Shape shape;
    shape.name = tr("QR code").toStdString();
    shape.geometry = domain::PathGeometry{domain::qr_outline(*code, module, corner)};
    shape.style.fill = domain::Paint{domain::brand::BLACK};
    shape.style.stroke.reset();
    controller_.apply(
        controller_.editor().insert({std::move(shape)}, application::EditAction::Draw));
}

void MainWindow::blend_selection() {
    bool accepted = false;
    const int steps = QInputDialog::getInt(
        this,
        tr("Blend"),
        tr("Steps between the two shapes"),
        DEFAULT_BLEND_STEPS,
        1,
        MAX_BLEND_STEPS,
        1,
        &accepted);
    if (accepted) {
        controller_.apply(controller_.editor().blend_selection(steps));
    }
}

void MainWindow::add_path_extras(QMenu* object) {
    auto& editor = controller_.editor();
    object->addSeparator();
    selection_actions_ << object->addAction(
        tr("Com&bine"), QKeySequence{tr("Ctrl+L")}, this, [this, &editor] {
            controller_.apply(editor.merge_selection());
        });
    selection_actions_ << object->addAction(
        tr("Brea&k Apart"), QKeySequence{tr("Ctrl+Shift+K")}, this, [this, &editor] {
            controller_.apply(editor.break_apart_selection());
        });
    selection_actions_ << object->addAction(tr("&Join Curves…"), this, [this, &editor] {
        bool accepted = false;
        const double gap = QInputDialog::getDouble(
            this,
            tr("Join Curves"),
            tr("Largest gap closed (mm)"),
            DEFAULT_JOIN_MM,
            0.0,
            MAX_CLEAN_UP_MM,
            LENGTH_DECIMALS,
            &accepted);
        if (accepted) {
            controller_.apply(editor.join_curves(gap));
        }
    });
    selection_actions_ << object->addAction(tr("Re&duce Nodes…"), this, [this, &editor] {
        bool accepted = false;
        const double tolerance = QInputDialog::getDouble(
            this,
            tr("Reduce Nodes"),
            tr("Largest change allowed (mm)"),
            DEFAULT_REDUCE_MM,
            0.01,
            MAX_CLEAN_UP_MM,
            LENGTH_DECIMALS,
            &accepted);
        if (accepted) {
            controller_.apply(editor.reshape_selection(
                [tolerance](const domain::Path& outline) {
                    return domain::simplified(outline, tolerance);
                },
                application::EditAction::ReduceNodes));
        }
    });
    selection_actions_ << object->addAction(
        tr("&Fillet / Chamfer Corners…"), this, &MainWindow::round_corners);
}

void MainWindow::add_select_same(QMenu* edit) {
    QMenu* same = edit->addMenu(tr("Select &Same"));
    const auto add = [&](const QString& text, application::SameAs match) {
        selection_actions_ << same->addAction(text, this, [this, match] {
            controller_.apply(controller_.editor().select_same(match));
        });
    };
    add(tr("&Fill"), application::SameAs::Fill);
    add(tr("&Outline"), application::SameAs::Outline);
    add(tr("&Kind of Object"), application::SameAs::Kind);
}

void MainWindow::round_corners() {
    QDialog dialog{this};
    dialog.setWindowTitle(tr("Corners"));
    auto* style = new QComboBox{&dialog};
    style->addItem(tr("Fillet (rounded)"));
    style->addItem(tr("Chamfer (bevel)"));
    style->addItem(tr("Scallop (hollow)"));
    auto* radius = new QDoubleSpinBox{&dialog};
    radius->setRange(MIN_CORNER_MM, MAX_BRIDGE_MM);
    radius->setDecimals(LENGTH_DECIMALS);
    radius->setValue(DEFAULT_CORNER_MM);
    radius->setSuffix(QStringLiteral(" mm"));
    auto* form = new QFormLayout;
    form->addRow(tr("Style"), style);
    form->addRow(tr("Radius or cut"), radius);
    auto* buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }
    const domain::CornerStyle chosen =
        CORNER_STYLES.at(static_cast<std::size_t>(style->currentIndex()));
    const double size = radius->value();
    controller_.apply(controller_.editor().reshape_selection(
        [chosen, size](const domain::Path& outline) {
            return domain::with_corners(outline, size, chosen);
        },
        application::EditAction::Corners));
}

void MainWindow::hatch_selection() {
    bool accepted = false;
    const double spacing = QInputDialog::getDouble(
        this,
        tr("Engraving Hatch"),
        tr("Distance between lines (mm)"),
        DEFAULT_HATCH_MM,
        MIN_HATCH_MM,
        MAX_BRIDGE_MM,
        LENGTH_DECIMALS,
        &accepted);
    if (!accepted) {
        return;
    }
    const double angle = QInputDialog::getDouble(
        this,
        tr("Engraving Hatch"),
        tr("Angle of the lines (°)"),
        DEFAULT_HATCH_DEGREES,
        -MAX_ANGLE_DEGREES,
        MAX_ANGLE_DEGREES,
        1,
        &accepted);
    if (accepted) {
        controller_.apply(controller_.editor().hatch_selection(spacing, angle));
    }
}

void MainWindow::trim_image_margins() {
    const std::vector<domain::Shape> selected = controller_.editor().selected_shapes();
    bool trimmed = false;
    for (const domain::Shape& shape : selected) {
        const auto* image = std::get_if<domain::ImageGeometry>(&shape.geometry);
        if (image == nullptr || !image->data || image->data->width <= 0 ||
            image->data->height <= 0) {
            continue;
        }
        const domain::Raster raster = infra::raster_of(image->data);
        const auto content = domain::content_rect(raster, DEFAULT_TRIM_TOLERANCE);
        if (!content || (content->width == raster.width && content->height == raster.height)) {
            continue;
        }
        const double column = image->bounds.width() / raster.width;
        const double row = image->bounds.height() / raster.height;
        const domain::Point corner{
            image->bounds.min.x + (content->x * column), image->bounds.min.y + (content->y * row)};
        const domain::Rect bounds{
            corner, corner + domain::Vector{content->width * column, content->height * row}};
        trimmed = controller_.apply(controller_.editor().set_image(
                      shape.id,
                      domain::ImageGeometry{
                          bounds,
                          infra::encoded_like(domain::cropped(raster, *content), image->data)})) ||
                  trimmed;
    }
    if (!trimmed) {
        show_failure(tr("Select an image with margins to trim."));
    }
}

void MainWindow::print_life_size() {
    const auto selection = controller_.editor().selection_bounds();
    const domain::Rect area = selection.value_or(controller_.document().page().rect());
    QStringList papers;
    for (const Paper& paper : PAPERS) {
        papers << QString::fromLatin1(paper.name);
    }
    bool accepted = false;
    const QString chosen = QInputDialog::getItem(
        this, tr("Print Life-Size"), tr("Paper"), papers, 0, false, &accepted);
    if (!accepted) {
        return;
    }
    const double overlap = QInputDialog::getDouble(
        this,
        tr("Print Life-Size"),
        tr("Overlap between sheets, for gluing (mm)"),
        DEFAULT_OVERLAP_MM,
        0.0,
        MAX_OVERLAP_MM,
        1,
        &accepted);
    if (!accepted) {
        return;
    }
    // An index, not an iterator: MSVC's array iterators are not pointers.
    const qsizetype paper = papers.indexOf(chosen);
    const QString path = with_extension(
        QFileDialog::getSaveFileName(
            this,
            tr("Print Life-Size"),
            last_directory(),
            QStringLiteral("%1 (*.pdf)").arg(tr("PDF document"))),
        PDF_EXTENSION);
    if (path.isEmpty() || paper < 0) {
        return;
    }
    const auto written = infra::export_tiled_pdf(
        controller_.document(),
        path,
        area,
        infra::TileOptions{
            PAPERS.at(static_cast<std::size_t>(paper)).size, LIFE_SIZE_MARGIN_MM, overlap});
    if (!written) {
        show_failure(messages::describe(written.error()));
        return;
    }
    remember_directory(path);
    controller_.inform(tr("%1 sheets written to %2 — print at 100%, without fitting to the page.")
                           .arg(*written)
                           .arg(path));
}

} // namespace borba::draw::ui
