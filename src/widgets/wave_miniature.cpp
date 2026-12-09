#include "widgets/wave_miniature.h"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>
#include <vector>

#include "ui/canvas.h"
#include "widgets/wave.h"
#include "widgets/wave_picture.h"

namespace mixbar::widgets {

namespace {

// How high it is at `x` DIPs from the left of a picture this wide: a few words, each with its syllables. Whole ones, so
// that it begins and ends with the picture.
float HeightAt(float x, float width) {
    constexpr float kWord = 66, kPi = std::numbers::pi_v<float>;
    const float words = std::max(1.0f, std::round(width / kWord)), at = x / width;
    const float word = std::pow(std::abs(std::sin(kPi * words * at)), 0.8f), syllables = 0.68f + 0.32f * std::cos(2 * kPi * (x - width / 2 + 5) / 23);
    const float joined = 0.12f * std::min(1.0f, 8 * std::min(at, 1 - at));  // one word runs into the next
    return joined + 0.84f * word * syllables;
}

}  // namespace

void WaveMiniature::SetWave(const WaveSettings& wave) {
    if (wave == wave_) return;
    wave_ = wave;
    pixels_.reset();
    Invalidate();
}

void WaveMiniature::Paint(ui::Canvas& canvas) {
    const float scale = canvas.Scale();
    const ui::Rect all = canvas.Snap(LocalBounds());
    int width = static_cast<int>(std::lround(all.w * scale));
    const int height = static_cast<int>(std::lround(all.h * scale));
    const ui::Color ink = wave_.accent ? ui::theme::Accent().bright : ui::White(1);
    const WaveLook look{.style = wave_.style, .ink = ink, .lineWidth = wave_.lineWidth, .mirrored = wave_.mirrored, .seam = 0, .moves = false};
    if (look.style == WaveStyle::Bars) {
        // As many whole ones as fit, in the middle.
        const int pitch = static_cast<int>(WavePicture::PitchOfBars(look, scale));
        width = width / pitch * pitch;
    }
    if (width <= 0 || height <= 0) return;
    if (!pixels_ || pixels_->width != width || pixels_->height != height || ink_ != ink) {
        const float dips = width / scale;
        const double cellsPerDip = kCellsPerSecond / kDipsPerSecond, edge = dips * cellsPerDip;
        std::vector<float> heights(static_cast<size_t>(std::ceil(edge)));
        for (size_t i = 0; i < heights.size(); ++i) heights[i] = HeightAt(static_cast<float>((i + 0.5) / cellsPerDip), dips);
        Wave wave(WavePicture::SecondsIn(dips) + 1);
        wave.SetSmoothing(wave_.smoothing);
        wave.Hold(heights, edge);
        auto pixels = std::make_shared<ui::Pixels>();
        pixels->width = width;
        pixels->height = height;
        pixels->data.resize(static_cast<size_t>(width) * height);
        WavePicture().Paint(wave, look, scale, *pixels);
        pixels_ = std::move(pixels);
        ink_ = ink;
    }
    const float w = width / scale;
    canvas.Image(pixels_, {canvas.Snap(all.x + (all.w - w) / 2), all.y, w, all.h});
}

}  // namespace mixbar::widgets
