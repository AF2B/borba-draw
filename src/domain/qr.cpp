#include "borba/draw/domain/qr.hpp"

#include <algorithm>
#include <array>
#include <cstdlib>
#include <limits>
#include <stop_token>

#include "pixel_loops.hpp"

namespace borba::draw::domain {

namespace {

constexpr int MIN_VERSION = 1;
constexpr int MAX_VERSION = 40;
constexpr int VERSIONS = MAX_VERSION + 1;
constexpr int BITS_PER_BYTE = 8;
constexpr std::size_t BYTE_BITS = 8;
constexpr int SIZE_BASE = 17;
constexpr int SIZE_PER_VERSION = 4;
constexpr std::size_t MASKS = 8;
/// Every third row or column, in the mask rules.
constexpr int THIRD = 3;
/// Fewest corners of an outline.
constexpr std::size_t MIN_CORNERS = 3;

// Tables of ISO/IEC 18004, indexed by correction level then version (index 0 unused).
constexpr std::array<std::array<int, VERSIONS>, 4> ECC_PER_BLOCK{{
    {0,  7,  10, 15, 20, 26, 18, 20, 24, 30, 18, 20, 24, 26, 30, 22, 24, 28, 30, 28, 28,
     28, 28, 30, 30, 26, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
    {0,  10, 16, 26, 18, 24, 16, 18, 22, 22, 26, 30, 22, 22, 24, 24, 28, 28, 26, 26, 26,
     26, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28, 28},
    {0,  13, 22, 18, 26, 18, 24, 18, 22, 20, 24, 28, 26, 24, 20, 30, 24, 28, 28, 26, 30,
     28, 30, 30, 30, 30, 28, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
    {0,  17, 28, 22, 16, 22, 28, 26, 26, 24, 28, 24, 28, 22, 24, 24, 30, 28, 28, 26, 28,
     30, 24, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30, 30},
}};
constexpr std::array<std::array<int, VERSIONS>, 4> BLOCKS{{
    {0, 1, 1, 1,  1,  1,  2,  2,  2,  2,  4,  4,  4,  4,  4,  6,  6,  6,  6,  7, 8,
     8, 9, 9, 10, 12, 12, 12, 13, 14, 15, 16, 17, 18, 19, 19, 20, 21, 22, 24, 25},
    {0,  1,  1,  1,  2,  2,  4,  4,  4,  5,  5,  5,  8,  9,  9,  10, 10, 11, 13, 14, 16,
     17, 17, 18, 20, 21, 23, 25, 26, 28, 29, 31, 33, 35, 37, 38, 40, 43, 45, 47, 49},
    {0,  1,  1,  2,  2,  4,  4,  6,  6,  8,  8,  8,  10, 12, 16, 12, 17, 16, 18, 21, 20,
     23, 23, 25, 27, 29, 34, 34, 35, 38, 40, 43, 45, 48, 51, 53, 56, 59, 62, 65, 68},
    {0,  1,  1,  2,  4,  4,  4,  5,  6,  8,  8,  11, 11, 16, 16, 18, 16, 19, 21, 25, 25,
     25, 34, 30, 32, 35, 37, 40, 42, 45, 48, 51, 54, 57, 60, 63, 66, 70, 74, 77, 81},
}};

constexpr unsigned BYTE_MODE = 0b0100;
constexpr int MODE_BITS = 4;
constexpr int SHORT_COUNT_BITS = 8;
constexpr int LONG_COUNT_BITS = 16;
constexpr int LAST_SHORT_COUNT_VERSION = 9;
constexpr int MAX_TERMINATOR_BITS = 4;
constexpr std::array<std::uint8_t, 2> PAD_BYTES{0xEC, 0x11};
constexpr unsigned GF_REDUCER = 0x11D;
constexpr unsigned HIGH_BIT = 7U;
constexpr unsigned FORMAT_GENERATOR = 0x537;
constexpr unsigned FORMAT_MASK = 0x5412;
constexpr unsigned FORMAT_ECC_BITS = 10U;
constexpr unsigned VERSION_GENERATOR = 0x1F25;
constexpr unsigned VERSION_ECC_BITS = 12U;
constexpr int VERSION_BITS = 18;
constexpr int FIRST_VERSION_WITH_INFO = 7;
constexpr int TIMING = 6;
constexpr int FINDER_REACH = 4;
constexpr int ALIGNMENT_REACH = 2;
constexpr int PENALTY_RUN = 3;
constexpr int PENALTY_BLOCK = 3;
constexpr int PENALTY_FINDER = 40;
constexpr int PENALTY_BALANCE = 10;
constexpr int MIN_PENALISED_RUN = 5;
constexpr std::array<std::uint8_t, 11> FINDER_THEN_LIGHT{1, 0, 1, 1, 1, 0, 1, 0, 0, 0, 0};
constexpr std::array<std::uint8_t, 11> LIGHT_THEN_FINDER{0, 0, 0, 0, 1, 0, 1, 1, 1, 0, 1};

std::size_t level(QrCorrection correction) {
    return static_cast<std::size_t>(correction);
}

/// The two format bits of a correction level, as the standard numbers them.
unsigned format_level(QrCorrection correction) {
    // Low, Medium, Quartile, High: the standard numbers them 1, 0, 3, 2.
    constexpr std::array<unsigned, 4> FORMAT_LEVELS{1U, 0U, 3U, 2U};
    return FORMAT_LEVELS.at(level(correction));
}

int side(int version) {
    return SIZE_BASE + (SIZE_PER_VERSION * version);
}

/// Modules left for data and correction once the fixed patterns are drawn.
int raw_modules(int version) {
    constexpr int GROWTH = 16;
    constexpr int BASE = 128;
    constexpr int OFFSET = 64;
    int result = (((GROWTH * version) + BASE) * version) + OFFSET;
    if (version >= 2) {
        constexpr int ALIGNMENT_SPAN = 7;
        constexpr int PER_PATTERN = 25;
        constexpr int SHARED_TIMING = 10;
        constexpr int OVERLAP = 55;
        const int alignments = (version / ALIGNMENT_SPAN) + 2;
        result -= (((PER_PATTERN * alignments) - SHARED_TIMING) * alignments) - OVERLAP;
        if (version >= FIRST_VERSION_WITH_INFO) {
            constexpr int VERSION_INFO_MODULES = 36;
            result -= VERSION_INFO_MODULES;
        }
    }
    return result;
}

int data_codewords(int version, QrCorrection correction) {
    const auto at = static_cast<std::size_t>(version);
    return (raw_modules(version) / BITS_PER_BYTE) -
           (ECC_PER_BLOCK.at(level(correction)).at(at) * BLOCKS.at(level(correction)).at(at));
}

int count_bits(int version) {
    return version <= LAST_SHORT_COUNT_VERSION ? SHORT_COUNT_BITS : LONG_COUNT_BITS;
}

std::vector<int> alignment_positions(int version) {
    if (version == 1) {
        return {};
    }
    constexpr int ALIGNMENT_SPAN = 7;
    constexpr int STEP_GROWTH = 8;
    constexpr int STEP_PER_PATTERN = 3;
    constexpr int STEP_OFFSET = 5;
    constexpr int STEP_DIVISOR = 4;
    constexpr int EDGE = 7;
    const int count = (version / ALIGNMENT_SPAN) + 2;
    const int step = ((version * STEP_GROWTH) + (count * STEP_PER_PATTERN) + STEP_OFFSET) /
                     ((count * STEP_DIVISOR) - STEP_DIVISOR) * 2;
    std::vector<int> positions(static_cast<std::size_t>(count));
    positions.front() = TIMING;
    int position = side(version) - EDGE;
    for (std::size_t index = positions.size() - 1; index >= 1; --index) {
        positions[index] = position;
        position -= step;
    }
    return positions;
}

std::uint8_t gf_multiply(std::uint8_t left, std::uint8_t right) {
    unsigned product = 0;
    for (int bit = BITS_PER_BYTE - 1; bit >= 0; --bit) {
        product = (product << 1U) ^ ((product >> HIGH_BIT) * GF_REDUCER);
        product ^= ((static_cast<unsigned>(right) >> static_cast<unsigned>(bit)) & 1U) * left;
    }
    return static_cast<std::uint8_t>(product);
}

std::vector<std::uint8_t> rs_divisor(int degree) {
    std::vector<std::uint8_t> result(static_cast<std::size_t>(degree));
    result.back() = 1;
    std::uint8_t root = 1;
    constexpr std::uint8_t GENERATOR = 0x02;
    for (int round = 0; round < degree; ++round) {
        for (std::size_t index = 0; index < result.size(); ++index) {
            result[index] = gf_multiply(result[index], root);
            if (index + 1 < result.size()) {
                result[index] ^= result[index + 1];
            }
        }
        root = gf_multiply(root, GENERATOR);
    }
    return result;
}

std::vector<std::uint8_t>
rs_remainder(std::span<const std::uint8_t> data, std::span<const std::uint8_t> divisor) {
    std::vector<std::uint8_t> result(divisor.size());
    for (const std::uint8_t byte : data) {
        const auto factor = static_cast<std::uint8_t>(byte ^ result.front());
        std::ranges::rotate(result, result.begin() + 1);
        result.back() = 0;
        for (std::size_t index = 0; index < result.size(); ++index) {
            result[index] ^= gf_multiply(divisor[index], factor);
        }
    }
    return result;
}

/// Bits written most significant first.
class BitWriter {
public:
    void put(unsigned value, int count) {
        for (int bit = count - 1; bit >= 0; --bit) {
            bits_.push_back(static_cast<std::uint8_t>((value >> static_cast<unsigned>(bit)) & 1U));
        }
    }

    [[nodiscard]] std::size_t size() const {
        return bits_.size();
    }

    [[nodiscard]] std::vector<std::uint8_t> bytes() const {
        std::vector<std::uint8_t> result(bits_.size() / BITS_PER_BYTE);
        for (std::size_t index = 0; index < bits_.size(); ++index) {
            const auto shift = static_cast<unsigned>(BYTE_BITS - 1 - (index % BYTE_BITS));
            result[index / BYTE_BITS] |= static_cast<std::uint8_t>(bits_[index] << shift);
        }
        return result;
    }

private:
    std::vector<std::uint8_t> bits_;
};

/// The data codewords: mode, length, bytes, terminator and padding.
std::vector<std::uint8_t> data_stream(std::string_view text, int version, QrCorrection correction) {
    const auto capacity = static_cast<std::size_t>(data_codewords(version, correction)) *
                          static_cast<std::size_t>(BITS_PER_BYTE);
    BitWriter writer;
    writer.put(BYTE_MODE, MODE_BITS);
    writer.put(static_cast<unsigned>(text.size()), count_bits(version));
    for (const char letter : text) {
        writer.put(static_cast<unsigned char>(letter), BITS_PER_BYTE);
    }
    writer.put(
        0, static_cast<int>(std::min<std::size_t>(MAX_TERMINATOR_BITS, capacity - writer.size())));
    writer.put(
        0, static_cast<int>((BITS_PER_BYTE - (writer.size() % BITS_PER_BYTE)) % BITS_PER_BYTE));
    for (std::size_t pad = 0; writer.size() < capacity; ++pad) {
        writer.put(PAD_BYTES.at(pad % PAD_BYTES.size()), BITS_PER_BYTE);
    }
    return writer.bytes();
}

/// Data split into blocks, each followed by its correction codewords, then interleaved.
std::vector<std::uint8_t>
with_correction(std::span<const std::uint8_t> data, int version, QrCorrection correction) {
    const auto at = static_cast<std::size_t>(version);
    const auto blocks = static_cast<std::size_t>(BLOCKS.at(level(correction)).at(at));
    const auto ecc = static_cast<std::size_t>(ECC_PER_BLOCK.at(level(correction)).at(at));
    const auto raw = static_cast<std::size_t>(raw_modules(version) / BITS_PER_BYTE);
    const std::size_t short_blocks = blocks - (raw % blocks);
    const std::size_t short_length = raw / blocks;
    const std::vector<std::uint8_t> divisor = rs_divisor(static_cast<int>(ecc));

    std::vector<std::vector<std::uint8_t>> parts;
    std::size_t taken = 0;
    for (std::size_t block = 0; block < blocks; ++block) {
        const std::size_t length = short_length - ecc + (block < short_blocks ? 0 : 1);
        std::vector<std::uint8_t> part{
            data.begin() + static_cast<std::ptrdiff_t>(taken),
            data.begin() + static_cast<std::ptrdiff_t>(taken + length)};
        taken += length;
        const std::vector<std::uint8_t> remainder = rs_remainder(part, divisor);
        if (block < short_blocks) {
            part.push_back(0); // Stands in for the byte short blocks lack; skipped below.
        }
        part.insert(part.end(), remainder.begin(), remainder.end());
        parts.push_back(std::move(part));
    }

    std::vector<std::uint8_t> result;
    result.reserve(raw);
    for (std::size_t index = 0; index <= short_length; ++index) {
        for (std::size_t block = 0; block < parts.size(); ++block) {
            if (index == short_length - ecc && block < short_blocks) {
                continue;
            }
            result.push_back(parts[block][index]);
        }
    }
    return result;
}

/// The code being built: modules and which of them belong to fixed patterns.
struct Grid {
    int size = 0;
    std::vector<std::uint8_t> dark;
    std::vector<std::uint8_t> fixed;

    [[nodiscard]] std::size_t at(int x, int y) const {
        return (static_cast<std::size_t>(y) * static_cast<std::size_t>(size)) +
               static_cast<std::size_t>(x);
    }

    void set_fixed(int x, int y, bool is_dark) {
        if (x < 0 || y < 0 || x >= size || y >= size) {
            return;
        }
        dark[at(x, y)] = is_dark ? 1 : 0;
        fixed[at(x, y)] = 1;
    }
};

bool bit_of(unsigned value, int index) {
    return ((value >> static_cast<unsigned>(index)) & 1U) != 0;
}

void draw_format(Grid& grid, QrCorrection correction, int mask) {
    constexpr unsigned MASK_BITS = 3U;
    const unsigned data = (format_level(correction) << MASK_BITS) | static_cast<unsigned>(mask);
    unsigned remainder = data;
    for (unsigned round = 0; round < FORMAT_ECC_BITS; ++round) {
        remainder = (remainder << 1U) ^ ((remainder >> (FORMAT_ECC_BITS - 1U)) * FORMAT_GENERATOR);
    }
    const unsigned bits = ((data << FORMAT_ECC_BITS) | remainder) ^ FORMAT_MASK;
    const int size = grid.size;
    constexpr int BITS = 15;
    constexpr int NEAR_TIMING = 6;
    constexpr int FINDER_EDGE = 8;
    for (int index = 0; index < NEAR_TIMING; ++index) {
        grid.set_fixed(FINDER_EDGE, index, bit_of(bits, index));
    }
    grid.set_fixed(FINDER_EDGE, NEAR_TIMING + 1, bit_of(bits, NEAR_TIMING));
    grid.set_fixed(FINDER_EDGE, FINDER_EDGE, bit_of(bits, NEAR_TIMING + 1));
    grid.set_fixed(NEAR_TIMING + 1, FINDER_EDGE, bit_of(bits, FINDER_EDGE));
    for (int index = FINDER_EDGE + 1; index < BITS; ++index) {
        grid.set_fixed(BITS - 1 - index, FINDER_EDGE, bit_of(bits, index));
    }
    for (int index = 0; index < FINDER_EDGE; ++index) {
        grid.set_fixed(size - 1 - index, FINDER_EDGE, bit_of(bits, index));
    }
    for (int index = FINDER_EDGE; index < BITS; ++index) {
        grid.set_fixed(FINDER_EDGE, size - BITS + index, bit_of(bits, index));
    }
    grid.set_fixed(FINDER_EDGE, size - FINDER_EDGE, true);
}

void draw_version(Grid& grid, int version) {
    if (version < FIRST_VERSION_WITH_INFO) {
        return;
    }
    auto remainder = static_cast<unsigned>(version);
    for (unsigned round = 0; round < VERSION_ECC_BITS; ++round) {
        remainder =
            (remainder << 1U) ^ ((remainder >> (VERSION_ECC_BITS - 1U)) * VERSION_GENERATOR);
    }
    const unsigned bits = (static_cast<unsigned>(version) << VERSION_ECC_BITS) | remainder;
    constexpr int ROWS = 3;
    constexpr int FROM_EDGE = 11;
    for (int index = 0; index < VERSION_BITS; ++index) {
        const int across = grid.size - FROM_EDGE + (index % ROWS);
        const int along = index / ROWS;
        grid.set_fixed(across, along, bit_of(bits, index));
        grid.set_fixed(along, across, bit_of(bits, index));
    }
}

void draw_patterns(Grid& grid, int version, QrCorrection correction) {
    const int size = grid.size;
    for (int index = 0; index < size; ++index) {
        grid.set_fixed(TIMING, index, index % 2 == 0);
        grid.set_fixed(index, TIMING, index % 2 == 0);
    }
    constexpr int FINDER_CENTRE = 3;
    const std::array<std::pair<int, int>, 3> finders{
        {{FINDER_CENTRE, FINDER_CENTRE},
         {size - FINDER_CENTRE - 1, FINDER_CENTRE},
         {FINDER_CENTRE, size - FINDER_CENTRE - 1}}};
    for (const auto& [cx, cy] : finders) {
        for (int dy = -FINDER_REACH; dy <= FINDER_REACH; ++dy) {
            for (int dx = -FINDER_REACH; dx <= FINDER_REACH; ++dx) {
                const int distance = std::max(std::abs(dx), std::abs(dy));
                grid.set_fixed(cx + dx, cy + dy, distance != 2 && distance != FINDER_REACH);
            }
        }
    }
    const std::vector<int> positions = alignment_positions(version);
    const std::size_t last = positions.empty() ? 0 : positions.size() - 1;
    for (std::size_t row = 0; row < positions.size(); ++row) {
        for (std::size_t column = 0; column < positions.size(); ++column) {
            const bool corner = (row == 0 && column == 0) || (row == 0 && column == last) ||
                                (row == last && column == 0);
            if (corner) {
                continue;
            }
            for (int dy = -ALIGNMENT_REACH; dy <= ALIGNMENT_REACH; ++dy) {
                for (int dx = -ALIGNMENT_REACH; dx <= ALIGNMENT_REACH; ++dx) {
                    grid.set_fixed(
                        positions[column] + dx,
                        positions[row] + dy,
                        std::max(std::abs(dx), std::abs(dy)) != 1);
                }
            }
        }
    }
    draw_format(grid, correction, 0); // Reserves the format area; redrawn once masked.
    draw_version(grid, version);
}

void draw_codewords(Grid& grid, std::span<const std::uint8_t> codewords) {
    const int size = grid.size;
    const std::size_t total_bits = codewords.size() * BYTE_BITS;
    std::size_t bit = 0;
    for (int right = size - 1; right >= 1; right -= 2) {
        if (right == TIMING) {
            right = TIMING - 1;
        }
        const bool upward = ((static_cast<unsigned>(right) + 1U) & 2U) == 0;
        for (int step = 0; step < size; ++step) {
            const int y = upward ? size - 1 - step : step;
            for (int column = 0; column < 2; ++column) {
                const int x = right - column;
                if (grid.fixed[grid.at(x, y)] != 0 || bit >= total_bits) {
                    continue;
                }
                const auto shift = static_cast<unsigned>(BYTE_BITS - 1 - (bit % BYTE_BITS));
                grid.dark[grid.at(x, y)] = static_cast<std::uint8_t>(
                    (static_cast<unsigned>(codewords[bit / BYTE_BITS]) >> shift) & 1U);
                ++bit;
            }
        }
    }
}

using MaskRule = bool (*)(int, int);

/// The eight mask patterns of the standard, by number: a module flips where its rule holds.
constexpr std::array<MaskRule, MASKS> MASK_RULES{
    [](int x, int y) { return (x + y) % 2 == 0; },
    [](int /*x*/, int y) { return y % 2 == 0; },
    [](int x, int /*y*/) { return x % THIRD == 0; },
    [](int x, int y) { return (x + y) % THIRD == 0; },
    [](int x, int y) { return ((x / THIRD) + (y / 2)) % 2 == 0; },
    [](int x, int y) { return ((x * y) % 2) + ((x * y) % THIRD) == 0; },
    [](int x, int y) { return (((x * y) % 2) + ((x * y) % THIRD)) % 2 == 0; },
    [](int x, int y) { return (((x + y) % 2) + ((x * y) % THIRD)) % 2 == 0; },
};

bool masked(int mask, int x, int y) {
    return MASK_RULES.at(static_cast<std::size_t>(mask))(x, y);
}

void apply_mask(Grid& grid, int mask) {
    for (int y = 0; y < grid.size; ++y) {
        for (int x = 0; x < grid.size; ++x) {
            if (grid.fixed[grid.at(x, y)] == 0 && masked(mask, x, y)) {
                grid.dark[grid.at(x, y)] ^= 1U;
            }
        }
    }
}

/// Penalty of one row or column, read through `module`.
template <class Module> int line_penalty(int size, const Module& module) {
    int penalty = 0;
    int run = 1;
    for (int index = 1; index <= size; ++index) {
        if (index < size && module(index) == module(index - 1)) {
            ++run;
            continue;
        }
        if (run >= MIN_PENALISED_RUN) {
            penalty += PENALTY_RUN + (run - MIN_PENALISED_RUN);
        }
        run = 1;
    }
    const auto pattern_size = static_cast<int>(FINDER_THEN_LIGHT.size());
    for (int start = 0; start + pattern_size <= size; ++start) {
        bool first = true;
        bool second = true;
        for (int offset = 0; offset < pattern_size; ++offset) {
            const auto value = static_cast<std::uint8_t>(module(start + offset));
            const auto at = static_cast<std::size_t>(offset);
            first = first && value == FINDER_THEN_LIGHT.at(at);
            second = second && value == LIGHT_THEN_FINDER.at(at);
        }
        penalty += (first ? PENALTY_FINDER : 0) + (second ? PENALTY_FINDER : 0);
    }
    return penalty;
}

int penalty(const Grid& grid) {
    const int size = grid.size;
    int total = 0;
    for (int line = 0; line < size; ++line) {
        total += line_penalty(size, [&](int index) { return grid.dark[grid.at(index, line)]; });
        total += line_penalty(size, [&](int index) { return grid.dark[grid.at(line, index)]; });
    }
    for (int y = 0; y + 1 < size; ++y) {
        for (int x = 0; x + 1 < size; ++x) {
            const std::uint8_t colour = grid.dark[grid.at(x, y)];
            if (grid.dark[grid.at(x + 1, y)] == colour && grid.dark[grid.at(x, y + 1)] == colour &&
                grid.dark[grid.at(x + 1, y + 1)] == colour) {
                total += PENALTY_BLOCK;
            }
        }
    }
    const auto dark = static_cast<int>(std::ranges::count(grid.dark, std::uint8_t{1}));
    const int modules = size * size;
    constexpr int TWENTY = 20;
    constexpr int HALF_OF_TWENTY = 10;
    const int steps =
        ((std::abs((dark * TWENTY) - (modules * HALF_OF_TWENTY)) + modules - 1) / modules) - 1;
    total += std::max(steps, 0) * PENALTY_BALANCE;
    return total;
}

/// Drops corners that lie on the straight line between their neighbours.
std::vector<Point> without_collinear(const std::vector<Point>& loop) {
    std::vector<Point> kept;
    const std::size_t count = loop.size();
    for (std::size_t index = 0; index < count; ++index) {
        const Point before = loop[(index + count - 1) % count];
        const Point here = loop[index];
        const Point after = loop[(index + 1) % count];
        const Vector in = here - before;
        const Vector out = after - here;
        if (std::abs((in.dx * out.dy) - (in.dy * out.dx)) > LENGTH_EPSILON) {
            kept.push_back(here);
        }
    }
    return kept;
}

} // namespace

bool QrCode::is_dark(int x, int y) const {
    if (x < 0 || y < 0 || x >= size || y >= size) {
        return false;
    }
    return dark
               [(static_cast<std::size_t>(y) * static_cast<std::size_t>(size)) +
                static_cast<std::size_t>(x)] != 0;
}

std::expected<QrCode, QrError> qr_encode(std::string_view text, QrCorrection correction) {
    int version = MIN_VERSION;
    for (; version <= MAX_VERSION; ++version) {
        const auto needed = static_cast<std::size_t>(MODE_BITS + count_bits(version)) +
                            (text.size() * BITS_PER_BYTE);
        const auto capacity = static_cast<std::size_t>(data_codewords(version, correction)) *
                              static_cast<std::size_t>(BITS_PER_BYTE);
        if (needed <= capacity) {
            break;
        }
    }
    if (version > MAX_VERSION) {
        return std::unexpected{QrError::TooLong};
    }
    const std::vector<std::uint8_t> codewords =
        with_correction(data_stream(text, version, correction), version, correction);

    Grid grid;
    grid.size = side(version);
    const auto modules = static_cast<std::size_t>(grid.size) * static_cast<std::size_t>(grid.size);
    grid.dark.assign(modules, 0);
    grid.fixed.assign(modules, 0);
    draw_patterns(grid, version, correction);
    draw_codewords(grid, codewords);

    Grid best;
    int best_penalty = std::numeric_limits<int>::max();
    for (std::size_t number = 0; number < MASKS; ++number) {
        const auto mask = static_cast<int>(number);
        Grid candidate = grid;
        apply_mask(candidate, mask);
        draw_format(candidate, correction, mask);
        const int score = penalty(candidate);
        if (score < best_penalty) {
            best_penalty = score;
            best = std::move(candidate);
        }
    }
    return QrCode{version, best.size, std::move(best.dark)};
}

Path qr_outline(const QrCode& code, double module, Point origin) {
    Bitmap bitmap = Bitmap::blank(code.size, code.size);
    for (int y = 0; y < code.size; ++y) {
        for (int x = 0; x < code.size; ++x) {
            bitmap.set(x, y, code.is_dark(x, y));
        }
    }
    Path path;
    for (const std::vector<Point>& loop :
         pixel_loops(bitmap, {}).value_or(std::vector<std::vector<Point>>{})) {
        const std::vector<Point> corners = without_collinear(loop);
        if (corners.size() < MIN_CORNERS) {
            continue;
        }
        const auto place = [&](Point corner) {
            return Point{origin.x + (corner.x * module), origin.y + (corner.y * module)};
        };
        SubPath subpath{place(corners.front()), {}, Closure::Closed};
        for (std::size_t index = 1; index < corners.size(); ++index) {
            subpath.segments.emplace_back(LineSegment{place(corners[index])});
        }
        path.subpaths.push_back(std::move(subpath));
    }
    return path;
}

} // namespace borba::draw::domain
