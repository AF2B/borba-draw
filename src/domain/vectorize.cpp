#include "borba/draw/domain/vectorize.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>

namespace borba::draw::domain {

namespace {

/// Colour tracing clusters at most this many sampled pixels; the rest follow the clusters.
constexpr std::size_t MAX_SAMPLES = 40'000;
/// Rounds of k-means refinement.
constexpr int CLUSTER_ROUNDS = 12;
/// Colours of colour tracing, at most.
constexpr int MAX_COLOURS = 64;
/// A pixel outside every colour area (the backdrop).
constexpr std::uint16_t NO_COLOUR = std::numeric_limits<std::uint16_t>::max();

// Preset values. Tolerances are percent of the largest colour distance; detail is the longest
// side traced in pixels; speckle areas are in traced pixels.
constexpr int CUTTING_TOLERANCE = 20;
constexpr int CUTTING_NOISE = 1;
constexpr int CUTTING_DETAIL = 1600;
constexpr double CUTTING_SMOOTHING = 0.6;
constexpr double CUTTING_CORNER = 130.0;
constexpr double CUTTING_ACCURACY = 2.0;
constexpr std::size_t CUTTING_SPECKLE = 80;

constexpr int LOGO_COLOURS = 6;
constexpr int LOGO_TOLERANCE = 12;
constexpr int LOGO_MERGE = 8;
constexpr int LOGO_DETAIL = 1600;
constexpr double LOGO_SMOOTHING = 0.5;
constexpr double LOGO_CORNER = 120.0;
constexpr double LOGO_ACCURACY = 0.6;
constexpr std::size_t LOGO_SPECKLE = 16;

constexpr int CLIPART_COLOURS = 12;
constexpr int CLIPART_TOLERANCE = 12;
constexpr int CLIPART_MERGE = 6;
constexpr int CLIPART_DETAIL = 1200;
constexpr double CLIPART_SMOOTHING = 0.6;
constexpr double CLIPART_CORNER = 115.0;
constexpr double CLIPART_ACCURACY = 0.9;
constexpr std::size_t CLIPART_SPECKLE = 24;

constexpr int LINE_ART_DETAIL = 2000;
constexpr double LINE_ART_SMOOTHING = 0.4;
constexpr double LINE_ART_CORNER = 135.0;
constexpr double LINE_ART_ACCURACY = 0.5;
constexpr std::size_t LINE_ART_SPECKLE = 9;

constexpr int SKETCH_DETAIL = 1200;
constexpr double SKETCH_SMOOTHING = 0.7;
constexpr double SKETCH_CORNER = 100.0;
constexpr double SKETCH_ACCURACY = 1.0;
constexpr std::size_t SKETCH_SPECKLE = 16;

constexpr int PHOTO_COLOURS = 24;
constexpr int PHOTO_MERGE = 4;
constexpr int PHOTO_DETAIL = 1000;
constexpr double PHOTO_SMOOTHING = 0.5;
constexpr double PHOTO_CORNER = 110.0;
constexpr double PHOTO_ACCURACY = 1.2;
constexpr std::size_t PHOTO_SPECKLE = 30;

Color colour_of(Rgba pixel) {
    return Color::rgb(pixel.red, pixel.green, pixel.blue);
}

/// Majority filter passes over the subject's mask for each pixel of noise radius.
constexpr int MAJORITY_PASSES_PER_RADIUS = 3;

/// Enclosed backdrop areas count as holes from this many speckle areas up.
constexpr std::size_t HOLE_SPECKLES = 4;

std::size_t hole_size(const TraceSettings& settings) {
    return std::max<std::size_t>(1, settings.outline.min_area) * HOLE_SPECKLES;
}

/// The picture as traced: shrunk to the detail asked and cleaned of noise.
Raster working_copy(const Raster& raster, const TraceSettings& settings) {
    return median_filtered(downscaled(raster, settings.detail), settings.noise_radius);
}

Bitmap separated(const Raster& work, const TraceSettings& settings) {
    switch (settings.separation) {
    case Separation::Background:
        return inverted(background_mask(
            work,
            settings.background_tolerance,
            settings.outline.holes == HoleRule::Keep ? hole_size(settings) : 0));
    case Separation::Dark:
        return tone_mask(work, settings.threshold.value_or(otsu_threshold(work)), InkTone::Dark);
    case Separation::Light:
        return tone_mask(work, settings.threshold.value_or(otsu_threshold(work)), InkTone::Light);
    }
    return Bitmap::blank(work.width, work.height);
}

Bitmap cleaned_subject(const Raster& work, const TraceSettings& settings) {
    Bitmap mask = separated(work, settings);
    // Each pass of the majority filter evens the edge a little more; bumps left by texture
    // touching the subject (wood grain, scratches) go after a few.
    for (int pass = 0; pass < settings.noise_radius * MAJORITY_PASSES_PER_RADIUS; ++pass) {
        mask = majority_smoothed(mask);
    }
    mask = despeckled(mask, settings.outline.min_area);
    switch (settings.outline.holes) {
    case HoleRule::Keep:
        return mask;
    case HoleRule::Fill:
        return holes_filled(mask);
    }
    return mask;
}

/// Mean colour of the subject, or black when the subject is empty.
Color subject_colour(const Raster& work, const Bitmap& mask) {
    return colour_of(
        mean_colour(work, mask).value_or(Rgba{0, 0, 0, static_cast<std::uint8_t>(CHANNEL_LIMIT)}));
}

/// Colours as points of RGB space, for clustering.
struct Sample {
    double red = 0.0;
    double green = 0.0;
    double blue = 0.0;
};

Sample sample_of(Rgba pixel) {
    return {
        static_cast<double>(pixel.red),
        static_cast<double>(pixel.green),
        static_cast<double>(pixel.blue)};
}

double squared_gap(const Sample& left, const Sample& right) {
    const double red = left.red - right.red;
    const double green = left.green - right.green;
    const double blue = left.blue - right.blue;
    return (red * red) + (green * green) + (blue * blue);
}

std::size_t nearest(const std::vector<Sample>& centres, const Sample& sample) {
    std::size_t best = 0;
    double best_gap = std::numeric_limits<double>::infinity();
    for (std::size_t index = 0; index < centres.size(); ++index) {
        const double gap = squared_gap(centres[index], sample);
        if (gap < best_gap) {
            best_gap = gap;
            best = index;
        }
    }
    return best;
}

/// Starting centres, far apart: the mean colour, then each time the sample farthest from
/// every centre so far. Deterministic, so the same picture always traces the same way.
std::vector<Sample> spread_centres(const std::vector<Sample>& samples, std::size_t count) {
    Sample mean;
    for (const Sample& sample : samples) {
        mean.red += sample.red;
        mean.green += sample.green;
        mean.blue += sample.blue;
    }
    const auto total = static_cast<double>(samples.size());
    mean = {mean.red / total, mean.green / total, mean.blue / total};
    std::vector<Sample> centres{samples[nearest(samples, mean)]};
    std::vector<double> gaps(samples.size(), std::numeric_limits<double>::infinity());
    while (centres.size() < count) {
        std::size_t farthest = 0;
        for (std::size_t index = 0; index < samples.size(); ++index) {
            gaps[index] = std::min(gaps[index], squared_gap(samples[index], centres.back()));
            if (gaps[index] > gaps[farthest]) {
                farthest = index;
            }
        }
        if (gaps[farthest] <= 0.0) {
            break;
        }
        centres.push_back(samples[farthest]);
    }
    return centres;
}

std::vector<Sample> clustered(const std::vector<Sample>& samples, std::size_t count) {
    std::vector<Sample> centres = spread_centres(samples, count);
    std::vector<Sample> sums(centres.size());
    std::vector<double> sizes(centres.size());
    for (int round = 0; round < CLUSTER_ROUNDS; ++round) {
        std::ranges::fill(sums, Sample{});
        std::ranges::fill(sizes, 0.0);
        for (const Sample& sample : samples) {
            const std::size_t cluster = nearest(centres, sample);
            sums[cluster].red += sample.red;
            sums[cluster].green += sample.green;
            sums[cluster].blue += sample.blue;
            sizes[cluster] += 1.0;
        }
        for (std::size_t index = 0; index < centres.size(); ++index) {
            if (sizes[index] > 0.0) {
                centres[index] = {
                    sums[index].red / sizes[index],
                    sums[index].green / sizes[index],
                    sums[index].blue / sizes[index]};
            }
        }
    }
    return centres;
}

/// Centres closer than `gap` merged into their average, the first one of each group kept.
std::vector<Sample> merged(const std::vector<Sample>& centres, double gap) {
    const double squared = gap * gap;
    std::vector<Sample> kept;
    for (const Sample& centre : centres) {
        const auto close = std::ranges::find_if(
            kept, [&](const Sample& other) { return squared_gap(centre, other) <= squared; });
        if (close == kept.end()) {
            kept.push_back(centre);
        } else {
            *close = {
                (close->red + centre.red) * HALFWAY,
                (close->green + centre.green) * HALFWAY,
                (close->blue + centre.blue) * HALFWAY};
        }
    }
    return kept;
}

std::optional<TraceResult>
colour_pieces(const Raster& work, const TraceSettings& settings, const std::stop_token& stop) {
    const Bitmap backdrop =
        settings.remove_background
            ? background_mask(work, settings.background_tolerance, hole_size(settings))
            : Bitmap::blank(work.width, work.height);
    const std::size_t pixels = work.pixels.size();
    const std::size_t stride = std::max<std::size_t>(1, pixels / MAX_SAMPLES);
    std::vector<Sample> samples;
    for (std::size_t index = 0; index < pixels; index += stride) {
        if (backdrop.ink[index] == 0 && visible(work.pixels[index])) {
            samples.push_back(sample_of(work.pixels[index]));
        }
    }
    if (samples.empty()) {
        return TraceResult{};
    }
    const std::vector<Sample> palette = merged(
        clustered(samples, static_cast<std::size_t>(std::clamp(settings.colours, 1, MAX_COLOURS))),
        distance_of_tolerance(settings.merge_tolerance));
    if (stop.stop_requested()) {
        return std::nullopt;
    }
    std::vector<std::uint16_t> labels(pixels, NO_COLOUR);
    std::vector<std::size_t> areas(palette.size(), 0);
    for (std::size_t index = 0; index < pixels; ++index) {
        if (backdrop.ink[index] == 0 && visible(work.pixels[index])) {
            const std::size_t cluster = nearest(palette, sample_of(work.pixels[index]));
            labels[index] = static_cast<std::uint16_t>(cluster);
            ++areas[cluster];
        }
    }
    // Largest colour at the bottom; each mask also covers every colour stacked above it, so
    // neighbouring areas overlap instead of leaving hairline gaps.
    std::vector<std::size_t> order(palette.size());
    std::ranges::iota(order, std::size_t{0});
    std::ranges::stable_sort(
        order, [&](std::size_t left, std::size_t right) { return areas[left] > areas[right]; });
    std::vector<std::size_t> rank(palette.size());
    for (std::size_t position = 0; position < order.size(); ++position) {
        rank[order[position]] = position;
    }
    TraceResult result;
    for (std::size_t position = 0; position < order.size(); ++position) {
        if (areas[order[position]] == 0) {
            continue;
        }
        Bitmap mask = Bitmap::blank(work.width, work.height);
        for (std::size_t index = 0; index < pixels; ++index) {
            mask.ink[index] = labels[index] != NO_COLOUR && rank[labels[index]] >= position ? 1 : 0;
        }
        const auto path =
            trace_outline(despeckled(mask, settings.outline.min_area), settings.outline, stop);
        if (!path) {
            return std::nullopt;
        }
        if (!path->empty()) {
            const Sample& centre = palette[order[position]];
            result.pieces.push_back(
                {*path,
                 Color::rgb(
                     static_cast<std::uint8_t>(std::lround(centre.red)),
                     static_cast<std::uint8_t>(std::lround(centre.green)),
                     static_cast<std::uint8_t>(std::lround(centre.blue))),
                 PieceStyle::Filled,
                 0.0});
        }
    }
    return result;
}

std::optional<TraceResult>
single_piece(const Raster& work, const TraceSettings& settings, const std::stop_token& stop) {
    const Bitmap mask = cleaned_subject(work, settings);
    TraceResult result;
    switch (settings.mode) {
    case TraceMode::Centreline: {
        const auto lines = trace_centrelines(mask, settings.outline, stop);
        if (!lines) {
            return std::nullopt;
        }
        if (!lines->path.empty()) {
            result.pieces.push_back(
                {lines->path,
                 subject_colour(work, mask),
                 PieceStyle::Stroked,
                 lines->stroke_width});
        }
        return result;
    }
    case TraceMode::Outline:
    case TraceMode::Colours: {
        const auto path = trace_outline(mask, settings.outline, stop);
        if (!path) {
            return std::nullopt;
        }
        if (!path->empty()) {
            result.pieces.push_back({*path, subject_colour(work, mask), PieceStyle::Filled, 0.0});
        }
        return result;
    }
    }
    return result;
}

} // namespace

TraceSettings preset_settings(TracePreset preset) {
    TraceSettings settings;
    switch (preset) {
    case TracePreset::CuttingOutline:
        settings.mode = TraceMode::Outline;
        settings.separation = Separation::Background;
        settings.background_tolerance = CUTTING_TOLERANCE;
        settings.noise_radius = CUTTING_NOISE;
        settings.detail = CUTTING_DETAIL;
        settings.outline = {
            CUTTING_SMOOTHING, CUTTING_CORNER, CUTTING_ACCURACY, CUTTING_SPECKLE, HoleRule::Keep};
        break;
    case TracePreset::Logo:
        settings.mode = TraceMode::Colours;
        settings.colours = LOGO_COLOURS;
        settings.background_tolerance = LOGO_TOLERANCE;
        settings.merge_tolerance = LOGO_MERGE;
        settings.noise_radius = 1;
        settings.detail = LOGO_DETAIL;
        settings.outline = {
            LOGO_SMOOTHING, LOGO_CORNER, LOGO_ACCURACY, LOGO_SPECKLE, HoleRule::Keep};
        break;
    case TracePreset::Clipart:
        settings.mode = TraceMode::Colours;
        settings.colours = CLIPART_COLOURS;
        settings.background_tolerance = CLIPART_TOLERANCE;
        settings.merge_tolerance = CLIPART_MERGE;
        settings.noise_radius = 1;
        settings.detail = CLIPART_DETAIL;
        settings.outline = {
            CLIPART_SMOOTHING, CLIPART_CORNER, CLIPART_ACCURACY, CLIPART_SPECKLE, HoleRule::Keep};
        break;
    case TracePreset::LineArt:
        settings.mode = TraceMode::Outline;
        settings.separation = Separation::Dark;
        settings.noise_radius = 1;
        settings.detail = LINE_ART_DETAIL;
        settings.outline = {
            LINE_ART_SMOOTHING,
            LINE_ART_CORNER,
            LINE_ART_ACCURACY,
            LINE_ART_SPECKLE,
            HoleRule::Keep};
        break;
    case TracePreset::Sketch:
        settings.mode = TraceMode::Centreline;
        settings.separation = Separation::Dark;
        settings.noise_radius = 1;
        settings.detail = SKETCH_DETAIL;
        settings.outline = {
            SKETCH_SMOOTHING, SKETCH_CORNER, SKETCH_ACCURACY, SKETCH_SPECKLE, HoleRule::Keep};
        break;
    case TracePreset::Photo:
        settings.mode = TraceMode::Colours;
        settings.colours = PHOTO_COLOURS;
        settings.merge_tolerance = PHOTO_MERGE;
        settings.remove_background = false;
        settings.noise_radius = 1;
        settings.detail = PHOTO_DETAIL;
        settings.outline = {
            PHOTO_SMOOTHING, PHOTO_CORNER, PHOTO_ACCURACY, PHOTO_SPECKLE, HoleRule::Keep};
        break;
    }
    return settings;
}

std::optional<TraceResult>
vectorize(const Raster& raster, const TraceSettings& settings, const std::stop_token& stop) {
    if (raster.empty()) {
        return TraceResult{};
    }
    const Raster work = working_copy(raster, settings);
    if (stop.stop_requested()) {
        return std::nullopt;
    }
    std::optional<TraceResult> result;
    switch (settings.mode) {
    case TraceMode::Colours:
        result = colour_pieces(work, settings, stop);
        break;
    case TraceMode::Outline:
    case TraceMode::Centreline:
        result = single_piece(work, settings, stop);
        break;
    }
    if (!result) {
        return std::nullopt;
    }
    // Back to the pixels of the original picture.
    const double across = static_cast<double>(raster.width) / static_cast<double>(work.width);
    const double down = static_cast<double>(raster.height) / static_cast<double>(work.height);
    const Transform to_original = Transform::scaling({across, down}, {});
    for (TracedPiece& piece : result->pieces) {
        piece.path = transformed(piece.path, to_original);
        piece.stroke_width *= std::sqrt(across * down);
        result->nodes += node_count(piece.path);
    }
    return result;
}

Bitmap subject_mask(const Raster& raster, const TraceSettings& settings) {
    TraceSettings full_size = settings;
    full_size.detail = 0;
    return cleaned_subject(working_copy(raster, full_size), settings);
}

} // namespace borba::draw::domain
