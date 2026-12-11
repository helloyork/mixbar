// Replay buffer: while it is open, it keeps the last seconds of what the computer plays, or one program, and saves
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

// How much the buffer keeps, as Settings changes it: writes replay.seconds, and a buffer that runs, or waits for its
// program, follows at once and keeps what it holds, as much of it as fits. The panel shows the new length by itself.
void SetReplayLength(Store& settings, Replay& replay, int seconds);

// Whether the panel shows that it records: the line along its wave in the accent colour. For tests and tools that read
// the panel instead of looking at it; `view` is what the panel made, or anything round it.
bool ShowsRecording(ui::View& view);

// ---- What it says. Pure.

// In the middle of the wave: why nothing is recorded, or why nothing can be heard in what is. Empty while there is
// nothing to say, which is nearly always.
struct ReplayStatus {
    bool recording = false;
    std::wstring text, tip;
};
// `program` is the one being recorded, if it is one and is known; `silent`: there is nothing to hear in what is held.
ReplayStatus WhatReplayDoes(const Replay::State& state, const audio::Program* program, bool silent);

// On the button: what it would save now. Nothing while nothing can be recorded, so that the button is grey whenever
// the wave says why it does not record.
struct SaveOffer {
    bool possible = false;
    std::wstring text;
};
SaveOffer WhatCanBeSaved(const Replay::State& state, bool silent);

// The lengths Settings offers, in seconds: four, and the one in use if somebody has written another into settings.json.
std::vector<int> ReplayLengths(int now);

}  // namespace mixbar
