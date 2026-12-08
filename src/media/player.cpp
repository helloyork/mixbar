#include "media/player.h"

#include <algorithm>
#include <cwchar>

namespace mixbar::media {

bool Player::operator==(const Player& o) const {
    const bool sameCover = cover == o.cover || (cover && o.cover && *cover == *o.cover);
    return sameCover && ref == o.ref && name == o.name && title == o.title && artist == o.artist && album == o.album &&
           playback == o.playback && can == o.can && position == o.position && duration == o.duration &&
           asOf == o.asOf && rate == o.rate;
}

const Player* Target(const State& state, const std::wstring& chosen) {
    const auto& all = state.players;
    const auto playing = [](const Player& p) { return p.playback == Playback::Playing; };
    if (!chosen.empty()) {
        const Player* found = nullptr;
        for (const Player& p : all) {
            if (p.ref.id != chosen) continue;
            if (playing(p)) return &p;
            if (!found) found = &p;
        }
        return found;
    }
    if (state.system >= 0 && state.system < static_cast<int>(all.size())) return &all[state.system];
    if (const auto it = std::find_if(all.begin(), all.end(), playing); it != all.end()) return &*it;
    return all.empty() ? nullptr : &all.front();
}

PlayPause PlayPauseFor(const Player* p) {
    if (!p) return PlayPause::Nothing;
    // While a piece is loading, the player is on its way to playing it: what people want then is to stop it.
    const bool running = p->playback == Playback::Playing || p->playback == Playback::Changing;
    if (running && (p->can.pause || p->can.toggle)) return PlayPause::Pause;
    if (p->playback != Playback::Playing && (p->can.play || p->can.toggle)) return PlayPause::Play;
    return PlayPause::Nothing;
}

bool Accepts(const Player& p, Command command) {
    switch (command) {
    case Command::PlayPause: return PlayPauseFor(&p) != PlayPause::Nothing;
    case Command::Play: return p.can.play || (p.can.toggle && p.playback != Playback::Playing);
    case Command::Pause: return p.can.pause || (p.can.toggle && p.playback == Playback::Playing);
    case Command::Next: return p.can.next;
    case Command::Previous: return p.can.previous;
    case Command::Seek: return p.can.seek;
    }
    return false;
}

Milliseconds PositionAt(const Player& p, Clock::time_point now) {
    Milliseconds at = p.position;
    // A report without a time, or from a clock ahead of ours, cannot be carried on from.
    if (p.playback == Playback::Playing && p.asOf != Clock::time_point{} && now > p.asOf) {
        const double elapsed = std::chrono::duration<double, std::milli>(now - p.asOf).count() * p.rate;
        // Without a duration nothing else would stop a report that is days old from adding days.
        const double limit = p.duration.count() > 0 ? static_cast<double>(p.duration.count()) : 24.0 * 3600 * 1000;
        at += Milliseconds(static_cast<int64_t>(std::clamp(elapsed, -limit, limit)));
    }
    if (p.duration.count() > 0) at = std::min(at, p.duration);
    return std::max(at, Milliseconds(0));
}

std::wstring NowPlaying(const Player& p) {
    if (p.title.empty() && p.artist.empty()) return p.name;
    if (p.title.empty()) return p.artist;
    return p.artist.empty() ? p.title : p.title + L" - " + p.artist;
}

std::wstring FormatTime(Milliseconds time) {
    const long long s = std::max<long long>(time.count(), 0) / 1000;
    wchar_t buf[32];
    if (s >= 3600) swprintf_s(buf, L"%lld:%02lld:%02lld", s / 3600, s / 60 % 60, s % 60);
    else swprintf_s(buf, L"%lld:%02lld", s / 60, s % 60);
    return buf;
}

}  // namespace mixbar::media
