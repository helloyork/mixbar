#include "features/mute.h"

#include <algorithm>

#include "core/log.h"
#include "core/tr.h"

namespace mixbar {

namespace {

// Segoe Fluent Icons.
constexpr wchar_t kMute = 0xE74F, kVolume = 0xE767, kSilent = 0xE992;  // Mute, Volume, Volume0

bool AllMuted(const audio::Listing& l, const std::vector<size_t>& which) {
    return !which.empty() && std::all_of(which.begin(), which.end(), [&](size_t i) { return l.sessions[i].muted; });
}

class MuteForeground : public SectorAction {
public:
    MuteForeground(Services& services, std::shared_ptr<audio::Sessions> sessions)
        : services_(services), sessions_(std::move(sessions)) {}

    // Whether the program is muted takes longer to find out than a sector may take to answer, so the
    // sector first shows what it does when nothing is muted, and the wheel asks again when the answer is
    // there, which is a few milliseconds into its fading in.
    wheel::Item Describe(HWND foreground) override {
        if (foreground && foreground != window_) LookUp(foreground);
        if (foreground && muted_) return {Tr(Str::Unmute), kMute, true};
        return {Tr(Str::MuteApp), kMute};
    }

    void Run(HWND foreground) override {
        Dismiss();
        sessions_->Read(foreground, [this, alive = std::weak_ptr<int>(alive_), foreground](const audio::Listing& l) {
            if (!alive.expired()) Toggle(foreground, l);
        });
    }

    // The wheel has closed. What was found out, or is still being found out, was about that opening: by
    // the next one the user may have changed it, even for the same window.
    void Dismiss() override {
        ++question_;
        window_ = nullptr;
        muted_ = false;
    }

private:
    void LookUp(HWND window) {
        Dismiss();
        window_ = window;
        sessions_->Read(window, [this, alive = std::weak_ptr<int>(alive_), question = question_](const audio::Listing& l) {
            if (alive.expired() || question != question_) return;  // the wheel closed, or is open over another window
            muted_ = AllMuted(l, audio::SessionsOf(l.front, l.sessions));
            if (muted_) services_.sectorsChanged();
        });
    }

    void Toggle(HWND window, const audio::Listing& before) {
        const audio::Target target = before.front;
        if (!target) {
            Log(L"mute: no program in front (%ls)", DescribeWindow(window).c_str());
            services_.notices.Show({Tr(Str::NoAppInFront), L"", {}, kSilent, ui::Notice::Tone::Quiet, window});
            return;
        }
        const std::vector<size_t> which = audio::SessionsOf(target, before.sessions);
        if (which.empty()) {
            Log(L"mute: %ls (pid %u) has no session, %zu in all", target.path.c_str(), target.pid, before.sessions.size());
            services_.notices.Show({target.name, Tr(Str::NotUsingAudio), target.path, kSilent, ui::Notice::Tone::Quiet, window});
            return;
        }
        // A program that is partly muted is muted first.
        const bool mute = !AllMuted(before, which);
        std::vector<audio::Change> changes;
        for (size_t i : which) changes.push_back({before.sessions[i].instance, mute, {}});
        sessions_->Apply(std::move(changes), [this, alive = std::weak_ptr<int>(alive_), target, mute, window](const audio::Listing& l) {
            if (alive.expired()) return;
            const std::vector<size_t> now = audio::SessionsOf(target, l.sessions);
            const bool done = std::all_of(now.begin(), now.end(), [&](size_t i) { return l.sessions[i].muted == mute; });
            if (!done)
                services_.notices.Show({target.name, Tr(mute ? Str::CouldNotMute : Str::CouldNotUnmute), target.path, kSilent,
                                        ui::Notice::Tone::Quiet, window});
            else if (mute)
                services_.notices.Show({target.name, Tr(Str::Muted), target.path, kMute, ui::Notice::Tone::Off, window});
            else
                services_.notices.Show({target.name, Tr(Str::Unmuted), target.path, kVolume, ui::Notice::Tone::Plain, window});
            Log(L"mute=%d %ls (pid %u): %zu sessions%ls", mute, target.path.c_str(), target.pid, now.size(),
                done ? L"" : L", not all of them changed");
        });
    }

    Services& services_;
    std::shared_ptr<audio::Sessions> sessions_;
    std::shared_ptr<int> alive_ = std::make_shared<int>();
    // For the opening of the wheel that is going on: the window asked about and what is known of it.
    HWND window_ = nullptr;
    bool muted_ = false;
    int question_ = 0;
};

}  // namespace

void RegisterMute(Services& services, Actions& actions, std::shared_ptr<audio::Sessions> sessions) {
    actions.Add(L"mute.foreground", std::make_unique<MuteForeground>(services, std::move(sessions)));
}

}  // namespace mixbar
