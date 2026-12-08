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

// ---- What it says. Pure.

// What is being recorded and how much of it there is, or why nothing is.
struct ReplayDoes {
    bool recording = false;
    std::wstring title, text;
};
ReplayDoes WhatReplayDoes(const Replay::State& state);

// 「已录下 24 秒，满 30 秒后只留最新的」, 「始终保留最近 30 秒」.
std::wstring HeldWords(double held, double seconds);

// Why a recording may not be what the user expects; empty if there is nothing to say. `program` is the one being
// recorded, if it is one and is known, and `peak` the loudest sample held.
std::wstring ReplayWarning(const Replay::State& state, const audio::Program* program, float peak);

// Next to the button: what it would do now.
std::wstring SaveHint(const Replay::State& state);
// What it has done.
std::wstring SavedWords(const SavedReplay& saved);
// Why a file could not be saved, where it was to go, and how long what is held lasts: `seconds`, the length of the
// buffer. Empty if it was saved.
std::wstring SaveFailure(const SavedReplay& saved, double seconds);

// The lengths to choose from, in seconds: four, and the one in use if somebody has written another into
// settings.json.
std::vector<int> ReplayLengths(int now);

// The process to record for a program: one that is playing, or else any that has a session. Not `exited`.
// 0 if there is none.
DWORD ProcessOf(const audio::Listing& list, const std::wstring& program, DWORD exited);

}  // namespace mixbar
