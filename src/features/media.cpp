#include "features/media.h"

#include "audio/background.h"
#include "core/tr.h"
#include "core/ui_thread.h"
#include "media/app_name.h"

namespace mixbar {

using media::Command;
using media::Outcome;

namespace {

constexpr wchar_t kPrevious = 0xE892, kNext = 0xE893, kPlay = 0xE768, kPause = 0xE769;

}  // namespace

wheel::Item PlayPauseItem(const media::Player* player) {
    wheel::Item item{Tr(Str::PlayPause), kPlay};
    if (!player) return item;
    item.detail = media::NowPlaying(*player);
    switch (media::PlayPauseFor(player)) {
    case media::PlayPause::Pause:
        item.label = Tr(Str::Pause);
        item.glyph = kPause;
        break;
    case media::PlayPause::Play: item.label = Tr(Str::Play); break;
    case media::PlayPause::Nothing: break;
    }
    return item;
}

std::optional<ui::Notice> MediaNotice(Command command, const Outcome& outcome) {
    if (outcome.kind == Outcome::Kind::Done) return std::nullopt;
    ui::Notice n;
    n.title = outcome.player;
    n.glyph = command == Command::Next ? kNext : command == Command::Previous ? kPrevious : kPlay;
    n.tone = ui::Notice::Tone::Quiet;
    switch (outcome.kind) {
    case Outcome::Kind::NoPlayer:
        n.text = Tr(Str::NothingPlaying);
        break;
    case Outcome::Kind::NotPossible:
        n.text = Tr(command == Command::Next       ? Str::NoNextTrack
                    : command == Command::Previous ? Str::NoPreviousTrack
                    : command == Command::Seek     ? Str::CannotSeek
                    : command == Command::Play     ? Str::CannotPlay
                    : command == Command::Pause    ? Str::CannotPause
                                                   : Str::CannotPlayOrPause);
        break;
    default: n.text = Tr(Str::NotResponding);
    }
    if (n.title.empty()) n.title.swap(n.text);  // no player to name: what there is to say is the title
    return n;
}

// ---- The players, shared

namespace {

class WindowsSystem : public PlayerSystem {
public:
    explicit WindowsSystem(std::function<bool(const std::wstring&)> visible) : players_(std::move(visible)) {}

    std::shared_ptr<void> Subscribe(media::Detail detail, std::function<void(const media::State&)> changed) override {
        return std::make_shared<media::Players::Subscription>(players_.Subscribe(detail, std::move(changed)));
    }
    const media::State& Now() const override { return players_.Now(); }
    void Choose(const std::wstring& id) override { players_.Choose(id); }
    const std::wstring& Chosen() const override { return players_.Chosen(); }
    void Send(const media::PlayerRef* player, Command command, media::Milliseconds position, Done done) override {
        if (player) players_.SendTo(*player, command, std::move(done), position);
        else players_.Send(command, std::move(done), position);
    }
    void FindName(const std::wstring& id, std::function<void(const std::wstring&)> found) override {
        audio::RunInBackground([id, found = std::move(found)] {
            ui_thread::Post([name = media::AppName(id), found] { found(name); });
        });
    }

private:
    media::Players players_;
};

}  // namespace

std::shared_ptr<PlayerSystem> WindowsPlayers(std::function<bool(const std::wstring&)> visible) {
    return std::make_shared<WindowsSystem>(std::move(visible));
}

PlayerControl::PlayerControl(Services& services, std::shared_ptr<PlayerSystem> system)
    : services_(services), system_(std::move(system)) {
    system_->Choose(services_.settings.Root()[L"media"][L"player"].AsString());
}

void PlayerControl::Choose(const std::wstring& id) {
    if (id == Chosen()) return;
    system_->Choose(id);
    if (id.empty()) services_.settings.Section(L"media").Remove(L"player");
    else services_.settings.Section(L"media").Set(L"player", id);
    services_.settings.SaveSoon();
}

void PlayerControl::PlayPause(HWND window) {
    const media::Player* player = Current();
    const media::PlayPause will = media::PlayPauseFor(player);
    if (will == media::PlayPause::Nothing) return Send(Command::PlayPause, window);
    const media::PlayerRef ref = player->ref;
    SendTo(&ref, will == media::PlayPause::Pause ? Command::Pause : Command::Play, window);
}

void PlayerControl::SendTo(const media::PlayerRef* player, Command command, HWND window, media::Milliseconds position,
                           std::function<void(bool)> done) {
    system_->Send(player, command, position,
                  [notices = &services_.notices, command, window, done = std::move(done)](const Outcome& outcome) {
                      if (auto notice = MediaNotice(command, outcome)) {
                          notice->window = window;
                          notices->Show(*notice);
                      }
                      if (done) done(outcome.kind == Outcome::Kind::Done);
                  });
}

// ---- The sectors

namespace {

// Describe cannot wait for the players, and nothing may follow them while the wheel is closed. So the
// sector subscribes when the wheel first asks for it, says Play/pause until the answer is there, and
// lets go as the wheel closes. With the subscription goes everything that was known, so that the next
// opening does not begin with what was playing at the last one.
class TogglePlayback : public SectorAction {
public:
    TogglePlayback(Services& services, std::shared_ptr<PlayerControl> players)
        : services_(services), players_(std::move(players)) {}

    wheel::Item Describe(HWND) override {
        if (!subscription_)
            subscription_ = players_->Subscribe(media::Detail::Basic, [this](const media::State&) {
                // Players also report how far they have got, which the sector does not show.
                const wheel::Item now = PlayPauseItem(players_->Current());
                if (now.label != shown_.label || now.detail != shown_.detail) services_.sectorsChanged();
            });
        shown_ = PlayPauseItem(players_->Current());
        return shown_;
    }

    void Run(HWND foreground) override {
        players_->PlayPause(foreground);
        subscription_.reset();
    }

    void Dismiss() override { subscription_.reset(); }

private:
    Services& services_;
    const std::shared_ptr<PlayerControl> players_;
    std::shared_ptr<void> subscription_;
    wheel::Item shown_;
};

class Skip : public SectorAction {
public:
    Skip(std::shared_ptr<PlayerControl> players, Command command) : players_(std::move(players)), command_(command) {}

    wheel::Item Describe(HWND) override {
        return command_ == Command::Next ? wheel::Item{Tr(Str::Next), kNext} : wheel::Item{Tr(Str::Previous), kPrevious};
    }
    void Run(HWND foreground) override { players_->Send(command_, foreground); }

private:
    const std::shared_ptr<PlayerControl> players_;
    const Command command_;
};

}  // namespace

void RegisterMedia(Services& services, Actions& actions, std::shared_ptr<PlayerControl> players) {
    actions.Add(L"media.play_pause", std::make_unique<TogglePlayback>(services, players));
    actions.Add(L"media.next", std::make_unique<Skip>(players, Command::Next));
    actions.Add(L"media.previous", std::make_unique<Skip>(players, Command::Previous));
}

}  // namespace mixbar
