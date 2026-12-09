#include <cmath>

#include "check.h"
#include "fake_listening.h"
#include "features/panels/who_panel.h"
#include "panel_bench.h"

using namespace mixbar;

namespace {

struct Bench : PanelWorld {
    explicit Bench(double recordedSeconds = 3600)
        : listening(std::make_shared<FakeListening>(sessions, recordedSeconds)), panel(MakeWhoPanel(services, listening)), stage(*panel) {
        stage.Open();
    }
    void Look() {
        stage.Look();
        sessions->Pump();
        stage.Run(0.05);
    }
    // So many seconds later, with the same things heard.
    void Later(double seconds) {
        listening->heard.now += seconds * 1000;
        stage.Run(0.05);
    }
    std::wstring Names() const { return stage.RowNames(); }

    std::shared_ptr<FakeListening> listening;
    std::unique_ptr<Panel> panel;
    PanelBench stage;
};

}  // namespace

// ---------------------------------------------------------------- the words

TEST(WhenHeardSaysHowLongAgo) {
    const double now = 100'000;
    CHECK(WhenHeard({87'400, 87'700, 0.1f, false}, now) == L"12 秒前");
    CHECK(WhenHeard({99'000, 99'800, 0.1f, false}, now) == L"刚刚");
    CHECK(WhenHeard({91'500, 99'990, 0.1f, true}, now) == L"正在发声");
}

TEST(TheTipOfASoundSaysWhenAndForHowLong) {
    const auto clock = [](double at) { return std::to_wstring(static_cast<int>(at / 1000)); };
    CHECK(AboutSound({28'000, 28'300, 0.1f, false}, 0, clock) == L"28，持续 0.3 秒");
    CHECK(AboutSound({57'000, 99'000, 0.1f, true}, 0, clock) == L"自 57 起");
    // It was there when recording began: nobody knows for how long.
    CHECK(AboutSound({100, 99'000, 0.1f, true}, 0, clock) == L"至少自 0 起");
    CHECK(AboutSound({100, 40'100, 0.1f, false}, 0, clock) == L"40 结束，至少持续 40 秒");
}

TEST(TheSectorNamesTheLastOneIfThereIsARecord) {
    FakeListening listening(std::make_shared<FakeSessions>());
    CHECK(WhoSector(false, {}).detail == L"未开启");
    CHECK(WhoSector(true, listening.heard).detail == L"暂无记录");
    listening.Add(L"music", {{50, 0}}, 0.1f, 50);
    listening.Add(L"mail", {{3, 2.7}});
    CHECK(WhoSector(true, listening.heard).label == L"发声记录");
    CHECK(WhoSector(true, listening.heard).detail == L"mail");
}

// ---------------------------------------------------------------- the strip

TEST(TheStripPutsNowAtItsRightEdge) {
    const MinuteStrip strip{600};  // 10 pixels a second
    const double now = 1'000'000;
    CHECK(strip.X(now, now) == 600);
    CHECK(strip.X(now - 1000, now) == 590);
    CHECK(strip.X(now - 60'000, now) == 0);
    CHECK(strip.X(now - 90'000, now) == -300);
    CHECK(std::abs(strip.UntilItMoves(now + 30) - 70) < 0.001);
}

TEST(WhatIsOnTheStripKeepsItsShapeAsItMoves) {
    const MinuteStrip strip{337};
    const std::vector<audio::Sound> sounds{{930'123, 931'456, 0.1f, false}, {940'777, 942'000, 0.2f, false}};
    std::vector<MinuteStrip::Mark> last;
    for (double now = 950'000; now < 955'000; now += 13.7) {
        const auto marks = strip.Marks(sounds, now, 3);
        CHECK(marks.size() == 2);
        if (!last.empty()) {
            CHECK(marks[0].w == last[0].w && marks[1].w == last[1].w);
            CHECK(marks[1].x - marks[0].x == last[1].x - last[0].x);
            CHECK(marks[0].x == last[0].x || marks[0].x == last[0].x - 1);
        }
        last = marks;
    }
}

TEST(AShortSoundCanBeSeenAndTwoAreTwo) {
    const MinuteStrip strip{300};  // 200 ms a pixel
    const double now = 1'000'000;
    const auto one = strip.Marks({{now - 10'000, now - 9'920, 0.1f, false}}, now, 4);
    CHECK(one.size() == 1 && one[0].w == 4);
    // Two dings 600 ms apart are 3 pixels from each other: a gap stays between them.
    const auto two = strip.Marks({{now - 10'000, now - 9'920, 0.1f, false}, {now - 9'400, now - 9'320, 0.1f, false}}, now, 4);
    CHECK(two.size() == 2 && two[0].x + two[0].w < two[1].x);
    // One that has only just begun is not cut off by the edge.
    const auto fresh = strip.Marks({{now - 20, now, 0.1f, true}}, now, 4);
    CHECK(fresh.size() == 1 && fresh[0].x + fresh[0].w == 300 && fresh[0].w == 4);
    // One that goes on reaches the edge, and one that has left is gone.
    const auto long_ = strip.Marks({{now - 90'000, now - 61'000, 0.1f, false}, {now - 30'000, now - 5, 0.1f, true}}, now, 4);
    CHECK(long_.size() == 1 && long_[0].x == 150 && long_[0].w == 150);
}

TEST(AMarkKnowsItsSoundAlsoWhenOthersHaveLeft) {
    const double now = 1'000'000;
    const auto marks = MinuteStrip{300}.Marks({{now - 90'000, now - 80'000, 0.1f, false}, {now - 9'000, now - 8'000, 0.1f, false}}, now, 4);
    CHECK(marks.size() == 1 && marks[0].sound == 1);
}

TEST(TimeNobodyListenedToIsUnknownAndShrinks) {
    const MinuteStrip strip{600};
    const double began = 1'000'000;
    CHECK(strip.Unknown(began, began) == 600);
    CHECK(strip.Unknown(began, began + 20'000) == 400);
    CHECK(strip.Unknown(began, began + 60'000) == 0);
    CHECK(strip.Unknown(began, began + 600'000) == 0);
}

TEST(OneSoundOfAllIsTheLatest) {
    FakeListening listening(std::make_shared<FakeSessions>());
    CHECK(!LatestSound(listening.heard));
    listening.Add(L"music", {{50, 0}}, 0.1f, 50);
    CHECK(LatestSound(listening.heard)->going);
    // After a ding it is the ding, though the music goes on.
    listening.Add(L"mail", {{30, 29.7}, {3, 2.7}});
    CHECK(LatestSound(listening.heard) == &listening.heard.programs[0].sounds[1]);
    CHECK(LatestSound(listening.heard)->from == listening.heard.now - 3000);
}

// ---------------------------------------------------------------- the panel

TEST(WhoRecordsFromStartToStopWhetherSeenOrNot) {
    Bench b;
    CHECK(b.listening->recording == 1);
    CHECK(b.sessions->Subscribers() == 0);
    b.Look();
    CHECK(b.listening->recording == 1 && b.listening->watchingOutputs == 1 && b.sessions->Subscribers() == 1);
    b.stage.Away();
    CHECK(b.listening->recording == 1 && b.listening->watchingOutputs == 0 && b.sessions->Subscribers() == 0);
    CHECK(b.stage.Scene().Still());  // no clock runs while nobody looks
    b.stage.Close();
    CHECK(b.listening->recording == 0);
}

TEST(WhoIsClosedUntilOpened) {
    Bench b;
    CHECK(!b.panel->Info().openAtFirst);
}

TEST(TheOneHeardLastIsFirst) {
    Bench b;
    for (DWORD pid = 1; const wchar_t* p : {L"music", L"mail", L"chat"}) b.sessions->Play(p, pid++);
    b.listening->Add(L"music", {{50, 0}}, 0.1f, 50);
    b.listening->Add(L"mail", {{12.4, 12.1}});
    b.listening->Add(L"chat", {{31, 30}});
    b.Look();
    CHECK(b.Names() == L"mailchatmusic");
    CHECK(b.stage.Says(L"12 秒前") && b.stage.Says(L"30 秒前") && b.stage.Says(L"正在发声"));

    // The next ding is there at once, not when the picture moves next.
    b.listening->Add(L"game", {{0.1, 0}}, 0.3f, 0.1);
    b.listening->Tell();
    CHECK(b.Names() == L"gamemailchatmusic");
}

TEST(WhoStaysCalmUnderTheHand) {
    Bench b;
    b.listening->Add(L"a", {{20, 19}});
    b.listening->Add(L"b", {{30, 29}});
    b.Look();
    CHECK(b.Names() == L"ab");
    b.stage.Point(*b.stage.Get<ui::IconButton>(1));
    b.listening->Add(L"c", {{1, 0.5}});
    b.listening->Tell();
    CHECK(b.Names() == L"abc");
    b.stage.Scene().scene.PointerLeave();
    b.listening->Tell();
    CHECK(b.Names() == L"cab");
}

TEST(EveryEmptyStateOfWhoSaysWhatItIs) {
    Bench b(2);
    b.Look();
    CHECK(b.stage.Texts() == std::vector<std::wstring>{L"暂无记录"});
    b.listening->SetOutput(false);
    CHECK(b.stage.Texts() == std::vector<std::wstring>{L"无输出设备"});
    b.listening->SetOutput(true);
    CHECK(b.stage.Texts() == std::vector<std::wstring>{L"暂无记录"});
    // Once there is something, it says nothing else.
    b.listening->Add(L"a", {{0.5, 0.1}});
    b.listening->Tell();
    CHECK(b.stage.Texts() == (std::vector<std::wstring>{L"a", L"刚刚"}));
}

TEST(TheMinuteFillsUpWithNothingHeard) {
    Bench b(2);
    b.Look();
    b.stage.Run(1.1);
    b.stage.Drawn();
    b.Later(20);
    b.stage.Run(1.1);  // nobody tells the panel: it looks by itself
    CHECK(b.stage.Drawn());
    b.Later(40);
    b.stage.Run(1.1);
    CHECK(b.stage.Drawn());
    // All of it is known now, and the picture of a quiet minute does not change.
    b.Later(40);
    b.stage.Run(1.1);
    CHECK(!b.stage.Drawn());
}

TEST(WhatWasNotHeardWhileClosedIsUnknownAgain) {
    // The record is new each time, and with it the time it began: what the panel draws comes from that alone.
    Bench b(600);
    b.Look();
    b.stage.Away();
    b.stage.Close();
    b.listening->heard.recordingSince = b.listening->heard.now;
    b.stage.Open();
    b.Look();
    b.stage.Drawn();
    b.Later(5);
    b.stage.Run(0.3);
    CHECK(b.stage.Drawn());  // the unknown part is there and shrinks
}

TEST(ASoundUnderThePointerTellsAboutItself) {
    Bench b;
    b.listening->Add(L"mail", {{30, 29.7}});
    b.Look();
    const ui::Rect row = b.stage.Get<ui::ListRow>()->WindowBounds();
    for (float x = row.x; x < row.Right() && !b.stage.HasTip(L"14:26:11，持续 0.3 秒"); x += 4)
        b.stage.Scene().scene.PointerMove({x, row.Center().y});
    CHECK(b.stage.HasTip(L"14:26:11，持续 0.3 秒"));
}

TEST(MutingFromALaneCanBeTakenBack) {
    Bench b;
    b.sessions->Play(L"a", 1);
    b.listening->Add(L"a", {{20, 0}}, 0.1f, 20);
    b.Look();
    b.stage.Click(*b.stage.Get<ui::IconButton>());
    b.sessions->Pump();
    CHECK(b.sessions->Muted(1));
    // A minute later there is nothing left of it, but its row is there.
    b.listening->Forget();
    b.Later(70);
    b.stage.Scene().scene.PointerLeave();
    b.stage.Run(1.1);
    CHECK(b.Names() == L"a" && b.stage.Says(L"已静音") && b.stage.HasTip(L"取消静音"));
    b.stage.Click(*b.stage.Get<ui::IconButton>());
    b.sessions->Pump();
    CHECK(!b.sessions->Muted(1));
}

TEST(WhoThatExitedCannotBeMuted) {
    Bench b;
    b.listening->Add(L"gone", {{20, 19.9}});
    b.Look();
    CHECK(b.Names() == L"gone");
    CHECK(!b.stage.Get<ui::IconButton>()->Enabled());
}

TEST(TimeMovesByPixelsAndNothingIsDrawnInBetween) {
    Bench b;
    b.sessions->Play(L"a", 1);
    b.listening->Add(L"a", {{20, 19}});
    b.Look();
    b.stage.Run(0.5);
    b.stage.Drawn();
    // The minute is some 300 pixels wide: it moves every 200 ms. The clock of the record stands still, so nothing changes.
    b.stage.Run(1);
    CHECK(!b.stage.Drawn());
    b.listening->heard.now += 300;
    b.stage.Run(0.3);
    CHECK(b.stage.Drawn());
}

TEST(TheSectorOpensThePanelAndNeverRecordsByItself) {
    PanelWorld world;
    Actions actions;
    Panels panels;
    const auto listening = std::make_shared<FakeListening>(world.sessions);
    RegisterWho(world.services, actions, panels, listening);
    SectorAction* who = actions.Find(L"who");
    CHECK(who && panels.Find(L"who"));
    CHECK(who->Describe(nullptr).detail == L"未开启");
    who->Run(nullptr);
    CHECK(world.shell.shown == std::vector<std::wstring>{L"who"});
    CHECK(listening->recording == 0);
}
