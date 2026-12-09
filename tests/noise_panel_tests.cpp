#include "check.h"
#include "fake_listening.h"
#include "features/panels/noise_panel.h"
#include "features/panels/panel_parts.h"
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
    const BarRow& Bar(size_t n) const { return *stage.Get<BarRow>(n); }

    std::shared_ptr<FakeListening> listening;
    std::unique_ptr<Panel> panel;
    PanelBench stage;
};

}  // namespace

TEST(TheTipOfASteadySourceSaysSinceWhen) {
    const auto clock = [](double at) { return at == 40'000 ? std::wstring(L"14:03") : std::wstring(L"?"); };
    CHECK(SoundingSince(40'000, 0, clock) == L"自 14:03 起");
    // Already there when recording began, so that is all that is known.
    CHECK(SoundingSince(40'000, 39'800, clock) == L"至少自 14:03 起");
}

TEST(WhiteTextCanBeReadOnTheBarOfEveryAccent) {
    using namespace ui;
    for (const uint32_t accent : {0xF4F4F4u, 0xFFD800u, 0x12205Au, 0x000000u, 0x2FA8FFu, 0x00E5A8u, 0xFF6EB4u}) {
        theme::SetAccent(Rgb(accent));
        const Color bar = SteadyBar(theme::Accent().fill);
        CHECK(Contrast(White(1), bar) >= 4.5f);
        CHECK(Contrast(bar, theme::kBody) > 1.2f);  // and the bar seen on the panel
    }
    theme::Refresh();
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
    CHECK(!b.Bar(0).Steady() && b.Bar(1).Steady());
    CHECK(b.stage.Texts() == (std::vector<std::wstring>{L"call", L"fan", L"11 分钟"}));
    CHECK(b.stage.HasTip(L"自 14:15 起"));
}

TEST(ABarIsAsLongAsItsSourceIsLoud) {
    Bench b;
    b.Look();
    b.Sound({{L"a", 1.0f}, {L"b", 0.1f}, {L"c", 0.01f}, {L"d", 0.0004f}});
    CHECK(b.Bar(0).Share() == 1);
    CHECK(b.Bar(0).Share() > b.Bar(1).Share() && b.Bar(1).Share() > b.Bar(2).Share() && b.Bar(2).Share() > b.Bar(3).Share());
    CHECK(b.Bar(3).Share() > 0);  // however faint, it can be seen
    // It goes there calmly, and then stands still.
    b.stage.Run(1);
    b.Sound({{L"a", 0.5f}});
    CHECK(b.stage.Run(0.1) > 0 || b.stage.Drawn());
}

TEST(NoiseKeepsARowForAWhile) {
    Bench b;
    b.Look();
    b.Sound({{L"a", 0.3f}, {L"b", 0.2f}, {L"c", 0.1f}});
    CHECK(b.Names() == L"abc");
    b.Sound({{L"a", 0.3f}, {L"c", 0.1f}}, 1);
    CHECK(b.Names() == L"abc" && b.Bar(1).Share() == 0 && !b.Bar(1).Steady());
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
    CHECK(b.Bar(0).Share() == 0 && b.stage.HasTip(L"取消静音"));  // at once, though the meters are a moment behind
    b.sessions->Pump();
    CHECK(b.sessions->Muted(1) && !b.sessions->Muted(2));
    b.stage.Scene().scene.PointerLeave();
    b.Sound({{L"b", 0.2f}}, 1);
    CHECK(b.Names() == L"ab");  // still where it was clicked on
    b.Sound({{L"b", 0.2f}}, 60);
    CHECK(b.Names() == L"ba");
    b.stage.Click(*b.stage.Get<ui::IconButton>(1));
    b.sessions->Pump();
    CHECK(!b.sessions->Muted(1) && !b.stage.HasTip(L"取消静音"));
}

TEST(EveryEmptyStateOfNoiseSaysWhatItIs) {
    Bench b;
    b.Look();
    CHECK(b.stage.Texts() == std::vector<std::wstring>{L"无应用发声"});
    b.listening->SetOutput(false);
    CHECK(b.stage.Texts() == std::vector<std::wstring>{L"无输出设备"});
    b.listening->SetOutput(true);
    // What begins to sound is there at once.
    b.listening->Add(L"a", {{0.1, 0}}, 0.3f, 0.1);
    b.listening->Tell();
    CHECK(b.stage.Texts() == std::vector<std::wstring>{L"a"});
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
    CHECK(b.stage.Drawn());
}
