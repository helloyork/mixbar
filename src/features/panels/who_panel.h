// Sound history: the last minute as tracks, one for each program that was heard, and the sector that leads to it.
//
// It records from being opened to being closed, and what was before that nobody knows: that part of the minute is
// drawn as unknown, not as silent.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "audio/activity.h"
#include "features/feature.h"
#include "features/panels/listening.h"
#include "overlay/panel.h"

namespace mixbar {

void RegisterWho(Services& services, Actions& actions, Panels& panels, std::shared_ptr<Listening> listening);

// The panel by itself, for pictures and tests.
std::unique_ptr<Panel> MakeWhoPanel(Services& services, std::shared_ptr<Listening> listening);

// ---- What it says and where it draws. Pure. Times are in ms, as in activity.h.

// Under the name of a program, about its last sound: "12 s ago", "Playing now".
std::wstring WhenHeard(const audio::Sound& last, double now);

// The tip of a sound: "14:26:28, lasted 0.3 s", "Since 14:25:57" while it goes on. One that was there when recording began
// may have been longer, and says "at least". `clock` says what time on the clock a moment was.
std::wstring AboutSound(const audio::Sound& sound, double recordingSince, const std::function<std::wstring(double at)>& clock);

wheel::Item WhoSector(bool recording, const audio::ActivitySnapshot& heard);

// The last minute on a strip so many pixels wide, now at its right edge. Time moves on by whole pixels, and all
// strips of a width move at the same moment. A time always falls on the same pixel of an endless strip of which
// this is the end, so what is on it keeps its width and its distances as it goes by.
struct MinuteStrip {
    static constexpr double kSpan = 60000;
    int pixels = 0;

    double PerPixel() const { return kSpan / pixels; }
    int X(double at, double now) const;        // from the left; `pixels` for now
    double UntilItMoves(double now) const;     // ms
    // How much of it, from the left, was before recording began.
    int Unknown(double recordingSince, double now) const;

    struct Mark {
        int x = 0, w = 0;  // pixels
        size_t sound = 0;  // which of them it stands for
        bool operator==(const Mark&) const = default;
    };
    // However short, a sound is `least` pixels wide, but does not run into the next.
    std::vector<Mark> Marks(const std::vector<audio::Sound>& sounds, double now, int least) const;
};

// The last of these, or null: the one sound in the accent colour. `heard` is what it is the last of.
const audio::Sound* LatestSound(const audio::ActivitySnapshot& heard);

}  // namespace mixbar
