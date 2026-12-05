#include "borba/draw/infra/exporter.hpp"

#include <QFileInfo>
#include <QMarginsF>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSvgGenerator>
#include <algorithm>
#include <cmath>

#include "borba/draw/infra/renderer.hpp"

namespace borba::draw::infra {

namespace {

constexpr double MM_PER_INCH = 25.4;
/// SVG user units are CSS pixels; the viewBox is in millimetres, so units stay exact.
constexpr int SVG_DPI = 96;
/// Fine enough that PDF coordinates never visibly round.
constexpr int PDF_DPI = 1200;
constexpr auto PNG_FORMAT = "PNG";
constexpr auto EXPORT_TITLE = "BorbaDraw";

double pixels_per_mm(int dpi) {
    return static_cast<double>(dpi) / MM_PER_INCH;
}

/// Room around the bleed for crop marks, and their stroke, in millimetres.
constexpr double MARK_ZONE_MM = 8.0;
constexpr double MARK_WIDTH_MM = 0.1;
/// A margin or bleed counts twice across a page: once per side.
constexpr double BOTH_SIDES = 2.0;

/// Short lines in the margin that show where to cut, kept clear of the bleed.
void paint_crop_marks(QPainter& painter, domain::PageSize page, double margin, double bleed) {
    QPen pen{Qt::black};
    pen.setWidthF(MARK_WIDTH_MM);
    painter.save();
    painter.setPen(pen);
    const double left = margin;
    const double top = margin;
    const double right = margin + page.width();
    const double bottom = margin + page.height();
    const double gap = bleed;
    for (const double x : {left, right}) {
        painter.drawLine(QPointF{x, 0.0}, QPointF{x, top - gap});
        painter.drawLine(QPointF{x, bottom + gap}, QPointF{x, bottom + margin});
    }
    for (const double y : {top, bottom}) {
        painter.drawLine(QPointF{0.0, y}, QPointF{left - gap, y});
        painter.drawLine(QPointF{right + gap, y}, QPointF{right + margin, y});
    }
    painter.restore();
}

int pixels(double millimetres, int dpi) {
    return static_cast<int>(std::lround(millimetres * pixels_per_mm(dpi)));
}

} // namespace

QImage render_page(const domain::Document& document, Dpi dpi, Background background) {
    const domain::PageSize page = document.page();
    QImage image{
        pixels(page.width(), dpi.value()),
        pixels(page.height(), dpi.value()),
        QImage::Format_ARGB32_Premultiplied};
    image.fill(Qt::transparent);
    QPainter painter{&image};
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(pixels_per_mm(dpi.value()), pixels_per_mm(dpi.value()));
    switch (background) {
    case Background::Paper:
        paint_paper(painter, page);
        break;
    case Background::Transparent:
        break;
    }
    paint_layers(painter, document);
    painter.end();
    return image;
}

std::expected<void, FileError> export_svg(const domain::Document& document, const QString& path) {
    const domain::PageSize page = document.page();
    QSvgGenerator generator;
    generator.setFileName(path);
    generator.setResolution(SVG_DPI);
    generator.setSize(QSize{pixels(page.width(), SVG_DPI), pixels(page.height(), SVG_DPI)});
    generator.setViewBox(QRectF{0.0, 0.0, page.width(), page.height()});
    generator.setTitle(QString::fromLatin1(EXPORT_TITLE));
    QPainter painter;
    if (!painter.begin(&generator)) {
        return std::unexpected(FileError::CannotWrite);
    }
    painter.setRenderHint(QPainter::Antialiasing);
    paint_layers(painter, document);
    if (!painter.end()) {
        return std::unexpected(FileError::CannotWrite);
    }
    return {};
}

std::expected<void, FileError>
export_png(const domain::Document& document, const QString& path, Dpi dpi, Background background) {
    const QImage image = render_page(document, dpi, background);
    if (!image.save(path, PNG_FORMAT)) {
        return std::unexpected(FileError::CannotWrite);
    }
    return {};
}

std::expected<void, FileError>
export_pdf(const domain::Document& document, const QString& path, const PrintOptions& options) {
    const domain::PageSize page = document.page();
    const double bleed = std::clamp(options.bleed, 0.0, MAX_BLEED_MM);
    const double marks = options.marks == CropMarks::Corners ? MARK_ZONE_MM : 0.0;
    const double margin = bleed + marks;
    QPdfWriter writer{path};
    writer.setTitle(QString::fromLatin1(EXPORT_TITLE));
    writer.setCreator(QString::fromLatin1(EXPORT_TITLE));
    writer.setResolution(PDF_DPI);
    switch (options.colors) {
    case PdfColors::Rgb:
        writer.setColorModel(QPdfWriter::ColorModel::RGB);
        break;
    case PdfColors::Cmyk:
        writer.setColorModel(QPdfWriter::ColorModel::CMYK);
        break;
    }
    writer.setPageSize(
        QPageSize{
            QSizeF{page.width() + (BOTH_SIDES * margin), page.height() + (BOTH_SIDES * margin)},
            QPageSize::Millimeter});
    writer.setPageMargins(QMarginsF{}, QPageLayout::Millimeter);
    QPainter painter;
    if (!painter.begin(&writer)) {
        return std::unexpected(FileError::CannotWrite);
    }
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(pixels_per_mm(PDF_DPI), pixels_per_mm(PDF_DPI));
    const auto sheets = document.sheets();
    for (std::size_t index = 0; index < sheets.size(); ++index) {
        if (index > 0 && !writer.newPage()) {
            return std::unexpected(FileError::CannotWrite);
        }
        painter.save();
        painter.translate(margin, margin);
        painter.setClipRect(
            QRectF{
                -bleed,
                -bleed,
                page.width() + (BOTH_SIDES * bleed),
                page.height() + (BOTH_SIDES * bleed)});
        paint_sheet(painter, sheets[index]);
        painter.restore();
        if (options.marks == CropMarks::Corners) {
            paint_crop_marks(painter, page, margin, bleed);
        }
    }
    painter.end();
    if (!QFileInfo::exists(path)) {
        return std::unexpected(FileError::CannotWrite);
    }
    return {};
}

} // namespace borba::draw::infra
