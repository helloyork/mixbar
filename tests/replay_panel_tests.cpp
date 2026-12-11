#include <cmath>

#include "check.h"
#include "fake_replay.h"
#include "features/panels/panel_parts.h"
#include "features/panels/replay_panel.h"
#include "features/panels/settings_panel.h"
#include "features/panels/time_words.h"
#include "panel_bench.h"

using namespace mixbar;
using Kind = audio::CaptureState::Kind;
using Outcome = SavedReplay::Outcome;

namespace {

constexpr double kNow = 1'796'000'000;  // a day in 2026

// That moment on the clock, as the panel writes it for a file saved then: in the time zone of this computer.
std::wstring At() {
    return OnTheClock(ClockAt(kNow), ClockAt(kNow), true);
}

Replay::State Recording(double held, double seconds = 30, const std::wstring& program = {}) {
    Replay::State s;
    s.running = true;
    s.held = held;
    s.seconds = seconds;
    s.program = program;
    s.capture.kind = Kind::Recording;
    return s;
}

SavedReplay Saved(const std::wstring& path, double seconds = 30) {
    return {Outcome::Done, path, L"D:\\", seconds};
}
SavedReplay Failed(DWORD error) {
    return {Outcome::Failed, {}, L"D:\\Music\\Mixbar", 0, false, error};
}

float Tone(double ago) { return 0.1f * static_cast<float>(std::sin(ago * 2000)); }

struct Bench : PanelWorld {
    std::shared_ptr<FakeReplay> replay = std::make_shared<FakeReplay>(settings);
    std::vector<std::wstring> looked, revealed;
    bool there = true;
    std::vector<std::pair<double, std::function<void()>>> timers;

    std::unique_ptr<Panel> panel;
    std::unique_ptr<PanelBench> stage;

    Bench() { Make(); }
    // Mixbar starts, with what it remembers.
    void Make() {
        stage.reset();
        ReplayOutside outside;
        outside.find = [this](const std::wstring& path, std::function<void(bool)> done) {
            looked.push_back(path);
            done(there);
        };
        outside.reveal = [this](const std::wstring& path) { revealed.push_back(path); };
        outside.after = [this](double seconds, std::function<void()> then) {
            timers.push_back({seconds, std::move(then)});
            return std::make_unique<audio::Subscription>();
        };
        outside.clock = [] { return kNow; };
        panel = MakeReplayPanel(services, replay, sessions, std::move(outside));
        stage = std::make_unique<PanelBench>(*panel);
    }
    void Open() {
        stage->Open();
        sessions->Pump();
    }
    void Look() {
        stage->Look();
        sessions->Pump();
        stage->Run(0.15);
    }
    // Chooses the n-th entry of the source list.
    void ChooseSource(size_t n) {
        Choose(*stage, *stage->Get<ui::DropDown>(0), n);
        sessions->Pump();
    }
    void SetProgram(const std::wstring& name) {
        json::Value program = json::Value::Object();
        program.Set(L"key", name);
        program.Set(L"name", name);
        state.Section(L"panels").At(L"replay").Set(L"program", std::move(program));
    }
    // Says this on its button.
    bool Offers(const wchar_t* words, bool enabled = true) const {
        const SayingButton* save = stage->Get<SayingButton>();
        return save->Says() == words && save->Enabled() == enabled;
    }
    // The line along the wave has the accent colour.
    bool Records() const { return ShowsRecording(*stage->Get<ui::View>()); }
    // What the line under the button says, or nothing while it is not there.
    std::vector<std::wstring> Line() const {
        std::vector<std::wstring> words;
        if (const ui::ListRow* line = stage->Get<ui::ListRow>())
            for (const ui::View* v : Visible(*line))
                if (const auto* label = dynamic_cast<const ui::Label*>(v); label && !label->Text().empty()) words.push_back(label->Text());
        return words;
    }
    bool Lit() const { return stage->Get<ui::ListRow>() && stage->Get<ui::ListRow>()->Current(); }
    DWORD RecordedPid() const { return replay->state.running ? replay->state.source.pid : 0; }

    // Chooses the n-th entry of a drop-down list on a panel.
    static void Choose(PanelBench& on, const ui::DropDown& from, size_t n) {
        on.Click(from);
        const ui::Layer* popup = on.Scene().scene.Popup();
        CHECK(popup != nullptr);
        if (!popup) return;
        on.Run(0.3);
        ui::ScrollView* list = nullptr;
        for (ui::View* v = &popup->Root(); !list && v && !v->Children().empty();) {
            v = v->Children().front().get();
            list = dynamic_cast<ui::ScrollView*>(v);
        }
        CHECK(list && n < list->Content().Children().size());
        if (!list || n >= list->Content().Children().size()) return;
        // A panel on its own has little room below it: the list may have to be scrolled to the entry.
        ui::View& entry = *list->Content().Children()[n];
        list->ScrollIntoView(entry);
        on.Run(0.3);
        on.Click(entry);
        on.Run(0.3);
    }
    static std::vector<const ui::View*> Visible(const ui::View& in) {
        std::vector<const ui::View*> all;
        if (!in.Visible()) return all;
        all.push_back(&in);
        for (const auto& child : in.Children())
            for (const ui::View* v : Visible(*child)) all.push_back(v);
        return all;
    }
};

}  // namespace

// ---------------------------------------------------------------- the words

TEST(ReplaySaysWhyItDoesNotRecordAndElseNothing) {
    const auto says = [](const Replay::State& s, bool recording, const wchar_t* text) {
        const ReplayStatus does = WhatReplayDoes(s, nullptr, false);
        return does.recording == recording && does.text == text;
    };
    const auto with = [](Kind kind) {
        Replay::State s = Recording(12);
        s.capture.kind = kind;
        return s;
    };
    CHECK(says(Recording(12), true, L"") && says(Recording(12, 30, L"Spotify"), true, L""));
    CHECK(says(with(Kind::Starting), false, L""));
    CHECK(says(with(Kind::NoDevice), false, L"无输出设备"));
    CHECK(says(with(Kind::InUse), false, L"输出设备被独占"));
    CHECK(says(with(Kind::Unsupported), false, L"此版本 Windows 不支持录制单个应用"));
    Replay::State failed = with(Kind::Failed);
    failed.capture.error = static_cast<HRESULT>(0x88890008);
    CHECK(says(failed, false, L"录制出错") && WhatReplayDoes(failed, nullptr, false).tip == L"错误 0x88890008");

    // It is recorded on: what it started may still play, and it may come back.
    Replay::State ended = Recording(12, 30, L"Spotify");
    ended.capture.ended = true;
    CHECK(says(ended, true, L"Spotify 已退出"));
    Replay::State waiting;
    waiting.waiting = true;
    waiting.program = L"Spotify";
    CHECK(says(waiting, false, L"等待 Spotify 播放"));
    waiting.program = L"网易云音乐";
    CHECK(says(waiting, false, L"等待网易云音乐播放"));
}

TEST(ReplaySaysWhyNothingCanBeHeard) {
    audio::Program p;
    const Replay::State s = Recording(30, 30, L"Spotify");
    CHECK(WhatReplayDoes(s, &p, true).text.empty());  // nothing plays: that is no fault
    p.muted = true;
    CHECK(WhatReplayDoes(s, &p, true).text == L"Spotify 已静音" && WhatReplayDoes(s, &p, true).recording);
    CHECK(WhatReplayDoes(s, &p, false).text.empty());  // there still is something to hear in what is held
    Replay::State silenced = Recording(30);
    silenced.capture.silenced = true;
    CHECK(WhatReplayDoes(silenced, nullptr, true).text == L"录制被其他应用静音");
    CHECK(WhatReplayDoes(silenced, nullptr, false).text.empty());
    silenced.capture.kind = Kind::NoDevice;
    CHECK(WhatReplayDoes(silenced, nullptr, true).text == L"无输出设备");
}

TEST(TheButtonSaysWhatItWouldSave) {
    const auto offers = [](const Replay::State& s, bool silent, bool possible, const wchar_t* text) {
        const SaveOffer offer = WhatCanBeSaved(s, silent);
        return offer.possible == possible && offer.text == text;
    };
    CHECK(offers(Recording(24.5), false, true, L"保存最近 24 秒"));
    CHECK(offers(Recording(30), false, true, L"保存最近 30 秒"));
    CHECK(offers(Recording(84, 120), false, true, L"保存最近 1 分 24 秒"));
    CHECK(offers(Recording(120, 120), true, true, L"保存最近 2 分钟"));  // silence, if that is what was played
    CHECK(offers(Recording(0.5), false, false, L"保存"));
    CHECK(offers({}, false, false, L"保存"));
    // A program that has exited is recorded on, and what it played can be saved; the silence after it cannot.
    Replay::State ended = Recording(30, 30, L"Spotify");
    ended.capture.ended = true;
    CHECK(offers(ended, false, true, L"保存最近 30 秒"));
    CHECK(offers(ended, true, false, L"保存"));
}

// The button and the wave agree: grey together, with the reason on the wave, whenever nothing can be recorded, also
// when something was held before that.
TEST(TheButtonIsGreyExactlyWhenNothingCanBeRecorded) {
    for (const Kind kind : {Kind::Starting, Kind::Recording, Kind::NoDevice, Kind::InUse, Kind::Unsupported, Kind::Failed}) {
        Replay::State s = Recording(24.5);
        s.capture.kind = kind;
        for (const bool silent : {false, true}) {
            const bool records = WhatReplayDoes(s, nullptr, silent).recording;
            CHECK(records == (kind == Kind::Recording));
            CHECK(WhatCanBeSaved(s, silent).possible == records);
            CHECK(records || WhatCanBeSaved(s, silent).text == L"保存");
        }
    }
    Replay::State waiting;
    waiting.waiting = true;
    waiting.program = L"Spotify";
    CHECK(!WhatReplayDoes(waiting, nullptr, false).recording && !WhatCanBeSaved(waiting, false).possible);
    CHECK(!WhatReplayDoes({}, nullptr, false).recording && !WhatCanBeSaved({}, false).possible);
}

TEST(LengthsToChooseFromIncludeTheOneInUse) {
    CHECK(ReplayLengths(30) == (std::vector<int>{15, 30, 60, 120}));
    CHECK(ReplayLengths(45) == (std::vector<int>{15, 30, 45, 60, 120}));
    CHECK(ReplayLengths(300) == (std::vector<int>{15, 30, 60, 120, 300}));
}

TEST(TheProcessOfAProgramIsTheOneThatPlays) {
    FakeSessions sessions;
    sessions.Play(L"a", 1).active = false;
    sessions.Play(L"a", 2).active = false;
    sessions.Play(L"b", 3);
    CHECK(audio::ProcessOf(sessions.List(), L"a", 0) == 1);
    CHECK(audio::ProcessOf(sessions.List(), L"a", 1) == 2);
    sessions.world[1].active = true;
    CHECK(audio::ProcessOf(sessions.List(), L"a", 0) == 2);
    CHECK(audio::ProcessOf(sessions.List(), L"c", 0) == 0);
}

// ---------------------------------------------------------------- the panel

TEST(OpenMeansRecordingAndClosedMeansNot) {
    Bench b;
    CHECK(!b.panel->Info().openAtFirst);
    CHECK(b.replay->starts.empty());
    b.Open();
    CHECK(b.replay->starts.size() == 1 && b.replay->starts[0].source == audio::CaptureSource{});
    CHECK(b.sessions->Subscribers() == 0);
    b.Look();
    CHECK(!b.Records() && b.stage->Texts().empty() && b.Line().empty());  // nothing has been recorded yet, and nothing happened
    // In silence too, the line along the wave says that it records.
    b.replay->Hold(5, [](double) { return 0.0f; });
    b.stage->Run(0.15);
    CHECK(b.Records() && b.stage->Texts().empty() && b.Offers(L"保存最近 5 秒"));
    b.stage->Away();
    CHECK(b.replay->state.running && b.sessions->Subscribers() == 0 && b.stage->Scene().Still());
    b.stage->Close();
    CHECK(!b.replay->state.running && b.replay->stops == 1);
}

TEST(TheWaveIsDrawnWhenItChanges) {
    Bench b;
    b.Open();
    b.Look();
    b.replay->Hold(30, [](double) { return 0.0f; });
    b.stage->Run(0.3);
    b.stage->Drawn();
    b.stage->Run(1);
    CHECK(!b.stage->Drawn());  // silence, and full: it looks the same all the time
    b.replay->Hold(30, Tone);
    b.stage->Run(0.3);
    CHECK(b.stage->Drawn());
}

TEST(SavingIsToldOnTheLineUnderTheButton) {
    Bench b;
    b.Open();
    b.Look();
    CHECK(b.Offers(L"保存", false) && b.Line().empty());
    b.replay->Hold(30, Tone);
    b.stage->Run(0.15);
    CHECK(b.Offers(L"保存最近 30 秒"));
    const ui::Rect button = b.stage->Get<ui::Button>()->WindowBounds();
    b.stage->Click(*b.stage->Get<ui::Button>());
    CHECK(b.replay->saves == 1 && b.Offers(L"保存最近 30 秒"));  // it is over before anybody could read more
    b.stage->Run(0.6);
    CHECK(b.Offers(L"正在保存", false));  // unless the disk is asleep
    b.replay->EndSave(Saved(L"D:\\one.wav"));
    CHECK(b.Offers(L"保存最近 30 秒"));
    // When, and how long: whose it is goes without saying while that is what is recorded.
    CHECK(b.Line() == (std::vector<std::wstring>{L"已保存", At(), L"30 秒"}) && b.stage->HasTip(L"D:\\one.wav"));
    // Lit for six seconds.
    CHECK(b.Lit());
    b.stage->Run(5.5);
    CHECK(b.Lit());
    b.stage->Run(1);
    CHECK(!b.Lit());
    // The line had its room before there was anything on it: the button has not moved.
    CHECK(b.stage->Get<ui::Button>()->WindowBounds() == button);
    b.stage->Scene().scene.PointerLeave();
    b.stage->Run(0.1);
    CHECK(b.stage->Get<ui::Button>()->WindowBounds() == button);
}

TEST(TheLineShowsTheFileSavedLastAlsoFromTheWheel) {
    Bench b;
    b.Open();
    for (int i = 0; i < 7; ++i) {
        b.replay->Save({});
        b.replay->EndSave(Saved(L"D:\\" + std::to_wstring(i) + L".wav", 10 + i));
    }
    // Also after Mixbar was started anew. Saved while nobody looked, it is not lit.
    b.Make();
    b.Open();
    b.Look();
    CHECK(b.Line() == (std::vector<std::wstring>{L"已保存", At(), L"16 秒"}) && !b.Lit());
    CHECK(b.stage->HasTip(L"D:\\6.wav"));
    // Only that one is remembered, as it was always written, whatever the interface calls it.
    const json::Value& files = b.state.Root()[L"panels"][L"replay"][L"files"];
    CHECK(files.Items().size() == 1 && files.Items()[0][L"what"].AsString() == L"整台电脑");
    // Of another source than the one recorded now, it says whose.
    b.sessions->Play(L"game", 7);
    b.sessions->Pump();
    b.ChooseSource(1);
    CHECK(b.Line() == (std::vector<std::wstring>{L"已保存", At(), L"16 秒 · 系统音频"}));
}

TEST(TheLineSaysOnlyTheLatestThing) {
    Bench b;
    b.sessions->Play(L"game", 7);
    b.Open();
    b.Look();
    b.replay->Hold(24, Tone);
    b.stage->Run(0.15);
    b.stage->Click(*b.stage->Get<ui::Button>());
    b.replay->EndSave(Saved(L"D:\\one.wav"));
    CHECK(b.Line().front() == L"已保存");
    // What the source before left over comes before the file saved last, and a failure before both.
    b.ChooseSource(1);
    CHECK(b.Line() == (std::vector<std::wstring>{L"切换前的 24 秒", L"系统音频"}) && !b.Lit());
    b.replay->Save({});  // from the wheel
    b.replay->EndSave(Failed(ERROR_DISK_FULL));
    CHECK(b.Line() == (std::vector<std::wstring>{L"保存失败", L"磁盘空间不足"}) && b.Lit());
    CHECK(!b.stage->Get<ui::IconButton>());  // there is nothing to do about it here
    // Once seen, the failure is over.
    b.stage->Away();
    b.Look();
    CHECK(b.Line().front() == L"切换前的 24 秒");
    b.timers.back().second();  // what was left over is dropped after a while
    CHECK(b.Line().front() == L"已保存" && b.stage->HasTip(L"D:\\one.wav"));
}

TEST(TheLineOfAFileOpensItsFolderWithTheFileSelected) {
    Bench b;
    b.Open();
    b.replay->Save({});
    b.replay->EndSave(Saved(L"D:\\one.wav"));
    b.replay->Save({});
    b.replay->EndSave(Saved(L"D:\\two.wav"));
    b.Look();
    b.stage->Click(*b.stage->Get<ui::IconButton>());
    CHECK(b.looked == std::vector<std::wstring>{L"D:\\two.wav"} && b.revealed == std::vector<std::wstring>{L"D:\\two.wav"});
    CHECK(b.shell.toggled == 1);  // the overlay is put away, or it would be in front of the folder
    b.stage->Click(*b.stage->Get<ui::ListRow>());  // the line does what its button does
    CHECK(b.revealed.size() == 2 && b.revealed[1] == L"D:\\two.wav" && b.shell.toggled == 2);
}

TEST(AFileThatIsGoneIsSaidToBe) {
    Bench b;
    b.Open();
    b.replay->Save({});
    b.replay->EndSave(Saved(L"D:\\one.wav"));
    b.Look();
    b.there = false;
    b.stage->Click(*b.stage->Get<ui::IconButton>());
    CHECK(b.revealed.empty() && b.shell.toggled == 0);
    CHECK(b.stage->Says(L"30 秒 · 文件不存在") && !b.stage->Get<ui::IconButton>()->Enabled() && !b.stage->Get<ui::ListRow>()->onClick);
}

TEST(AFailureToSaveStaysUntilItWasSeenOrIsOver) {
    Bench b;
    b.Open();
    b.replay->Hold(30, Tone);
    b.replay->Save({});  // from the wheel, with the overlay put away
    b.replay->EndSave(Failed(ERROR_DISK_FULL));
    b.Look();
    CHECK(b.stage->Texts() == (std::vector<std::wstring>{L"保存失败", L"磁盘空间不足"}) && b.stage->HasTip(L"D:\\Music\\Mixbar"));
    b.stage->Run(10);
    CHECK(b.stage->Says(L"磁盘空间不足") && b.Lit());
    const ui::Rect button = b.stage->Get<ui::Button>()->WindowBounds();
    b.stage->Click(*b.stage->Get<ui::Button>());
    CHECK(!b.stage->Says(L"磁盘空间不足"));
    CHECK(b.stage->Get<ui::Button>()->WindowBounds() == button);  // it can be pressed again where it was
    b.replay->EndSave(Saved(L"D:\\one.wav"));
    CHECK(!b.stage->Says(L"保存失败") && b.Line().front() == L"已保存");
    b.replay->Save({});
    b.replay->EndSave(Failed(ERROR_PATH_NOT_FOUND));
    CHECK(b.Line() == (std::vector<std::wstring>{L"保存失败", L"文件夹不存在"}));
    b.stage->Away();
    b.Look();
    CHECK(b.Line().front() == L"已保存");
}

// 「设置」 changes the length; the panel has no choice of its own for it any more.
TEST(AnotherLengthKeepsTheSourceAndWhatIsHeld) {
    Bench b;
    b.sessions->Play(L"game", 7);
    b.SetProgram(L"game");
    b.Open();
    CHECK(b.RecordedPid() == 7);
    b.replay->Hold(30, Tone);
    b.Look();
    CHECK(b.stage->Get<ui::DropDown>(0) && !b.stage->Get<ui::DropDown>(1));  // the source, and nothing else
    SetReplayLength(b.settings, *b.replay, 60);
    CHECK(b.settings.Root()[L"replay"][L"seconds"].AsInt() == 60);
    const FakeReplay::Started& last = b.replay->starts.back();
    CHECK(last.seconds == 60 && last.source.pid == 7 && last.program == L"game" && b.replay->starts.size() == 2);
    b.stage->Run(0.15);
    CHECK(b.replay->state.held == 30 && b.Offers(L"保存最近 30 秒") && b.Records());
    SetReplayLength(b.settings, *b.replay, 15);
    b.stage->Run(0.15);
    CHECK(b.replay->state.held == 15 && b.Offers(L"保存最近 15 秒") && b.Records());
}

// The line in 「设置」 while the panel is open and recording: its button says the new length, and it records on.
TEST(ALengthChosenInTheSettingsIsFollowedByTheOpenPanel) {
    Bench b;
    b.Open();
    b.Look();
    b.replay->Hold(30, Tone);
    b.stage->Run(0.15);
    CHECK(b.Offers(L"保存最近 30 秒") && b.Records());
    overlay::BackgroundChoice background;
    const std::unique_ptr<Panel> settings = MakeSettingsPanel(b.services, background, b.replay, {.hasDiscreteGpu = [] { return true; }});
    PanelBench shown(*settings);
    shown.Look();
    CHECK(shown.Get<ui::DropDown>()->Text() == L"30 秒");
    Bench::Choose(shown, *shown.Get<ui::DropDown>(), 0);  // 15 秒
    b.stage->Run(0.15);
    CHECK(b.settings.Root()[L"replay"][L"seconds"].AsInt() == 15 && shown.Get<ui::DropDown>()->Text() == L"15 秒");
    CHECK(b.replay->starts.size() == 2 && b.replay->starts.back().source == audio::CaptureSource{} && b.replay->stops == 0);
    CHECK(b.Offers(L"保存最近 15 秒") && b.Records());
    Bench::Choose(shown, *shown.Get<ui::DropDown>(), 3);  // 2 分钟: what is held stays, and grows from there
    b.stage->Run(0.15);
    CHECK(b.replay->state.seconds == 120 && b.replay->state.held == 15);
    CHECK(b.Offers(L"保存最近 15 秒"));
    CHECK(b.Records());
}

TEST(AnotherSourceIsRecordedFromTheStartAndRemembered) {
    Bench b;
    b.sessions->Play(L"player", 5);
    b.sessions->Play(L"game", 7);
    b.sessions->PlaySystemSounds();  // nobody can record those alone
    b.Open();
    b.Look();
    b.replay->Hold(30, Tone);
    CHECK(b.stage->HasTip(L"来源：系统音频"));
    b.ChooseSource(1);  // by name: game, then player
    CHECK(b.RecordedPid() == 7 && b.replay->state.program == L"game" && b.replay->state.held == 0);
    CHECK(!b.replay->starts.back().sameProgram);
    CHECK(b.stage->HasTip(L"来源：game"));

    b.stage->Away();
    b.stage->Close();
    b.Make();
    b.Open();
    CHECK(b.RecordedPid() == 7);
    CHECK(b.sessions->Subscribers() == 0);  // found, and nobody is looking

    b.Look();
    b.ChooseSource(0);
    CHECK(b.replay->state.running && b.replay->state.source == audio::CaptureSource{} && b.replay->state.program.empty());
    CHECK(b.state.Root()[L"panels"][L"replay"][L"program"].IsNull());
}

TEST(WhatAnotherSourceLeftOverCanStillBeSaved) {
    Bench b;
    b.sessions->Play(L"game", 7);
    b.Open();
    b.Look();
    b.replay->Hold(24, Tone);
    b.stage->Run(0.15);
    b.ChooseSource(1);
    CHECK(b.stage->Texts() == (std::vector<std::wstring>{L"切换前的 24 秒", L"系统音频"}));
    CHECK(b.stage->Get<ui::IconButton>()->Tip() == L"保存");
    CHECK(b.timers.size() == 1 && b.timers[0].first == 60);
    b.stage->Click(*b.stage->Get<ui::IconButton>());
    CHECK(b.replay->leftoversSaved == 1 && b.replay->saves == 0 && !b.stage->Says(L"切换前的"));
    b.replay->EndSave(Saved(L"D:\\one.wav", 24));
    CHECK(b.Line() == (std::vector<std::wstring>{L"已保存", At(), L"24 秒 · 系统音频"}) && b.Lit());  // whose it was

    // It does not stay for ever: it takes as much memory as the buffer.
    b.replay->Hold(30, Tone);
    b.stage->Run(0.15);
    b.ChooseSource(0);
    CHECK(b.Line() == (std::vector<std::wstring>{L"切换前的 30 秒", L"game"}) && b.timers.size() == 2);
    b.stage->Click(*b.stage->Get<ui::ListRow>());  // the line does what its button does
    CHECK(b.replay->leftoversSaved == 2);
    b.replay->EndSave(Failed(ERROR_DISK_FULL));
    b.replay->state.leftover = Replay::Leftover{L"game", 30};  // back, as Replay does when that failed, for another while
    b.replay->Tell();
    CHECK(b.Line().front() == L"保存失败" && b.timers.size() == 3);
    b.stage->Away();
    b.Look();
    CHECK(b.Line().front() == L"切换前的 30 秒");
    b.timers.back().second();
    CHECK(b.replay->leftoversDropped == 1 && !b.stage->Says(L"切换前的"));
    // Silence is nothing to keep.
    b.replay->Hold(30, [](double) { return 0.0f; });
    b.stage->Run(0.15);
    b.ChooseSource(1);
    CHECK(!b.stage->Says(L"切换前的") && b.timers.size() == 3);
}

TEST(AProgramThatIsNotThereIsWaitedFor) {
    Bench b;
    b.SetProgram(L"game");
    b.Open();
    CHECK(b.replay->state.waiting && b.replay->starts.empty() && b.sessions->Subscribers() == 1);
    b.Look();
    CHECK(b.stage->Says(L"等待 game 播放") && !b.stage->Get<ui::Button>()->Enabled() && !b.Records());
    SetReplayLength(b.settings, *b.replay, 15);
    CHECK(b.replay->state.waiting && b.replay->state.seconds == 15);
    b.stage->Away();
    CHECK(b.sessions->Subscribers() == 1);
    b.sessions->Play(L"game", 7);
    b.sessions->Pump();
    CHECK(b.RecordedPid() == 7 && b.sessions->Subscribers() == 0);
}

TEST(AProgramThatStartsAgainIsRecordedOn) {
    Bench b;
    b.sessions->Play(L"game", 7);
    b.SetProgram(L"game");
    b.Open();
    b.replay->Hold(30, Tone);
    // It exits. Its session is still there for a moment.
    b.replay->state.capture.ended = true;
    b.replay->Tell();
    b.sessions->Pump();
    CHECK(b.RecordedPid() == 7 && b.replay->starts.size() == 1 && b.sessions->Subscribers() == 1);
    b.sessions->Quit(7);
    b.sessions->Pump();
    b.Look();
    CHECK(b.stage->Says(L"game 已退出") && b.stage->Get<ui::Button>()->Enabled() && b.Records());
    b.stage->Away();
    b.sessions->Play(L"game", 8);
    b.sessions->Pump();
    CHECK(b.RecordedPid() == 8 && b.replay->starts.back().sameProgram && b.replay->state.held == 30);
    CHECK(b.sessions->Subscribers() == 0);
}

TEST(AProgramThatExitedIsNotRecordedOnceOnlySilenceIsLeft) {
    Bench b;
    b.sessions->Play(L"game", 7);
    b.SetProgram(L"game");
    b.Open();
    b.replay->Hold(30, Tone);
    b.sessions->Quit(7);
    b.replay->state.capture.ended = true;
    b.replay->Tell();
    b.sessions->Pump();
    CHECK(b.timers.size() == 1 && b.timers[0].first == 30);
    // Something it has started goes on playing.
    b.timers[0].second();
    CHECK(b.replay->state.running && b.timers.size() == 2);
    b.replay->Hold(30, [](double) { return 0.0f; });
    b.timers[1].second();
    CHECK(!b.replay->state.running && b.replay->state.waiting && b.timers.size() == 2);
    b.sessions->Play(L"game", 9);
    b.sessions->Pump();
    CHECK(b.RecordedPid() == 9);
}

TEST(TheSourceListStaysOpenWhileProgramsComeAndGo) {
    Bench b;
    b.sessions->Play(L"player", 5);
    b.Open();
    b.Look();
    b.stage->Click(*b.stage->Get<ui::DropDown>());
    CHECK(b.stage->Get<ui::DropDown>()->IsOpen());
    b.sessions->Play(L"game", 7);
    b.sessions->Pump();
    b.stage->Run(0.5);
    CHECK(b.stage->Get<ui::DropDown>()->IsOpen());
}

// Why it does not record is written on the wave, and the button is grey with it, even with something held from before.
TEST(EveryFailureOfReplayIsSaidInThePanel) {
    Bench b;
    b.Open();
    b.Look();
    b.replay->Hold(24, Tone);
    const auto says = [&](Kind kind, const std::vector<std::wstring>& words, bool records) {
        b.replay->state.capture.kind = kind;
        b.replay->Tell();
        b.stage->Run(0.1);
        return b.stage->Texts() == words && b.Records() == records && b.stage->Get<SayingButton>()->Enabled() == records;
    };
    CHECK(says(Kind::Recording, {}, true) && b.Offers(L"保存最近 24 秒"));
    CHECK(says(Kind::NoDevice, {L"无输出设备"}, false) && b.Offers(L"保存", false));
    CHECK(says(Kind::InUse, {L"输出设备被独占"}, false));
    CHECK(says(Kind::Unsupported, {L"此版本 Windows 不支持录制单个应用"}, false));
    b.replay->state.capture.error = static_cast<HRESULT>(0x88890008);
    CHECK(says(Kind::Failed, {L"录制出错"}, false) && b.stage->HasTip(L"错误 0x88890008"));
    CHECK(says(Kind::Starting, {}, false));
    CHECK(says(Kind::Recording, {}, true) && !b.stage->HasTip(L"错误 0x88890008"));
    // Recording, it can only not hear anything: silence is saved if that is what was played.
    b.replay->Hold(24, [](double) { return 0.0f; });
    b.replay->state.capture.silenced = true;
    CHECK(says(Kind::Recording, {L"录制被其他应用静音"}, true) && b.Offers(L"保存最近 24 秒"));
}
