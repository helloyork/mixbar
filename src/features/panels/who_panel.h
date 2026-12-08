// 「刚才是谁」: the last minute as a time line with a lane for each program that was heard, and the sector that
// leads to it.
//
// It records from being opened to being closed, and what was before that nobody knows: the panel says so in words
// and draws that part of the minute as unknown, not as silent.
#pragma once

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

// About the last sound of a program: 「12 秒前，响了 0.3 秒」, 「正在响，已 8 秒」.
std::wstring WhenHeard(const audio::Sound& last, double now, double recordingSince);

// In place of the lanes when there are none.
NoteWords NobodyHeard(double recordedMs, bool anyOutput);
// At the foot. `began` is the time on the clock recording began at; `shared` is Listening::Shared.
NoteWords WhoRecords(double recordedMs, const std::wstring& began, bool shared, bool anyOutput);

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

    struct Mark {
        int x = 0, w = 0;  // pixels
        float loud = 0;    // LoudnessShare of it, 0 to 1
        bool operator==(const Mark&) const = default;
    };
    // However short, a sound is `least` pixels wide, but does not run into the next.
    std::vector<Mark> Marks(const std::vector<audio::Sound>& sounds, double now, int least) const;
};

}  // namespace mixbar
