#pragma once

#include <QByteArray>
#include <QString>
#include <expected>
#include <optional>
#include <vector>

#include "borba/draw/domain/shape.hpp"
#include "borba/draw/infra/document_format.hpp"

/// Reading PDF and Illustrator drawings, and CorelDRAW, EPS and old Illustrator files through
/// Inkscape when it is installed.
namespace borba::draw::infra {

/// Reads the vector drawing of the first page of a PDF, or of an Illustrator file saved with
/// PDF compatibility (every .ai since Illustrator 9), as editable shapes in millimetres.
///
/// Read: paths (lines, curves, rectangles) with their fill and outline colours (grey, RGB,
/// CMYK, ICC, spot and indexed colours) and widths, forms (nested drawings) and JPEG or plain
/// pictures. Text is not read: convert it to outlines (curves) before saving the PDF. Clipping
/// is ignored, so everything a clip would hide shows.
/// @param bytes the file contents
/// @return one group holding the page's shapes (or the single shape), ids not assigned yet
std::expected<std::vector<domain::Shape>, FileError> import_pdf(const QByteArray& bytes);

/// @param path the PDF or Illustrator file read
std::expected<std::vector<domain::Shape>, FileError> import_pdf_file(const QString& path);

/// The Inkscape program, when it is installed (on the PATH, or in its usual Windows folder).
std::optional<QString> inkscape_program();

/// Reads a file Inkscape can open but BorbaDraw cannot (CorelDRAW .cdr, .cmx, EPS, PostScript,
/// old Illustrator) by having Inkscape convert it to SVG first.
/// @param path the file read
std::expected<std::vector<domain::Shape>, FileError> import_with_inkscape(const QString& path);

} // namespace borba::draw::infra
