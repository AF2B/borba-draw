#include "pdf_objects.hpp"

#include <QtEndian>
#include <algorithm>
#include <array>
#include <cstdint>
#include <cstdlib>
#include <limits>

namespace borba::draw::infra::pdf {

namespace {

/// Arrays and dictionaries nested deeper than this are garbage, not drawings.
constexpr int MAX_DEPTH = 64;
/// References followed in a row before giving up (a loop).
constexpr int MAX_HOPS = 32;
constexpr QByteArrayView OBJ{"obj"};
constexpr QByteArrayView END{"end"};
constexpr QByteArrayView STREAM{"stream"};
constexpr QByteArrayView END_STREAM{"endstream"};
constexpr QByteArrayView TRAILER{"trailer"};
constexpr int HEX_BASE = 16;
constexpr int OCTAL_BASE = 8;
constexpr int MAX_OCTAL_DIGITS = 3;
constexpr int BITS_PER_BYTE = 8;
constexpr int PNG_PREDICTORS = 10;
// The filter byte at the start of each PNG row.
constexpr unsigned char PNG_SUB = 1;
constexpr unsigned char PNG_UP = 2;
constexpr unsigned char PNG_AVERAGE = 3;
constexpr unsigned char PNG_PAETH = 4;
constexpr std::uint64_t BYTE_MASK = 0xFFU;
/// A name escape: `#` and two hexadecimal digits.
constexpr qsizetype NAME_ESCAPE_LENGTH = 3;
constexpr int BASE85 = 85;
constexpr int BASE85_GROUP = 5;
constexpr int BASE85_BYTES = 4;
constexpr char BASE85_FIRST = '!';
constexpr char BASE85_LAST = 'u';
constexpr char BASE85_ZERO = 'z';
constexpr int RUN_LENGTH_END = 128;
constexpr int RUN_LENGTH_COPY_LIMIT = 128;
constexpr int RUN_LENGTH_REPEAT_BASE = 257;

/// The null every missing value resolves to.
const Object& null_object() {
    static const Object nothing{};
    return nothing;
}

bool is_blank(char letter) {
    return letter == '\0' || letter == '\t' || letter == '\n' || letter == '\f' || letter == '\r' ||
           letter == ' ';
}

bool is_delimiter(char letter) {
    switch (letter) {
    case '(':
    case ')':
    case '<':
    case '>':
    case '[':
    case ']':
    case '{':
    case '}':
    case '/':
    case '%':
        return true;
    default:
        return false;
    }
}

bool is_regular(char letter) {
    return !is_blank(letter) && !is_delimiter(letter);
}

bool is_digit(char letter) {
    return letter >= '0' && letter <= '9';
}

int hex_value(char letter) {
    if (letter >= '0' && letter <= '9') {
        return letter - '0';
    }
    constexpr int TEN = 10;
    if (letter >= 'a' && letter <= 'f') {
        return letter - 'a' + TEN;
    }
    if (letter >= 'A' && letter <= 'F') {
        return letter - 'A' + TEN;
    }
    return -1;
}

std::optional<int> whole(const Object& object) {
    const auto value = object.number();
    if (!value || *value < 0.0 || *value > std::numeric_limits<int>::max()) {
        return std::nullopt;
    }
    return static_cast<int>(*value);
}

/// The PNG "Paeth" guess: whichever neighbour is closest to left + up − corner.
int paeth(int left, int up, int corner) {
    const int estimate = left + up - corner;
    const int to_left = std::abs(estimate - left);
    const int to_up = std::abs(estimate - up);
    const int to_corner = std::abs(estimate - corner);
    if (to_left <= to_up && to_left <= to_corner) {
        return left;
    }
    if (to_up <= to_corner) {
        return up;
    }
    return corner;
}

/// Bytes of an image row as PNG filters left them, undone in place.
QByteArray without_png_predictor(const QByteArray& data, int colours, int bits, int columns) {
    const qsizetype row =
        ((static_cast<qsizetype>(colours) * bits * columns) + BITS_PER_BYTE - 1) / BITS_PER_BYTE;
    const qsizetype pixel = std::max<qsizetype>(1, (colours * bits) / BITS_PER_BYTE);
    if (row <= 0) {
        return {};
    }
    QByteArray result;
    QByteArray previous(row, '\0');
    for (qsizetype start = 0; start + 1 + row <= data.size(); start += row + 1) {
        const auto filter = static_cast<unsigned char>(data.at(start));
        QByteArray current = data.mid(start + 1, row);
        for (qsizetype index = 0; index < row; ++index) {
            const int left =
                index >= pixel ? static_cast<unsigned char>(current.at(index - pixel)) : 0;
            const int up = static_cast<unsigned char>(previous.at(index));
            const int corner =
                index >= pixel ? static_cast<unsigned char>(previous.at(index - pixel)) : 0;
            int predicted = 0;
            switch (filter) {
            case PNG_SUB:
                predicted = left;
                break;
            case PNG_UP:
                predicted = up;
                break;
            case PNG_AVERAGE:
                predicted = (left + up) / 2;
                break;
            case PNG_PAETH:
                predicted = paeth(left, up, corner);
                break;
            default:
                break;
            }
            current[index] =
                static_cast<char>(static_cast<unsigned char>(current.at(index)) + predicted);
        }
        result.append(current);
        previous = current;
    }
    return result;
}

std::optional<QByteArray> inflated(const QByteArray& data) {
    // qUncompress wants a big-endian size hint first; zero lets it grow as it goes.
    QByteArray framed(static_cast<qsizetype>(sizeof(quint32)), '\0');
    framed.append(data);
    QByteArray result = qUncompress(framed);
    if (result.isEmpty() && !data.isEmpty()) {
        return std::nullopt;
    }
    return result;
}

QByteArray from_hex(const QByteArray& data) {
    QByteArray result;
    int pending = -1;
    for (const char letter : data) {
        if (letter == '>') {
            break;
        }
        const int value = hex_value(letter);
        if (value < 0) {
            continue;
        }
        if (pending < 0) {
            pending = value;
        } else {
            result.append(static_cast<char>((pending * HEX_BASE) + value));
            pending = -1;
        }
    }
    if (pending >= 0) {
        result.append(static_cast<char>(pending * HEX_BASE));
    }
    return result;
}

QByteArray from_base85(const QByteArray& data) {
    QByteArray result;
    std::array<std::uint32_t, BASE85_GROUP> group{};
    int filled = 0;
    const auto flush = [&](int count) {
        std::uint64_t value = 0;
        for (int index = 0; index < BASE85_GROUP; ++index) {
            value = (value * BASE85) +
                    (index < count ? group.at(static_cast<std::size_t>(index)) : BASE85 - 1);
        }
        for (int index = 0; index < count - 1; ++index) {
            const auto shift = static_cast<unsigned>(BITS_PER_BYTE * (BASE85_BYTES - 1 - index));
            result.append(static_cast<char>((value >> shift) & BYTE_MASK));
        }
    };
    for (const char letter : data) {
        if (letter == '~') {
            break;
        }
        if (letter == BASE85_ZERO && filled == 0) {
            result.append(QByteArray(BASE85_BYTES, '\0'));
            continue;
        }
        if (letter < BASE85_FIRST || letter > BASE85_LAST) {
            continue;
        }
        group.at(static_cast<std::size_t>(filled)) =
            static_cast<std::uint32_t>(letter - BASE85_FIRST);
        if (++filled == BASE85_GROUP) {
            flush(BASE85_GROUP);
            filled = 0;
        }
    }
    if (filled > 1) {
        flush(filled);
    }
    return result;
}

QByteArray from_run_length(const QByteArray& data) {
    QByteArray result;
    qsizetype index = 0;
    while (index < data.size()) {
        const int length = static_cast<unsigned char>(data.at(index++));
        if (length == RUN_LENGTH_END) {
            break;
        }
        if (length < RUN_LENGTH_COPY_LIMIT) {
            const qsizetype count = std::min<qsizetype>(length + 1, data.size() - index);
            result.append(data.mid(index, count));
            index += count;
        } else if (index < data.size()) {
            result.append(QByteArray(RUN_LENGTH_REPEAT_BASE - length, data.at(index++)));
        }
    }
    return result;
}

} // namespace

std::optional<double> Object::number() const {
    if (const auto* found = std::get_if<double>(&value)) {
        return *found;
    }
    return std::nullopt;
}

const QByteArray* Object::name() const {
    const auto* found = std::get_if<Name>(&value);
    return found != nullptr ? &found->text : nullptr;
}

const Array* Object::array() const {
    const auto* found = std::get_if<std::shared_ptr<const Array>>(&value);
    return found != nullptr ? found->get() : nullptr;
}

const Dictionary* Object::dictionary() const {
    if (const auto* found = std::get_if<std::shared_ptr<const Dictionary>>(&value)) {
        return found->get();
    }
    if (const auto* found = std::get_if<std::shared_ptr<const Stream>>(&value)) {
        return &(*found)->dictionary;
    }
    return nullptr;
}

const Stream* Object::stream() const {
    const auto* found = std::get_if<std::shared_ptr<const Stream>>(&value);
    return found != nullptr ? found->get() : nullptr;
}

const Keyword* Object::keyword() const {
    return std::get_if<Keyword>(&value);
}

std::optional<Reference> Object::reference() const {
    if (const auto* found = std::get_if<Reference>(&value)) {
        return *found;
    }
    return std::nullopt;
}

const Object& Dictionary::get(const QByteArray& key) const {
    const auto found = entries.find(key);
    return found != entries.end() ? found->second : null_object();
}

Lexer::Lexer(const QByteArray& bytes, qsizetype start)
    : bytes_(bytes)
    , position_(start) {}

char Lexer::at(qsizetype index) const {
    return index >= 0 && index < bytes_.size() ? bytes_.at(index) : '\0';
}

bool Lexer::at_end() const {
    return position_ >= bytes_.size();
}

void Lexer::skip_blank() {
    while (!at_end()) {
        const char letter = at(position_);
        if (letter == '%') {
            while (!at_end() && at(position_) != '\n' && at(position_) != '\r') {
                ++position_;
            }
        } else if (is_blank(letter)) {
            ++position_;
        } else {
            return;
        }
    }
}

std::optional<Object> Lexer::next() {
    skip_blank();
    if (at_end()) {
        return std::nullopt;
    }
    return read_value(0);
}

std::optional<Object> Lexer::read_value(int depth) {
    if (depth > MAX_DEPTH) {
        return std::nullopt;
    }
    skip_blank();
    if (at_end()) {
        return std::nullopt;
    }
    const char letter = at(position_);
    if (letter == '/') {
        return read_name();
    }
    if (letter == '(') {
        return read_literal_string();
    }
    if (letter == '<' && at(position_ + 1) == '<') {
        position_ += 2;
        auto dictionary = std::make_shared<Dictionary>();
        while (true) {
            skip_blank();
            if (at_end()) {
                break;
            }
            if (at(position_) == '>' && at(position_ + 1) == '>') {
                position_ += 2;
                break;
            }
            const auto key = read_value(depth + 1);
            if (!key) {
                break;
            }
            const QByteArray* name = key->name();
            if (name == nullptr) {
                continue; // Garbage where a key should be: skip it.
            }
            auto value = read_value(depth + 1);
            if (!value) {
                break;
            }
            dictionary->entries[*name] = std::move(*value);
        }
        return Object{std::shared_ptr<const Dictionary>{std::move(dictionary)}};
    }
    if (letter == '<') {
        return read_hex_string();
    }
    if (letter == '[') {
        ++position_;
        auto array = std::make_shared<Array>();
        while (true) {
            skip_blank();
            if (at_end()) {
                break;
            }
            if (at(position_) == ']') {
                ++position_;
                break;
            }
            auto value = read_value(depth + 1);
            if (!value) {
                break;
            }
            array->push_back(std::move(*value));
        }
        return Object{std::shared_ptr<const Array>{std::move(array)}};
    }
    if (is_digit(letter) || letter == '+' || letter == '-' || letter == '.') {
        Object number = read_number();
        // `n g R` is a reference.
        const auto first = whole(number);
        const qsizetype after = position_;
        if (first) {
            skip_blank();
            if (is_digit(at(position_))) {
                const Object generation = read_number();
                skip_blank();
                if (generation.number() && at(position_) == 'R' && !is_regular(at(position_ + 1))) {
                    ++position_;
                    return Object{Reference{*first}};
                }
            }
        }
        position_ = after;
        return number;
    }
    if (!is_regular(letter)) {
        ++position_; // A stray delimiter: hand it back as a keyword the caller ignores.
        return Object{Keyword{QByteArray(1, letter)}};
    }
    return read_keyword();
}

Object Lexer::read_number() {
    const qsizetype start = position_;
    while (!at_end() && (is_digit(at(position_)) || at(position_) == '+' || at(position_) == '-' ||
                         at(position_) == '.')) {
        ++position_;
    }
    bool parsed = false;
    const double value = bytes_.mid(start, position_ - start).toDouble(&parsed);
    return Object{parsed ? value : 0.0};
}

Object Lexer::read_name() {
    ++position_;
    QByteArray text;
    while (!at_end() && is_regular(at(position_))) {
        const char letter = at(position_);
        if (letter == '#' && hex_value(at(position_ + 1)) >= 0 &&
            hex_value(at(position_ + 2)) >= 0) {
            text.append(
                static_cast<char>(
                    (hex_value(at(position_ + 1)) * HEX_BASE) + hex_value(at(position_ + 2))));
            position_ += NAME_ESCAPE_LENGTH;
        } else {
            text.append(letter);
            ++position_;
        }
    }
    return Object{Name{text}};
}

Object Lexer::read_literal_string() {
    ++position_;
    QByteArray text;
    int nesting = 1;
    while (!at_end()) {
        const char letter = at(position_++);
        if (letter == '(') {
            ++nesting;
        } else if (letter == ')') {
            if (--nesting == 0) {
                break;
            }
        } else if (letter == '\\') {
            const char escaped = at(position_++);
            switch (escaped) {
            case 'n':
                text.append('\n');
                continue;
            case 'r':
                text.append('\r');
                continue;
            case 't':
                text.append('\t');
                continue;
            case 'b':
                text.append('\b');
                continue;
            case 'f':
                text.append('\f');
                continue;
            case '\r':
                if (at(position_) == '\n') {
                    ++position_;
                }
                continue;
            case '\n':
                continue;
            default:
                break;
            }
            if (escaped >= '0' && escaped <= '7') {
                int value = escaped - '0';
                for (int digit = 1;
                     digit < MAX_OCTAL_DIGITS && at(position_) >= '0' && at(position_) <= '7';
                     ++digit) {
                    value = (value * OCTAL_BASE) + (at(position_++) - '0');
                }
                text.append(static_cast<char>(value));
                continue;
            }
            text.append(escaped);
            continue;
        }
        text.append(letter);
    }
    return Object{Text{text}};
}

Object Lexer::read_hex_string() {
    ++position_;
    const qsizetype start = position_;
    while (!at_end() && at(position_) != '>') {
        ++position_;
    }
    const QByteArray digits = bytes_.mid(start, position_ - start);
    if (!at_end()) {
        ++position_;
    }
    return Object{Text{from_hex(digits)}};
}

Object Lexer::read_keyword() {
    const qsizetype start = position_;
    while (!at_end() && is_regular(at(position_))) {
        ++position_;
    }
    const QByteArray word = bytes_.mid(start, position_ - start);
    if (word == "true") {
        return Object{true};
    }
    if (word == "false") {
        return Object{false};
    }
    if (word == "null") {
        return Object{};
    }
    return Object{Keyword{word}};
}

ObjectTable::ObjectTable(const QByteArray& bytes) {
    scan(bytes);
    unpack_object_streams();
    note_trailers(bytes);
}

void ObjectTable::scan(const QByteArray& bytes) {
    qsizetype from = 0;
    while (true) {
        const qsizetype found = bytes.indexOf(OBJ, from);
        if (found < 0) {
            return;
        }
        from = found + OBJ.size();
        const char after = found + OBJ.size() < bytes.size() ? bytes.at(found + OBJ.size()) : ' ';
        if (is_regular(after) ||
            (found >= END.size() && bytes.mid(found - END.size(), END.size()) == END)) {
            continue;
        }
        // Walk back over "number blank generation blank".
        qsizetype cursor = found - 1;
        const auto skip_back = [&](auto predicate) {
            const qsizetype start = cursor;
            while (cursor >= 0 && predicate(bytes.at(cursor))) {
                --cursor;
            }
            return start - cursor;
        };
        if (skip_back(is_blank) == 0 || skip_back(is_digit) == 0 || skip_back(is_blank) == 0) {
            continue;
        }
        const qsizetype number_end = cursor + 1;
        if (skip_back(is_digit) == 0 || (cursor >= 0 && is_regular(bytes.at(cursor)))) {
            continue;
        }
        bool parsed = false;
        const int number = bytes.mid(cursor + 1, number_end - cursor - 1).toInt(&parsed);
        if (!parsed) {
            continue;
        }
        Lexer lexer{bytes, from};
        auto value = lexer.next();
        if (!value) {
            continue;
        }
        lexer.skip_blank();
        const qsizetype keyword = lexer.position();
        const Dictionary* dictionary = value->dictionary();
        if (dictionary != nullptr && bytes.mid(keyword, STREAM.size()) == STREAM) {
            qsizetype start = keyword + STREAM.size();
            if (start < bytes.size() && bytes.at(start) == '\r') {
                ++start;
            }
            if (start < bytes.size() && bytes.at(start) == '\n') {
                ++start;
            }
            const auto length = whole(dictionary->get("Length"));
            qsizetype end = -1;
            if (length && start + *length <= bytes.size()) {
                Lexer check{bytes, start + *length};
                check.skip_blank();
                if (bytes.mid(check.position(), END_STREAM.size()) == END_STREAM) {
                    end = start + *length;
                }
            }
            if (end < 0) {
                end = bytes.indexOf(END_STREAM, start);
                if (end < 0) {
                    end = bytes.size();
                }
                while (end > start && (bytes.at(end - 1) == '\n' || bytes.at(end - 1) == '\r')) {
                    --end;
                }
            }
            auto stream =
                std::make_shared<Stream>(Stream{*dictionary, bytes.mid(start, end - start)});
            value = Object{std::shared_ptr<const Stream>{std::move(stream)}};
            from = end;
        } else {
            from = std::max(from, lexer.position());
        }
        objects_[number] = std::move(*value);
    }
}

void ObjectTable::unpack_object_streams() {
    std::vector<std::shared_ptr<const Stream>> packs;
    for (const auto& [number, object] : objects_) {
        const auto* stream = std::get_if<std::shared_ptr<const Stream>>(&object.value);
        if (stream != nullptr) {
            const QByteArray* type = (*stream)->dictionary.get("Type").name();
            if (type != nullptr && *type == "ObjStm") {
                packs.push_back(*stream);
            }
        }
    }
    for (const auto& pack : packs) {
        const auto data = decoded(*pack, *this);
        const auto count = whole(resolve(pack->dictionary.get("N")));
        const auto first = whole(resolve(pack->dictionary.get("First")));
        if (!data || !count || !first) {
            continue;
        }
        Lexer header{*data, 0};
        std::vector<std::pair<int, int>> entries;
        for (int index = 0; index < *count; ++index) {
            const auto number = header.next();
            const auto offset = header.next();
            if (!number || !offset || !whole(*number) || !whole(*offset)) {
                break;
            }
            entries.emplace_back(*whole(*number), *whole(*offset));
        }
        for (const auto& [number, offset] : entries) {
            if (objects_.contains(number)) {
                continue;
            }
            Lexer body{*data, static_cast<qsizetype>(*first) + offset};
            if (auto value = body.next()) {
                objects_[number] = std::move(*value);
            }
        }
    }
}

void ObjectTable::note_trailers(const QByteArray& bytes) {
    const auto note = [this](const Dictionary& dictionary) {
        if (!std::holds_alternative<std::monostate>(dictionary.get("Encrypt").value)) {
            encrypted_ = true;
        }
        if (const auto root = dictionary.get("Root").reference()) {
            root_ = root;
        }
    };
    for (qsizetype from = bytes.indexOf(TRAILER); from >= 0;
         from = bytes.indexOf(TRAILER, from + TRAILER.size())) {
        Lexer lexer{bytes, from + TRAILER.size()};
        if (const auto value = lexer.next(); value && value->dictionary() != nullptr) {
            note(*value->dictionary());
        }
    }
    for (const auto& [number, object] : objects_) {
        const Stream* stream = object.stream();
        const QByteArray* type =
            stream != nullptr ? stream->dictionary.get("Type").name() : nullptr;
        if (type != nullptr && *type == "XRef") {
            note(stream->dictionary);
        }
    }
}

const Object& ObjectTable::resolve(const Object& object) const {
    const Object* current = &object;
    for (int hop = 0; hop < MAX_HOPS; ++hop) {
        const auto reference = current->reference();
        if (!reference) {
            return *current;
        }
        const auto found = objects_.find(reference->number);
        if (found == objects_.end()) {
            return null_object();
        }
        current = &found->second;
    }
    return null_object();
}

const Dictionary* ObjectTable::catalog() const {
    if (root_) {
        if (const Dictionary* root = resolve(Object{*root_}).dictionary()) {
            return root;
        }
    }
    const Dictionary* found = nullptr;
    for (const auto& [number, object] : objects_) {
        const Dictionary* dictionary = object.dictionary();
        const QByteArray* type = dictionary != nullptr ? dictionary->get("Type").name() : nullptr;
        if (type != nullptr && *type == "Catalog") {
            found = dictionary;
        }
    }
    return found;
}

std::vector<QByteArray> filters_of(const Stream& stream, const ObjectTable& table) {
    const Object& filter = table.resolve(stream.dictionary.get("Filter"));
    std::vector<QByteArray> names;
    if (const QByteArray* name = filter.name()) {
        names.push_back(*name);
    } else if (const Array* array = filter.array()) {
        for (const Object& entry : *array) {
            if (const QByteArray* entry_name = table.resolve(entry).name()) {
                names.push_back(*entry_name);
            }
        }
    }
    return names;
}

std::optional<QByteArray> decoded(const Stream& stream, const ObjectTable& table) {
    const std::vector<QByteArray> filters = filters_of(stream, table);
    const Object& parameters = table.resolve(stream.dictionary.get("DecodeParms"));
    QByteArray data = stream.raw;
    for (std::size_t index = 0; index < filters.size(); ++index) {
        const QByteArray& filter = filters[index];
        const Dictionary* options = parameters.dictionary();
        if (const Array* list = parameters.array(); list != nullptr && index < list->size()) {
            options = table.resolve((*list)[index]).dictionary();
        }
        if (filter == "FlateDecode" || filter == "Fl") {
            auto inflated_data = inflated(data);
            if (!inflated_data) {
                return std::nullopt;
            }
            data = std::move(*inflated_data);
            const auto predictor =
                options != nullptr ? whole(table.resolve(options->get("Predictor"))) : std::nullopt;
            if (predictor && *predictor >= PNG_PREDICTORS) {
                const auto read = [&](const char* key, int fallback) {
                    return whole(table.resolve(options->get(key))).value_or(fallback);
                };
                data = without_png_predictor(
                    data,
                    read("Colors", 1),
                    read("BitsPerComponent", BITS_PER_BYTE),
                    read("Columns", 1));
            } else if (predictor && *predictor > 1) {
                return std::nullopt; // TIFF predictor: not met in drawings.
            }
        } else if (filter == "ASCIIHexDecode" || filter == "AHx") {
            data = from_hex(data);
        } else if (filter == "ASCII85Decode" || filter == "A85") {
            data = from_base85(data.startsWith("<~") ? data.mid(2) : data);
        } else if (filter == "RunLengthDecode" || filter == "RL") {
            data = from_run_length(data);
        } else if (
            (filter == "DCTDecode" || filter == "DCT" || filter == "JPXDecode") &&
            index + 1 == filters.size()) {
            return data; // Picture codecs: the bytes are the picture file itself.
        } else {
            return std::nullopt;
        }
    }
    return data;
}

} // namespace borba::draw::infra::pdf
