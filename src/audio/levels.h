// What the meters of the sessions show, followed closely enough to say what was heard when.
//
// Sessions::SubscribeLevels delivers it, activity.h makes sense of it. Nothing in here calls Windows
// except the clock.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace mixbar::audio {

// Milliseconds since the computer started. The same in every process; goes on while the computer sleeps.
double MeterClock();

// A session's meter shows the loudest sample of the last tenth of a second, so it stays up for this long
// after a sound has ended. Measured on Windows 11; the documentation only speaks of "the device period".
inline constexpr double kMeterHoldMs = 100;

// What is softer than this (-70 dBFS) counts as silence. The dither of a 16-bit stream that plays nothing
// reaches about -84 dBFS.
inline constexpr float kAudible = 0.000316f;

// Whose sound it is. Never changes once made, so it stays good when the program has exited.
struct Source {
    std::wstring program;  // Program::key: the same when the program runs again
    std::wstring name;     // "Google Chrome", "System sounds"
    std::wstring path;     // the executable, for its icon; empty for the system sounds
    bool system = false;
};

struct Level {
    double at = 0;  // MeterClock()
    // The peak of the session times its volume, 0 to 1. Nothing is heard of a session that is muted, or whose
    // device is. The volume of the device is left out: people set it so that full scale is as loud as they
    // want it from these headphones or speakers.
    float heard = 0;
    // With `heard` 0: the stream was stopped or muted, or its program ended, so the sound went on until now.
    // Otherwise the program fell silent by itself, kMeterHoldMs before its meter did.
    bool cut = false;
};

// The levels of one session, in order of time: while it is audible, then one of 0 when it no longer is.
struct Track {
    uint32_t session = 0;  // a number of its own for as long as the subscription lasts
    std::shared_ptr<const Source> source;
    std::vector<Level> levels;
};
using Levels = std::vector<Track>;

// Follows the meter of one session and writes down what is worth telling.
class MeterFollower {
public:
    // `running` is whether the stream plays and may be heard: not stopped, muted or gone.
    void Read(double at, float heard, bool running, std::vector<Level>& out);
    bool Audible() const { return audible_; }

private:
    bool audible_ = false;
    double stopped_ = -1e9;  // when the stream was last cut off
};

}  // namespace mixbar::audio
