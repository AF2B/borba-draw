#include <QBuffer>
#include <QImage>
#include <memory>
#include <vector>

#include <catch2/catch_test_macros.hpp>

#include "borba/draw/infra/renderer.hpp"

using namespace borba::draw;

namespace {

/// The budget of decoded pictures, as documented.
constexpr qsizetype BUDGET = qsizetype{512} * 1024 * 1024;
/// 4096 × 4096 pixels: 64 MB once decoded, a few kilobytes as a plain PNG.
constexpr int SIDE = 4096;
/// Enough versions to overflow the budget if nothing were let go.
constexpr int VERSIONS = 12;

std::shared_ptr<const domain::ImageData> plain_picture(int shade) {
    QImage image{SIDE, SIDE, QImage::Format_RGB32};
    image.fill(qRgb(shade, shade, shade));
    QByteArray bytes;
    QBuffer buffer{&bytes};
    REQUIRE(buffer.open(QIODevice::WriteOnly));
    REQUIRE(image.save(&buffer, "PNG"));
    auto data = std::make_shared<domain::ImageData>();
    data->encoded.assign(bytes.begin(), bytes.end());
    data->width = SIDE;
    data->height = SIDE;
    return data;
}

} // namespace

TEST_CASE("decoded pictures stay within their memory budget", "[images]") {
    // Like the undo history after many edits of one photo: every version stays alive.
    std::vector<std::shared_ptr<const domain::ImageData>> versions;
    for (int version = 0; version < VERSIONS; ++version) {
        versions.push_back(plain_picture(version * 10));
        const QImage pixels = infra::decoded(versions.back());
        REQUIRE(pixels.width() == SIDE);
        REQUIRE(infra::decoded_image_bytes() <= BUDGET);
    }
    // Versions let go free their pixels too.
    versions.clear();
    (void)infra::decoded(plain_picture(1));
    REQUIRE(infra::decoded_image_bytes() <= qsizetype{SIDE} * SIDE * 4);
}
