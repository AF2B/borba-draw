// The Bitmaps menu: tracing, background removal, cropping, tone changes and compression of
// the images placed in the drawing.
#include <QApplication>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QInputDialog>
#include <QLocale>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QSlider>
#include <QSpinBox>
#include <QVBoxLayout>
#include <array>

#include "borba/draw/domain/raster.hpp"
#include "borba/draw/domain/vectorize.hpp"
#include "borba/draw/infra/images.hpp"
#include "borba/draw/ui/main_window.hpp"

namespace borba::draw::ui {

namespace {

constexpr int DEFAULT_BACKGROUND_TOLERANCE = 20;
/// Enclosed backdrop areas are removed too from this share of the picture up (one in a thousand).
constexpr std::size_t HOLE_SHARE = 1000;
constexpr int TONE_LIMIT = 100;
constexpr int DEFAULT_JPEG_QUALITY = 85;
constexpr int MAX_QUALITY = 100;
constexpr int MIN_SIDE = 16;
constexpr int TOLERANCE_STEP = 1;
constexpr std::array ENCODINGS{infra::ImageEncoding::Png, infra::ImageEncoding::Jpeg};

/// The selected image shapes.
std::vector<domain::Shape> selected_images(const application::Editor& editor) {
    std::vector<domain::Shape> images;
    for (domain::Shape& shape : editor.selected_shapes()) {
        if (domain::kind_of(shape.geometry) == domain::ShapeKind::Image) {
            images.push_back(std::move(shape));
        }
    }
    return images;
}

/// Brightness and contrast, both from -100 to 100.
std::optional<domain::ToneAdjustment> ask_tones(QWidget* parent) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("MainWindow", "Brightness and Contrast"));
    auto* brightness = new QSlider{Qt::Horizontal, &dialog};
    auto* contrast = new QSlider{Qt::Horizontal, &dialog};
    for (QSlider* slider : {brightness, contrast}) {
        slider->setRange(-TONE_LIMIT, TONE_LIMIT);
    }
    auto* form = new QFormLayout;
    form->addRow(QCoreApplication::translate("MainWindow", "Brightness"), brightness);
    form->addRow(QCoreApplication::translate("MainWindow", "Contrast"), contrast);
    auto* buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return domain::ToneAdjustment{brightness->value(), contrast->value()};
}

/// How an image is stored again: encoding, quality and longest side.
struct Compression {
    infra::ImageEncoding encoding = infra::ImageEncoding::Png;
    int quality = DEFAULT_JPEG_QUALITY;
    int max_side = 0;
};

std::optional<Compression> ask_compression(QWidget* parent, int longest_side) {
    QDialog dialog{parent};
    dialog.setWindowTitle(QCoreApplication::translate("MainWindow", "Resample and Compress"));
    auto* side = new QSpinBox{&dialog};
    side->setRange(MIN_SIDE, std::max(MIN_SIDE, longest_side));
    side->setValue(std::max(MIN_SIDE, longest_side));
    side->setSuffix(QCoreApplication::translate("MainWindow", " px"));
    auto* encoding = new QComboBox{&dialog};
    encoding->addItem(QCoreApplication::translate("MainWindow", "PNG (lossless, transparency)"));
    encoding->addItem(QCoreApplication::translate("MainWindow", "JPEG (small, for photos)"));
    auto* quality = new QSpinBox{&dialog};
    quality->setRange(1, MAX_QUALITY);
    quality->setValue(DEFAULT_JPEG_QUALITY);
    auto* form = new QFormLayout;
    form->addRow(QCoreApplication::translate("MainWindow", "Longest side"), side);
    form->addRow(QCoreApplication::translate("MainWindow", "Store as"), encoding);
    form->addRow(QCoreApplication::translate("MainWindow", "JPEG quality"), quality);
    auto* buttons = new QDialogButtonBox{QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog};
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    auto* layout = new QVBoxLayout{&dialog};
    layout->addLayout(form);
    layout->addWidget(buttons);
    if (dialog.exec() != QDialog::Accepted) {
        return std::nullopt;
    }
    return Compression{
        ENCODINGS.at(static_cast<std::size_t>(encoding->currentIndex())),
        quality->value(),
        side->value() >= longest_side ? 0 : side->value()};
}

} // namespace

void MainWindow::build_bitmap_menu() {
    QMenu* bitmaps = menuBar()->addMenu(tr("&Bitmaps"));
    context_.bitmaps = bitmaps;
    selection_actions_ << bitmaps->addAction(
        tr("&Trace Bitmap…"), QKeySequence{tr("Ctrl+Shift+T")}, this, &MainWindow::trace_image);
    // An area of a picture on its own: any picture under it, selected or not.
    bitmaps->addAction(tr("Trace an &Area"), QKeySequence{tr("Ctrl+Alt+T")}, this, [this] {
        trace_area(AreaShape::Rectangle);
    });
    bitmaps->addAction(tr("Trace a &Free Area"), QKeySequence{tr("Ctrl+Alt+L")}, this, [this] {
        trace_area(AreaShape::Lasso);
    });
    bitmaps->addSeparator();
    selection_actions_ << bitmaps->addAction(tr("&Remove Background…"), this, [this] {
        bool accepted = false;
        const int tolerance = QInputDialog::getInt(
            this,
            tr("Remove Background"),
            tr("Background tolerance (%)"),
            DEFAULT_BACKGROUND_TOLERANCE,
            0,
            domain::MAX_TOLERANCE_PERCENT,
            TOLERANCE_STEP,
            &accepted);
        if (!accepted) {
            return;
        }
        edit_selected_images([tolerance](const domain::Raster& raster) {
            const std::size_t min_hole =
                std::max<std::size_t>(1, raster.pixels.size() / HOLE_SHARE);
            return std::optional{
                domain::erased(raster, domain::background_mask(raster, tolerance, min_hole))};
        });
    });
    selection_actions_ << bitmaps->addAction(
        tr("&Crop to the Frontmost Shape"), this, &MainWindow::crop_image);
    selection_actions_ << bitmaps->addAction(
        tr("&Trim Margins"), this, &MainWindow::trim_image_margins);
    selection_actions_ << bitmaps->addAction(
        tr("Real &Size from Two Points…"), this, &MainWindow::set_real_size);
    selection_actions_ << bitmaps->addAction(
        tr("Correct &Perspective…"), this, &MainWindow::correct_perspective);
    bitmaps->addSeparator();
    selection_actions_ << bitmaps->addAction(tr("&Brightness and Contrast…"), this, [this] {
        if (const auto tones = ask_tones(this)) {
            edit_selected_images([tones](const domain::Raster& raster) {
                return std::optional{domain::adjusted(raster, *tones)};
            });
        }
    });
    selection_actions_ << bitmaps->addAction(tr("&Greyscale"), this, [this] {
        edit_selected_images(
            [](const domain::Raster& raster) { return std::optional{domain::greyscale(raster)}; });
    });
    selection_actions_ << bitmaps->addAction(tr("Black and &White…"), this, [this] {
        bool accepted = false;
        const int threshold = QInputDialog::getInt(
            this,
            tr("Black and White"),
            tr("Darkness threshold (0–255)"),
            infra::DEFAULT_TRACE_THRESHOLD,
            0,
            domain::CHANNEL_LIMIT,
            1,
            &accepted);
        if (accepted) {
            edit_selected_images([threshold](const domain::Raster& raster) {
                return std::optional{domain::black_and_white(raster, threshold)};
            });
        }
    });
    selection_actions_ << bitmaps->addAction(tr("&Negative"), this, [this] {
        edit_selected_images(
            [](const domain::Raster& raster) { return std::optional{domain::negative(raster)}; });
    });
    bitmaps->addSeparator();
    selection_actions_ << bitmaps->addAction(
        tr("Re&sample and Compress…"), this, &MainWindow::resample_images);
    selection_actions_ << bitmaps->addAction(
        tr("Image &Information"), this, &MainWindow::image_info);
}

void MainWindow::edit_selected_images(
    const std::function<std::optional<domain::Raster>(const domain::Raster&)>& edit) {
    std::vector<domain::Shape> images = selected_images(controller_.editor());
    if (images.empty()) {
        show_failure(tr("Select an image."));
        return;
    }
    if (picture_job_) {
        controller_.inform(tr("Wait until the picture being edited is done."));
        return;
    }
    run_picture_job(std::move(images), [edit](const domain::Raster& raster, const domain::Shape&) {
        return edit(raster);
    });
}

void MainWindow::run_picture_job(std::vector<domain::Shape> images, PictureChange change) {
    QApplication::setOverrideCursor(Qt::BusyCursor);
    picture_job_.emplace([this, images = std::move(images), change = std::move(change)] {
        std::vector<std::pair<domain::ShapeId, PictureEdit>> results;
        for (const domain::Shape& shape : images) {
            const auto* image = std::get_if<domain::ImageGeometry>(&shape.geometry);
            if (image == nullptr || !image->data) {
                continue;
            }
            const auto changed = change(infra::decoded_raster(*image->data), shape);
            if (changed && !changed->empty()) {
                results.emplace_back(
                    shape.id,
                    PictureEdit{
                        image->data,
                        domain::ImageGeometry{
                            image->bounds, infra::encoded_like(*changed, image->data)}});
            }
        }
        QMetaObject::invokeMethod(
            this,
            [this, results = std::move(results)] mutable {
                land_picture_edits(std::move(results));
            },
            Qt::QueuedConnection);
    });
}

void MainWindow::rub_pictures(std::vector<domain::ShapeId> pictures, domain::Path area) {
    pending_sweeps_.emplace_back(std::move(pictures), std::move(area));
    rub_next_sweep();
}

void MainWindow::rub_next_sweep() {
    while (!picture_job_ && !pending_sweeps_.empty()) {
        auto [ids, area] = std::move(pending_sweeps_.front());
        pending_sweeps_.pop_front();
        std::vector<domain::Shape> images;
        for (const domain::ShapeId id : ids) {
            if (const auto found = controller_.document().find(id)) {
                images.push_back(found->get());
            }
        }
        if (images.empty()) {
            continue;
        }
        run_picture_job(
            std::move(images),
            [area = std::move(area)](const domain::Raster& raster, const domain::Shape& shape)
                -> std::optional<domain::Raster> {
                const auto* image = std::get_if<domain::ImageGeometry>(&shape.geometry);
                if (image == nullptr) {
                    return std::nullopt;
                }
                const domain::Bitmap mask = infra::covered_pixels(shape, *image, area);
                const bool fits = mask.width == raster.width && mask.height == raster.height;
                if (!fits || mask.ink_count() == 0) {
                    return std::nullopt;
                }
                return domain::erased(raster, mask);
            });
    }
}

void MainWindow::land_picture_edits(std::vector<std::pair<domain::ShapeId, PictureEdit>> results) {
    QApplication::restoreOverrideCursor();
    if (picture_job_) {
        picture_job_->join();
        picture_job_.reset();
    }
    for (auto& [id, edit] : results) {
        // The image may have been deleted, edited or undone meanwhile: then the result is stale.
        const auto found = controller_.document().find(id);
        const auto* image =
            found ? std::get_if<domain::ImageGeometry>(&found->get().geometry) : nullptr;
        if (image == nullptr || image->data != edit.before) {
            continue;
        }
        controller_.apply(controller_.editor().set_image(id, std::move(edit.after)));
    }
    rub_next_sweep();
}

void MainWindow::crop_image() {
    const std::vector<domain::Shape> selected = controller_.editor().selected_shapes();
    const auto image_shape = std::ranges::find_if(selected, [](const domain::Shape& shape) {
        return domain::kind_of(shape.geometry) == domain::ShapeKind::Image;
    });
    const auto frame = std::ranges::find_if(selected, [](const domain::Shape& shape) {
        return domain::kind_of(shape.geometry) != domain::ShapeKind::Image;
    });
    if (image_shape == selected.end() || frame == selected.end()) {
        show_failure(tr("Select an image and the shape it is cropped to."));
        return;
    }
    const auto& image = std::get<domain::ImageGeometry>(image_shape->geometry);
    const auto frame_box = domain::bounds(*frame);
    const auto to_pixels = infra::pixels_to_parent(*image_shape, image).inverted();
    if (!image.data || !frame_box || !to_pixels) {
        return;
    }
    std::vector<domain::Point> corners;
    for (const domain::Point corner : frame_box->corners()) {
        corners.push_back(to_pixels->apply(corner));
    }
    const auto pixels = domain::bounding_rect(corners);
    if (!pixels) {
        return;
    }
    const domain::PixelRect area{
        static_cast<int>(std::floor(pixels->min.x)),
        static_cast<int>(std::floor(pixels->min.y)),
        static_cast<int>(std::ceil(pixels->width())),
        static_cast<int>(std::ceil(pixels->height()))};
    const domain::Raster cut = domain::cropped(infra::raster_of(image.data), area);
    if (cut.empty()) {
        show_failure(tr("The shape does not cover the image."));
        return;
    }
    // The kept pixels stay where they were on the page.
    const double column = image.bounds.width() / image.data->width;
    const double row = image.bounds.height() / image.data->height;
    const domain::Point origin{
        image.bounds.min.x + (std::clamp(area.x, 0, image.data->width) * column),
        image.bounds.min.y + (std::clamp(area.y, 0, image.data->height) * row)};
    const domain::Rect bounds{
        origin, origin + domain::Vector{cut.width * column, cut.height * row}};
    controller_.apply(controller_.editor().set_image(
        image_shape->id, domain::ImageGeometry{bounds, infra::encoded(cut)}));
}

void MainWindow::resample_images() {
    const std::vector<domain::Shape> images = selected_images(controller_.editor());
    if (images.empty()) {
        show_failure(tr("Select an image."));
        return;
    }
    int longest = 0;
    for (const domain::Shape& shape : images) {
        const auto& pixels = std::get<domain::ImageGeometry>(shape.geometry).data;
        longest = std::max({longest, pixels ? pixels->width : 0, pixels ? pixels->height : 0});
    }
    const auto compression = ask_compression(this, longest);
    if (!compression) {
        return;
    }
    for (const domain::Shape& shape : images) {
        const auto& image = std::get<domain::ImageGeometry>(shape.geometry);
        controller_.apply(controller_.editor().set_image(
            shape.id,
            domain::ImageGeometry{
                image.bounds,
                infra::recompressed(
                    image.data,
                    compression->encoding,
                    compression->quality,
                    compression->max_side)}));
    }
}

void MainWindow::image_info() {
    const std::vector<domain::Shape> images = selected_images(controller_.editor());
    if (images.empty()) {
        show_failure(tr("Select an image."));
        return;
    }
    QStringList lines;
    const QLocale locale;
    for (const domain::Shape& shape : images) {
        const auto& image = std::get<domain::ImageGeometry>(shape.geometry);
        if (!image.data) {
            continue;
        }
        constexpr double MM_PER_INCH = 25.4;
        const double dpi = image.bounds.width() > 0.0
                               ? image.data->width * MM_PER_INCH / image.bounds.width()
                               : 0.0;
        lines << tr("%1 × %2 px · %3 × %4 mm · %5 DPI · %6 in the file")
                     .arg(image.data->width)
                     .arg(image.data->height)
                     .arg(image.bounds.width(), 0, 'f', 1)
                     .arg(image.bounds.height(), 0, 'f', 1)
                     .arg(static_cast<int>(std::lround(dpi)))
                     .arg(
                         locale.formattedDataSize(static_cast<qint64>(image.data->encoded.size())));
    }
    QMessageBox::information(this, tr("Image Information"), lines.join(u'\n'));
}

} // namespace borba::draw::ui
