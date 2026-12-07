#include "borba/draw/domain/raster.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <queue>

namespace borba::draw::domain {

namespace {

/// Luminance weights (ITU-R BT.601), in thousandths.
constexpr int RED_WEIGHT = 299;
constexpr int GREEN_WEIGHT = 587;
constexpr int BLUE_WEIGHT = 114;
constexpr int WEIGHT_TOTAL = 1000;
/// Alpha from which a pixel is part of the picture.
constexpr int OPAQUE_ENOUGH = 128;
/// Middle of a channel, the pivot of contrast changes.
constexpr double CHANNEL_MIDDLE = 128.0;
/// Bits kept per channel when border colours are grouped to find the background.
constexpr unsigned BUCKET_BITS = 4;
constexpr unsigned CHANNEL_BITS = 8;
constexpr unsigned BUCKET_SHIFT = CHANNEL_BITS - BUCKET_BITS;
constexpr std::size_t RGB_CHANNELS = 3;
constexpr std::size_t BUCKET_COUNT = std::size_t{1} << (RGB_CHANNELS * BUCKET_BITS);
/// The backdrop flood never steps between two pixels further apart than this fraction of the
/// tolerance: the sharp edge of the subject is a wall even where the subject's own colour
/// comes close to the backdrop's (a highlight on polished steel).
constexpr double EDGE_STEP_FRACTION = 0.6;
/// A hole is grown from pixels this close (a fraction of the tolerance) to the backdrop colour.
constexpr double HOLE_SEED_FRACTION = 0.5;
/// Share of a hole's rim that must be a sharp edge.
constexpr double SHARP_RIM_SHARE = 0.5;
/// A contrast change of ±100 percent is held just short of a flat or infinite slope.
constexpr int CONTRAST_LIMIT = 99;
constexpr double PERCENT = 100.0;
/// Pixels are sampled at their centre: half a pixel in from their top-left corner.
constexpr double PIXEL_CENTRE = 0.5;

std::size_t index_of(int width, int x, int y) {
    return (static_cast<std::size_t>(y) * static_cast<std::size_t>(width)) +
           static_cast<std::size_t>(x);
}

std::size_t pixel_count(int width, int height) {
    return width <= 0 || height <= 0
               ? 0
               : static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
}

std::uint8_t clamp_channel(double value) {
    return static_cast<std::uint8_t>(std::clamp(std::lround(value), 0L, long{CHANNEL_LIMIT}));
}

/// The four neighbours sharing an edge with a pixel.
constexpr std::array<std::array<int, 2>, 4> EDGE_NEIGHBOURS{{{1, 0}, {-1, 0}, {0, 1}, {0, -1}}};

/// Marks in `reached` every pixel connected to the seeds through pixels that `accept` lets in
/// (seeds included only when accepted and not reached yet); returns the pixels marked.
template <typename Accept>
std::vector<std::array<int, 2>>
grow(Bitmap& reached, const std::vector<std::array<int, 2>>& seeds, Accept accept) {
    std::vector<std::array<int, 2>> marked;
    std::queue<std::array<int, 2>> pending;
    for (const auto& seed : seeds) {
        if (!reached.inked(seed[0], seed[1]) && accept(seed[0], seed[1], seed[0], seed[1])) {
            reached.set(seed[0], seed[1], true);
            pending.push(seed);
            marked.push_back(seed);
        }
    }
    while (!pending.empty()) {
        const auto [x, y] = pending.front();
        pending.pop();
        for (const auto& [dx, dy] : EDGE_NEIGHBOURS) {
            const int next_x = x + dx;
            const int next_y = y + dy;
            if (next_x < 0 || next_y < 0 || next_x >= reached.width || next_y >= reached.height ||
                reached.inked(next_x, next_y) || !accept(next_x, next_y, x, y)) {
                continue;
            }
            reached.set(next_x, next_y, true);
            pending.push({next_x, next_y});
            marked.push_back({next_x, next_y});
        }
    }
    return marked;
}

/// Every pixel connected to the seeds through pixels that `accept` lets in.
template <typename Accept>
Bitmap flood(int width, int height, const std::vector<std::array<int, 2>>& seeds, Accept accept) {
    Bitmap reached = Bitmap::blank(width, height);
    grow(reached, seeds, accept);
    return reached;
}

std::vector<std::array<int, 2>> border_pixels(int width, int height) {
    std::vector<std::array<int, 2>> border;
    if (width <= 0 || height <= 0) {
        return border;
    }
    for (int x = 0; x < width; ++x) {
        border.push_back({x, 0});
        border.push_back({x, height - 1});
    }
    for (int y = 1; y + 1 < height; ++y) {
        border.push_back({0, y});
        border.push_back({width - 1, y});
    }
    return border;
}

/// The dominant colour of the border: the mean of the most common colour group.
Rgba border_colour(const Raster& raster) {
    std::vector<std::size_t> counts(BUCKET_COUNT, 0);
    std::vector<std::array<double, RGB_CHANNELS>> sums(BUCKET_COUNT, {0.0, 0.0, 0.0});
    for (const auto& [x, y] : border_pixels(raster.width, raster.height)) {
        const Rgba pixel = raster.at(x, y);
        if (!visible(pixel)) {
            continue;
        }
        const std::size_t bucket = (std::size_t{pixel.red} >> BUCKET_SHIFT << (2U * BUCKET_BITS)) |
                                   (std::size_t{pixel.green} >> BUCKET_SHIFT << BUCKET_BITS) |
                                   (std::size_t{pixel.blue} >> BUCKET_SHIFT);
        ++counts[bucket];
        sums[bucket][0] += pixel.red;
        sums[bucket][1] += pixel.green;
        sums[bucket][2] += pixel.blue;
    }
    const auto biggest = std::ranges::max_element(counts);
    const auto bucket = static_cast<std::size_t>(biggest - counts.begin());
    if (*biggest == 0) {
        return {};
    }
    const auto count = static_cast<double>(*biggest);
    return {
        clamp_channel(sums[bucket][0] / count),
        clamp_channel(sums[bucket][1] / count),
        clamp_channel(sums[bucket][2] / count),
        static_cast<std::uint8_t>(CHANNEL_LIMIT)};
}

/// Sizes of the 4-connected areas of one value, and which area each pixel belongs to.
struct Areas {
    std::vector<std::size_t> label; ///< Area of each pixel.
    std::vector<std::size_t> size;  ///< Pixels of each area.
};

Areas areas_of(const Bitmap& mask, bool ink) {
    const std::size_t count = pixel_count(mask.width, mask.height);
    constexpr auto UNLABELLED = std::numeric_limits<std::size_t>::max();
    Areas areas{std::vector<std::size_t>(count, UNLABELLED), {}};
    std::vector<std::array<int, 2>> pending;
    for (int y = 0; y < mask.height; ++y) {
        for (int x = 0; x < mask.width; ++x) {
            if (areas.label[index_of(mask.width, x, y)] != UNLABELLED || mask.inked(x, y) != ink) {
                continue;
            }
            const std::size_t area = areas.size.size();
            areas.size.push_back(0);
            pending.push_back({x, y});
            areas.label[index_of(mask.width, x, y)] = area;
            while (!pending.empty()) {
                const auto [px, py] = pending.back();
                pending.pop_back();
                ++areas.size[area];
                for (const auto& [dx, dy] : EDGE_NEIGHBOURS) {
                    const int nx = px + dx;
                    const int ny = py + dy;
                    if (nx < 0 || ny < 0 || nx >= mask.width || ny >= mask.height ||
                        mask.inked(nx, ny) != ink ||
                        areas.label[index_of(mask.width, nx, ny)] != UNLABELLED) {
                        continue;
                    }
                    areas.label[index_of(mask.width, nx, ny)] = area;
                    pending.push_back({nx, ny});
                }
            }
        }
    }
    return areas;
}

/// The mask with the areas of one value smaller than `min_area` switched to the other value.
Bitmap without_small_areas(const Bitmap& mask, bool ink, std::size_t min_area) {
    const Areas areas = areas_of(mask, ink);
    Bitmap result = mask;
    for (int y = 0; y < mask.height; ++y) {
        for (int x = 0; x < mask.width; ++x) {
            if (mask.inked(x, y) == ink &&
                areas.size[areas.label[index_of(mask.width, x, y)]] < min_area) {
                result.set(x, y, !ink);
            }
        }
    }
    return result;
}

template <typename Map> Raster mapped(const Raster& raster, Map map) {
    Raster result = raster;
    for (Rgba& pixel : result.pixels) {
        pixel = map(pixel);
    }
    return result;
}

std::uint8_t median_of(std::vector<std::uint8_t>& values) {
    const auto middle = values.begin() + static_cast<std::ptrdiff_t>(values.size() / 2);
    std::ranges::nth_element(values, middle);
    return *middle;
}

} // namespace

Rgba Raster::at(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) {
        return {};
    }
    const std::size_t index = index_of(width, x, y);
    return index < pixels.size() ? pixels[index] : Rgba{};
}

Bitmap Bitmap::blank(int width, int height) {
    return Bitmap{
        std::max(width, 0),
        std::max(height, 0),
        std::vector<std::uint8_t>(pixel_count(width, height), 0)};
}

bool Bitmap::inked(int x, int y) const {
    if (x < 0 || y < 0 || x >= width || y >= height) {
        return false;
    }
    const std::size_t index = index_of(width, x, y);
    return index < ink.size() && ink[index] != 0;
}

void Bitmap::set(int x, int y, bool value) {
    if (x < 0 || y < 0 || x >= width || y >= height) {
        return;
    }
    const std::size_t index = index_of(width, x, y);
    if (index < ink.size()) {
        ink[index] = value ? 1 : 0;
    }
}

std::size_t Bitmap::ink_count() const {
    return static_cast<std::size_t>(
        std::ranges::count_if(ink, [](std::uint8_t value) { return value != 0; }));
}

int luminance(Rgba pixel) {
    return ((RED_WEIGHT * pixel.red) + (GREEN_WEIGHT * pixel.green) + (BLUE_WEIGHT * pixel.blue)) /
           WEIGHT_TOTAL;
}

double colour_distance(Rgba left, Rgba right) {
    const double red = static_cast<double>(left.red) - static_cast<double>(right.red);
    const double green = static_cast<double>(left.green) - static_cast<double>(right.green);
    const double blue = static_cast<double>(left.blue) - static_cast<double>(right.blue);
    return std::sqrt((red * red) + (green * green) + (blue * blue));
}

double distance_of_tolerance(int percent) {
    const double largest = colour_distance({}, {CHANNEL_LIMIT, CHANNEL_LIMIT, CHANNEL_LIMIT, 0});
    return largest * std::clamp(percent, 0, MAX_TOLERANCE_PERCENT) / PERCENT;
}

bool visible(Rgba pixel) {
    return pixel.alpha >= OPAQUE_ENOUGH;
}

int otsu_threshold(const Raster& raster) {
    std::array<double, CHANNEL_LEVELS> histogram{};
    double total = 0.0;
    for (const Rgba pixel : raster.pixels) {
        if (visible(pixel)) {
            histogram[static_cast<std::size_t>(luminance(pixel))] += 1.0;
            total += 1.0;
        }
    }
    double weighted_total = 0.0;
    for (std::size_t level = 0; level < histogram.size(); ++level) {
        weighted_total += static_cast<double>(level) * histogram[level];
    }
    double below = 0.0;
    double weighted_below = 0.0;
    double best_spread = -1.0;
    int best = CHANNEL_LEVELS / 2;
    for (std::size_t level = 0; level < histogram.size(); ++level) {
        below += histogram[level];
        weighted_below += static_cast<double>(level) * histogram[level];
        const double above = total - below;
        if (below <= 0.0 || above <= 0.0) {
            continue;
        }
        const double mean_below = weighted_below / below;
        const double mean_above = (weighted_total - weighted_below) / above;
        const double spread = below * above * (mean_below - mean_above) * (mean_below - mean_above);
        if (spread > best_spread) {
            best_spread = spread;
            best = static_cast<int>(level) + 1;
        }
    }
    return best;
}

Rgba dominant_border_colour(const Raster& raster) {
    return border_colour(raster);
}

Bitmap tone_mask(const Raster& raster, int threshold, InkTone tone) {
    Bitmap mask = Bitmap::blank(raster.width, raster.height);
    for (int y = 0; y < raster.height; ++y) {
        for (int x = 0; x < raster.width; ++x) {
            const Rgba pixel = raster.at(x, y);
            if (!visible(pixel)) {
                continue;
            }
            switch (tone) {
            case InkTone::Dark:
                mask.set(x, y, luminance(pixel) < threshold);
                break;
            case InkTone::Light:
                mask.set(x, y, luminance(pixel) >= threshold);
                break;
            }
        }
    }
    return mask;
}

Bitmap background_mask(const Raster& raster, int tolerance_percent, std::size_t min_hole) {
    const Rgba reference = border_colour(raster);
    const double tolerance = distance_of_tolerance(tolerance_percent);
    const double edge_step = tolerance * EDGE_STEP_FRACTION;
    const auto backdrop = [&](int x, int y, int from_x, int from_y) {
        const Rgba pixel = raster.at(x, y);
        if (!visible(pixel)) {
            return true;
        }
        const Rgba previous = raster.at(from_x, from_y);
        const bool across_an_edge =
            visible(previous) && colour_distance(pixel, previous) > edge_step;
        return !across_an_edge && colour_distance(pixel, reference) <= tolerance;
    };
    Bitmap reached =
        flood(raster.width, raster.height, border_pixels(raster.width, raster.height), backdrop);
    if (min_hole == 0) {
        return reached;
    }
    // Holes through the subject show the backdrop too: enclosed areas of its colour, grown
    // from pixels close to it. A hole has a sharp rim, where the backdrop meets the subject's
    // edge; a highlight on the subject fades out softly. Only the first become holes.
    const double seed_gap = tolerance * HOLE_SEED_FRACTION;
    Bitmap tried = reached;
    for (int y = 0; y < raster.height; ++y) {
        for (int x = 0; x < raster.width; ++x) {
            if (tried.inked(x, y) || colour_distance(raster.at(x, y), reference) > seed_gap) {
                continue;
            }
            std::size_t sharp_rim = 0;
            std::size_t soft_rim = 0;
            const auto hole = grow(tried, {{x, y}}, [&](int px, int py, int fx, int fy) {
                const bool inside = backdrop(px, py, fx, fy);
                if (!inside && (px != fx || py != fy)) {
                    const bool sharp =
                        colour_distance(raster.at(px, py), raster.at(fx, fy)) > edge_step;
                    ++(sharp ? sharp_rim : soft_rim);
                }
                return inside;
            });
            const auto rim = static_cast<double>(sharp_rim + soft_rim);
            const bool sharp_edged =
                rim > 0.0 && static_cast<double>(sharp_rim) >= rim * SHARP_RIM_SHARE;
            if (hole.size() >= min_hole && sharp_edged) {
                for (const auto& [hx, hy] : hole) {
                    reached.set(hx, hy, true);
                }
            }
        }
    }
    return reached;
}

Bitmap region_at(const Raster& raster, int x, int y, int tolerance_percent) {
    const Rgba seed = raster.at(x, y);
    if (!visible(seed)) {
        return Bitmap::blank(raster.width, raster.height);
    }
    const double tolerance = distance_of_tolerance(tolerance_percent);
    return flood(raster.width, raster.height, {{x, y}}, [&](int px, int py, int, int) {
        const Rgba pixel = raster.at(px, py);
        return visible(pixel) && colour_distance(pixel, seed) <= tolerance;
    });
}

Bitmap inverted(const Bitmap& mask) {
    Bitmap result = mask;
    for (std::uint8_t& value : result.ink) {
        value = value != 0 ? 0 : 1;
    }
    return result;
}

Bitmap despeckled(const Bitmap& mask, std::size_t min_area) {
    if (min_area <= 1) {
        return mask;
    }
    return without_small_areas(without_small_areas(mask, true, min_area), false, min_area);
}

Bitmap majority_smoothed(const Bitmap& mask) {
    constexpr int MAJORITY = 5;
    Bitmap result = mask;
    for (int y = 0; y < mask.height; ++y) {
        for (int x = 0; x < mask.width; ++x) {
            int inked = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    inked += mask.inked(x + dx, y + dy) ? 1 : 0;
                }
            }
            result.set(x, y, inked >= MAJORITY);
        }
    }
    return result;
}

Bitmap holes_filled(const Bitmap& mask) {
    const Bitmap outside = flood(
        mask.width,
        mask.height,
        border_pixels(mask.width, mask.height),
        [&](int x, int y, int, int) { return !mask.inked(x, y); });
    return inverted(outside);
}

std::optional<Rgba> mean_colour(const Raster& raster, const Bitmap& mask) {
    std::array<double, RGB_CHANNELS> sums{};
    double count = 0.0;
    for (int y = 0; y < raster.height; ++y) {
        for (int x = 0; x < raster.width; ++x) {
            if (!mask.inked(x, y)) {
                continue;
            }
            const Rgba pixel = raster.at(x, y);
            sums[0] += pixel.red;
            sums[1] += pixel.green;
            sums[2] += pixel.blue;
            count += 1.0;
        }
    }
    if (count <= 0.0) {
        return std::nullopt;
    }
    return Rgba{
        clamp_channel(sums[0] / count),
        clamp_channel(sums[1] / count),
        clamp_channel(sums[2] / count),
        static_cast<std::uint8_t>(CHANNEL_LIMIT)};
}

Raster median_filtered(const Raster& raster, int radius) {
    if (radius <= 0 || raster.empty()) {
        return raster;
    }
    Raster result = raster;
    const std::size_t side = (2 * static_cast<std::size_t>(radius)) + 1;
    std::vector<std::uint8_t> red;
    std::vector<std::uint8_t> green;
    std::vector<std::uint8_t> blue;
    red.reserve(side * side);
    green.reserve(side * side);
    blue.reserve(side * side);
    for (int y = 0; y < raster.height; ++y) {
        for (int x = 0; x < raster.width; ++x) {
            red.clear();
            green.clear();
            blue.clear();
            for (int dy = -radius; dy <= radius; ++dy) {
                for (int dx = -radius; dx <= radius; ++dx) {
                    const int sx = std::clamp(x + dx, 0, raster.width - 1);
                    const int sy = std::clamp(y + dy, 0, raster.height - 1);
                    const Rgba pixel = raster.at(sx, sy);
                    red.push_back(pixel.red);
                    green.push_back(pixel.green);
                    blue.push_back(pixel.blue);
                }
            }
            Rgba& target = result.pixels[index_of(raster.width, x, y)];
            target.red = median_of(red);
            target.green = median_of(green);
            target.blue = median_of(blue);
        }
    }
    return result;
}

Raster downscaled(const Raster& raster, int max_side) {
    const int longest = std::max(raster.width, raster.height);
    if (raster.empty() || max_side <= 0 || longest <= max_side) {
        return raster;
    }
    const double factor = static_cast<double>(longest) / static_cast<double>(max_side);
    const int width = std::max(1, static_cast<int>(std::lround(raster.width / factor)));
    const int height = std::max(1, static_cast<int>(std::lround(raster.height / factor)));
    Raster result{width, height, std::vector<Rgba>(pixel_count(width, height))};
    for (int y = 0; y < height; ++y) {
        const int top = static_cast<int>(std::floor(y * factor));
        const int bottom = std::max(top + 1, static_cast<int>(std::floor((y + 1) * factor)));
        for (int x = 0; x < width; ++x) {
            const int left = static_cast<int>(std::floor(x * factor));
            const int right = std::max(left + 1, static_cast<int>(std::floor((x + 1) * factor)));
            // Colours are averaged weighted by alpha, so transparent pixels add no fringe.
            std::array<double, RGB_CHANNELS> sums{};
            double alpha = 0.0;
            double count = 0.0;
            for (int sy = top; sy < std::min(bottom, raster.height); ++sy) {
                for (int sx = left; sx < std::min(right, raster.width); ++sx) {
                    const Rgba pixel = raster.at(sx, sy);
                    sums[0] += static_cast<double>(pixel.red) * pixel.alpha;
                    sums[1] += static_cast<double>(pixel.green) * pixel.alpha;
                    sums[2] += static_cast<double>(pixel.blue) * pixel.alpha;
                    alpha += pixel.alpha;
                    count += 1.0;
                }
            }
            Rgba& target = result.pixels[index_of(width, x, y)];
            if (alpha > 0.0) {
                target = {
                    clamp_channel(sums[0] / alpha),
                    clamp_channel(sums[1] / alpha),
                    clamp_channel(sums[2] / alpha),
                    clamp_channel(alpha / count)};
            }
        }
    }
    return result;
}

Raster cropped(const Raster& raster, PixelRect area) {
    const int left = std::clamp(area.x, 0, raster.width);
    const int top = std::clamp(area.y, 0, raster.height);
    const int right = std::clamp(area.x + area.width, left, raster.width);
    const int bottom = std::clamp(area.y + area.height, top, raster.height);
    Raster result{
        right - left, bottom - top, std::vector<Rgba>(pixel_count(right - left, bottom - top))};
    for (int y = top; y < bottom; ++y) {
        for (int x = left; x < right; ++x) {
            result.pixels[index_of(result.width, x - left, y - top)] = raster.at(x, y);
        }
    }
    return result;
}

Raster cleared_outside(const Raster& raster, std::span<const Point> outline) {
    Raster result = raster;
    std::vector<double> crossings;
    for (int y = 0; y < raster.height; ++y) {
        // Where the outline crosses the line through the pixel centres of this row.
        const double row = y + PIXEL_CENTRE;
        crossings.clear();
        for (std::size_t index = 0; index < outline.size(); ++index) {
            const Point from = outline[index];
            const Point to = outline[(index + 1) % outline.size()];
            if ((from.y <= row) != (to.y <= row)) {
                crossings.push_back(from.x + ((row - from.y) * (to.x - from.x) / (to.y - from.y)));
            }
        }
        std::ranges::sort(crossings);
        // Even-odd: a pixel is inside between the first and second crossing, the third and
        // fourth... Everything else is cleared.
        std::size_t next = 0;
        bool inside = false;
        for (int x = 0; x < raster.width; ++x) {
            const double column = x + PIXEL_CENTRE;
            while (next < crossings.size() && crossings[next] <= column) {
                inside = !inside;
                ++next;
            }
            if (!inside) {
                result.pixels[index_of(raster.width, x, y)] = Rgba{};
            }
        }
    }
    return result;
}

Raster adjusted(const Raster& raster, ToneAdjustment adjustment) {
    const int contrast = std::clamp(adjustment.contrast, -CONTRAST_LIMIT, CONTRAST_LIMIT);
    const double slope =
        contrast <= 0 ? (PERCENT + contrast) / PERCENT : PERCENT / (PERCENT - contrast);
    const double shift =
        CHANNEL_LIMIT *
        std::clamp(adjustment.brightness, -MAX_TOLERANCE_PERCENT, MAX_TOLERANCE_PERCENT) / PERCENT;
    const auto channel = [&](std::uint8_t value) {
        return clamp_channel(((value - CHANNEL_MIDDLE) * slope) + CHANNEL_MIDDLE + shift);
    };
    return mapped(raster, [&](Rgba pixel) {
        return Rgba{channel(pixel.red), channel(pixel.green), channel(pixel.blue), pixel.alpha};
    });
}

Raster greyscale(const Raster& raster) {
    return mapped(raster, [](Rgba pixel) {
        const auto grey = static_cast<std::uint8_t>(luminance(pixel));
        return Rgba{grey, grey, grey, pixel.alpha};
    });
}

Raster black_and_white(const Raster& raster, int threshold) {
    return mapped(raster, [threshold](Rgba pixel) {
        const auto tone =
            static_cast<std::uint8_t>(luminance(pixel) < threshold ? 0 : CHANNEL_LIMIT);
        return Rgba{tone, tone, tone, pixel.alpha};
    });
}

Raster negative(const Raster& raster) {
    return mapped(raster, [](Rgba pixel) {
        return Rgba{
            static_cast<std::uint8_t>(CHANNEL_LIMIT - pixel.red),
            static_cast<std::uint8_t>(CHANNEL_LIMIT - pixel.green),
            static_cast<std::uint8_t>(CHANNEL_LIMIT - pixel.blue),
            pixel.alpha};
    });
}

Raster erased(const Raster& raster, const Bitmap& mask) {
    Raster result = raster;
    for (int y = 0; y < raster.height; ++y) {
        for (int x = 0; x < raster.width; ++x) {
            if (mask.inked(x, y)) {
                result.pixels[index_of(raster.width, x, y)] = {};
            }
        }
    }
    return result;
}

} // namespace borba::draw::domain
