#pragma once

#include <QImage>
#include <QString>
#include <algorithm>
#include <cstdint>
#include <expected>

#include "borba/draw/domain/document.hpp"
#include "borba/draw/infra/document_format.hpp"

/// Exports of the page: what is inside the page rectangle, as the canvas shows it.
namespace borba::draw::infra {

/// What lies behind the drawing in a raster export.
enum class Background : std::uint8_t {
    Paper,       ///< The white page.
    Transparent, ///< Nothing: alpha 0 where nothing is drawn.
};

/// Raster resolution, in dots per inch.
class Dpi {
public:
    static constexpr int MIN = 36;
    static constexpr int MAX = 2400;
    static constexpr int DEFAULT = 300;

    /// @param value between MIN and MAX; clamped into that range
    static constexpr Dpi clamped(int value) {
        return Dpi{std::clamp(value, MIN, MAX)};
    }

    [[nodiscard]] constexpr int value() const {
        return value_;
    }

private:
    constexpr explicit Dpi(int value)
        : value_(value) {}

    int value_;
};

/// The page as an image.
/// @param document the document drawn
/// @param dpi the resolution
/// @param background paper or transparent
QImage render_page(const domain::Document& document, Dpi dpi, Background background);

/// @param document the document exported
/// @param path the SVG file written
std::expected<void, FileError> export_svg(const domain::Document& document, const QString& path);

/// @param document the document exported
/// @param path the PNG file written
/// @param dpi the resolution
/// @param background paper or transparent
std::expected<void, FileError>
export_png(const domain::Document& document, const QString& path, Dpi dpi, Background background);

/// Colours written into a PDF.
enum class PdfColors : std::uint8_t {
    Rgb,  ///< Screen colours.
    Cmyk, ///< Converted to cyan, magenta, yellow and black for the printer.
};

/// Whether crop marks are drawn around the trimmed page.
enum class CropMarks : std::uint8_t {
    None,
    Corners,
};

/// Largest bleed accepted, in millimetres.
inline constexpr double MAX_BLEED_MM = 20.0;

/// How a PDF is prepared for print.
struct PrintOptions {
    double bleed = 0.0; ///< Extra drawing kept past the page edges, in millimetres.
    CropMarks marks = CropMarks::None;
    PdfColors colors = PdfColors::Rgb;
};

/// Every page of the document, vector, one PDF page each.
/// @param document the document exported
/// @param path the PDF file written
/// @param options bleed, crop marks and colours
std::expected<void, FileError>
export_pdf(const domain::Document& document, const QString& path, const PrintOptions& options = {});

/// How a drawing is printed at its real size on several sheets of paper.
struct TileOptions {
    domain::Size paper;   ///< The sheet of paper, portrait.
    double margin = 0.0;  ///< Edge the printer cannot reach, on every side.
    double overlap = 0.0; ///< How much neighbouring sheets share, for gluing.
};

/// The active page's drawing within `area`, at 1:1, cut into sheets of paper (see
/// `domain::tiles`): each sheet carries a frame, corner crosses to align the next one and its
/// place as a letter (row) and a number (column). Sheets turn landscape when that takes fewer.
/// @param document the document printed
/// @param path the PDF written
/// @param area what is printed, in page millimetres
/// @param options paper, margin and overlap
/// @return the number of sheets written
std::expected<std::size_t, FileError> export_tiled_pdf(
    const domain::Document& document,
    const QString& path,
    const domain::Rect& area,
    const TileOptions& options);

} // namespace borba::draw::infra
