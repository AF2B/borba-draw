#include "borba/draw/infra/exporter.hpp"

#include <QFileInfo>
#include <QMarginsF>
#include <QPageSize>
#include <QPainter>
#include <QPdfWriter>
#include <QSvgGenerator>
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

std::expected<void, FileError> export_pdf(const domain::Document& document, const QString& path) {
    const domain::PageSize page = document.page();
    QPdfWriter writer{path};
    writer.setTitle(QString::fromLatin1(EXPORT_TITLE));
    writer.setCreator(QString::fromLatin1(EXPORT_TITLE));
    writer.setResolution(PDF_DPI);
    writer.setPageSize(QPageSize{QSizeF{page.width(), page.height()}, QPageSize::Millimeter});
    writer.setPageMargins(QMarginsF{}, QPageLayout::Millimeter);
    QPainter painter;
    if (!painter.begin(&writer)) {
        return std::unexpected(FileError::CannotWrite);
    }
    painter.setRenderHint(QPainter::Antialiasing);
    painter.scale(pixels_per_mm(PDF_DPI), pixels_per_mm(PDF_DPI));
    paint_layers(painter, document);
    painter.end();
    if (!QFileInfo::exists(path)) {
        return std::unexpected(FileError::CannotWrite);
    }
    return {};
}

} // namespace borba::draw::infra
