// Paints a Wave: as a line, a filled shape or bars.
//
// It works out the pixels itself instead of having Direct2D draw a path. Every style is a few vertical stretches in
// each column of pixels, so that is little work, and the edges come out exactly as soft as they have to be for a
// shape that moves by parts of a pixel from one picture to the next.
//
// Everything is tied to moments of the sound, never to columns of the picture: between two pictures the same shape
// has moved to the left, and that is the only difference.
//
// Pure: memory in, memory out.
#pragma once

#include <vector>

#include "ui/pixels.h"
#include "ui/theme.h"
#include "widgets/wave.h"

namespace mixbar::widgets {

// How fast the picture moves, at every size: a wider widget shows more of the past, not the same faster.
inline constexpr float kDipsPerSecond = 60;

enum class WaveStyle { Line, Filled, Bars };

struct WaveLook {
    WaveStyle style = WaveStyle::Bars;
    ui::Color ink = ui::White(1);
    float lineWidth = 2.5f;  // DIPs: of the line, of the outline of the filled shape, of a bar
    bool mirrored = true;    // the same upwards and downwards from the middle; otherwise it stands on the bottom edge
    // A dark seam round the shape, 0 to 1, without which it cannot be seen on a white window. Not needed on a background.
    float seam = 0.4f;
    bool moves = true;       // the past goes out of the picture gently; a still picture is as clear at both edges
};

class WavePicture {
public:
    // Paints the sound up to wave.Edge() into `out`, whose size is the picture's, in pixels of `scale` to a DIP.
    // Allocates nothing once it has painted at this size.
    void Paint(const Wave& wave, const WaveLook& look, float scale, ui::Pixels& out);

    // From one bar to the next, in pixels: a whole number.
    static float PitchOfBars(const WaveLook& look, float scale);
    // The seconds that a picture of this width shows.
    static double SecondsIn(float dips) { return dips / kDipsPerSecond; }

private:
    struct Stretch {
        float from, to;  // pixels from the top
    };

    void TraceCurve(const Wave& wave, const WaveLook& look, float scale, int width, int height);
    void TraceBars(const Wave& wave, const WaveLook& look, float scale, int width, int height);
    static void Widen(const std::vector<float>& line, float radius, std::vector<Stretch>* out);

    // Each column of pixels is looked at in so many places.
    static constexpr int kAcross = 4;

    std::vector<float> line_;                        // the curve, from the top, at each of those places
    std::vector<Stretch> solid_, pale_, seam_;       // what is covered there
    std::vector<float> solidIn_, paleIn_, seamIn_;   // how much of each pixel of one column is
};

}  // namespace mixbar::widgets
