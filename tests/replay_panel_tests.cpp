#include <cmath>

#include "check.h"
#include "fake_replay.h"
#include "features/panels/panel_parts.h"
#include "features/panels/replay_panel.h"
#include "panel_bench.h"

using namespace mixbar;
using Kind = audio::CaptureState::Kind;
using Outcome = SavedReplay::Outcome;

namespace {

constexpr double kNow = 1'796'000'000;  // a day in 2026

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
    // Chooses the n-th entry of the source list, or of that of lengths.
    void ChooseSource(size_t n) { Choose(*stage->Get<ui::DropDown>(0), n); }
    void ChooseLength(size_t n) { Choose(*stage->Get<ui::DropDown>(1), n); }
    void Choose(const ui::DropDown& from, size_t n) {
        stage->Click(from);
        const ui::Layer* popup = stage->Scene().scene.Popup();
        CHECK(popup != nullptr);
        if (!popup) return;
        stage->Run(0.3);
        const auto* list = dynamic_cast<const ui::ScrollView*>(popup->Root().Children().front().get());
        for (const ui::View* v = &popup->Root(); !list && v && !v->Children().empty();) {
            v = v->Children().front().get();
            list = dynamic_cast<const ui::ScrollView*>(v);
        }
        CHECK(list && n < list->Content().Children().size());
        if (list && n < list->Content().Children().size()) stage->Click(*list->Content().Children()[n]);
        stage->Run(0.3);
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
    DWORD RecordedPid() const { return replay->state.running ? replay->state.source.pid : 0; }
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

    Replay::State ended = Recording(12, 30, L"Spotify");
    ended.capture.ended = true;
    CHECK(says(ended, false, L"Spotify 已退出"));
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
    // What was recorded before something went wrong can still be saved.
    Replay::State s = Recording(24.5);
    s.capture.kind = Kind::NoDevice;
    CHECK(offers(s, false, true, L"保存最近 24 秒"));
    CHECK(offers(s, true, false, L"保存"));
    Replay::State ended = Recording(30, 30, L"Spotify");
    ended.capture.ended = true;
    CHECK(offers(ended, false, true, L"保存最近 30 秒"));
}

TEST(TheWaveAndTheListShareTheHeight) {
    constexpr float kUsual = 288, kLeast = 168;  // the panel without its title and its edge
    const ReplayPlaces usual = PlaceReplay(kUsual, 5);
    CHECK(usual.rows == 3 && usual.wave == 104 && usual.button == 116 && usual.list == 172);
    CHECK(usual.list + 3 * 36 + 8 == kUsual);
    // Without files there is more to see of the wave, and one that comes has its place.
    CHECK(PlaceReplay(kUsual, 0).rows == 1 && PlaceReplay(kUsual, 1).rows == 2 && PlaceReplay(kUsual, 0).wave == 176);
    const ReplayPlaces least = PlaceReplay(kLeast, 5);
    CHECK(least.rows == 1 && least.wave >= 48 && least.list + 36 <= kLeast);
    CHECK(PlaceReplay(900, 5).rows == 5 && PlaceReplay(900, 5).wave > 500);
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
    CHECK(b.stage->Get<RecordingDot>() && b.stage->Texts().empty());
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

TEST(SavingIsToldAndTheFileIsListed) {
    Bench b;
    b.Open();
    b.Look();
    CHECK(b.Offers(L"保存", false) && !b.stage->Get<ui::ListRow>());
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
    CHECK(b.stage->Says(L"30 秒") && b.stage->Says(L"系统音频") && b.stage->HasTip(L"D:\\one.wav"));
    CHECK(b.stage->Get<ui::ListRow>()->Current());
    b.stage->Run(7);
    CHECK(!b.stage->Get<ui::ListRow>()->Current());
    // The button has not moved away from under the pointer, and makes room for the next file when that has gone.
    CHECK(b.stage->Get<ui::Button>()->WindowBounds() == button);
    b.stage->Scene().scene.PointerLeave();
    b.stage->Run(0.1);
    CHECK(b.stage->Get<ui::Button>()->WindowBounds().y < button.y);
}

TEST(FilesSavedFromTheWheelAreListedToo) {
    Bench b;
    b.Open();
    for (int i = 0; i < 7; ++i) {
        b.replay->Save({});
        b.replay->EndSave(Saved(L"D:\\" + std::to_wstring(i) + L".wav", 10 + i));
    }
    // Also after Mixbar was started anew.
    b.Make();
    b.Open();
    b.Look();
    CHECK(b.stage->Get<ui::ListRow>(4) && !b.stage->Get<ui::ListRow>(5));
    CHECK(b.stage->Says(L"16 秒") && b.stage->Says(L"12 秒") && !b.stage->Says(L"11 秒"));
    CHECK(b.stage->Says(L"系统音频"));
    // As it was always written, whatever the interface calls it.
    CHECK(b.state.Root()[L"panels"][L"replay"][L"files"].Items()[0][L"what"].AsString() == L"整台电脑");
}

TEST(AFileIsShownInItsFolder) {
    Bench b;
    b.Open();
    b.replay->Save({});
    b.replay->EndSave(Saved(L"D:\\one.wav"));
    b.Look();
    b.stage->Click(*b.stage->Get<ui::IconButton>());
    CHECK(b.revealed == std::vector<std::wstring>{L"D:\\one.wav"});
    CHECK(b.shell.toggled == 1);  // the overlay is put away, or it would be in front of the folder
    b.stage->Click(*b.stage->Get<ui::ListRow>());  // the row does what its button does
    CHECK(b.revealed.size() == 2 && b.shell.toggled == 2);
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
    CHECK(b.stage->Says(L"文件不存在") && !b.stage->Get<ui::IconButton>()->Enabled() && !b.stage->Get<ui::ListRow>()->onClick);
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
    CHECK(b.stage->Says(L"磁盘空间不足"));
    const ui::Rect button = b.stage->Get<ui::Button>()->WindowBounds();
    b.stage->Click(*b.stage->Get<ui::Button>());
    CHECK(!b.stage->Says(L"磁盘空间不足"));
    CHECK(b.stage->Get<ui::Button>()->WindowBounds().y == button.y);  // it can be pressed again where it was
    b.replay->EndSave(Saved(L"D:\\one.wav"));
    CHECK(!b.stage->Says(L"保存失败") && b.stage->Get<ui::ListRow>());
    b.replay->Save({});
    b.replay->EndSave(Failed(ERROR_PATH_NOT_FOUND));
    CHECK(b.stage->Says(L"保存失败") && b.stage->Says(L"文件夹不存在"));
    b.stage->Away();
    b.Look();
    CHECK(!b.stage->Says(L"保存失败"));
}

TEST(AnotherLengthKeepsTheSourceAndWhatIsHeld) {
    Bench b;
    b.sessions->Play(L"game", 7);
    b.SetProgram(L"game");
    b.Open();
    CHECK(b.RecordedPid() == 7);
    b.replay->Hold(30, Tone);
    b.Look();
    b.ChooseLength(2);
    CHECK(b.settings.Root()[L"replay"][L"seconds"].AsInt() == 60);
    const FakeReplay::Started& last = b.replay->starts.back();
    CHECK(last.seconds == 60 && last.source.pid == 7 && last.program == L"game");
    CHECK(b.replay->state.held == 30 && b.Offers(L"保存最近 30 秒"));
}

TEST(ALengthFromTheSettingsFileIsOffered) {
    Bench b;
    b.settings.Section(L"replay").Set(L"seconds", 45);
    b.Open();
    b.Look();
    CHECK(b.stage->Get<ui::DropDown>(1)->Selected() == 2);
    b.ChooseLength(0);
    CHECK(b.settings.Root()[L"replay"][L"seconds"].AsInt() == 15 && b.stage->Get<ui::DropDown>(1)->Selected() == 0);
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
    CHECK(b.stage->Texts() == (std::vector<std::wstring>{L"未保存", L"24 秒", L"系统音频"}));
    CHECK(b.timers.size() == 1 && b.timers[0].first == 60);
    b.stage->Click(*b.stage->Get<ui::IconButton>());
    CHECK(b.replay->leftoversSaved == 1 && b.replay->saves == 0 && !b.stage->Says(L"未保存"));
    b.replay->EndSave(Saved(L"D:\\one.wav", 24));
    CHECK(b.stage->Says(L"24 秒") && b.stage->Says(L"系统音频") && !b.stage->Says(L"game"));  // whose it was

    // It does not stay for ever: it takes as much memory as the buffer.
    b.replay->Hold(30, Tone);
    b.stage->Run(0.15);
    b.ChooseSource(0);
    CHECK(b.stage->Says(L"未保存") && b.timers.size() == 2);
    b.timers[1].second();
    CHECK(b.replay->leftoversDropped == 1 && !b.stage->Says(L"未保存"));
    // Silence is nothing to keep.
    b.replay->Hold(30, [](double) { return 0.0f; });
    b.stage->Run(0.15);
    b.ChooseSource(1);
    CHECK(!b.stage->Says(L"未保存") && b.timers.size() == 2);
}

TEST(AProgramThatIsNotThereIsWaitedFor) {
    Bench b;
    b.SetProgram(L"game");
    b.Open();
    CHECK(b.replay->state.waiting && b.replay->starts.empty() && b.sessions->Subscribers() == 1);
    b.Look();
    CHECK(b.stage->Says(L"等待 game 播放") && !b.stage->Get<ui::Button>()->Enabled());
    b.ChooseLength(0);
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
    CHECK(b.stage->Says(L"game 已退出") && b.stage->Get<ui::Button>()->Enabled());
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

TEST(EveryFailureOfReplayIsSaidInThePanel) {
    Bench b;
    b.Open();
    b.Look();
    const auto says = [&](Kind kind, const std::vector<std::wstring>& words, bool dot) {
        b.replay->state.capture.kind = kind;
        b.replay->Tell();
        return b.stage->Texts() == words && (b.stage->Get<RecordingDot>() != nullptr) == dot;
    };
    CHECK(says(Kind::NoDevice, {L"无输出设备"}, false));
    CHECK(says(Kind::InUse, {L"输出设备被独占"}, false));
    CHECK(says(Kind::Unsupported, {L"此版本 Windows 不支持录制单个应用"}, false));
    b.replay->state.capture.error = static_cast<HRESULT>(0x88890008);
    CHECK(says(Kind::Failed, {L"录制出错"}, false) && b.stage->HasTip(L"错误 0x88890008"));
    CHECK(says(Kind::Recording, {}, true) && !b.stage->HasTip(L"错误 0x88890008"));
    b.replay->state.capture.silenced = true;
    CHECK(says(Kind::Recording, {L"录制被其他应用静音"}, true));
}
