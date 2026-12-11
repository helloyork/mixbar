// Controlling whatever is playing, for the sectors (media.play_pause, media.next and media.previous) and the
// panel (panels/media_panel.h) alike.
//
// settings.json: media.player is the program they control (a PlayerRef::id); without it, the one that
// Windows sends the media keys to.
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "features/feature.h"
#include "media/players.h"

namespace mixbar {

// Where the players are. An interface over media::Players, so that what is shown and sent can be tested on
// players made up for the purpose. UI thread only.
class PlayerSystem {
public:
    using Done = media::Players::Done;
    virtual ~PlayerSystem() = default;
    // See media::Players; the subscription lasts as long as what is returned.
    virtual std::shared_ptr<void> Subscribe(media::Detail detail, std::function<void(const media::State&)> changed) = 0;
    virtual const media::State& Now() const = 0;
    virtual void Choose(const std::wstring& id) = 0;
    virtual const std::wstring& Chosen() const = 0;
    // To the player named, or without one to the one chosen.
    virtual void Send(const media::PlayerRef* player, media::Command command, media::Milliseconds position, Done done) = 0;
    // What people call the program, which need not be running. `found` is called later.
    virtual void FindName(const std::wstring& id, std::function<void(const std::wstring& name)> found) = 0;
};
// `visible` as for media::Players.
std::shared_ptr<PlayerSystem> WindowsPlayers(std::function<bool(const std::wstring& id)> visible = {});

// The one choice of player Mixbar has, and the one way it tells players something: whatever does not work, a
// card says so on the monitor of `window`. Shared by the sectors and the panel. UI thread only.
class PlayerControl {
public:
    explicit PlayerControl(Services& services, std::shared_ptr<PlayerSystem> system = WindowsPlayers());

    [[nodiscard]] std::shared_ptr<void> Subscribe(media::Detail detail, std::function<void(const media::State&)> changed) {
        return system_->Subscribe(detail, std::move(changed));
    }
    const media::State& Now() const { return system_->Now(); }
    // The player that commands go to; null when there is none, or while nobody is subscribed.
    const media::Player* Current() const { return media::Target(Now(), Chosen()); }

    // media.player; empty for the one Windows picks.
    const std::wstring& Chosen() const { return system_->Chosen(); }
    void Choose(const std::wstring& id);
    void FindName(const std::wstring& id, std::function<void(const std::wstring&)> found) {
        system_->FindName(id, std::move(found));
    }

    // Does what the button for it said it would do (see PlayPauseFor), to the player it said it about, even if
    // that has changed in the meantime. Before anything is known, it goes by what the player is doing by then.
    void PlayPause(HWND window);
    // To the player that is chosen at that moment.
    void Send(media::Command command, HWND window) { SendTo(nullptr, command, window); }
    // `done` is told whether it worked, in either case.
    void SendTo(const media::PlayerRef* player, media::Command command, HWND window, media::Milliseconds position = {},
                std::function<void(bool worked)> done = {});

private:
    Services& services_;
    const std::shared_ptr<PlayerSystem> system_;
};

void RegisterMedia(Services& services, Actions& actions, std::shared_ptr<PlayerControl> players);

// How the play/pause sector looks: "Pause" or "Play", whichever it will do, and what is playing. `player` is
// the one it will do it to, or null when there is none or that is not known yet.
wheel::Item PlayPauseItem(const media::Player* player);

// The card for a command that did not work. None when it did: that can be heard.
std::optional<ui::Notice> MediaNotice(media::Command command, const media::Outcome& outcome);

}  // namespace mixbar
