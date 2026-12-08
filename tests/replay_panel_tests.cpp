#include <cmath>

#include "check.h"
#include "fake_replay.h"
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
    // Chooses the n-th entry of the source list.
    void ChooseSource(size_t n) {
        ui::DropDown* source = stage->Get<ui::DropDown>();
        stage->Click(*source);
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
    void ChooseLength(size_t n, size_t of) {
        const ui::Segmented* s = stage->Get<ui::Segmented>();
        const ui::Rect r = s->WindowBounds();
        stage->Scene().Click({r.x + r.w * (n + 0.5f) / of, r.Center().y});
        stage->Run(0.3);
    }
    void SetProgram(const std::wstring& name) {
        json::Value program = json::Value::Object();
        program.Set(L"key", name);
        program.Set(L"name", name);
        state.Section(L"panels").At(L"replay").Set(L"program", std::move(program));
    }
    DWORD RecordedPid() const { return replay->state.running ? replay->state.source.pid : 0; }
};

}  // namespace

// ---------------------------------------------------------------- the words

TEST(ReplaySaysWhatItHolds) {
    CHECK(HeldWords(0.4, 30) == L"刚开始录，满 30 秒后只留最新的");
    CHECK(HeldWords(24.9, 30) == L"已录下 24 秒，满 30 秒后只留最新的");
    CHECK(HeldWords(84, 120) == L"已录下 1 分 24 秒，满 2 分钟后只留最新的");
    CHECK(HeldWords(30, 30) == L"始终保留最近 30 秒");
}

TEST(ReplaySaysWhatItRecordsOrWhyNot) {
    const auto with = [](Kind kind) {
        Replay::State s = Recording(12);
        s.capture.kind = kind;
        return WhatReplayDoes(s);
    };
    CHECK(WhatReplayDoes(Recording(12)).recording && WhatReplayDoes(Recording(12)).title == L"正在录整台电脑的声音");
    CHECK(WhatReplayDoes(Recording(12, 30, L"Spotify")).title == L"正在录 Spotify 的声音");
    CHECK(WhatReplayDoes(Recording(12, 30, L"网易云音乐")).title == L"正在录网易云音乐的声音");
    for (Kind kind : {Kind::Starting, Kind::NoDevice, Kind::InUse, Kind::Unsupported, Kind::Failed}) CHECK(!with(kind).recording);
    CHECK(with(Kind::NoDevice).title.find(L"没有输出设备") == 0);
    CHECK(with(Kind::InUse).text.find(L"独占") != std::wstring::npos);
    CHECK(with(Kind::Unsupported).text.find(L"请把来源改为整台电脑") != std::wstring::npos);
    Replay::State failed = Recording(12);
    failed.capture.kind = Kind::Failed;
    failed.capture.error = static_cast<HRESULT>(0x88890008);
    CHECK(WhatReplayDoes(failed).text.find(L"0x88890008") != std::wstring::npos);

    Replay::State ended = Recording(12, 30, L"Spotify");
    ended.capture.ended = true;
    CHECK(!WhatReplayDoes(ended).recording && WhatReplayDoes(ended).title == L"Spotify 已退出");
    Replay::State waiting;
    waiting.waiting = true;
    waiting.program = L"Spotify";
    CHECK(!WhatReplayDoes(waiting).recording && WhatReplayDoes(waiting).title == L"等待 Spotify 出声");
    CHECK(WhatReplayDoes(waiting).text.find(L"现在没有录任何声音") != std::wstring::npos);
}

TEST(ReplayWarnsOnlyWhenItMatters) {
    audio::Program p;
    p.volume = 1;
    CHECK(ReplayWarning(Recording(30), nullptr, 0.5f).empty());
    CHECK(ReplayWarning(Recording(30), nullptr, 0).empty());  // nothing plays: that is no fault
    CHECK(ReplayWarning(Recording(30), &p, 0.5f).empty());
    CHECK(ReplayWarning(Recording(30), nullptr, 0.004f).find(L"录到的声音很轻") == 0);
    CHECK(ReplayWarning(Recording(3), nullptr, 0.004f).empty());  // it may have only begun to fade in
    p.volume = 0.2f;
    CHECK(ReplayWarning(Recording(30), &p, 0.5f) == L"这个程序的音量只有 20%，录下来的也这么轻。");
    p.muted = true;
    CHECK(ReplayWarning(Recording(30), &p, 0).find(L"已静音") != std::wstring::npos);
    Replay::State silenced = Recording(30);
    silenced.capture.silenced = true;
    CHECK(ReplayWarning(silenced, nullptr, 0).find(L"有别的程序不断把 Mixbar 的录音调低或静音") == 0);
    silenced.capture.kind = Kind::NoDevice;
    CHECK(ReplayWarning(silenced, nullptr, 0).empty());  // there is a worse problem, and it is told already
}

TEST(TheButtonSaysWhatItWouldSave) {
    CHECK(SaveHint(Recording(24.5)) == L"存下最近 24 秒，录音不中断");
    CHECK(SaveHint(Recording(0.5)) == L"还没有可存的声音");
    CHECK(SaveHint({}) == L"还没有可存的声音");
    Replay::State s = Recording(24.5);
    s.capture.kind = Kind::NoDevice;
    CHECK(SaveHint(s) == L"存下最近 24 秒");
    s.saving = 1;
    CHECK(SaveHint(s) == L"正在存…");
}

TEST(WhatCameOfSavingIsSaidInWordsThatHelp) {
    CHECK(SavedWords(Saved(L"D:\\a.wav", 29.98)) == L"已存下 30 秒");
    SavedReplay silent = Saved(L"D:\\a.wav", 12);
    silent.silent = true;
    CHECK(SavedWords(silent) == L"已存下 12 秒，其中没有声音");
    CHECK(SaveFailure(Saved(L"D:\\a.wav"), 30).empty());
    const std::wstring full = SaveFailure(Failed(ERROR_DISK_FULL), 30);
    CHECK(full.find(L"磁盘空间不足") != std::wstring::npos && full.find(L"D:\\Music\\Mixbar") != std::wstring::npos);
    CHECK(full.find(L"会在 30 秒内被新的替换") != std::wstring::npos);
    CHECK(SaveFailure(Failed(ERROR_PATH_NOT_FOUND), 30).find(L"找不到保存文件夹") != std::wstring::npos);
    CHECK(SaveFailure(Failed(ERROR_ACCESS_DENIED), 30).find(L"没有写入保存文件夹的权限") != std::wstring::npos);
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
    CHECK(b.stage->Says(L"正在录整台电脑的声音") && b.stage->Says(L"关闭面板就停止，没存下的声音随即清除"));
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
    CHECK(!b.stage->Get<ui::Button>()->Enabled() && b.stage->Says(L"还没有。WAV 文件会放在「音乐」文件夹的 Mixbar 里。"));
    b.replay->Hold(30, Tone);
    b.stage->Run(0.15);
    b.stage->Click(*b.stage->Get<ui::Button>());
    CHECK(b.replay->saves == 1 && b.stage->Says(L"正在存…"));
    b.replay->EndSave(Saved(L"D:\\one.wav"));
    CHECK(b.stage->Says(L"已存下 30 秒") && b.stage->Says(L"30 秒，整台电脑"));
    CHECK(b.stage->Get<ui::ListRow>()->Current());
    b.stage->Run(7);
    CHECK(!b.stage->Says(L"已存下 30 秒") && b.stage->Says(L"存下最近 30 秒，录音不中断"));
    CHECK(!b.stage->Get<ui::ListRow>()->Current());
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
    CHECK(b.stage->Says(L"16 秒，整台电脑") && b.stage->Says(L"12 秒，整台电脑") && !b.stage->Says(L"11 秒，整台电脑"));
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
    CHECK(b.stage->Says(L"找不到了，可能已移走或删除") && !b.stage->Get<ui::IconButton>()->Enabled());
}

TEST(AFailureToSaveStaysUntilItWasSeenOrIsOver) {
    Bench b;
    b.Open();
    b.replay->Hold(30, Tone);
    b.replay->Save({});  // from the wheel, with the overlay put away
    b.replay->EndSave(Failed(ERROR_DISK_FULL));
    b.Look();
    CHECK(b.stage->Says(L"没能存下：磁盘空间不足"));
    b.stage->Run(10);
    CHECK(b.stage->Says(L"没能存下：磁盘空间不足"));
    const ui::Rect button = b.stage->Get<ui::Button>()->WindowBounds();
    b.stage->Click(*b.stage->Get<ui::Button>());
    CHECK(!b.stage->Says(L"磁盘空间不足"));
    CHECK(b.stage->Get<ui::Button>()->WindowBounds().y == button.y);  // it can be pressed again where it was
    b.replay->EndSave(Saved(L"D:\\one.wav"));
    CHECK(b.stage->Says(L"已存下 30 秒") && b.stage->Get<ui::ListRow>());
    b.replay->Save({});
    b.replay->EndSave(Failed(ERROR_PATH_NOT_FOUND));
    CHECK(b.stage->Says(L"没能存下：找不到保存文件夹"));
    b.stage->Away();
    b.Look();
    CHECK(!b.stage->Says(L"没能存下"));
}

TEST(AnotherLengthKeepsTheSourceAndWhatIsHeld) {
    Bench b;
    b.sessions->Play(L"game", 7);
    b.SetProgram(L"game");
    b.Open();
    CHECK(b.RecordedPid() == 7);
    b.replay->Hold(30, Tone);
    b.Look();
    b.ChooseLength(2, 4);
    CHECK(b.settings.Root()[L"replay"][L"seconds"].AsInt() == 60);
    const FakeReplay::Started& last = b.replay->starts.back();
    CHECK(last.seconds == 60 && last.source.pid == 7 && last.program == L"game");
    CHECK(b.replay->state.held == 30 && b.stage->Says(L"已录下 30 秒，满 1 分钟后只留最新的"));
}

TEST(ALengthFromTheSettingsFileIsOffered) {
    Bench b;
    b.settings.Section(L"replay").Set(L"seconds", 45);
    b.Open();
    b.Look();
    CHECK(b.stage->Get<ui::Segmented>()->Selected() == 2);
    b.ChooseLength(0, 5);
    CHECK(b.settings.Root()[L"replay"][L"seconds"].AsInt() == 15 && b.stage->Get<ui::Segmented>()->Selected() == 0);
}

TEST(AnotherSourceIsRecordedFromTheStartAndRemembered) {
    Bench b;
    b.sessions->Play(L"player", 5);
    b.sessions->Play(L"game", 7);
    b.sessions->PlaySystemSounds();  // nobody can record those alone
    b.Open();
    b.Look();
    b.replay->Hold(30, Tone);
    CHECK(b.stage->Says(L"换来源会从头录，已录下的不保留"));  // before it is done
    b.ChooseSource(1);                                        // by name: game, then player
    CHECK(b.RecordedPid() == 7 && b.replay->state.program == L"game" && b.replay->state.held == 0);
    CHECK(!b.replay->starts.back().sameProgram);
    CHECK(b.stage->Says(L"正在录 game 的声音"));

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

TEST(AProgramThatIsNotThereIsWaitedFor) {
    Bench b;
    b.SetProgram(L"game");
    b.Open();
    CHECK(b.replay->state.waiting && b.replay->starts.empty() && b.sessions->Subscribers() == 1);
    b.Look();
    CHECK(b.stage->Says(L"等待 game 出声") && !b.stage->Get<ui::Button>()->Enabled());
    b.ChooseLength(0, 4);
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
    const auto says = [&](Kind kind, const wchar_t* words) {
        b.replay->state.capture.kind = kind;
        b.replay->Tell();
        return b.stage->Says(words);
    };
    CHECK(says(Kind::NoDevice, L"没有输出设备，录不到声音"));
    CHECK(says(Kind::InUse, L"输出设备被独占，录不到声音"));
    CHECK(says(Kind::Unsupported, L"这个版本的 Windows 不能只录一个程序"));
    CHECK(says(Kind::Failed, L"录音出错，正在重试"));
    CHECK(says(Kind::Recording, L"正在录整台电脑的声音"));
    b.replay->state.capture.silenced = true;
    CHECK(says(Kind::Recording, L"有别的程序不断把 Mixbar 的录音调低或静音"));
}
