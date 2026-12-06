#pragma once

#include <QByteArray>
#include <QString>
#include <expected>
#include <vector>

#include "borba/draw/domain/document.hpp"
#include "borba/draw/infra/document_format.hpp"

/// AutoCAD DXF, the exchange format of cutting plotters and laser cutters (millimetres).
namespace borba::draw::infra {

/// The active page as ASCII DXF R12: curves flattened into polylines, one DXF layer per
/// BorbaDraw layer, y pointing up as DXF expects.
/// @param document the document exported
QByteArray encode_dxf(const domain::Document& document);

/// @param document the document exported
/// @param path the DXF file written
std::expected<void, FileError> export_dxf(const domain::Document& document, const QString& path);

/// Lines, polylines, circles, arcs and texts of an ASCII DXF as shapes, flipped to y down and
/// moved so that their bounds start at the page origin.
/// @param bytes the file contents
std::expected<std::vector<domain::Shape>, FileError> decode_dxf(const QByteArray& bytes);

/// @param path the DXF file read
std::expected<std::vector<domain::Shape>, FileError> import_dxf_file(const QString& path);

} // namespace borba::draw::infra
