#include "check.h"
#include "fake_listening.h"
#include "features/panels/noise_panel.h"
#include "panel_bench.h"

using namespace mixbar;

namespace {

struct Bench : PanelWorld {
    explicit Bench(double recordedSeconds = 3600)
        : listening(std::make_shared<FakeListening>(sessions, recordedSeconds)), panel(MakeNoisePanel(services, listening)), stage(*panel) {
        stage.Open();
    }
    void Look() {
        stage.Look();
        sessions->Pump();
        stage.Run(0.05);
    }
    // These are sounding now, with their loudness, for a minute each.
    void Sound(std::vector<std::pair<std::wstring, float>> programs, double later = 0) {
        listening->heard.now += later * 1000;
        listening->Forget();
        for (const auto& [name, loudness] : programs) listening->Add(name, {{60, 0}}, loudness, 60);
        listening->Tell();
        stage.Run(0.2);
    }
    std::wstring Names() const { return stage.RowNames(); }

    std::shared_ptr<FakeListening> listening;
    std::unique_ptr<Panel> panel;
    PanelBench stage;
};

}  // namespace

// ---------------------------------------------------------------- the words

TEST(ASteadySourceIsNamedWithItsBeginning) {
    const auto clock = [](double at) { return at == 40'000 ? std::wstring(L"14:03") : std::wstring(L"?"); };
    audio::ProgramActivity p;
    p.since = 40'000;
    CHECK(HowLongItSounds(p, 40'500, 0, clock) == L"刚开始响");
    CHECK(HowLongItSounds(p, 44'500, 0, clock) == L"响了 4 秒");
    p.steady = true;
    CHECK(HowLongItSounds(p, 52'000, 0, clock) == L"14:03 起一直在响，已 12 秒");
    CHECK(HowLongItSounds(p, 40'000 + 12 * 60'000, 0, clock) == L"14:03 起一直在响，已 12 分钟");
    // Already there when recording began, so that is all that is known.
    CHECK(HowLongItSounds(p, 52'000, 39'800, clock) == L"至少从 14:03 起一直在响，已 12 秒");
}

TEST(LevelsAreInDecibelsOfFullScale) {
    CHECK(Decibels(1) == L"0 dB");
    CHECK(Decibels(0.1f) == L"-20 dB");
    CHECK(Decibels(0.00316f) == L"-50 dB");
    CHECK(Decibels(0).empty());
}

TEST(NoiseSaysWhatClosingDoes) {
    CHECK(NoiseRecords(L"14:03:22", false, true).title == L"正在记录，14:03:22 开始");
    CHECK(NoiseRecords(L"14:03:22", false, true).text.find(L"关闭面板就停止") != std::wstring::npos);
    CHECK(NoiseRecords(L"14:03:22", true, true).text.find(L"「刚才是谁」仍在使用") != std::wstring::npos);
    CHECK(NothingSounds(true).title == L"现在没有程序出声");
    CHECK(NothingSounds(false).title == L"没有输出设备");
}

// ---------------------------------------------------------------- the panel

TEST(NoiseRecordsFromStartToStop) {
    Bench b;
    CHECK(!b.panel->Info().openAtFirst);
    CHECK(b.listening->recording == 1 && b.sessions->Subscribers() == 0);
    b.Look();
    CHECK(b.sessions->Subscribers() == 1);
    b.stage.Away();
    CHECK(b.listening->recording == 1 && b.sessions->Subscribers() == 0 && b.stage.Scene().Still());
    b.stage.Close();
    CHECK(b.listening->recording == 0);
}

TEST(TheLoudestIsFirstAndTheSteadyOnesAreMarked) {
    Bench b;
    b.listening->Add(L"fan", {{700, 0}}, 0.003f, 700);
    b.listening->Add(L"call", {{4, 0}}, 0.2f, 4);
    b.listening->Add(L"mail", {{20, 19}});  // not sounding now
    b.Look();
    CHECK(b.Names() == L"callfan");
    CHECK(!b.stage.Get<ui::ListRow>(0)->Current() && b.stage.Get<ui::ListRow>(1)->Current());
    CHECK(b.stage.Says(L"响了 4 秒") && b.stage.Says(L"14:15 起一直在响，已 11 分钟") && b.stage.Says(L"-50 dB"));
}

TEST(NoiseKeepsARowForAWhile) {
    Bench b;
    b.Look();
    b.Sound({{L"a", 0.3f}, {L"b", 0.2f}, {L"c", 0.1f}});
    CHECK(b.Names() == L"abc");
    b.Sound({{L"a", 0.3f}, {L"c", 0.1f}}, 1);
    CHECK(b.Names() == L"abc" && b.stage.Says(L"已停止"));
    b.Sound({{L"a", 0.3f}, {L"c", 0.1f}}, 7);
    CHECK(b.Names() == L"ac");
}

TEST(NoiseHoldsStillWhileSomebodyIsAboutToClick) {
    Bench b;
    b.Look();
    b.Sound({{L"a", 0.3f}, {L"b", 0.2f}});
    b.stage.Point(*b.stage.Get<ui::IconButton>(1));
    b.Sound({{L"b", 0.3f}, {L"c", 0.25f}, {L"a", 0.2f}}, 1);
    CHECK(b.Names() == L"abc");
    // A pointer that was left lying there does not keep the order wrong for ever.
    b.stage.Run(3);
    CHECK(b.Names() == L"bca");
}

TEST(MutingOnTheRowLeavesTheRow) {
    Bench b;
    b.sessions->Play(L"a", 1);
    b.sessions->Play(L"b", 2);
    b.Look();
    b.Sound({{L"a", 0.3f}, {L"b", 0.2f}});
    b.stage.Click(*b.stage.Get<ui::IconButton>(0));
    CHECK(b.stage.Says(L"已静音"));  // at once, though the meters are a moment behind
    b.sessions->Pump();
    CHECK(b.sessions->Muted(1) && !b.sessions->Muted(2));
    b.stage.Scene().scene.PointerLeave();
    b.Sound({{L"b", 0.2f}}, 1);
    CHECK(b.Names() == L"ab");  // still where it was clicked on
    b.Sound({{L"b", 0.2f}}, 60);
    CHECK(b.Names() == L"ba" && b.stage.Says(L"已静音"));
    b.stage.Click(*b.stage.Get<ui::IconButton>(1));
    b.sessions->Pump();
    CHECK(!b.sessions->Muted(1));
    // It sounds again, but nobody has measured that yet. Only if nothing comes has it really stopped.
    b.Sound({{L"b", 0.2f}}, 0.2);
    CHECK(b.Names() == L"ba" && !b.stage.Says(L"已静音") && !b.stage.Says(L"已停止"));
    b.Sound({{L"b", 0.2f}}, 1);
    CHECK(b.stage.Says(L"已停止"));
}

TEST(EveryEmptyStateOfNoiseSaysWhatItIs) {
    Bench b;
    b.Look();
    CHECK(b.stage.Says(L"现在没有程序出声") && b.stage.Says(L"正在记录，13:26:41 开始"));
    b.listening->SetOutput(false);
    CHECK(b.stage.Says(L"没有输出设备") && b.stage.Says(kNoOutputNow) && !b.stage.Says(L"正在记录"));
    b.listening->SetOutput(true);
    // What begins to sound is there at once.
    b.listening->Add(L"a", {{0.1, 0}}, 0.3f, 0.1);
    b.listening->Tell();
    CHECK(b.Names() == L"a" && b.stage.Says(L"刚开始响"));
}

TEST(ALevelThatHardlyChangesIsNotDrawn) {
    Bench b;
    b.Look();
    b.Sound({{L"a", 0.1f}});
    b.stage.Run(0.5);
    b.stage.Drawn();
    b.Sound({{L"a", 0.1001f}});
    CHECK(!b.stage.Drawn());
    b.Sound({{L"a", 0.2f}});
    CHECK(b.stage.Drawn() && b.stage.Says(L"-14 dB"));
}
