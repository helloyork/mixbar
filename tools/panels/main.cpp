// panels: draws the control panels of the overlay, Replay buffer and Settings into PNGs, with made-up data.
//
//   panels <folder> [name] [--lang en|zh-CN] [--cover <image file>]
//
// The usual, the crowded, the failing and the empty case of each, at the size it opens with, the least it can have
// and a large one side by side, at 96, 144 and 192 DPI. With a name ("volume-many"), only the cases that have it in
// theirs. In English unless --lang says otherwise, and the made-up names and titles with it. --cover: the media panels
// show this picture (JPEG, PNG, whatever WIC reads) as the cover instead of the drawn one. Nothing is shown, heard or
// changed.

#include <windows.h>

#include <objbase.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <fstream>
#include <iterator>
#include <functional>
#include <string>
#include <vector>

#include "core/language.h"
#include "core/log.h"
#include "core/tr.h"
#include "core/ui_thread.h"
#include "fake_outputs.h"
#include "fake_players.h"
#include "fake_replay.h"
#include "fake_volume.h"
#include "features/panels/media_panel.h"
#include "features/panels/output_panel.h"
#include "features/panels/replay_panel.h"
#include "features/panels/settings_panel.h"
#include "features/panels/volume_panel.h"
#include "panel_stage.h"
#include "ui/offscreen.h"
#include "ui/picture.h"

using namespace mixbar;
using namespace std::chrono_literals;

namespace {

// ---- drawing

struct Frame {
    const wchar_t* name;
    ui::Size size;
};

// Makes the panel three times, lets each settle, and draws them next to each other. `run` is called between steps
// and lets the made-up world answer; `pose` is called when the view is there and may move the pointer.
struct Shot {
    std::wstring name;
    ui::Size large;
    std::function<std::unique_ptr<Panel>(Surroundings&)> make;
    std::function<void()> run = [] {};
    std::function<void(PanelStage&)> pose = [](PanelStage&) {};
    int steps = 40;
};

bool Draw(const Shot& shot, const std::wstring& folder, int dpi) {
    const float scale = dpi / 96.0f;
    struct Made {
        Surroundings around;
        std::unique_ptr<Panel> panel;
        std::unique_ptr<PanelStage> stage;
        ui::Size size;
    };
    std::vector<std::unique_ptr<Made>> made;
    ui::Size all;
    for (int i = 0; i < 3; ++i) {
        auto m = std::make_unique<Made>();
        m->panel = shot.make(m->around);
        m->size = i == 0 ? m->panel->Info().size : i == 1 ? m->panel->Info().least : shot.large;
        m->stage = std::make_unique<PanelStage>(*m->panel, m->size, scale);
        for (int s = 0; s < shot.steps; ++s) {
            shot.run();
            m->stage->Step();
            if (s == shot.steps / 2) shot.pose(*m->stage);
            Sleep(3);  // for what is decoded and looked up on other threads
        }
        all.w += m->size.w + PanelStage::kRoom;
        all.h = std::max(all.h, m->size.h + 2 * PanelStage::kRoom);
        made.push_back(std::move(m));
    }
    all.w += PanelStage::kRoom;
    ui::Offscreen out(all, scale);
    if (!out.Ok()) return false;
    out.Backdrop();
    out.GetCanvas().Fill({0, 0, all.w, all.h}, 0, ui::Black(0.35f));  // the overlay's dimmed screen
    float x = 0;
    for (const auto& m : made) {
        out.Draw(m->stage->scene, {x, 0});
        x += m->size.w + PanelStage::kRoom;
    }
    return out.Save(folder + L"\\" + shot.name + Fmt(L"-%d.png", dpi));
}

// ---- App volume

// Says about Solo what the picture needs.
struct PaintedSolo : SoloStatus::Control {
    void Start(const std::wstring&, HWND) override {}
    void End(HWND) override {}
    bool Heard(const audio::Session& s) const override { return s.name == name; }
    bool Silenced(const audio::Session& s) const override { return s.muted && s.name != byHand; }
    std::wstring name, byHand;
};

struct World {
    std::shared_ptr<FakeSessions> sessions = std::make_shared<FakeSessions>();
    std::shared_ptr<PaintedSolo> painted = std::make_shared<PaintedSolo>();
    std::shared_ptr<SoloStatus> solo = std::make_shared<SoloStatus>();
    Microsoft::WRL::ComPtr<FakeVolume> volume = Microsoft::WRL::Make<FakeVolume>();
    audio::VolumeEndpoint device{volume, Sample(L"Speakers (Realtek(R) Audio)", L"扬声器 (Realtek(R) Audio)"), audio::DeviceForm::Speakers};

    void Add(const std::wstring& name, const std::wstring& path, float volume_, float peak, bool muted = false) {
        FakeSessions::Session& s = sessions->Play(path, static_cast<DWORD>(sessions->world.size() + 100));
        s.name = name;
        s.volume = volume_;
        s.peak = peak;
        s.active = peak > 0;
        s.muted = muted;
    }
    void AddSystemSounds(float volume_, bool muted = false) {
        FakeSessions::Session& s = sessions->PlaySystemSounds();
        s.name = Tr(Str::SystemSounds);
        s.volume = volume_;
        s.active = false;
        s.muted = muted;
    }
    // Everybody but this one is silent, and one of them because the user wanted it.
    void SoloFor(const std::wstring& name, const std::wstring& byHand, const std::wstring& path) {
        painted->name = name;
        painted->byHand = byHand;
        for (FakeSessions::Session& s : sessions->world) s.muted = s.name != name;
        solo->SetControl(painted.get());
        solo->Set(true, {100, path, name});
    }
    Shot Make(const std::wstring& name) {
        Shot shot;
        shot.name = L"volume-" + name;
        shot.large = {900, 560};
        shot.make = [w = *this](Surroundings& around) {
            return MakeVolumePanel(around.services, w.sessions, w.solo, [device = w.device] { return device; });
        };
        shot.run = [s = sessions] { s->Pump(); };
        return shot;
    }
};

std::wstring Folder(const wchar_t* variable) {
    wchar_t path[MAX_PATH] = L"";
    ExpandEnvironmentStringsW(variable, path, MAX_PATH);
    return path;
}

const wchar_t* LongName() {
    return Sample(L"A Game with a Very Long Name: Ultimate Deluxe Edition of the Year", L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)");
}

// The first `count` of them, and the system sounds.
World Programs(int count) {
    const std::wstring w = Folder(L"%SystemRoot%"), p = Folder(L"%ProgramFiles(x86)%");
    World world;
    const auto add = [&](const wchar_t* name, const std::wstring& path, float volume, float peak, bool muted = false) {
        if (count-- > 0) world.Add(name, path, volume, peak, muted);
    };
    add(L"Microsoft Edge", p + L"\\Microsoft\\Edge\\Application\\msedge.exe", 0.72f, 0.42f);
    add(L"Windows Media Player", p + L"\\Windows Media Player\\wmplayer.exe", 1.0f, 0.18f);
    add(Sample(L"Windows Explorer", L"资源管理器"), w + L"\\explorer.exe", 0.46f, 0, true);
    add(LongName(), w + L"\\System32\\mmc.exe", 0.88f, 0.75f);
    add(Sample(L"App without an icon", L"没有图标的应用"), w + L"\\no-such-program.exe", 0.30f, 0.06f);
    world.AddSystemSounds(0.24f);
    world.sessions->front = {100, p + L"\\Microsoft\\Edge\\Application\\msedge.exe", L"Microsoft Edge"};
    return world;
}

World ManyPrograms() {
    const std::wstring s = Folder(L"%SystemRoot%") + L"\\System32\\";
    const wchar_t* const files[] = {L"notepad.exe", L"mspaint.exe", L"calc.exe", L"cmd.exe", L"taskmgr.exe", L"mmc.exe",
                                    L"osk.exe", L"magnify.exe", L"charmap.exe", L"dxdiag.exe", L"msinfo32.exe", L"control.exe",
                                    L"perfmon.exe", L"resmon.exe", L"wscript.exe", L"mstsc.exe", L"cleanmgr.exe", L"dfrgui.exe",
                                    L"eudcedit.exe", L"iexpress.exe"};
    World world;
    world.device.form = audio::DeviceForm::Headphones;
    for (int i = 0; i < 20; ++i) {
        std::wstring name = i % 4 == 1   ? Fmt(Sample(L"App number %d, with a name too long for a panel of any width, and more (Definitive Edition)",
                                                L"第 %d 个应用，名字长得在任何宽度的面板里都放不下，后面还有 (Definitive Edition)"),
                                         i + 1)
                            : i % 4 == 2 ? Fmt(L"Program-without-a-single-space-in-its-name-%d", i + 1)
                            : i % 4 == 3 ? Fmt(L"%d", i + 1)
                                         : Fmt(Sample(L"App %d", L"应用 %d"), i + 1);
        world.Add(name, s + files[i], static_cast<float>((i * 37) % 101) / 100, i < 12 ? 0.05f + 0.08f * i : 0, i % 7 == 3);
    }
    world.AddSystemSounds(1);
    world.sessions->front = {108, s + files[8], L""};
    return world;
}

// The strip that is the second from the left.
ui::View* SecondStrip(PanelStage& stage) {
    const auto* list = FindView<ui::SideList>(*stage.content);
    return list && list->Content().Children().size() > 1 ? list->Content().Children()[1].get() : nullptr;
}

std::vector<Shot> VolumeShots() {
    std::vector<Shot> shots;
    shots.push_back(Programs(5).Make(L"usual"));
    shots.push_back(Programs(1).Make(L"one"));
    shots.push_back(ManyPrograms().Make(L"many"));
    // In the middle of them, with the pointer there: the bar, and a strip that lights up.
    shots.push_back(ManyPrograms().Make(L"scrolled"));
    shots.back().pose = [](PanelStage& stage) {
        auto* list = FindView<ui::SideList>(*stage.content);
        stage.scene.PointerMove({list->WindowBounds().x + 40, list->WindowBounds().Center().y});
        list->ScrollTo(78 * 4);
    };
    World muted = ManyPrograms();
    for (auto& s : muted.sessions->world) s.muted = true;
    muted.volume->muted = true;
    shots.push_back(muted.Make(L"muted"));
    {
        World solo = Programs(5);
        solo.SoloFor(L"Microsoft Edge", Sample(L"Windows Explorer", L"资源管理器"), solo.sessions->front.path);
        shots.push_back(solo.Make(L"solo"));
    }
    {
        // Solo from the wheel for a program that has no sound.
        World solo = Programs(5);
        solo.SoloFor(Sample(L"Notepad", L"记事本"), Sample(L"Windows Explorer", L"资源管理器"), Folder(L"%SystemRoot%") + L"\\System32\\notepad.exe");
        solo.sessions->front = {7, solo.solo->Target().path, Sample(L"Notepad", L"记事本")};
        shots.push_back(solo.Make(L"solo-soundless"));
    }
    {
        // One fader is in the hand. Meanwhile one program has exited and another has come.
        World world = Programs(5);
        Shot shot = world.Make(L"held");
        shot.make = [world](Surroundings& around) {
            *world.sessions = *Programs(5).sessions;
            return MakeVolumePanel(around.services, world.sessions, world.solo, [device = world.device] { return device; });
        };
        shot.pose = [world](PanelStage& stage) {
            const ui::Fader& fader = *FindView<ui::Fader>(*SecondStrip(stage));
            const auto at = [&](float value) { return fader.WindowBounds().Origin() + fader.CapAt(value); };
            stage.scene.PointerDown(at(fader.Value()));
            stage.scene.PointerMove(at(0.6f));
            world.sessions->Quit(101);
            World more = world;
            more.Add(Sample(L"App just opened", L"刚打开的应用"), Folder(L"%SystemRoot%") + L"\\System32\\notepad.exe", 0.6f, 0.5f);
            world.sessions->Tell();
        };
        shots.push_back(shot);
    }
    shots.push_back(World().Make(L"none"));
    World lost;
    lost.device = {};
    shots.push_back(lost.Make(L"no-device"));
    return shots;
}

// ---- Output devices

struct Devices {
    std::shared_ptr<FakeOutputs> system = std::make_shared<FakeOutputs>();
    std::vector<std::wstring> skipped;

    Shot Make(const std::wstring& name) {
        Shot shot;
        shot.name = L"output-" + name;
        shot.large = {620, 420};
        shot.make = [d = *this](Surroundings& around) {
            auto outputs = std::make_shared<Outputs>(around.services, d.system);
            for (const std::wstring& id : d.skipped) outputs->SetSkipped(id, true);
            return MakeOutputPanel(around.services, outputs);
        };
        shot.run = [s = system] { s->Tell(); };
        return shot;
    }
};

std::vector<Shot> OutputShots() {
    using audio::DeviceForm;
    const audio::OutputList usual = {{L"1", Sample(L"Speakers", L"扬声器"), L"Realtek(R) Audio", DeviceForm::Speakers},
                                     {L"2", Sample(L"Headphones", L"头戴式耳机"), L"3- WH-1000XM5", DeviceForm::Headphones},
                                     {L"3", L"UHD Monitor", L"NVIDIA High Definition Audio", DeviceForm::Display},
                                     {L"4", Sample(L"Digital Output", L"数字输出"), L"Realtek(R) Audio", DeviceForm::Digital}};
    const auto tile = [](PanelStage& stage, const wchar_t* id) -> ui::View* {
        const auto* tiles = FindView<ui::TileList>(*stage.content);
        return tiles ? tiles->RowFor(id) : nullptr;
    };
    std::vector<Shot> shots;
    Devices d;
    d.system->Set(usual, L"2");
    d.skipped = {L"4"};
    shots.push_back(d.Make(L"usual"));
    // The pointer on one that could be left out, and on the button of the one that is in use.
    shots.push_back(d.Make(L"hover"));
    shots.back().pose = [tile](PanelStage& stage) {
        stage.scene.PointerMove(tile(stage, L"1")->WindowBounds().Center());
    };
    shots.push_back(d.Make(L"hover-current"));
    shots.back().pose = [tile](PanelStage& stage) {
        const ui::Rect r = tile(stage, L"2")->WindowBounds();
        stage.scene.PointerMove({r.Right() - 22, r.y + 22});
    };

    Devices calls;
    calls.system->Set(usual, L"1", L"2");
    calls.skipped = {L"1"};  // in use and left out
    shots.push_back(calls.Make(L"calls"));

    Devices slow;
    slow.system->Set(usual, L"1");
    slow.system->wait = true;
    shots.push_back(slow.Make(L"switching"));
    shots.back().pose = [tile](PanelStage& stage) { stage.Click(tile(stage, L"3")->WindowBounds().Center()); };

    Devices many;
    audio::OutputList list;
    for (int i = 0; i < 14; ++i) {
        const std::wstring id = std::to_wstring(i);
        list.push_back({id, i % 3 == 0 ? Fmt(Sample(L"Output device with a name too long for a whole line %d (S/PDIF)", L"名字很长的输出设备，写满一整行还不够 %d (S/PDIF)"), i + 10)
                                       : Fmt(L"Line %d", i + 10),
                        i % 3 == 1 ? L"" : L"Focusrite Scarlett 18i20 USB Audio Interface (3rd Generation)",
                        static_cast<DeviceForm>(i % 6)});
        if (i % 4 == 2) many.skipped.push_back(id);
    }
    many.system->Set(list, L"3", L"0");
    shots.push_back(many.Make(L"many"));
    shots.back().pose = [](PanelStage& stage) {
        stage.scene.PointerMove(FindView<ui::TileList>(*stage.content)->WindowBounds().Center());
    };

    // Two displays of a kind, and one device that Windows has met at two sockets.
    Devices twins;
    twins.system->Set({{L"1", L"UHD Monitor", L"NVIDIA High Definition Audio", DeviceForm::Display},
                       {L"2", L"UHD Monitor", L"NVIDIA High Definition Audio", DeviceForm::Display},
                       {L"3", Sample(L"Speakers", L"扬声器"), L"2- Gaming Headset", DeviceForm::Speakers},
                       {L"4", Sample(L"Speakers", L"扬声器"), L"3- Gaming Headset", DeviceForm::Headset}},
                      L"1");
    shots.push_back(twins.Make(L"twins"));

    Devices one;
    one.system->Set({usual[0]}, L"1");
    shots.push_back(one.Make(L"one"));
    Devices none;
    none.system->Set({}, L"");
    shots.push_back(none.Make(L"none"));
    return shots;
}

// ---- Media

// --cover: the picture the media panels show, as a file of an image. Never checked in.
std::wstring g_cover;

// A picture that looks like a cover: a bitmap file, wider than it is high. Or the one --cover names.
std::shared_ptr<const media::Cover> MakeCover() {
    if (!g_cover.empty()) {
        std::ifstream in(g_cover, std::ios::binary);
        auto bytes = std::make_shared<media::Cover>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
        if (!bytes->empty()) return bytes;
        std::printf("could not read %ls; the drawn cover instead\n", g_cover.c_str());
    }
    constexpr int w = 480, h = 360;
    auto f = std::make_shared<media::Cover>(54 + w * h * 4);
    const auto put = [&](size_t at, uint32_t v, int bytes) {
        for (int i = 0; i < bytes; ++i) (*f)[at + i] = static_cast<uint8_t>(v >> (8 * i));
    };
    (*f)[0] = 'B', (*f)[1] = 'M';
    put(2, static_cast<uint32_t>(f->size()), 4), put(10, 54, 4), put(14, 40, 4);
    put(18, w, 4), put(22, h, 4), put(26, 1, 2), put(28, 32, 2), put(34, w * h * 4, 4);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            const float dx = (x - w * 0.5f) / h, dy = (y - h * 0.42f) / h, r = std::sqrt(dx * dx + dy * dy);
            const float sun = std::clamp((0.24f - r) * 60, 0.0f, 1.0f), sky = static_cast<float>(y) / h;
            const float sea = y < h * 0.36f ? 1.0f : 0.0f;
            const auto mix = [&](float a, float b, float c, float s) {
                const float base = (a + (b - a) * sky) * (1 - 0.55f * sea * (0.6f + 0.4f * std::sin(y * 0.35f)));
                return static_cast<uint32_t>(std::clamp(base + (c - base) * sun * (1 - sea * 0.6f) + s * r, 0.0f, 255.0f));
            };
            put(54 + (static_cast<size_t>(y) * w + x) * 4,
                mix(236, 38, 255, 0) << 16 | mix(112, 34, 226, 10) << 8 | mix(96, 92, 168, 30), 4);
        }
    }
    return f;
}

struct Players {
    std::shared_ptr<FakePlayers> system = std::make_shared<FakePlayers>();
    media::State state;
    std::wstring chosen;
    ui::Size large{420, 560};

    static media::Player Music() {
        media::Player p;
        p.ref = {L"Spotify.exe", 0};
        p.name = L"Spotify";
        p.title = Sample(L"Sunset by the Sea", L"海边的日落");
        p.artist = Sample(L"Morning Radio", L"晨间电台");
        p.cover = MakeCover();
        p.playback = media::Playback::Playing;
        p.can = {false, true, true, true, true, true};
        p.duration = 247s;
        p.position = 83s;
        p.asOf = Time();
        return p;
    }
    static media::Clock::time_point Time() { return media::Clock::time_point(std::chrono::hours(500000)); }

    Shot Make(const std::wstring& name) {
        Shot shot;
        shot.name = L"media-" + name;
        shot.large = large;
        shot.make = [p = *this](Surroundings& around) {
            p.system->names = {{Sample(L"wmplayer.exe", L"cloudmusic.exe"), Sample(L"Windows Media Player", L"网易云音乐")}};
            if (!p.chosen.empty()) around.settings.Section(L"media").Set(L"player", p.chosen);
            return MakeMediaPanel(around.services, std::make_shared<PlayerControl>(around.services, p.system), Time);
        };
        shot.run = [p = *this] {
            p.system->Set(p.state);
            p.system->AnswerNames();
        };
        return shot;
    }
};

std::vector<Shot> MediaShots() {
    std::vector<Shot> shots;
    const auto with = [](media::Player p) {
        Players players;
        media::Player video;
        video.ref = {L"MSEdge", 0};
        video.name = L"Microsoft Edge";
        players.state.players = {std::move(p), video};
        players.state.system = 0;
        return players;
    };
    shots.push_back(with(Players::Music()).Make(L"usual"));
    // One player: nothing to choose between. The third one is wide and low.
    Players single = with(Players::Music());
    single.state.players.pop_back();
    single.large = {620, 300};
    shots.push_back(single.Make(L"single"));

    media::Player longer = Players::Music();
    longer.title = Sample(L"Symphony No. 9 in D minor, Op. 125 \"Choral\": IV. Presto – Allegro assai – Finale for four soloists, choir and orchestra (2024 remaster)",
                          L"Symphony No. 9 in D minor, Op. 125 \"Choral\": IV. Presto – Allegro assai – 为四位独唱、合唱与乐队而作的终曲（2024 年重制版）");
    longer.artist = Sample(L"Berliner Philharmoniker, Herbert von Karajan, Wiener Singverein, and many others nobody wrote down",
                           L"Berliner Philharmoniker, Herbert von Karajan, Wiener Singverein, 以及其他许多没有写下来的人");
    longer.name = Sample(L"A Player with a Very, Very Long Name (Preview Edition)", L"一个名字也很长很长的播放器 (Preview Edition)");
    longer.duration = 2h + 4min + 9s;
    longer.position = 1h + 2min + 45s;
    longer.playback = media::Playback::Paused;
    longer.can = {true, false, true, true, true, true};
    shots.push_back(with(longer).Make(L"long"));
    shots.back().pose = [](PanelStage& stage) {
        const ui::Rect r = FindView<ui::Slider>(*stage.content)->WindowBounds();
        stage.scene.PointerMove(r.Center());
    };

    // A stream in a browser: no cover, no end, nothing before or after it, no seeking.
    media::Player live = Players::Music();
    live.cover = nullptr;
    live.title = Sample(L"Late Night Radio, Live", L"深夜电台直播");
    live.artist = L"";
    live.duration = 0s;
    live.can = {false, true, true, false, false, false};
    shots.push_back(with(live).Make(L"live"));

    // It plays, and that is all it says.
    media::Player mute = Players::Music();
    mute.title = mute.artist = L"";
    mute.cover = nullptr;
    mute.can = {};
    mute.duration = mute.position = 0s;
    mute.asOf = {};
    shots.push_back(with(mute).Make(L"untold"));

    // It has an end, and cannot be told to go anywhere in it.
    media::Player fixed = Players::Music();
    fixed.can.seek = false;
    fixed.can.next = fixed.can.previous = false;
    fixed.cover = nullptr;
    shots.push_back(with(fixed).Make(L"no-cover"));

    shots.push_back(Players().Make(L"none"));
    Players closed = with(Players::Music());
    closed.chosen = Sample(L"wmplayer.exe", L"cloudmusic.exe");
    shots.push_back(closed.Make(L"closed"));

    shots.push_back(with(Players::Music()).Make(L"choosing"));
    shots.back().pose = [](PanelStage& stage) {
        const ui::Rect r = stage.bar->WindowBounds();
        stage.scene.PointerDown(r.Center());
        stage.scene.PointerUp(r.Center());
    };
    return shots;
}

// ---- Replay buffer

constexpr double kClock = 1796106401;  // a day in December 2026

// Somebody speaking over music, so that it looks like sound: loud and quiet in phrases, with pauses.
float Speech(double ago) {
    const double phrase = std::fmod(ago, 4.3), word = std::fmod(ago, 0.41) / 0.41;
    const double loud = phrase < 3.2 ? 0.32 * std::pow(std::sin(3.14159 * word), 2) * (0.6 + 0.4 * std::sin(ago * 2.1)) : 0.0;
    return static_cast<float>((0.04 + loud) * std::sin(ago * 2000));
}

void AddFile(json::Value& files, const wchar_t* what, double seconds, double ago, bool silent = false) {
    json::Value f = json::Value::Object();
    f.Set(L"path", Fmt(L"D:\\%ls %.0f.wav", Tr(Str::ReplayFile).c_str(), ago));
    f.Set(L"what", what);
    f.Set(L"seconds", seconds);
    f.Set(L"at", kClock - ago);
    f.Set(L"silent", silent);
    files.Append(std::move(f));
}

struct Recorded {
    std::wstring name;
    double held = 30;  // seconds of sound, put in once the panel is there
    float gain = 1;
    int files = 3;          // saved before
    std::wstring program;   // recorded instead of everything
    // After the sound is there. May move the clock on.
    std::function<void(FakeReplay&, double& clock)> then = {};
};

// The made-up world of the panel being drawn. Draw makes the panels one after the other, so one at a time.
struct ReplayWorld {
    std::shared_ptr<FakeSessions> sessions;
    std::shared_ptr<FakeReplay> replay;
    double clock = kClock;
};

Shot ReplayShot(const Recorded& r) {
    const auto world = std::make_shared<std::shared_ptr<ReplayWorld>>();
    Shot shot;
    shot.name = L"replay-" + r.name;
    shot.large = {760, 560};
    shot.make = [r, world](Surroundings& around) {
        auto w = std::make_shared<ReplayWorld>();
        w->sessions = std::make_shared<FakeSessions>();
        DWORD pid = 100;
        for (const wchar_t* n : {L"Microsoft Edge", L"Windows Media Player", LongName()}) w->sessions->Play(n, ++pid).muted = n[0] == L'W';
        around.settings.Section(L"replay").Set(L"seconds", 30);
        json::Value& mine = around.state.Section(L"panels").At(L"replay");
        mine = json::Value::Object();
        if (r.files) {
            json::Value files = json::Value::Array();
            AddFile(files, L"整台电脑", 30, 340);
            if (r.files > 1) AddFile(files, L"Microsoft Edge", 30, 2700);
            if (r.files > 2) AddFile(files, L"整台电脑", 12.4, 3000, true);
            mine.Set(L"files", std::move(files));
        }
        if (!r.program.empty()) {
            json::Value program = json::Value::Object();
            program.Set(L"key", r.program);
            program.Set(L"name", r.program);
            mine.Set(L"program", std::move(program));
        }
        w->replay = std::make_shared<FakeReplay>(around.settings);
        ReplayOutside outside;
        outside.find = [](const std::wstring&, std::function<void(bool)> done) { done(true); };
        outside.reveal = [](const std::wstring&) {};  // nothing is clicked here, and Explorer is never to open
        outside.after = [](double, std::function<void()>) { return std::make_unique<audio::Subscription>(); };
        outside.clock = [w] { return w->clock; };
        *world = w;
        return MakeReplayPanel(around.services, w->replay, w->sessions, outside);
    };
    shot.run = [world] {
        if (*world) (*world)->sessions->Pump();
    };
    shot.pose = [r, world](PanelStage&) {
        ReplayWorld& w = **world;
        FakeReplay& replay = *w.replay;
        if (r.held > 0) {
            if (replay.state.waiting) replay.Start({audio::CaptureSource::Kind::Program, {}, 7}, r.program, false);
            replay.Hold(r.held, [&](double ago) { return r.gain * Speech(ago); });
        }
        if (r.then) r.then(replay, w.clock);
        replay.Tell();
    };
    return shot;
}

// While it records, as it opens, after saving, when saving failed, when the program is not running, and after another
// source was chosen.
std::vector<Shot> ReplayShots() {
    const auto save = [](const SavedReplay& s, double later) {
        return [=](FakeReplay& r, double& clock) {
            r.Save({});
            r.EndSave(s);
            clock += later;  // so many seconds have passed since
        };
    };
    const SavedReplay saved{SavedReplay::Outcome::Done, Sample(L"D:\\Replay.wav", L"D:\\回放.wav"), L"D:\\", 30};
    const SavedReplay full{SavedReplay::Outcome::Failed, {}, L"C:\\Users\\someone\\Music\\Mixbar", 0, false, ERROR_DISK_FULL};
    std::vector<Shot> shots;
    for (const Recorded& r : std::vector<Recorded>{
             {L"recording"},
             {L"quiet", 8, 0},
             {L"saved", 30, 1, 3, {}, save(saved, 2)},
             {L"diskfull", 30, 1, 3, {}, save(full, 0)},
             {L"waiting", 0, 1, 3, Sample(L"Racing Game", L"没在运行的游戏")},
             {L"changed", 7, 1, 2, L"Microsoft Edge", [](FakeReplay& r, double&) { r.state.leftover = Replay::Leftover{L"", 30}; }},
             {L"first", 0.3, 1, 0},
         })
        shots.push_back(ReplayShot(r));
    return shots;
}

// ---- Settings

// The blur chosen or not, the question that comes first where there is no discrete GPU, a length of the replay buffer
// from settings.json that is none of those offered, with the list of them open, and the list of the languages.
std::vector<Shot> SettingsShots() {
    const auto make = [](const wchar_t* name, const wchar_t* background, bool discrete, int seconds = 0) {
        Shot shot;
        shot.name = std::wstring(L"settings-") + name;
        shot.large = {520, 420};
        shot.make = [background, discrete, seconds](Surroundings& around) {
            static std::deque<overlay::BackgroundChoice> chosen;  // for as long as the panels that tell them
            if (background) around.settings.Section(L"overlay").Set(L"background", background);
            if (seconds) around.settings.Section(L"replay").Set(L"seconds", seconds);
            return MakeSettingsPanel(around.services, chosen.emplace_back(), std::make_shared<FakeReplay>(around.settings),
                                     {.hasDiscreteGpu = [discrete] { return discrete; }, .displayLanguage = [] { return std::wstring(L"en-US"); }});
        };
        return shot;
    };
    std::vector<Shot> shots{make(L"dim", nullptr, false), make(L"blur", L"blur", false), make(L"ask", nullptr, false)};
    shots.back().pose = [](PanelStage& stage) {
        const ui::Rect r = FindView<ui::Segmented>(*stage.content)->WindowBounds();
        stage.Click({r.x + r.w * 0.75f, r.Center().y});
    };
    shots.push_back(make(L"length", nullptr, false, 45));
    shots.back().pose = [](PanelStage& stage) { stage.Click(*FindView<ui::DropDown>(*stage.content)); };
    shots.push_back(make(L"language", nullptr, false));
    shots.back().pose = [](PanelStage& stage) { stage.Click(*FindViews<ui::DropDown>(*stage.content).back()); };
    return shots;
}

int Render(const std::wstring& folder, const std::wstring& only) {
    wchar_t full[MAX_PATH];
    if (!GetFullPathNameW(folder.c_str(), MAX_PATH, full, nullptr)) return 1;
    SHCreateDirectoryExW(nullptr, full, nullptr);
    int failed = 0, drawn = 0;
    for (const auto& shots : {VolumeShots, OutputShots, MediaShots, ReplayShots, SettingsShots}) {
        for (const Shot& shot : shots()) {
            if (!only.empty() && shot.name.find(only) == std::wstring::npos) continue;
            for (const int dpi : {96, 144, 192}) {
                ++drawn;
                if (Draw(shot, full, dpi)) continue;
                ++failed;
                std::printf("failed: %ls at %d\n", shot.name.c_str(), dpi);
            }
        }
    }
    std::printf("%d pictures, %d failed\n", drawn, failed);
    return failed ? 1 : 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ui_thread::Init();
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    std::vector<std::wstring> args(argv + 1, argv + argc), plain;
    SetLanguage(LanguageArgument(args));
    for (size_t i = 0; i < args.size(); ++i) {
        if (args[i] == L"--lang" || args[i] == L"--cover") {
            if (i + 1 < args.size() && args[i] == L"--cover") g_cover = args[i + 1];
            ++i;
        } else {
            plain.push_back(args[i]);
        }
    }
    int result = 2;
    if (!plain.empty()) result = Render(plain[0], plain.size() > 1 ? plain[1] : L"");
    else std::printf("panels <folder> [name] [--lang en|zh-CN] [--cover <image file>]\n");
    ui_thread::Shutdown();
    CoUninitialize();
    return result;
}
