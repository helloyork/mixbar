// What the user has chosen for one waveform, as it stands in state.json:
//
//   { "program": "", "programName": "", "style": "bars", "colour": "accent", "lineWidth": 2.5, "smoothing": 0.4,
//     "mirrored": true, "fade": true }
#pragma once

#include <string>

#include "core/json.h"
#include "widgets/wave_picture.h"

namespace mixbar::widgets {

struct WaveSettings {
    static constexpr float kLeastLine = 1, kMostLine = 8;  // DIPs

    // Whose sound: audio::Program::key, or empty for everything that plays. The name is for while it is not running.
    std::wstring program, programName;
    WaveStyle style = WaveStyle::Bars;
    bool accent = true;  // in the system's accent colour, otherwise white
    float lineWidth = 2.5f;
    float smoothing = 0.4f;  // Wave::SetSmoothing
    bool mirrored = true;
    bool fade = true;  // away while there is silence

    bool operator==(const WaveSettings&) const = default;
};

// The default for what is missing or makes no sense.
WaveSettings LoadWave(const json::Value& settings);
// Writes them into `settings`. What else is in there stays.
json::Value SaveWave(const WaveSettings& wave, json::Value settings = json::Value::Object());

}  // namespace mixbar::widgets
