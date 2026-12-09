#include "widgets/wave_picture.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace mixbar::widgets {

namespace {

constexpr float kSeamWidth = 1.25f;    // DIPs
constexpr float kPale = 0.42f;         // the inside of the filled shape
constexpr float kGapOverBar = 0.8f;    // between two bars
constexpr float kLeastGap = 1.5f;      // DIPs
constexpr float kWaveOverLine = 2.6f;  // half a period of the mirrored line, in widths of it
constexpr float kLeastWave = 5;        // DIPs

// The past goes out of the picture gently, and the present comes in with hardly a delay: a beat has to be seen when
// it is heard.
constexpr float kFadeOut = 90, kMostFadeOut = 0.3f;  // DIPs, and no more than this share of the width
constexpr float kFadeIn = 3;

float SmoothStep(float t) {
    t = std::clamp(t, 0.0f, 1.0f);
    return t * t * (3 - 2 * t);
}

// Adds what a stretch covers of each pixel of a column.
void Cover(std::vector<float>& pixels, float from, float to, float weight) {
    from = std::max(from, 0.0f);
    to = std::min(to, static_cast<float>(pixels.size()));
    if (from >= to) return;
    const int first = static_cast<int>(from), last = std::min(static_cast<int>(to), static_cast<int>(pixels.size()) - 1);
    if (first == last) {
        pixels[first] += (to - from) * weight;
        return;
    }
    pixels[first] += (first + 1 - from) * weight;
    for (int i = first + 1; i < last; ++i) pixels[i] += weight;
    pixels[last] += (to - last) * weight;
}

// Whole pixels, so that all bars lie on the pixels in the same way and look the same.
float BarWidth(const WaveLook& look, float scale) { return std::max(1.0f, std::round(look.lineWidth * scale)); }
float GapWidth(const WaveLook& look, float scale) {
    return std::max(1.0f, std::round(std::max(kLeastGap, kGapOverBar * look.lineWidth) * scale));
}

uint32_t Byte(float v) { return static_cast<uint32_t>(std::clamp(v, 0.0f, 1.0f) * 255 + 0.5f); }

}  // namespace

float WavePicture::PitchOfBars(const WaveLook& look, float scale) {
    return BarWidth(look, scale) + GapWidth(look, scale);
}

// What a round pen of this radius covers when it is drawn along the line.
void WavePicture::Widen(const std::vector<float>& line, float radius, std::vector<Stretch>* out) {
    const int n = static_cast<int>(line.size()), reach = static_cast<int>(radius * kAcross);
    for (int i = 0; i < n; ++i) (*out)[i] = {line[i] - radius, line[i] + radius};
    for (int d = 1; d <= reach; ++d) {
        const float dx = static_cast<float>(d) / kAcross, dy = std::sqrt(std::max(0.0f, radius * radius - dx * dx));
        const auto include = [&](int to, int from) {
            (*out)[to].from = std::min((*out)[to].from, line[from] - dy);
            (*out)[to].to = std::max((*out)[to].to, line[from] + dy);
        };
        for (int i = d; i < n; ++i) include(i, i - d);
        for (int i = 0; i + d < n; ++i) include(i, i + d);
    }
}

void WavePicture::TraceCurve(const Wave& wave, const WaveLook& look, float scale, int width, int height) {
    const double cellsPerPixel = kCellsPerSecond / (kDipsPerSecond * scale);
    const float pen = std::max(1.0f, look.lineWidth * scale) / 2, seam = look.seam > 0 ? kSeamWidth * scale : 0;
    const float border = pen + seam;  // between the tallest there is and the edge of the picture
    const bool waves = look.mirrored && look.style == WaveStyle::Line;
    const double period = 2 * std::max(kLeastWave, kWaveOverLine * look.lineWidth) / kDipsPerSecond * kCellsPerSecond;
    const float middle = height / 2.0f, base = look.mirrored ? middle : height - border;
    const float room = std::max(0.0f, base - border);
    const int places = static_cast<int>(line_.size());
    for (int i = 0; i < places; ++i) {
        const double moment = wave.Edge() - (width - (i + 0.5) / kAcross) * cellsPerPixel;
        float up = wave.At(moment) * room;
        // Once round in each period of time, not of the picture: the waves go along with the sound.
        if (waves) up *= static_cast<float>(std::cos(std::fmod(moment, period) / period * 2 * std::numbers::pi));
        line_[i] = base - up;
    }
    Widen(line_, pen, &solid_);
    if (seam > 0) Widen(line_, pen + seam, &seam_);
    if (look.style != WaveStyle::Filled) return;
    // Standing on the bottom, it reaches down as far as the line does where there is silence: one straight edge.
    const float bottom = look.mirrored ? middle : base + pen;
    for (int i = 0; i < places; ++i) {
        pale_[i] = {line_[i], bottom};
        if (seam > 0) seam_[i].to = std::max(seam_[i].to, bottom + seam);
    }
}

void WavePicture::TraceBars(const Wave& wave, const WaveLook& look, float scale, int width, int height) {
    const double cellsPerPixel = kCellsPerSecond / (kDipsPerSecond * scale);
    const float bar = BarWidth(look, scale), gap = GapWidth(look, scale);
    const double pitch = bar + gap;
    const float radius = bar / 2, seam = look.seam > 0 ? std::min(kSeamWidth * scale, gap / 2) : 0;
    const float middle = height / 2.0f, base = look.mirrored ? middle : height - seam - radius;
    const float room = std::max(0.0f, base - seam - radius);
    std::fill(solid_.begin(), solid_.end(), Stretch{0, 0});
    std::fill(seam_.begin(), seam_.end(), Stretch{0, 0});
    // Bar n is for the time from n to n + 1 pitches. It grows while that time passes, and then stays as it is.
    const double edge = wave.Edge() / cellsPerPixel;
    const double left = edge - width;  // of the picture, in pixels since the beginning of the sound
    const int64_t last = static_cast<int64_t>(std::floor((edge + seam) / pitch));
    for (int64_t n = static_cast<int64_t>(std::floor(left / pitch)) - 1; n <= last; ++n) {
        const double from = static_cast<double>(n) * pitch;
        const float up = wave.Most(from * cellsPerPixel, (from + pitch) * cellsPerPixel) * room;
        const float x = static_cast<float>(from - left + pitch / 2);
        const auto draw = [&](std::vector<Stretch>& out, float r) {
            const int a = std::max(0, static_cast<int>(std::ceil((x - r) * kAcross - 0.5f)));
            const int b = std::min(static_cast<int>(out.size()), static_cast<int>(std::ceil((x + r) * kAcross - 0.5f)));
            for (int i = a; i < b; ++i) {
                const float dx = (i + 0.5f) / kAcross - x, round = std::sqrt(std::max(0.0f, r * r - dx * dx));
                out[i] = {base - up - round, (look.mirrored ? base + up : base) + round};
            }
        };
        draw(solid_, radius);
        if (seam > 0) draw(seam_, radius + seam);
    }
}

void WavePicture::Paint(const Wave& wave, const WaveLook& look, float scale, ui::Pixels& out) {
    const int width = out.width, height = out.height;
    if (width <= 0 || height <= 0) return;
    const size_t places = static_cast<size_t>(width) * kAcross;
    line_.resize(places);
    for (auto* v : {&solid_, &pale_, &seam_}) v->resize(places);
    for (auto* v : {&solidIn_, &paleIn_, &seamIn_}) v->resize(static_cast<size_t>(height));

    const bool filled = look.style == WaveStyle::Filled, seamed = look.seam > 0;
    if (look.style == WaveStyle::Bars) TraceBars(wave, look, scale, width, height);
    else TraceCurve(wave, look, scale, width, height);

    const bool reflect = filled && look.mirrored;  // the curve is the upper half
    const float fadeOut = std::min(kFadeOut * scale, kMostFadeOut * width), fadeIn = kFadeIn * scale;
    constexpr float kWeight = 1.0f / kAcross;
    for (int x = 0; x < width; ++x) {
        for (auto* v : {&solidIn_, &paleIn_, &seamIn_}) std::fill(v->begin(), v->end(), 0.0f);
        for (int i = x * kAcross; i < (x + 1) * kAcross; ++i) {
            const auto cover = [&](std::vector<float>& pixels, Stretch s) {
                if (!reflect) return Cover(pixels, s.from, s.to, kWeight);
                // Both halves meet in the middle. Where they reach into each other, it counts once.
                const float middle = height / 2.0f;
                s.to = std::min(s.to, middle);
                Cover(pixels, s.from, s.to, kWeight);
                Cover(pixels, height - s.to, height - s.from, kWeight);
            };
            cover(solidIn_, solid_[i]);
            if (filled) cover(paleIn_, pale_[i]);
            if (seamed) cover(seamIn_, seam_[i]);
        }
        const float shown = look.moves ? SmoothStep((x + 0.5f) / fadeOut) * SmoothStep((width - x - 0.5f) / fadeIn) : 1;
        uint32_t* pixel = out.data.data() + x;
        for (int y = 0; y < height; ++y, pixel += width) {
            const float solid = std::min(solidIn_[y], 1.0f);
            const float ink = (solid + (1 - solid) * std::min(paleIn_[y], 1.0f) * kPale) * look.ink.a * shown;
            const float dark = std::min(seamIn_[y], 1.0f) * look.seam * shown * (1 - ink);
            if (ink + dark <= 0) {
                *pixel = 0;
                continue;
            }
            *pixel = Byte(ink + dark) << 24 | Byte(look.ink.r * ink) << 16 | Byte(look.ink.g * ink) << 8 | Byte(look.ink.b * ink);
        }
    }
}

}  // namespace mixbar::widgets
