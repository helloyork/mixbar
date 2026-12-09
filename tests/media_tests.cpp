// What follows from the state of the media players: which one is meant, what play/pause does, where in
// the piece it is, and what the sector and the notices say.
#include "check.h"
#include "fake_players.h"
#include "fake_sessions.h"
#include "features/media.h"

using namespace mixbar;
using namespace mixbar::media;
using namespace std::chrono_literals;

namespace {

Player Make(const wchar_t* id, Playback playback, int nth = 0) {
    Player p;
    p.ref = {id, nth};
    p.name = std::wstring(id) + L" name";
    p.playback = playback;
    p.can.play = playback != Playback::Playing;
    p.can.pause = playback == Playback::Playing;
    return p;
}

State Of(std::vector<Player> players, int system) {
    State s;
    s.known = true;
    s.players = std::move(players);
    s.system = system;
    return s;
}

std::wstring IdOf(const Player* p) { return p ? p->ref.id : L"(none)"; }

}  // namespace

TEST(MediaTargetIsTheOneWindowsNames) {
    const State s = Of({Make(L"a", Playback::Playing), Make(L"b", Playback::Paused)}, 1);
    CHECK(IdOf(Target(s, L"")) == L"b");  // even if another one is playing: so do the media keys
    CHECK(Target(State{}, L"") == nullptr);
    CHECK(Target(Of({}, -1), L"") == nullptr);
}

TEST(MediaTargetWithoutAWordFromWindowsIsWhoPlays) {
    CHECK(IdOf(Target(Of({Make(L"a", Playback::Paused), Make(L"b", Playback::Playing)}, -1), L"")) == L"b");
    CHECK(IdOf(Target(Of({Make(L"a", Playback::Paused), Make(L"b", Playback::Stopped)}, -1), L"")) == L"a");
    CHECK(IdOf(Target(Of({Make(L"a", Playback::Paused)}, 5), L"")) == L"a");  // an index that points nowhere
}

TEST(MediaChosenPlayerIsMeantOrNobody) {
    const State s = Of({Make(L"a", Playback::Playing), Make(L"b", Playback::Paused)}, 0);
    CHECK(IdOf(Target(s, L"b")) == L"b");
    CHECK(Target(s, L"closed") == nullptr);
    // Of two pieces in one program, the one that plays.
    const State two = Of({Make(L"b", Playback::Paused, 0), Make(L"b", Playback::Playing, 1)}, 0);
    CHECK(Target(two, L"b") && Target(two, L"b")->ref.nth == 1);
    const State quiet = Of({Make(L"b", Playback::Paused, 0), Make(L"b", Playback::Paused, 1)}, 1);
    CHECK(Target(quiet, L"b") && Target(quiet, L"b")->ref.nth == 0);
}

TEST(MediaPlayPauseGoesByStateAndAbility) {
    CHECK(PlayPauseFor(nullptr) == PlayPause::Nothing);
    Player p = Make(L"a", Playback::Playing);
    CHECK(PlayPauseFor(&p) == PlayPause::Pause);
    p = Make(L"a", Playback::Paused);
    CHECK(PlayPauseFor(&p) == PlayPause::Play);
    p = Make(L"a", Playback::Stopped);
    CHECK(PlayPauseFor(&p) == PlayPause::Play);

    // A player with nothing but a toggle.
    p.can = {};
    p.can.toggle = true;
    CHECK(PlayPauseFor(&p) == PlayPause::Play);
    p.playback = Playback::Playing;
    CHECK(PlayPauseFor(&p) == PlayPause::Pause);

    // A broadcast that cannot be paused: Play would not do anything either.
    p.can = {};
    p.can.play = true;
    CHECK(PlayPauseFor(&p) == PlayPause::Nothing);

    // Between two pieces it is about to play, so the thing to do is to stop it; if it can only be started, start it.
    p.playback = Playback::Changing;
    CHECK(PlayPauseFor(&p) == PlayPause::Play);
    p.can.pause = true;
    CHECK(PlayPauseFor(&p) == PlayPause::Pause);
}

TEST(MediaAcceptsWhatThePlayerAllows) {
    Player p = Make(L"a", Playback::Playing);
    CHECK(Accepts(p, Command::PlayPause) && Accepts(p, Command::Pause));
    CHECK(!Accepts(p, Command::Play) && !Accepts(p, Command::Next) && !Accepts(p, Command::Previous) && !Accepts(p, Command::Seek));
    p.can.next = p.can.previous = p.can.seek = true;
    CHECK(Accepts(p, Command::Next) && Accepts(p, Command::Previous) && Accepts(p, Command::Seek));
    // A toggle stands in for Pause while playing, never for a Play that would pause.
    p.can = {};
    p.can.toggle = true;
    CHECK(Accepts(p, Command::Pause) && !Accepts(p, Command::Play));
    p.playback = Playback::Paused;
    CHECK(!Accepts(p, Command::Pause) && Accepts(p, Command::Play));
}

TEST(MediaPositionMovesOnWhilePlaying) {
    const Clock::time_point start = Clock::time_point{} + 1000000h;
    Player p = Make(L"a", Playback::Playing);
    p.position = 30s;
    p.duration = 200s;
    p.asOf = start;
    CHECK(PositionAt(p, start) == 30s);
    CHECK(PositionAt(p, start + 10s) == 40s);
    p.rate = 1.5;
    CHECK(PositionAt(p, start + 10s) == 45s);
    CHECK(PositionAt(p, start + 1h) == 200s);  // not beyond the end
    p.rate = -10;
    CHECK(PositionAt(p, start + 10s) == 0s);  // rewinding: not before the beginning
    p.rate = 1;
    CHECK(PositionAt(p, start - 10s) == 30s);  // reported by a clock ahead of ours
    p.playback = Playback::Paused;
    CHECK(PositionAt(p, start + 10s) == 30s);
    // Nobody ever said when: it stays where it was reported.
    p.playback = Playback::Playing;
    p.asOf = {};
    CHECK(PositionAt(p, start) == 30s);
    // A live stream has no end to stop at; years of it are still not shown.
    p.duration = 0s;
    p.asOf = start - 100000h;
    CHECK(PositionAt(p, start) == 30s + 24h);
}

TEST(MediaPlayersCompareCoversByContent) {
    Player a = Make(L"a", Playback::Playing), b = a;
    CHECK(a == b);
    a.cover = std::make_shared<Cover>(Cover{1, 2, 3});
    CHECK(!(a == b));
    b.cover = std::make_shared<Cover>(Cover{1, 2, 3});
    CHECK(a == b);
    b.cover = std::make_shared<Cover>(Cover{1, 2, 4});
    CHECK(!(a == b));
}

TEST(MediaTextsPutTheTitleFirst) {
    Player p = Make(L"a", Playback::Playing);
    CHECK(NowPlaying(p) == L"a name");
    p.artist = L"艺术家";
    CHECK(NowPlaying(p) == L"艺术家");
    p.title = L"曲名";
    CHECK(NowPlaying(p) == L"曲名 - 艺术家");
    p.artist.clear();
    CHECK(NowPlaying(p) == L"曲名");
    CHECK(FormatTime(0ms) == L"0:00");
    CHECK(FormatTime(187999ms) == L"3:07");
    CHECK(FormatTime(3765s) == L"1:02:45");
    CHECK(FormatTime(-5s) == L"0:00");
}

TEST(MediaSectorSaysWhatItWillDo) {
    const wheel::Item unknown = PlayPauseItem(nullptr);
    CHECK(unknown.label == L"播放/暂停" && unknown.detail.empty() && unknown.glyph);
    Player p = Make(L"a", Playback::Playing);
    p.title = L"曲名";
    const wheel::Item playing = PlayPauseItem(&p);
    CHECK(playing.label == L"暂停" && playing.detail == L"曲名" && playing.glyph != unknown.glyph && !playing.on);
    p = Make(L"a", Playback::Paused);
    CHECK(PlayPauseItem(&p).label == L"播放" && PlayPauseItem(&p).glyph == unknown.glyph);
    p.can = {};
    CHECK(PlayPauseItem(&p).label == L"播放/暂停");
}

TEST(MediaNoticesOnlyWhenItDidNotWork) {
    using K = Outcome::Kind;
    CHECK(!MediaNotice(Command::PlayPause, {K::Done, L"Spotify"}));
    const auto nobody = MediaNotice(Command::PlayPause, {K::NoPlayer, L""});
    CHECK(nobody && nobody->title == L"无媒体播放" && nobody->text.empty());
    CHECK(nobody->tone == ui::Notice::Tone::Quiet);
    const auto closed = MediaNotice(Command::Next, {K::NoPlayer, L"Spotify"});
    CHECK(closed && closed->title == L"Spotify" && closed->text == L"无媒体播放");
    CHECK(MediaNotice(Command::Next, {K::Refused, L""})->title == L"无响应");
    const auto next = MediaNotice(Command::Next, {K::NotPossible, L"Spotify"});
    const auto previous = MediaNotice(Command::Previous, {K::NotPossible, L"Spotify"});
    CHECK(next && previous && next->text != previous->text && next->glyph != previous->glyph);
    CHECK(MediaNotice(Command::Pause, {K::Refused, L"Spotify"}));
}

// ---- what the sectors and the panel share

TEST(MediaChoiceOfPlayerIsKeptAndObeyedAtOnce) {
    Store settings, state;
    FakeNotices notices;
    FakeShell shell;
    Services services{settings, state, notices, shell};
    settings.Section(L"media").Set(L"player", L"music");
    const auto system = std::make_shared<FakePlayers>();
    const auto players = std::make_shared<PlayerControl>(services, system);
    Actions actions;
    RegisterMedia(services, actions, players);
    CHECK(system->Chosen() == L"music");  // from the file

    SectorAction& toggle = *actions.Find(L"media.play_pause");
    toggle.Describe(nullptr);
    system->Set(Of({Make(L"video", Playback::Playing), Make(L"music", Playback::Paused)}, 0));
    CHECK(toggle.Describe(nullptr).label == L"播放");
    players->Choose(L"");
    CHECK(!settings.Root()[L"media"].Find(L"player"));
    CHECK(toggle.Describe(nullptr).label == L"暂停");
    toggle.Run(nullptr);
    CHECK(system->sent.size() == 1 && system->sent[0].player->id == L"video" && system->sent[0].command == Command::Pause);
    CHECK(system->Subscribers() == 0);  // the wheel has closed
    players->Choose(L"music");
    CHECK(settings.Root()[L"media"][L"player"].AsString() == L"music" && system->Chosen() == L"music");
}

TEST(MediaFailuresAreReportedWhoeverAsked) {
    Store settings, state;
    FakeNotices notices;
    FakeShell shell;
    Services services{settings, state, notices, shell};
    const auto system = std::make_shared<FakePlayers>();
    PlayerControl players(services, system);
    std::vector<bool> worked;
    const PlayerRef ref{L"music", 0};
    const auto done = [&](bool ok) { worked.push_back(ok); };
    players.SendTo(&ref, Command::Seek, nullptr, 90s, done);
    players.SendTo(&ref, Command::Seek, nullptr, 95s, done);
    CHECK(system->sent.size() == 2 && system->sent[0].position == 90s);
    system->sent[0].done({Outcome::Kind::Done, L"Music"});
    CHECK(notices.shown.empty());
    system->sent[1].done({Outcome::Kind::NotPossible, L"Music"});
    CHECK(notices.shown.size() == 1 && notices.shown[0].text == L"无法调整进度");
    CHECK(worked == (std::vector<bool>{true, false}));
}
