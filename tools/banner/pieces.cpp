#include "pieces.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <deque>
#include <fstream>
#include <functional>
#include <iterator>
#include <memory>
#include <numbers>
#include <string>
#include <vector>

#include "app/actions.h"
#include "audio/ring.h"
#include "core/language.h"
#include "core/log.h"
#include "core/store.h"
#include "core/tr.h"
#include "fake_listening.h"
#include "fake_outputs.h"
#include "fake_players.h"
#include "fake_replay.h"
#include "fake_sessions.h"
#include "fake_volume.h"
#include "features/panels/media_panel.h"
#include "features/panels/noise_panel.h"
#include "features/panels/output_panel.h"
#include "features/panels/replay_panel.h"
#include "features/panels/settings_panel.h"
#include "features/panels/volume_panel.h"
#include "features/panels/who_panel.h"
#include "panel_stage.h"
#include "ui/notice_card.h"
#include "ui/panel_frame.h"
#include "ui/picture.h"
#include "wheel/wheel.h"
#include "widgets/card.h"
#include "widgets/host.h"
#include "widgets/panel.h"
#include "widgets/wave.h"
#include "widgets/wave_settings.h"
#include "widgets/waveform.h"

using namespace mixbar;
using namespace std::chrono_literals;
using ui::Point;
using ui::Rect;
using ui::Size;

namespace {

std::wstring g_cover;

std::wstring Folder(const wchar_t* variable) {
    wchar_t path[MAX_PATH] = L"";
    ExpandEnvironmentStringsW(variable, path, MAX_PATH);
    return path;
}
std::wstring WindowsFile(const wchar_t* name) { return Folder(L"%SystemRoot%") + L"\\" + name; }
std::wstring SystemFile(const wchar_t* name) { return Folder(L"%SystemRoot%") + L"\\System32\\" + name; }

// ---------------------------------------------------------------- time

// Every scene is stepped this often, a thirtieth of a second at a time on a clock of its own, and sleeps between the
// first kWaiting steps, so that what is read on other threads (the icons of programs, a cover) has come back by then.
// What that starts, a fade, has ended long before the last step, and everything else follows the clock: the same steps
// draw the same picture.
constexpr int kSteps = 90, kWaiting = 60;
constexpr DWORD kSleep = 5;  // ms

// What a window does for a scene in one step: messages from other threads, timers that are due, a frame.
void Step(ui::Scene& scene) {
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    if (scene.NextTimer() == 0) scene.RunTimers();
    if (scene.WantsFrame()) scene.Frame();
    scene.Layout();
}

// Steps these scenes, which share `time`.
void Settle(const std::vector<ui::Scene*>& scenes, double& time) {
    for (int s = 0; s < kSteps; ++s) {
        time += 1 / 30.0;
        for (ui::Scene* scene : scenes) Step(*scene);
        if (s < kWaiting) Sleep(kSleep);
    }
}

// Room round a piece in its scene, for the shadow: more than any of them throws.
constexpr float kRoom = 60;

// ---------------------------------------------------------------- panels

using Make = std::function<std::unique_ptr<Panel>(Surroundings&)>;

// The panel in its frame, as the overlay shows it, after the made-up world has answered. `run` lets that world answer,
// between steps; `pose` is called once the view is there, and may click.
float DrawPanel(Sheet& sheet, Point at, Size size, float scale, const Make& make, const std::function<void()>& run = [] {},
                const std::function<void(PanelStage&)>& pose = {}) {
    Surroundings around;
    std::unique_ptr<Panel> panel = make(around);
    PanelStage stage(*panel, size, scale);
    for (int s = 0; s < kSteps; ++s) {
        run();
        stage.Step();
        if (s == 10 && pose) {
            pose(stage);
            stage.scene.PointerLeave();  // no highlight and no tip where it clicked
        }
        if (s < kWaiting) Sleep(kSleep);
    }
    const float room = PanelStage::kRoom * scale;
    sheet.Paint(stage.scene, {at.x - room, at.y - room}, scale);
    return std::round(size.h * scale);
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

struct Mixer {
    std::shared_ptr<FakeSessions> sessions = std::make_shared<FakeSessions>();
    std::shared_ptr<PaintedSolo> painted = std::make_shared<PaintedSolo>();
    std::shared_ptr<SoloStatus> solo = std::make_shared<SoloStatus>();
    Microsoft::WRL::ComPtr<FakeVolume> volume = Microsoft::WRL::Make<FakeVolume>();
    audio::VolumeEndpoint device{volume, L"Speakers", audio::DeviceForm::Speakers};

    void Add(const std::wstring& name, const std::wstring& path, float level, float peak, bool muted = false) {
        FakeSessions::Session& s = sessions->Play(path, static_cast<DWORD>(sessions->world.size() + 100));
        s.name = name;
        s.volume = level;
        s.peak = peak;
        s.active = peak > 0;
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
};

// Three apps, as many as a column has room for, with the one in front first.
Mixer ThreeApps() {
    Mixer m;
    m.Add(L"Microsoft Edge", EdgePath(), 0.72f, 0.42f);
    m.Add(L"Windows Media Player", MediaPlayerPath(), 1.0f, 0.24f);
    m.Add(L"Windows Explorer", WindowsFile(L"explorer.exe"), 0.46f, 0, true);
    m.sessions->front = {100, EdgePath(), L"Microsoft Edge"};
    return m;
}

float DrawVolume(Sheet& sheet, Point at, Size size, float scale, const Mixer& m) {
    return DrawPanel(
        sheet, at, size, scale,
        [m](Surroundings& around) { return MakeVolumePanel(around.services, m.sessions, m.solo, [device = m.device] { return device; }); },
        [s = m.sessions] { s->Pump(); });
}

// ---- Output devices

// Devices as Windows names them: what the endpoint is, and the adapter it is on. The panel puts the adapter first,
// and a display's own name.
float DrawOutputs(Sheet& sheet, Point at, Size size, float scale, bool many) {
    using audio::DeviceForm;
    const auto system = std::make_shared<FakeOutputs>();
    std::vector<std::wstring> skipped;
    if (!many) {
        system->Set({{L"1", L"Speakers", L"Realtek Audio", DeviceForm::Speakers},
                     {L"2", L"Headphones", L"USB Headphones", DeviceForm::Headphones},
                     {L"3", L"Monitor", L"HDMI Audio", DeviceForm::Display},
                     {L"4", L"Line out", L"Realtek Audio", DeviceForm::Other}},
                    L"2");
        skipped = {L"4"};
    } else {
        // A desk with more plugged in: the headphones for everything, the headset for calls.
        system->Set({{L"1", L"Speakers", L"Realtek Audio", DeviceForm::Speakers},
                     {L"2", L"Headphones", L"USB Headphones", DeviceForm::Headphones},
                     {L"3", L"Monitor", L"HDMI Audio", DeviceForm::Display},
                     {L"4", L"TV", L"Intel Display Audio", DeviceForm::Display},
                     {L"5", L"Line out", L"Realtek Audio", DeviceForm::Other},
                     {L"6", L"Headset", L"Bluetooth Headset", DeviceForm::Headset},
                     {L"7", L"Speakers", L"Bluetooth Speaker", DeviceForm::Speakers},
                     {L"8", L"Optical out", L"Realtek Audio", DeviceForm::Digital}},
                    L"2", L"6");
        skipped = {L"4", L"8"};
    }
    return DrawPanel(
        sheet, at, size, scale,
        [system, skipped](Surroundings& around) {
            auto outputs = std::make_shared<Outputs>(around.services, system);
            for (const std::wstring& id : skipped) outputs->SetSkipped(id, true);
            return MakeOutputPanel(around.services, outputs);
        },
        [system] { system->Tell(); });
}

// ---- Media

// The cover: the photo --cover names, or a bitmap file drawn here that looks like a sunset over the sea.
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
            put(54 + (static_cast<size_t>(y) * w + x) * 4, mix(236, 38, 255, 0) << 16 | mix(112, 34, 226, 10) << 8 | mix(96, 92, 168, 30), 4);
        }
    }
    return f;
}

media::Clock::time_point MediaTime() { return media::Clock::time_point(std::chrono::hours(500000)); }

media::Player Music(const std::shared_ptr<const media::Cover>& cover) {
    media::Player p;
    p.ref = {L"Spotify.exe", 0};
    p.name = L"Spotify";
    p.title = L"Sunset by the Sea";
    p.artist = L"Morning Radio";
    p.cover = cover;
    p.playback = media::Playback::Playing;
    p.can = {false, true, true, true, true, true};
    p.duration = 247s;
    p.position = 83s;
    p.asOf = MediaTime();
    return p;
}

float DrawMedia(Sheet& sheet, Point at, Size size, float scale, media::Player player) {
    const auto system = std::make_shared<FakePlayers>();
    media::State state;
    media::Player video;
    video.ref = {L"MSEdge", 0};
    video.name = L"Microsoft Edge";
    state.players = {std::move(player), video};
    state.system = 0;
    return DrawPanel(
        sheet, at, size, scale,
        [system](Surroundings& around) {
            system->names = {{L"wmplayer.exe", L"Windows Media Player"}};
            return MakeMediaPanel(around.services, std::make_shared<PlayerControl>(around.services, system), MediaTime);
        },
        [system, state] {
            system->Set(state);
            system->AnswerNames();
        });
}

// ---- Sound history and Live sources

struct Made {
    std::wstring name, path;
    std::vector<FakeListening::Heard> sounds;
    float loudness = 0;  // now; 0 for one that is not sounding
    double since = 0;    // seconds ago
    bool muted = false, system = false;
};

FakeListening::Heard Heard(double from, double to, float db) { return {from, to, std::pow(10.0f, db / 20)}; }

std::vector<Made> Evening() {
    return {{L"Windows PowerShell", SystemFile(L"WindowsPowerShell\\v1.0\\powershell.exe"), {Heard(12.4, 12.1, -14)}},
            {Tr(Str::SystemSounds), L"", {Heard(47, 46.2, -22), Heard(31, 30.4, -20)}, 0, 0, false, true},
            {L"Microsoft Edge", EdgePath(), {Heard(44, 0, -9)}, 0.18f, 44},
            {L"Windows Media Player", MediaPlayerPath(), {Heard(700, 52, -12)}}};
}

// Things that have been sounding for very different times, and one that is muted.
std::vector<Made> Hours() {
    return {{L"Microsoft Edge", EdgePath(), {Heard(7600, 0, -9)}, 0.18f, 3900},
            {L"Windows Media Player", MediaPlayerPath(), {Heard(700, 0, -12)}, 0.06f, 745},
            {Tr(Str::SystemSounds), L"", {Heard(4, 0, -22)}, 0.02f, 4, false, true},
            {L"Windows PowerShell", SystemFile(L"WindowsPowerShell\\v1.0\\powershell.exe"), {Heard(36.5, 0, -50)}, 0.002f, 36.5},
            {L"Notepad", SystemFile(L"notepad.exe"), {Heard(20, 0, -20)}, 0.01f, 20, true}};
}

std::vector<Made> Twelve() {
    std::vector<Made> all = Evening();
    const wchar_t* const names[] = {L"Notepad", L"Calculator", L"Paint", L"Task Manager", L"Control Panel",
                                    L"Remote Desktop Connection", L"Character Map", L"Sound Recorder"};
    const wchar_t* const files[] = {L"notepad.exe", L"calc.exe", L"mspaint.exe", L"Taskmgr.exe", L"control.exe", L"mstsc.exe", L"charmap.exe", L"none.exe"};
    for (int i = 0; i < 8; ++i) {
        Made m{names[i], SystemFile(files[i]), {}};
        for (double at = 58 - i; at > 45 + 1.5 * i; at -= 2.5 + i) m.sounds.push_back(Heard(at, at - 0.25 * (i + 1), -8.0f - 5 * i));
        if (i % 3 == 0) {
            m.sounds.push_back(Heard(14.0 + i, 0, -10.0f - 4 * i));
            m.loudness = std::pow(10.0f, (-18.0f - 5 * i) / 20);
            m.since = 14.0 + i;
        } else if (i % 3 == 1) {
            m.sounds.push_back(Heard(1.0 + i, 0, -20));
            m.loudness = 0.05f;
            m.since = 1.0 + i;
        }
        all.push_back(std::move(m));
    }
    return all;
}

float DrawListening(Sheet& sheet, Point at, Size size, float scale, const std::vector<Made>& made, double recorded, bool history) {
    const auto sessions = std::make_shared<FakeSessions>();
    DWORD pid = 100;
    for (const Made& m : made) {
        FakeSessions::Session& s = sessions->Play(m.path, ++pid);
        s.name = m.name;
        s.muted = m.muted;
    }
    const auto listening = std::make_shared<FakeListening>(sessions, recorded);
    for (const Made& m : made) listening->Add(m.path, m.sounds, m.loudness, m.since, m.system, m.name);
    return DrawPanel(
        sheet, at, size, scale,
        [listening, history](Surroundings& around) {
            return history ? MakeWhoPanel(around.services, listening) : MakeNoisePanel(around.services, listening);
        },
        [sessions] { sessions->Pump(); });
}

// ---- Replay buffer

constexpr double kClock = 1796106401;  // a day in December 2026

// Somebody speaking over music, so that it looks like sound: loud and quiet in phrases, with pauses.
float Speech(double ago) {
    const double phrase = std::fmod(ago, 4.3), word = std::fmod(ago, 0.41) / 0.41;
    const double loud = phrase < 3.2 ? 0.32 * std::pow(std::sin(3.14159 * word), 2) * (0.6 + 0.4 * std::sin(ago * 2.1)) : 0.0;
    return static_cast<float>((0.04 + loud) * std::sin(ago * 2000));
}

void AddFile(json::Value& files, const std::wstring& what, double seconds, double ago) {
    json::Value f = json::Value::Object();
    f.Set(L"path", Fmt(L"D:\\%ls %.0f.wav", Tr(Str::ReplayFile).c_str(), ago));
    f.Set(L"what", what);
    f.Set(L"seconds", seconds);
    f.Set(L"at", kClock - ago);
    f.Set(L"silent", false);
    files.Append(std::move(f));
}

// The made-up world of the panel being drawn.
struct ReplayWorld {
    std::shared_ptr<FakeSessions> sessions = std::make_shared<FakeSessions>();
    std::shared_ptr<FakeReplay> replay;
    double clock = kClock;
};

// With `held` seconds of sound; saved a moment ago, with two files from before, or nothing saved yet.
float DrawReplay(Sheet& sheet, Point at, Size size, float scale, double held, bool saved) {
    const auto world = std::make_shared<ReplayWorld>();
    DWORD pid = 100;
    for (const wchar_t* n : {L"Microsoft Edge", L"Windows Media Player"}) world->sessions->Play(n, ++pid);
    return DrawPanel(
        sheet, at, size, scale,
        [world, saved](Surroundings& around) {
            around.settings.Section(L"replay").Set(L"seconds", 30);
            json::Value& mine = around.state.Section(L"panels").At(L"replay");
            mine = json::Value::Object();
            if (saved) {
                json::Value files = json::Value::Array();
                AddFile(files, Tr(Str::SystemAudio), 30, 340);
                AddFile(files, L"Microsoft Edge", 30, 2700);
                mine.Set(L"files", std::move(files));
            }
            world->replay = std::make_shared<FakeReplay>(around.settings);
            ReplayOutside outside;
            outside.find = [](const std::wstring&, std::function<void(bool)> done) { done(true); };
            outside.reveal = [](const std::wstring&) {};  // nothing is clicked here, and Explorer is never to open
            outside.after = [](double, std::function<void()>) { return std::make_unique<audio::Subscription>(); };
            outside.clock = [world] { return world->clock; };
            return MakeReplayPanel(around.services, world->replay, world->sessions, outside);
        },
        [world] { world->sessions->Pump(); },
        [world, held, saved](PanelStage&) {
            FakeReplay& replay = *world->replay;
            if (replay.state.waiting) replay.Start({audio::CaptureSource::Kind::Program, {}, 7}, L"", false);
            replay.Hold(held, Speech);
            if (saved) {
                replay.Save({});
                replay.EndSave({SavedReplay::Outcome::Done, L"D:\\Replay.wav", L"D:\\", 30});
                world->clock += 2;  // two seconds ago
            }
            replay.Tell();
        });
}

// ---- Settings

float DrawSettings(Sheet& sheet, Point at, Size size, float scale) {
    return DrawPanel(sheet, at, size, scale, [](Surroundings& around) {
        static std::deque<overlay::BackgroundChoice> chosen;  // for as long as the panels that tell them
        around.settings.Section(L"overlay").Set(L"background", L"blur");
        return MakeSettingsPanel(around.services, chosen.emplace_back(), std::make_shared<FakeReplay>(around.settings),
                                 {.hasDiscreteGpu = [] { return true; }, .displayLanguage = [] { return std::wstring(L"en-US"); }});
    });
}

// ---------------------------------------------------------------- widgets

constexpr double kSoundSeconds = 7;

// A kick on every beat, a chord that swells, something like a voice on top, and a rest at the end of each bar.
audio::Frame Music(int64_t i) {
    const double t = static_cast<double>(i) / audio::kRate, beat = std::fmod(t, 0.5), bar = std::fmod(t, 4);
    const auto sine = [t](double hz) { return std::sin(2 * std::numbers::pi * hz * t); };
    if (bar > 3.5) return {};
    const double kick = std::exp(-beat * 14) * 0.6 * sine(62);
    const double chord = 0.07 * (1 + std::sin(t * 1.7)) * (sine(220) + sine(277) + sine(330)) / 2;
    const double voice = 0.22 * std::max(0.0, std::sin(t * 9.3) * std::sin(t * 2.3)) * sine(510);
    return {static_cast<float>(kick + chord + voice), static_cast<float>(kick + chord * 0.6 + voice)};
}

// A ring that has been filled with it, and the time the widgets are drawn at.
struct Sound {
    std::shared_ptr<const audio::Ring> ring;
    audio::Ticks end = 0;
};

Sound MadeUpSound() {
    constexpr audio::Ticks kStart = 1'000'000'000;
    const auto ring = std::make_shared<audio::Ring>(kSoundSeconds + 1, kStart);
    std::vector<audio::Frame> all(static_cast<size_t>((kSoundSeconds + 0.5) * audio::kRate));
    for (size_t i = 0; i < all.size(); ++i) all[i] = Music(static_cast<int64_t>(i));
    for (size_t at = 0; at + widgets::kCellFrames <= all.size(); at += widgets::kCellFrames)
        ring->Append(kStart + static_cast<audio::Ticks>(at) * audio::kSecond / audio::kRate, all.data() + at, widgets::kCellFrames, false);
    return {ring, kStart + static_cast<audio::Ticks>(kSoundSeconds * audio::kSecond)};
}

// Everybody listens to the same sound, and the time stands still.
struct OneEar : widgets::Ear {
    explicit OneEar(std::shared_ptr<const audio::Ring> sound) : ring(std::move(sound)) { state.kind = audio::CaptureState::Kind::Recording; }
    const audio::CaptureState& State() const override { return state; }
    std::shared_ptr<const audio::Ring> Sound() const override { return ring; }
    const std::shared_ptr<const audio::Ring> ring;
    audio::CaptureState state;
};

struct NothingFullScreen : widgets::FullScreen {
    bool Fills(const widgets::Monitor&) override { return false; }
};

widgets::Hearing HearingOf(const Sound& sound) {
    return {[ring = sound.ring](const audio::CaptureSource&, std::function<void()>) { return std::make_unique<OneEar>(ring); },
            [end = sound.end] { return end; }};
}

widgets::WaveSettings From(const wchar_t* program, widgets::WaveSettings wave) {
    wave.program = wave.programName = program;
    return wave;
}

// The panel with five waveforms, in a frame as the overlay gives it, and nothing else of the overlay.
float DrawWidgets(Sheet& sheet, Point at, Size size, float scale) {
    using namespace widgets;
    struct NoWindow : Float {
        ui::Scene scene;
        bool shown = false;
        ui::Scene& GetScene() override { return scene; }
        void SetBounds(const RECT& pixels, float s) override {
            scene.Resize({(pixels.right - pixels.left) / s, (pixels.bottom - pixels.top) / s}, s);
        }
        void SetHiddenFromCapture(bool) override {}
        void Show() override { shown = true; }
        void Hide() override { shown = false; }
        bool Shown() const override { return shown; }
    };
    const Sound sound = MadeUpSound();
    const WaveSettings bars, filled{.style = WaveStyle::Filled, .lineWidth = 1.5f}, line{.style = WaveStyle::Line, .lineWidth = 2};
    const WaveSettings five[] = {filled, From(L"Spotify", bars), From(L"Microsoft Edge", line),
                                 From(L"Racing Game", {.style = WaveStyle::Bars, .accent = false, .lineWidth = 4, .mirrored = false}),
                                 From(L"Windows Media Player", {.style = WaveStyle::Filled, .accent = false, .lineWidth = 1, .mirrored = false})};
    Store settings, state;
    FakeNotices notices;
    FakeShell shell;
    Services services{settings, state, notices, shell};
    const Monitors monitors{{0, 0, 1920, 1080, 96}};
    {
        KeptWidgets kept(state);
        for (const WaveSettings& w : five) kept.Add(L"waveform", SaveWave(w), {}, monitors, {0, {300, 300, 360, 96}});
    }
    WidgetTypes types;
    types.Add(MakeWaveform(std::make_shared<FakeSessions>(), HearingOf(sound)));
    Host host(state, types,
              Outside{.open = [] { return std::make_unique<NoWindow>(); },
                      .monitors = [monitors] { return monitors; },
                      .work = [](const Monitor& m) { return m.Room(); },
                      .watch = [](std::function<void()>) { return std::make_unique<NothingFullScreen>(); }});
    double time = 100;
    ui::Scene overlay, scene;
    for (ui::Scene* s : {&overlay, &scene}) s->clock = [&time] { return time; };
    overlay.Resize({1920, 1080}, 1);
    scene.Resize({size.w + 2 * kRoom, size.h + 2 * kRoom}, scale);
    host.Start();
    host.Come(overlay, {1920, 1080, 96}, {0, 0});
    const std::unique_ptr<Panel> panel = MakeWidgetsPanel(services, host);
    ui::Layer& layer = scene.AddLayer();
    auto& frame = layer.SetRoot<ui::PanelFrame>(Tr(panel->Info().title));
    frame.SetContent(panel->CreateView());
    frame.SetBar(panel->CreateBar());
    panel->Refresh();
    layer.SetBounds({kRoom, kRoom, size.w, size.h});
    Settle({&overlay, &scene}, time);
    sheet.Paint(scene, {at.x - kRoom * scale, at.y - kRoom * scale}, scale);
    panel->DestroyView();
    host.Go();
    host.Stop();
    return std::round(size.h * scale);
}

// The settings of a waveform of everything that plays, as the card beside it has them, as tall as the card wants.
float DrawWidgetCard(Sheet& sheet, Point at, Size size, float scale) {
    using namespace widgets;
    const auto type = MakeWaveform(std::make_shared<FakeSessions>(), {});
    double time = 100;
    ui::Scene scene;
    scene.clock = [&time] { return time; };
    ui::Layer& layer = scene.AddLayer();
    auto& card = layer.SetRoot<SettingsCard>(*type, WidgetLook{}, SaveWave({.style = WaveStyle::Filled, .lineWidth = 1.5f}));
    layer.SetOutset(card.GetShadow().Extent());
    const float height = std::ceil(layer.Measure({size.w, ui::kUnbounded}).h);
    scene.Resize({size.w + 2 * kRoom, height + 2 * kRoom}, scale);
    layer.SetBounds({kRoom, kRoom, size.w, height});
    Settle({&scene}, time);
    sheet.Paint(scene, {at.x - kRoom * scale, at.y - kRoom * scale}, scale);
    return std::round(height * scale);
}

}  // namespace

// ---------------------------------------------------------------- the pieces

void SetCover(const std::wstring& path) { g_cover = path; }

std::wstring EdgePath() { return Folder(L"%ProgramFiles(x86)%") + L"\\Microsoft\\Edge\\Application\\msedge.exe"; }
std::wstring MediaPlayerPath() { return Folder(L"%ProgramFiles(x86)%") + L"\\Windows Media Player\\wmplayer.exe"; }

float DrawPiece(Sheet& sheet, Piece piece, Point at, Size size, float scale) {
    switch (piece) {
        case Piece::Volume: return DrawVolume(sheet, at, size, scale, ThreeApps());
        case Piece::VolumeSolo: {
            Mixer m = ThreeApps();
            m.SoloFor(L"Microsoft Edge", L"Windows Explorer", EdgePath());
            return DrawVolume(sheet, at, size, scale, m);
        }
        case Piece::VolumeMuted: {
            Mixer m = ThreeApps();
            for (auto& s : m.sessions->world) s.muted = true;
            m.volume->muted = true;
            return DrawVolume(sheet, at, size, scale, m);
        }
        case Piece::Outputs: return DrawOutputs(sheet, at, size, scale, false);
        case Piece::OutputsMany: return DrawOutputs(sheet, at, size, scale, true);
        case Piece::Media:
        case Piece::MediaArt: return DrawMedia(sheet, at, size, scale, Music(MakeCover()));
        case Piece::MediaLong: {
            media::Player p = Music(MakeCover());
            p.title = L"Symphony No. 9 in D minor, Op. 125 \"Choral\": IV. Presto – Allegro assai";
            p.artist = L"Philharmonic Orchestra and Choir";
            p.duration = 1h + 4min + 9s;
            p.position = 22min + 45s;
            p.playback = media::Playback::Paused;
            return DrawMedia(sheet, at, size, scale, p);
        }
        case Piece::MediaLive: {
            media::Player p = Music(nullptr);
            p.title = L"Late Night Radio, Live";
            p.artist = L"";
            p.duration = 0s;
            p.can = {false, true, true, false, false, false};
            return DrawMedia(sheet, at, size, scale, p);
        }
        case Piece::History: return DrawListening(sheet, at, size, scale, Evening(), 3600, true);
        case Piece::HistoryMany: return DrawListening(sheet, at, size, scale, Twelve(), 3600, true);
        case Piece::Live: return DrawListening(sheet, at, size, scale, Twelve(), 3600, false);
        case Piece::LiveHours: return DrawListening(sheet, at, size, scale, Hours(), 3600 * 9, false);
        case Piece::Replay: return DrawReplay(sheet, at, size, scale, 30, true);
        case Piece::ReplayBegun: return DrawReplay(sheet, at, size, scale, 11, false);
        case Piece::Settings: return DrawSettings(sheet, at, size, scale);
        case Piece::Widgets: return DrawWidgets(sheet, at, size, scale);
        case Piece::WidgetCard: return DrawWidgetCard(sheet, at, size, scale);
    }
    return 0;
}

namespace {

// The card in a layer of its own, as large as it wants to be, in DIPs.
Size PutNotice(ui::Scene& scene, const ui::Notice& notice) {
    ui::Layer& layer = scene.AddLayer();
    layer.SetOutset(ui::theme::kNoticeShadow.Extent());
    layer.SetRoot<ui::NoticeView>().Set(notice);
    const Size size = layer.Measure({600, 64});
    layer.SetBounds({kRoom, kRoom, size.w, size.h});
    return size;
}

}  // namespace

Size MeasureNotice(const ui::Notice& notice, float scale) {
    ui::Scene scene;
    const Size size = PutNotice(scene, notice);
    return {std::round(size.w * scale), std::round(size.h * scale)};
}

void DrawNotice(Sheet& sheet, const ui::Notice& notice, Point at, float scale) {
    double time = 100;
    ui::Scene scene;
    scene.clock = [&time] { return time; };
    const Size size = PutNotice(scene, notice);
    scene.Resize({size.w + 2 * kRoom, size.h + 2 * kRoom}, scale);
    Settle({&scene}, time);
    sheet.Paint(scene, {at.x - kRoom * scale, at.y - kRoom * scale}, scale);
}

bool DrawWheel(Sheet& sheet, Point center, float diameter, uint32_t accent) {
    constexpr float kRing = 300;  // DIPs across the wheel's ring, which is what `diameter` is about
    wheel::Wheel w;
    if (!w.Create(GetModuleHandleW(nullptr))) return false;
    w.SetItems(DescribeSectors(SectorIds(Store()), Actions(), nullptr));
    w.SetCenter({L"72%", L"Speakers"});
    w.SetAccent(accent);
    wchar_t folder[MAX_PATH] = L"", file[MAX_PATH] = L"";
    GetTempPathW(MAX_PATH, folder);
    if (!GetTempFileNameW(folder, L"mxb", 0, file)) return false;
    // Sector 2 is Solo, to the right; the pointer points at it.
    std::wstring error;
    const UINT dpi = static_cast<UINT>(std::lround(96 * diameter / kRing));
    bool ok = w.RenderPng(file, dpi, 2, 90, false, &error);
    if (ok) ok = sheet.PlaceCentred(file, center);
    else std::printf("the wheel: %ls\n", error.c_str());
    DeleteFileW(file);
    return ok;
}
