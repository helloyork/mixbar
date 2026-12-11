// Mixbar's mark, as geometry: five capsule bars of a waveform, symmetric about the middle row, with the middle and
// tallest one lit. tools/icon draws the icons from it and tools/banner the logo in the README's banner, so that both are
// the same drawing.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace mark {

constexpr int kBars = 5;
constexpr int kLit = 2;  // the middle bar, which is also the tallest

struct Bar {
    float x0, y0, x1, y1;
};
using Bars = std::array<Bar, kBars>;

// The drawing, in a 256-unit square: bars 32 wide and 16 apart, centred, of these heights.
constexpr float kWidth = 32, kGap = 16;
constexpr float kHeights[kBars] = {92, 160, 232, 128, 68};

// In colour the lit bar is in the accent and the others are grey. The colours are fixed: the mark does not follow the
// user's Windows accent colour.
constexpr uint32_t kLitColour = 0xC4624A;
constexpr uint32_t kRestColour = 0x8E9099;

// The drawing scaled to n px with the bar width, the gap and each bar's top rounded to whole pixels, so that all bars
// have one width and one pitch and the straight sides stay sharp; each bar is mirrored about the middle row. An odd
// pixel left over across goes to the left. n / 256 is a binary fraction for the icon sizes, so the products are exact
// and the halves round the same way every time.
inline Bars FromDrawing(int n) {
    const float k = n / 256.0f;
    const auto round = [](float v) { return std::floor(v + 0.5f); };
    const float w = round(kWidth * k), gap = round(kGap * k);
    const float x0 = std::ceil((n - (kBars * w + (kBars - 1) * gap)) / 2);
    Bars bars{};
    for (int i = 0; i < kBars; ++i) {
        const float x = x0 + i * (w + gap);
        const float top = round((128 - kHeights[i] / 2) * k);
        bars[i] = {x, top, x + w, n - top};
    }
    return bars;
}

}  // namespace mark
