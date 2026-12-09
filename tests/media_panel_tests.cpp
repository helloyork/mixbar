#include "features/panels/media_panel.h"

#include <cmath>

#include "check.h"
#include "fake_players.h"
#include "panel_stage.h"
#include "posted.h"
#include "ui/picture.h"

using namespace mixbar;
using namespace std::chrono_literals;
using media::Command;
using media::Playback;
using media::Player;

namespace {

struct Bench {
    ~Bench() { stage = nullptr; }

    media::Clock::time_point Time() const {
        return media::Clock::time_point(std::chrono::hours(500000)) +
               std::chrono::round<media::Milliseconds>(std::chrono::duration<double>(stage ? stage->time : 1.0));
    }
    Player Music(Playback playback = Playback::Playing) const {
        Player p;
        p.ref = {L"Music.exe", 0};
        p.name = L"Music";
        p.title = L"海边的日落";
        p.artist = L"晨间电台";
        p.playback = playback;
        p.can = {true, true, true, true, true, true};
        p.duration = 200s;
        p.position = 50s;
        p.asOf = Time();
        return p;
    }
    Player Video() const {
        Player p = Music();
        p.ref = {L"Browser", 0};
        p.name = L"Browser";
        p.title = L"一段视频";
        p.artist = L"";
        return p;
    }
    void Set(std::vector<Player> list, int current = 0) {
        media::State s;
        s.system = list.empty() ? -1 : current;
        s.players = std::move(list);
        system->Set(std::move(s));
        stage->scene.Layout();
    }
    void Open() {
        stage = nullptr;
        if (!panel) panel = MakeMediaPanel(around.services, players, [this] { return Time(); });
        stage = std::make_unique<PanelStage>(*panel);
        system->Tell();
        stage->scene.Layout();
    }
    ui::View& Content() { return *stage->content; }
    ui::Slider& Seek() { return *FindView<ui::Slider>(Content()); }
    ui::Point Cap(float value) { return Seek().WindowBounds().Origin() + Seek().CapAt(value); }
    // The choice of player on the title bar, if it is there.
    ui::DropDown* Choice() { return stage->bar->Visible() ? FindView<ui::DropDown>(*stage->bar) : nullptr; }
    // Previous, play or pause, next.
    ui::IconButton& Button(int i) { return *FindViews<ui::IconButton>(Content())[i]; }
    // Opens the list of players, which has three lines, and takes the nth.
    void Choose(int n) {
        ui::DropDown& d = *Choice();
        stage->Click(d);
        const ui::Layer* list = stage->scene.Popup();
        CHECK(d.IsOpen() && list);
        if (!list) return;
        const ui::Rect r = list->Bounds();
        stage->Click(ui::Point{r.Center().x, r.y + r.h * (1 + 2 * n) / 6});
        stage->Run(0.3);
    }

    const UiThread ui;
    Surroundings around;
    std::shared_ptr<FakePlayers> system = std::make_shared<FakePlayers>();
    std::shared_ptr<PlayerControl> players = std::make_shared<PlayerControl>(around.services, system);
    std::unique_ptr<Panel> panel;
    std::unique_ptr<PanelStage> stage;
};

}  // namespace

TEST(MediaPanelPositionMovesEachSecondWhileItPlays) {
    Bench b;
    b.Open();
    b.Set({b.Music()});
    CHECK(Says(b.Content(), L"0:50") && Says(b.Content(), L"3:20") && std::fabs(b.Seek().Value() - 0.25f) < 0.001f);
    // Every second is shown, each once, and between them the panel does nothing.
    std::vector<std::wstring> seen;
    int work = 0;
    b.stage->Run(0.5);  // what moved when the panel came up has come to rest
    for (const double end = b.stage->time + 10; b.stage->time < end;) {
        b.stage->Step();
        const std::wstring now = Texts(*b.Seek().Parent())[0];
        if (seen.empty() || seen.back() != now) seen.push_back(now);
        work += b.stage->scene.NextTimer() == 0 || b.stage->scene.WantsFrame();
    }
    CHECK(seen.size() == 11 && seen.front() == L"0:50" && seen[1] == L"0:51" && seen.back() == L"1:00");
    CHECK(work <= 11);

    b.Set({b.Music(Playback::Paused)});
    b.stage->Run(0.5);
    CHECK(b.stage->scene.NextTimer() < 0 && !b.stage->scene.WantsFrame());
    b.stage->Run(3);
    CHECK(Says(b.Content(), L"0:50"));
}

TEST(MediaPanelFollowsThePlayersOnlyWhileItIsSeen) {
    Bench b;
    b.panel = MakeMediaPanel(b.around.services, b.players, [&b] { return b.Time(); });
    b.panel->Start();
    CHECK(b.system->Subscribers() == 0);
    b.panel->Stop();
    b.Open();
    b.Set({b.Music()});
    CHECK(b.system->Subscribers() == 1 && b.system->CoversWanted() && b.stage->scene.NextTimer() >= 0);
    b.stage->Hide();
    CHECK(b.system->Subscribers() == 0 && b.stage->scene.NextTimer() < 0);
}

TEST(MediaPanelSeeksWhereTheSliderIsLetGo) {
    Bench b;
    b.Open();
    b.Set({b.Music()});
    b.stage->scene.PointerDown(b.Cap(0.25f));
    b.stage->scene.PointerMove(b.Cap(0.5f));
    b.stage->Run(2);  // it plays on meanwhile, and the slider stays in the hand
    CHECK(b.system->sent.empty() && Says(b.Content(), L"1:40") && std::fabs(b.Seek().Value() - 0.5f) < 0.001f);
    b.stage->scene.PointerMove(b.Cap(0.7525f));
    CHECK(Says(b.Content(), L"2:30"));
    b.stage->scene.PointerUp(b.Cap(0.7525f));
    CHECK(b.system->sent.size() == 1 && b.system->sent[0].command == Command::Seek);
    CHECK(b.system->sent[0].player == media::PlayerRef(L"Music.exe", 0));
    CHECK(std::chrono::abs(b.system->sent[0].position - 150500ms) < 100ms);

    // Until the player says where it is, it is taken to be there: something else that changes does not take the
    // slider back, and time goes on.
    b.system->sent[0].done({media::Outcome::Kind::Done, L"Music"});
    Player p = b.system->Now().players[0];
    p.can.next = false;
    b.Set({p});
    CHECK(Says(b.Content(), L"2:30"));
    b.stage->Run(3);
    CHECK(Says(b.Content(), L"2:33"));
    p.position = 148s;  // a player that goes to the nearest place it can
    p.asOf = b.Time();
    b.Set({p});
    CHECK(Says(b.Content(), L"2:28"));
}

TEST(MediaPanelGoesBackWhenAPlayerDoesNotSeek) {
    Bench b;
    b.Open();
    b.Set({b.Music(Playback::Paused)});
    b.stage->Click(b.Cap(0.7525f));
    CHECK(b.system->sent.size() == 1 && Says(b.Content(), L"2:30"));
    b.system->sent[0].done({media::Outcome::Kind::Refused, L"Music"});
    b.stage->scene.Layout();
    CHECK(Says(b.Content(), L"0:50") && b.around.notices.shown.size() == 1);

    Player p = b.Music();
    p.can.seek = false;
    b.Set({p});
    b.stage->Click(b.Cap(0.75f));
    CHECK(b.system->sent.size() == 1 && !b.Seek().Enabled());
}

TEST(MediaPanelNextPieceUnderTheHandIsNotSoughtIn) {
    Bench b;
    b.Open();
    b.Set({b.Music()});
    b.stage->scene.PointerDown(b.Cap(0.25f));
    b.stage->scene.PointerMove(b.Cap(0.9f));
    Player next = b.Music();
    next.title = L"下一首";
    next.position = 0s;
    b.Set({next});
    CHECK(Says(b.Content(), L"下一首") && Says(b.Content(), L"0:00") && b.Seek().Enabled());
    b.stage->scene.PointerMove(b.Cap(0.95f));
    b.stage->scene.PointerUp(b.Cap(0.95f));
    CHECK(b.system->sent.empty());
    b.stage->Click(b.Cap(0.5f));  // and the next press is a new one
    CHECK(b.system->sent.size() == 1);
}

TEST(MediaPanelButtonsTellThePlayerThatIsShown) {
    Bench b;
    b.Open();
    b.Set({b.Video(), b.Music()}, 1);
    for (int i = 0; i < 3; ++i) b.stage->Click(b.Button(i));
    CHECK(b.system->sent.size() == 3);
    for (const FakePlayers::Sent& s : b.system->sent) CHECK(s.player && s.player->id == L"Music.exe");
    CHECK(b.system->sent[0].command == Command::Previous && b.system->sent[1].command == Command::Pause &&
          b.system->sent[2].command == Command::Next);

    Player p = b.Music();
    p.can = {};
    b.Set({p});
    for (int i = 0; i < 3; ++i) {
        CHECK(!b.Button(i).Enabled());
        b.stage->Click(b.Button(i));
    }
    CHECK(b.system->sent.size() == 3);
    p.can.next = true;
    b.Set({p});
    CHECK(b.Button(2).Enabled() && !b.Button(0).Enabled());
}

TEST(MediaPanelChoiceOfPlayerIsTheSectorsToo) {
    Bench b;
    Actions actions;
    RegisterMedia(b.around.services, actions, b.players);
    b.Open();
    b.Set({b.Music(), b.Video()}, 0);
    CHECK(Says(b.Content(), L"海边的日落") && b.Choice() && b.Choice()->Selected() == 0);
    b.Choose(1);  // 自动, Browser, Music
    CHECK(b.around.settings.Root()[L"media"][L"player"].AsString() == L"Browser" && Says(b.Content(), L"一段视频"));
    CHECK(b.system->Chosen() == L"Browser");
    actions.Find(L"media.next")->Run(nullptr);
    CHECK(b.system->sent.size() == 1);

    // It is closed. The choice stands, and the panel says so instead of showing another.
    b.Set({b.Music()});
    CHECK(Texts(b.Content()) == std::vector<std::wstring>{L"无媒体播放"});
    CHECK(b.Choice() && b.Choice()->Selected() == 1);
    b.Choose(0);
    CHECK(!b.around.settings.Root()[L"media"].Find(L"player") && Says(b.Content(), L"海边的日落"));
}

TEST(MediaPanelHasNoChoiceWhereThereIsNothingToChoose) {
    Bench b;
    b.Open();
    CHECK(!b.Choice());
    b.Set({});
    CHECK(!b.Choice());
    b.Set({b.Music()});
    CHECK(!b.Choice());
    Player second = b.Music();  // two windows of one program
    second.ref.nth = 1;
    b.Set({b.Music(), second});
    CHECK(!b.Choice());
    b.Set({b.Music(), b.Video()});
    CHECK(b.Choice());
    // With one chosen, there is always a way back.
    b.players->Choose(L"Music.exe");
    b.Set({b.Music()});
    CHECK(b.Choice() && b.Choice()->Selected() == 1);
}

TEST(MediaPanelKeepsItsButtonsWhenItGetsSmaller) {
    Bench b;
    b.Open();
    b.Set({b.Music()});
    const auto with = [&](ui::Size size, auto check) {
        b.stage = nullptr;
        b.stage = std::make_unique<PanelStage>(*b.panel, size, 1.0f);
        b.Set({b.Music()});
        const ui::Rect panel{PanelStage::kRoom, PanelStage::kRoom, size.w, size.h};
        for (int i = 0; i < 3; ++i) {
            const ui::Rect r = b.Button(i).WindowBounds();
            CHECK(r.w == (i == 1 ? 56 : 44) && r.h == r.w && r.x >= panel.x && r.Right() <= panel.Right());
            CHECK(r.Bottom() <= b.Seek().WindowBounds().y);
        }
        check(FindView<ui::Artwork>(b.Content())->Bounds().w, *FindView<ui::Artwork>(b.Content()));
    };
    const ui::Size usual = b.panel->Info().size, least = b.panel->Info().least;
    with(usual, [](float cover, ui::View&) { CHECK(cover == 116); });
    with({300, usual.h}, [](float cover, ui::View&) { CHECK(cover < 116 && cover >= 64); });
    with(least, [](float cover, ui::View&) { CHECK(cover == 0); });
    // And larger: first beside the words, then above them.
    with({560, 300}, [&](float cover, ui::View& art) {
        CHECK(cover > 180 && art.WindowBounds().Right() < b.Button(0).WindowBounds().x);
    });
    with({420, 560}, [&](float cover, ui::View& art) {
        CHECK(cover > 240 && art.WindowBounds().Bottom() < b.Button(0).WindowBounds().y);
    });
}

TEST(MediaPanelFindsTheNameOfAPlayerThatDoesNotRun) {
    Bench b;
    b.players->Choose(L"cloudmusic.exe");
    b.system->names = {{L"cloudmusic.exe", L"网易云音乐"}};
    b.Open();
    b.Set({});
    CHECK(Says(b.Content(), L"无媒体播放") && b.Choice() && b.Choice()->Text() == L"cloudmusic");
    b.system->AnswerNames();
    CHECK(b.Choice()->Text() == L"网易云音乐");
    b.Open();
    CHECK(b.system->asked.empty());  // it is asked once
}

TEST(MediaPanelWithoutAPlayerSaysSo) {
    Bench b;
    b.Open();
    CHECK(!Says(b.Content(), L"没有"));  // not before it is known
    b.Set({});
    CHECK(Says(b.Content(), L"无媒体播放") && !FindView<ui::Slider>(b.Content()));
    b.Set({b.Music()});
    CHECK(Says(b.Content(), L"海边的日落") && !Says(b.Content(), L"没有"));

    // It exits while its slider is held, and again while a command is on its way to it.
    b.stage->scene.PointerDown(b.Cap(0.25f));
    b.stage->scene.PointerMove(b.Cap(0.5f));
    b.Set({});
    b.stage->scene.PointerMove({100, 100});
    b.stage->scene.PointerUp({100, 100});
    b.stage->Run(1.5);
    CHECK(b.system->sent.empty() && Says(b.Content(), L"无媒体播放") && b.stage->scene.NextTimer() < 0);
    b.Set({b.Music()});
    b.stage->Click(b.Cap(0.75f));
    b.Set({});
    CHECK(b.system->sent.size() == 1);
    b.system->sent.back().done({media::Outcome::Kind::NoPlayer, L"Music"});
    CHECK(Says(b.Content(), L"无媒体播放"));
}

TEST(MediaPanelShowsWhatLittleAPlayerSays) {
    Bench b;
    b.Open();
    Player p = b.Music();
    p.title = L"";
    b.Set({p});
    CHECK(Texts(b.Content())[0] == L"晨间电台" && Texts(b.Content())[1] == L"0:50");  // the artist once, as the title
    p.artist = L"";
    p.duration = p.position = 0s;
    p.asOf = {};
    b.Set({p});
    CHECK(Texts(b.Content()) == std::vector<std::wstring>{L"Music"} && !FindView<ui::Slider>(b.Content()));
    // A stream without an end says how long it has been going.
    p.position = 90s;
    p.asOf = b.Time();
    b.Set({p});
    CHECK(Says(b.Content(), L"1:30") && !FindView<ui::Slider>(b.Content()));
}
