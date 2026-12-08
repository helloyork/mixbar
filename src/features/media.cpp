#include "features/media.h"

namespace mixbar {

using media::Command;
using media::Outcome;

namespace {

constexpr wchar_t kPrevious = 0xE892, kNext = 0xE893, kPlay = 0xE768, kPause = 0xE769;

}  // namespace

wheel::Item PlayPauseItem(const media::Player* player) {
    wheel::Item item{L"播放暂停", kPlay};
    if (!player) return item;
    item.detail = media::NowPlaying(*player);
    switch (media::PlayPauseFor(player)) {
    case media::PlayPause::Pause:
        item.label = L"暂停";
        item.glyph = kPause;
        break;
    case media::PlayPause::Play: item.label = L"播放"; break;
    case media::PlayPause::Nothing: break;
    }
    return item;
}

std::optional<ui::Notice> MediaNotice(Command command, const Outcome& outcome) {
    if (outcome.kind == Outcome::Kind::Done) return std::nullopt;
    ui::Notice n;
    n.title = outcome.player.empty() ? L"媒体控制" : outcome.player;
    n.glyph = command == Command::Next ? kNext : command == Command::Previous ? kPrevious : kPlay;
    n.tone = ui::Notice::Tone::Quiet;
    switch (outcome.kind) {
    case Outcome::Kind::NoPlayer:
        n.text = outcome.player.empty() ? L"没有可以控制的播放器" : L"播放器没有打开，或没有可播放的内容";
        break;
    case Outcome::Kind::NotPossible:
        n.text = command == Command::Next       ? L"现在不能切到下一首"
                 : command == Command::Previous ? L"现在不能切到上一首"
                                                : L"现在不能播放或暂停";
        break;
    default: n.text = L"播放器没有响应";
    }
    return n;
}

namespace {

class MediaAction : public SectorAction {
protected:
    MediaAction(Services& services, std::shared_ptr<media::Players> players)
        : services_(services), players_(std::move(players)) {}

    // Tells the user when the command, or what it was chosen as, does not work.
    media::Players::Done Report(Command command, HWND foreground) {
        return [notices = &services_.notices, command, foreground](const Outcome& outcome) {
            if (auto notice = MediaNotice(command, outcome)) {
                notice->window = foreground;
                notices->Show(*notice);
            }
        };
    }

    Services& services_;
    const std::shared_ptr<media::Players> players_;
};

// Describe cannot wait for the players, and nothing may follow them while the wheel is closed. So the
// sector subscribes when the wheel first asks for it, says 「播放暂停」 until the answer is there, and
// lets go as the wheel closes. With the subscription goes everything that was known, so that the next
// opening does not begin with what was playing at the last one.
class TogglePlayback : public MediaAction {
public:
    TogglePlayback(Services& services, std::shared_ptr<media::Players> players)
        : MediaAction(services, std::move(players)) {}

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
        // What the sector said it would do, to the player it said it about, even if that has changed in the
        // meantime. Released before anything was known, it goes by what the player is doing by then.
        const media::Player* player = players_->Current();
        const media::PlayPause will = media::PlayPauseFor(player);
        const auto report = Report(Command::PlayPause, foreground);
        if (will == media::PlayPause::Nothing) players_->Send(Command::PlayPause, report);
        else players_->SendTo(player->ref, will == media::PlayPause::Pause ? Command::Pause : Command::Play, report);
        subscription_.Reset();
    }

    void Dismiss() override { subscription_.Reset(); }

private:
    media::Players::Subscription subscription_;
    wheel::Item shown_;
};

class Skip : public MediaAction {
public:
    Skip(Services& services, std::shared_ptr<media::Players> players, Command command)
        : MediaAction(services, std::move(players)), command_(command) {}

    wheel::Item Describe(HWND) override {
        return command_ == Command::Next ? wheel::Item{L"下一首", kNext} : wheel::Item{L"上一首", kPrevious};
    }
    void Run(HWND foreground) override { players_->Send(command_, Report(command_, foreground)); }

private:
    const Command command_;
};

}  // namespace

void RegisterMedia(Services& services, Actions& actions, std::shared_ptr<media::Players> players) {
    players->Choose(services.settings.Root()[L"media"][L"player"].AsString());
    actions.Add(L"media.play_pause", std::make_unique<TogglePlayback>(services, players));
    actions.Add(L"media.next", std::make_unique<Skip>(services, players, Command::Next));
    actions.Add(L"media.previous", std::make_unique<Skip>(services, players, Command::Previous));
}

}  // namespace mixbar
