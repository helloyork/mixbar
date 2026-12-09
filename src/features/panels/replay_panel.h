// 「回放缓冲」: while it is open, it keeps the last seconds of what the computer plays, or one program, and saves
// them when asked to. The panel is the only thing that turns the buffer on: what is recorded can be seen on it.
//
// A program is recorded by its process, so the panel looks after what happens when that exits: what is held stays,
// and recording goes on by itself when the program plays again. Until then nothing is recorded any more once only
// silence is held, and the panel waits to be told.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "audio/sessions.h"
#include "features/feature.h"
#include "features/panels/listening.h"
#include "features/replay.h"
#include "overlay/panel.h"

namespace mixbar {

void RegisterReplayPanel(Services& services, Panels& panels, std::shared_ptr<Replay> replay,
                         std::shared_ptr<audio::Sessions> sessions);

// What it needs of Windows. Tests and pictures bring their own.
struct ReplayOutside {
    // Whether there is such a file. Answers later, on the UI thread.
    std::function<void(const std::wstring& path, std::function<void(bool there)> done)> find;
    // Opens its folder with the file selected.
    std::function<void(const std::wstring& path)> reveal;
    // Calls `then` on the UI thread once, after this time, unless what is returned has gone by then.
    std::function<std::unique_ptr<audio::Subscription>(double seconds, std::function<void()> then)> after;
    std::function<double()> clock;  // seconds since 1970

    static ReplayOutside Real();
};

// The panel by itself.
std::unique_ptr<Panel> MakeReplayPanel(Services& services, std::shared_ptr<Replay> replay, std::shared_ptr<audio::Sessions> sessions,
                                       ReplayOutside outside = ReplayOutside::Real());

// ---- What it says and where things are. Pure.

// In the middle of the wave: why nothing is recorded, or why nothing can be heard in what is. Empty while there is
// nothing to say, which is nearly always.
struct ReplayStatus {
    bool recording = false;
    std::wstring text, tip;
};
// `program` is the one being recorded, if it is one and is known; `silent`: there is nothing to hear in what is held.
ReplayStatus WhatReplayDoes(const Replay::State& state, const audio::Program* program, bool silent);

// On the button: what it would save now.
struct SaveOffer {
    bool possible = false;
    std::wstring text;
};
SaveOffer WhatCanBeSaved(const Replay::State& state, bool silent);

// The lengths to choose from, in seconds: four, and the one in use if somebody has written another into
// settings.json.
std::vector<int> ReplayLengths(int now);

// From the top: the wave, the button and the list below it, which has room for `rows` rows. The more height there
// is, the higher the wave and the longer the list, which never has more room than it could need: for the `files` there
// are and one more, so that the button stays where it is when that comes.
struct ReplayPlaces {
    float wave = 0, button = 0, list = 0;
    int rows = 0;
    bool operator==(const ReplayPlaces&) const = default;
};
ReplayPlaces PlaceReplay(float height, int files);

}  // namespace mixbar
