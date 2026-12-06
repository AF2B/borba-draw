#include <string>

#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "borba/draw/domain/qr.hpp"

using namespace borba::draw::domain;
using Catch::Matchers::WithinAbs;

namespace {

constexpr double TOLERANCE = 1e-9;
/// Most bytes a version 40 code holds at the low correction level.
constexpr std::size_t VERSION_40_LOW_CAPACITY = 2953;

} // namespace

TEST_CASE("a short text fits the smallest code, finder patterns in the corners", "[qr]") {
    const auto code = qr_encode("HELLO", QrCorrection::Medium);
    REQUIRE(code);
    REQUIRE(code->version == 1);
    REQUIRE(code->size == 21);
    REQUIRE(code->dark.size() == 21U * 21U);
    // Each finder: dark ring, light ring, dark 3 × 3 core.
    for (const auto& [x, y] : {std::pair{0, 0}, std::pair{14, 0}, std::pair{0, 14}}) {
        REQUIRE(code->is_dark(x, y));
        REQUIRE_FALSE(code->is_dark(x + 1, y + 1));
        REQUIRE(code->is_dark(x + 3, y + 3));
        REQUIRE_FALSE(code->is_dark(x + 7, y + 7));
    }
    // The dark module next to the lower-left finder is always there.
    REQUIRE(code->is_dark(8, 13));
    REQUIRE_FALSE(code->is_dark(-1, 0));
}

TEST_CASE("the code grows with the text and refuses what no version holds", "[qr]") {
    const std::string longest(VERSION_40_LOW_CAPACITY, 'a');
    const auto biggest = qr_encode(longest, QrCorrection::Low);
    REQUIRE(biggest);
    REQUIRE(biggest->version == 40);
    REQUIRE(biggest->size == 177);
    REQUIRE_FALSE(qr_encode(longest + 'a', QrCorrection::Low));
    const auto stronger = qr_encode("https://example.com/part/42", QrCorrection::High);
    const auto weaker = qr_encode("https://example.com/part/42", QrCorrection::Low);
    REQUIRE(stronger);
    REQUIRE(weaker);
    REQUIRE(stronger->version > weaker->version);
}

TEST_CASE("the outline of a code covers exactly its modules", "[qr]") {
    const auto code = qr_encode("BORBA", QrCorrection::Quartile);
    REQUIRE(code);
    const double module = 2.0;
    const Path outline = qr_outline(*code, module, {10, 20});
    const auto box = bounds(outline);
    REQUIRE(box);
    REQUIRE_THAT(box->min.x, WithinAbs(10, TOLERANCE));
    REQUIRE_THAT(box->min.y, WithinAbs(20, TOLERANCE));
    REQUIRE_THAT(box->max.x, WithinAbs(10 + (code->size * module), TOLERANCE));
    REQUIRE_THAT(box->max.y, WithinAbs(20 + (code->size * module), TOLERANCE));
    for (const SubPath& subpath : outline.subpaths) {
        REQUIRE(subpath.closure == Closure::Closed);
        REQUIRE(subpath.segments.size() >= 3);
    }
    // The centre of a module is inside the outline exactly when the module is dark.
    for (int y = 0; y < code->size; ++y) {
        for (int x = 0; x < code->size; ++x) {
            const Point centre{10 + ((x + 0.5) * module), 20 + ((y + 0.5) * module)};
            REQUIRE(encloses(outline, centre) == code->is_dark(x, y));
        }
    }
}
