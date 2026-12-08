// The sector that silences everybody but the program in front, and gives it all back: `solo`.
//
// What it mutes and gives back is decided in solo_rules.h. This part carries it out: it keeps what has
// to be restored in state.json (written before anything is muted), listens to the sessions while Solo is
// on, and ends Solo when its program or Mixbar does.
//
// Windows remembers a mute by program, so a program that was muted and is not running when Solo ends
// would come back silent some day. Solo goes on listening for just those, also across restarts of
// Mixbar, until the last of them has been heard again.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "audio/sessions.h"
#include "features/feature.h"

namespace mixbar {

// Whether Solo is on and for whom, and a way to end it, for whoever shows it. It may outlive the sector, and
// then Solo is off. UI thread only.
class SoloStatus {
public:
    bool On() const { return on_; }
    const audio::Target& Target() const { return target_; }  // while it is on
    // As releasing on the sector does, with its card on the monitor of `window`. Nothing while it is off.
    void End(HWND window) {
        if (on_ && end_) end_(window);
    }
    // Calls `changed` when Solo goes on or off, or over to another process of its program, for as long as the
    // result is kept.
    [[nodiscard]] std::shared_ptr<void> Watch(std::function<void()> changed);

    // For the sector.
    void Set(bool on, const audio::Target& target);
    void SetEnd(std::function<void(HWND)> end) { end_ = std::move(end); }

private:
    bool on_ = false;
    audio::Target target_;
    std::function<void(HWND)> end_;
    std::vector<std::weak_ptr<std::function<void()>>> watchers_;
};

// `exists` tells whether an executable is still there; tests have executables of their own.
std::shared_ptr<SoloStatus> RegisterSolo(Services& services, Actions& actions, std::shared_ptr<audio::Sessions> sessions,
                                         std::function<bool(const std::wstring&)> exists = {});

}  // namespace mixbar
