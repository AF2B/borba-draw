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

/// One page, the size of the document page, vector.
/// @param document the document exported
/// @param path the PDF file written
std::expected<void, FileError> export_pdf(const domain::Document& document, const QString& path);

} // namespace borba::draw::infra
