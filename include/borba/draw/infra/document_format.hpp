#pragma once

#include <QByteArray>
#include <QString>
#include <cstdint>
#include <expected>
#include <span>
#include <vector>

#include "borba/draw/domain/document.hpp"

/// The native file format: versioned JSON, never evaluated, readable by a person.
namespace borba::draw::infra {

/// Why a file could not be read, written or understood.
enum class FileError : std::uint8_t {
    CannotRead,
    CannotWrite,
    NotJson,
    NotBorbaDraw,       ///< JSON, but not a BorbaDraw document.
    UnsupportedVersion, ///< Written by a newer BorbaDraw.
    Malformed,          ///< A field is missing or has the wrong type.
    InvalidDocument,    ///< Well-formed, but breaks a document invariant.
    NotSvg,
    InvalidSvg,
    NotPdf,           ///< Not a PDF (nor a PDF-based Illustrator file).
    EncryptedPdf,     ///< Protected with a password or permissions.
    EmptyPdf,         ///< No page, or nothing BorbaDraw can draw on it.
    PostScript,       ///< EPS or an old Illustrator file: needs Inkscape.
    ConverterMissing, ///< The file needs Inkscape, which is not installed.
    ConversionFailed, ///< Inkscape could not convert the file.
};

/// Version written into every file; files with a newer version are refused. Version 3 writes
/// the segments of each outline as one compact text; versions 1 and 2 still open.
inline constexpr int FORMAT_VERSION = 3;

/// Extension of BorbaDraw documents, without the dot.
inline constexpr auto FILE_EXTENSION = "bdraw";

/// @param document the document written
QByteArray encode(const domain::Document& document);

/// @param bytes the file contents
std::expected<domain::Document, FileError> decode(const QByteArray& bytes);

/// Shapes alone, for the clipboard.
/// @param shapes the shapes written
QByteArray encode_shapes(std::span<const domain::Shape> shapes);

/// Shapes read back from the clipboard; instances of symbols come back as plain groups, since
/// they may be pasted into another drawing.
/// @param bytes what `encode_shapes` wrote
std::expected<std::vector<domain::Shape>, FileError> decode_shapes(const QByteArray& bytes);

/// Writes atomically: a failed save leaves the previous file intact.
/// @param document the document saved
/// @param path where it goes
std::expected<void, FileError> save_document(const domain::Document& document, const QString& path);

/// @param path the file read
std::expected<domain::Document, FileError> load_document(const QString& path);

} // namespace borba::draw::infra
