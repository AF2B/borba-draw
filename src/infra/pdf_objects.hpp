#pragma once

#include <QByteArray>
#include <map>
#include <memory>
#include <optional>
#include <variant>
#include <vector>

// The object layer of PDF files (ISO 32000): values, the lexer and the table of numbered
// objects. Shared by the PDF reader of this folder; not part of the infra interface.
namespace borba::draw::infra::pdf {

struct Object;
struct Dictionary;
struct Stream;

/// A name such as /Type, without the slash, escapes resolved.
struct Name {
    QByteArray text;
};

/// A string, escapes resolved: raw bytes.
struct Text {
    QByteArray bytes;
};

/// A reference to a numbered object.
struct Reference {
    int number = 0;
};

/// An operator or keyword met in a content stream, such as `re` or `BT`.
struct Keyword {
    QByteArray text;
};

using Array = std::vector<Object>;

/// Any PDF value; the empty state is `null`.
struct Object {
    std::variant<
        std::monostate,
        bool,
        double,
        Name,
        Text,
        Reference,
        Keyword,
        std::shared_ptr<const Array>,
        std::shared_ptr<const Dictionary>,
        std::shared_ptr<const Stream>>
        value;

    [[nodiscard]] std::optional<double> number() const;
    [[nodiscard]] const QByteArray* name() const;
    [[nodiscard]] const Array* array() const;
    [[nodiscard]] const Dictionary* dictionary() const;
    [[nodiscard]] const Stream* stream() const;
    [[nodiscard]] const Keyword* keyword() const;
    [[nodiscard]] std::optional<Reference> reference() const;
};

/// Keys and values, keys without the slash.
struct Dictionary {
    std::map<QByteArray, Object> entries;

    /// The value of a key, or null.
    /// @param key the key, without the slash
    [[nodiscard]] const Object& get(const QByteArray& key) const;
};

/// A dictionary followed by its raw (still encoded) bytes.
struct Stream {
    Dictionary dictionary;
    QByteArray raw;
};

/// Reads PDF tokens and values from bytes; never reads out of range.
class Lexer {
public:
    /// @param bytes what is read, outliving the lexer
    /// @param start where reading starts
    Lexer(const QByteArray& bytes, qsizetype start);

    /// The next value or keyword, or nothing at the end or on garbage that cannot be skipped.
    std::optional<Object> next();

    [[nodiscard]] qsizetype position() const {
        return position_;
    }

    void set_position(qsizetype position) {
        position_ = position;
    }

    /// Skips spaces, line breaks and comments.
    void skip_blank();

    /// Whether everything was read.
    [[nodiscard]] bool at_end() const;

private:
    [[nodiscard]] char at(qsizetype index) const;
    std::optional<Object> read_value(int depth);
    Object read_number();
    Object read_name();
    Object read_literal_string();
    Object read_hex_string();
    Object read_keyword();

    const QByteArray& bytes_;
    qsizetype position_;
};

/// Every numbered object of a file, found by scanning for `n g obj` rather than trusting the
/// cross-reference table (which damaged and edited files often get wrong); objects packed in
/// object streams are unpacked. Later definitions win, as incremental updates intend.
class ObjectTable {
public:
    /// @param bytes the whole file
    explicit ObjectTable(const QByteArray& bytes);

    /// The object a value refers to, following references; the value itself otherwise.
    /// @param object a value or a reference
    [[nodiscard]] const Object& resolve(const Object& object) const;

    /// The catalog (root) dictionary, or nothing.
    [[nodiscard]] const Dictionary* catalog() const;

    /// Whether the file is encrypted.
    [[nodiscard]] bool encrypted() const {
        return encrypted_;
    }

private:
    void scan(const QByteArray& bytes);
    void unpack_object_streams();
    void note_trailers(const QByteArray& bytes);

    std::map<int, Object> objects_;
    bool encrypted_ = false;
    std::optional<Reference> root_;
};

/// The decoded bytes of a stream through its filters (Flate with PNG predictors, ASCIIHex,
/// ASCII85, RunLength); nothing for a filter it does not know. DCT (JPEG) is left encoded.
/// @param stream the stream
/// @param table resolves indirect parameters
std::optional<QByteArray> decoded(const Stream& stream, const ObjectTable& table);

/// Names of the filters of a stream, in order.
/// @param stream the stream
/// @param table resolves indirect parameters
std::vector<QByteArray> filters_of(const Stream& stream, const ObjectTable& table);

} // namespace borba::draw::infra::pdf
