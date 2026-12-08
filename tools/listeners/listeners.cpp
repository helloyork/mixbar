// listeners: 「刚才是谁」, 「持续噪音源」 and 「回放缓冲」 without the overlay.
//
//   listeners draw <folder> [--dpi N] [--only <part of a name>]
//       Each panel in many states, with made-up sounds, as <panel>-<state>-<dpi>.png. Shows nothing and
//       records nothing. Look at these after changing anything in src/features/panels.
//
//   listeners live <panel> <seconds> --data <folder> --in <folder> [--program <path>] [--keep s] [--do <s> <what>]...
//       The real panel (`who`, `noise` or `replay`) in a window of its own for so long. Prints every text it
//       shows when that changes, after the time (QueryPerformanceCounter, in ms). --do has things done so many
//       seconds after the start:
//         save         presses 「存下来」
//         mute <name>  presses the button in the row of a program
//         length <n>   presses the n-th of the lengths
//         away, look   puts the panel out of sight, and shows it again
//         close, open  closes the panel, and opens it again (out of sight)
//       Files saved go to <data>\saved.
//
//   listeners cost <panel> <seconds> --data <folder> --in <folder> [--program <path>] [--keep s]
//       CPU time, threads, handles and memory while the panel is closed, open, seen, out of sight and closed
//       again, for so long each.
//
// Both have a window, and refuse to run on the desktop people look at: use tools\run-hidden.ps1. They see no
// programs but those in the folder given with --in, so nothing else can be muted; only 「回放缓冲」 without
// --program records everything. --program is what it records instead.

#include <windows.h>

#include <objbase.h>
#include <psapi.h>
#include <shlobj.h>
#include <tlhelp32.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "audio/capture.h"
#include "core/log.h"
#include "core/store.h"
#include "core/ui_thread.h"
#include "fake_listening.h"
#include "fake_replay.h"
#include "fake_sessions.h"
#include "features/panels/noise_panel.h"
#include "features/panels/replay_panel.h"
#include "features/panels/who_panel.h"
#include "ui/controls.h"
#include "ui/layout.h"
#include "ui/offscreen.h"
#include "ui/picture.h"
#include "ui/scroll.h"
#include "ui/window.h"

using namespace mixbar;

namespace {

std::vector<std::wstring> g_args;

const std::wstring* Option(const wchar_t* name) {
    for (size_t i = 0; i + 1 < g_args.size(); ++i)
        if (g_args[i] == name) return &g_args[i + 1];
    return nullptr;
}

void Print(const std::wstring& line) {
    std::string utf8(line.size() * 3 + 1, '\0');
    utf8.resize(WideCharToMultiByte(CP_UTF8, 0, line.c_str(), static_cast<int>(line.size()), utf8.data(),
                                    static_cast<int>(utf8.size()), nullptr, nullptr));
    std::printf("%s\n", utf8.c_str());
    std::fflush(stdout);
}

// The frame the overlay puts round the content of a panel.
ui::Layer& PutInFrame(ui::Scene& scene, const PanelInfo& info, std::unique_ptr<ui::View> content, const ui::Rect& bounds) {
    ui::Layer& layer = scene.AddLayer();
    layer.SetOutset(ui::theme::kPanelShadow.Extent());
    auto& card = layer.SetRoot<ui::Card>();
    auto& header = card.Add<ui::Row>(10.0f);
    header.SetPadding({16, 0, 8, 0});
    header.SetHeight(48);
    header.Add<ui::Icon>(info.glyph, 16.0f, ui::theme::Accent().bright);
    header.Add<ui::Label>(info.title, ui::TextStyle::Title).SetGrow(1);
    header.Add<ui::IconButton>(wchar_t(0xE70E), 12.0f);
    header.Add<ui::IconButton>(wchar_t(0xE8BB), 10.0f);
    card.Add<ui::Divider>();
    content->SetGrow(1);
    card.Insert(card.Children().size(), std::move(content));
    layer.SetBounds(bounds);
    return layer;
}

// ---------------------------------------------------------------- sounds that never were

struct Made {
    std::wstring name, path;
    std::vector<FakeListening::Heard> sounds;
    float loudness = 0;  // now; 0 for one that is not sounding
    double since = 0;    // seconds ago
    bool muted = false, gone = false, system = false;
};

FakeListening::Heard Heard(double from, double to, float db) {
    return {from, to, std::pow(10.0f, db / 20)};
}

// ---------------------------------------------------------------- a panel on a desktop

struct Stage {
    ui::Scene scene;
    double time = 1;

    void Settle(double seconds) {
        for (const double end = time + seconds; time < end;) {
            time += 0.05;
            scene.RunTimers();
            scene.Frame();
            scene.Layout();
        }
    }
};

struct Named {  // a size, and what the files with it are called
    const wchar_t* name;
    ui::Size size;
};

bool Draw(const std::wstring& folder, int dpi, const std::wstring& name, Panel& panel, ui::Size size, const std::function<void()>& pump,
          const std::function<void(Stage&)>& then = {}) {
    if (const std::wstring* only = Option(L"--only"); only && name.find(*only) == std::wstring::npos) return true;
    const float scale = dpi / 96.0f;
    const ui::Size window{size.w + 64, size.h + 60};
    ui::Offscreen out(window, scale);
    if (!out.Ok()) return false;
    out.Backdrop();
    Stage stage;
    stage.scene.clock = [&stage] { return stage.time; };
    stage.scene.Resize(window, scale);
    ui::Layer& dim = stage.scene.AddLayer();
    dim.SetFill(ui::Black(0.35f));
    dim.SetBounds({0, 0, window.w, window.h});
    panel.Start();
    pump();
    ui::Layer& layer = PutInFrame(stage.scene, panel.Info(), panel.CreateView(), {32, 24, size.w, size.h});
    panel.Refresh();
    pump();
    stage.Settle(0.5);
    if (then) {
        then(stage);
        pump();
        stage.Settle(0.5);
    }
    out.Draw(stage.scene, {0, 0});
    panel.DestroyView();
    stage.scene.RemoveLayer(layer);
    panel.Stop();
    const bool ok = out.Save(folder + Fmt(L"\\%ls-%d.png", name.c_str(), dpi));
    Print((ok ? L"drew   " : L"FAILED ") + name);
    return ok;
}

// ---------------------------------------------------------------- the pictures

struct Programs {
    std::wstring windows = L"C:\\Windows", files = L"C:\\Program Files (x86)";
    Programs() {
        wchar_t path[MAX_PATH];
        if (GetWindowsDirectoryW(path, MAX_PATH)) windows = path;
        if (ExpandEnvironmentStringsW(L"%ProgramFiles(x86)%", path, MAX_PATH)) files = path;
    }
    std::wstring Edge() const { return files + L"\\Microsoft\\Edge\\Application\\msedge.exe"; }
    std::wstring Player() const { return files + L"\\Windows Media Player\\wmplayer.exe"; }
    std::wstring System(const wchar_t* name) const { return windows + L"\\System32\\" + name; }
    std::wstring Explorer() const { return windows + L"\\explorer.exe"; }
};

std::vector<Made> OneDing(const Programs& p) { return {{L"Windows PowerShell", p.System(L"WindowsPowerShell\\v1.0\\powershell.exe"), {Heard(12.4, 12.1, -14)}}}; }

std::vector<Made> Evening(const Programs& p) {
    std::vector<Made> all = OneDing(p);
    all.push_back({L"系统声音", L"", {Heard(47, 46.2, -22), Heard(31, 30.4, -20)}, 0, 0, false, false, true});
    all.push_back({L"Microsoft Edge", p.Edge(), {Heard(44, 0, -9)}, 0.18f, 44});
    all.push_back({L"Windows Media Player", p.Player(), {Heard(700, 52, -12)}});
    return all;
}

std::vector<Made> Twelve(const Programs& p) {
    std::vector<Made> all = Evening(p);
    const wchar_t* const names[] = {L"记事本", L"计算器", L"画图", L"任务管理器", L"控制面板", L"远程桌面连接", L"字符映射表", L"没有图标的程序"};
    const wchar_t* const files[] = {L"notepad.exe", L"calc.exe", L"mspaint.exe", L"Taskmgr.exe", L"control.exe", L"mstsc.exe", L"charmap.exe", L"none.exe"};
    for (int i = 0; i < 8; ++i) {
        Made m{names[i], p.System(files[i]), {}};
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

std::vector<Made> LongNames(const Programs& p) {
    return {{L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)", p.System(L"mmc.exe"), {Heard(3.2, 2.5, -10)}, 0, 0, true},
            {L"Very Long Application Name That Does Not Fit Anywhere (64-bit)", p.Player(), {Heard(700, 0, -16)}, 0.1f, 700},
            {L"已经退出的程序", p.System(L"none.exe"), {Heard(25, 24.9, -30)}, 0, 0, false, true}};
}

// Somebody speaking over music, so that it looks like sound: loud and quiet in phrases, with pauses.
float Speech(double ago) {
    const double phrase = std::fmod(ago, 4.3), word = std::fmod(ago, 0.41) / 0.41;
    const double loud = phrase < 3.2 ? 0.32 * std::pow(std::sin(3.14159 * word), 2) * (0.6 + 0.4 * std::sin(ago * 2.1)) : 0.0;
    return static_cast<float>((0.04 + loud) * std::sin(ago * 2000));
}

constexpr double kClock = 1796106401;  // a day in December 2026

void AddFile(json::Value& files, const wchar_t* what, double seconds, double ago, bool silent = false) {
    json::Value f = json::Value::Object();
    f.Set(L"path", Fmt(L"D:\\%ls %.0f.wav", what, ago));
    f.Set(L"what", what);
    f.Set(L"seconds", seconds);
    f.Set(L"at", kClock - ago);
    f.Set(L"silent", silent);
    files.Append(std::move(f));
}

class Pictures {
public:
    Pictures(std::wstring folder, int dpi) : folder_(std::move(folder)), dpi_(dpi) {}

    bool All() {
        const Programs p;
        for (const auto& made : {Evening(p), Twelve(p), LongNames(p)})
            for (const Made& m : made) ui::program_icons::Load(m.path, static_cast<int>(std::lround(28 * dpi_ / 96.0f)));
        bool ok = true;
        const auto who = [&](const wchar_t* name, const std::vector<Made>& made, double recorded, Named size, bool shared = false, bool output = true) {
            ok = Listen(std::wstring(L"who-") + name + size.name, made, recorded, size.size, shared, output, MakeWhoPanel) && ok;
        };
        const auto noise = [&](const wchar_t* name, const std::vector<Made>& made, double recorded, Named size, bool shared = false, bool output = true) {
            ok = Listen(std::wstring(L"noise-") + name + size.name, made, recorded, size.size, shared, output, MakeNoisePanel) && ok;
        };
        const Named usual{L"", {}}, least{L"-least", {1, 1}}, large{L"-large", {900, 720}};
        for (const Named& size : {usual, least, large}) {
            who(L"evening", Evening(p), 3600, size);
            who(L"twelve", Twelve(p), 3600, size);
            who(L"opened", {}, 2, size);
            noise(L"evening", Evening(p), 3600, size);
            noise(L"twelve", Twelve(p), 3600, size);
            noise(L"nothing", {}, 600, size);
        }
        who(L"ding", OneDing(p), 3600, usual);
        who(L"quiet", {}, 3600, usual);
        who(L"soon", {}, 23, usual);
        who(L"short", Evening(p), 22, usual);
        who(L"shorter", Evening(p), 4, usual);
        who(L"longnames", LongNames(p), 3600, usual, true);
        who(L"longnames", LongNames(p), 3600, least, true);
        who(L"nodevice", {}, 3600, usual, false, false);
        noise(L"longnames", LongNames(p), 650, usual, true);
        noise(L"longnames", LongNames(p), 3600, least, true);
        noise(L"nodevice", {}, 3600, usual, false, false);
        return Replays(usual, least, large) && ok;
    }

private:
    using Kind = audio::CaptureState::Kind;

    struct Recorded {
        double held = 30;
        float gain = 1;
        bool files = true;
        int seconds = 30;
        std::wstring program = {};  // recorded instead of everything
        std::function<void(FakeReplay&)> then = {};
    };

    bool Replays(const Named& usual, const Named& least, const Named& large) {
        bool ok = true;
        const auto draw = [&](const wchar_t* name, const Recorded& r, const Named& size) {
            ok = OneReplay(std::wstring(L"replay-") + name + size.name, r, size.size) && ok;
        };
        const auto is = [](Kind kind, HRESULT error = S_OK) {
            return [=](FakeReplay& r) {
                r.state.capture.kind = kind;
                r.state.capture.error = error;
            };
        };
        const auto save = [](const SavedReplay& s) {
            return [=](FakeReplay& r) {
                r.Save({});
                r.EndSave(s);
            };
        };
        const SavedReplay saved{SavedReplay::Outcome::Done, L"D:\\回放.wav", L"D:\\", 30};
        const SavedReplay full{SavedReplay::Outcome::Failed, {}, L"C:\\Users\\someone\\Music\\Mixbar", 0, false, ERROR_DISK_FULL};
        for (const Named& size : {usual, least, large}) {
            draw(L"full", {}, size);
            draw(L"begun", {.held = 11, .files = false}, size);
            draw(L"diskfull", {.then = save(full)}, size);
            draw(L"waiting", {.held = 0, .program = L"没在运行的游戏"}, size);
        }
        draw(L"opened", {.held = 0.3, .files = false}, usual);
        draw(L"silence", {.gain = 0}, usual);
        draw(L"faint", {.gain = 0.02f}, usual);
        draw(L"saved", {.then = save(saved)}, usual);
        draw(L"minutes", {.held = 84, .seconds = 120}, usual);
        draw(L"custom", {.held = 45, .seconds = 45}, usual);
        draw(L"program", {.program = L"Microsoft Edge"}, usual);
        draw(L"longname", {.program = L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)"}, least);
        draw(L"muted", {.gain = 0, .program = L"Windows Media Player"}, usual);
        draw(L"exited", {.program = L"没在运行的游戏", .then = [](FakeReplay& r) { r.state.capture.ended = true; }}, usual);
        draw(L"nodevice", {.held = 12, .gain = 0, .then = is(Kind::NoDevice)}, usual);
        draw(L"inuse", {.then = is(Kind::InUse)}, usual);
        draw(L"unsupported", {.held = 0, .program = L"Microsoft Edge", .then = is(Kind::Unsupported)}, usual);
        draw(L"failed", {.gain = 0, .then = is(Kind::Failed, static_cast<HRESULT>(0x88890008))}, usual);
        draw(L"silenced", {.gain = 0, .then = [](FakeReplay& r) { r.state.capture.silenced = true; }}, usual);
        return ok;
    }

    bool OneReplay(const std::wstring& name, const Recorded& r, ui::Size size) {
        const auto sessions = std::make_shared<FakeSessions>();
        DWORD pid = 100;
        for (const wchar_t* n : {L"Microsoft Edge", L"Windows Media Player", L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)"}) {
            FakeSessions::Session& s = sessions->Play(n, ++pid);
            s.muted = std::wstring(n) == L"Windows Media Player";
        }
        Store settings, state;
        settings.Section(L"replay").Set(L"seconds", r.seconds);
        json::Value& mine = state.Section(L"panels").At(L"replay");
        mine = json::Value::Object();
        if (r.files) {
            json::Value files = json::Value::Array();
            AddFile(files, L"整台电脑", 30, 340);
            AddFile(files, L"Microsoft Edge", 30, 2700);
            AddFile(files, L"整台电脑", 12.4, 3000, true);
            AddFile(files, L"名字很长的一个游戏：终极豪华年度完整版 (Ultimate Edition)", 120, 200000);
            mine.Set(L"files", std::move(files));
        }
        if (!r.program.empty()) {
            json::Value program = json::Value::Object();
            program.Set(L"key", r.program);
            program.Set(L"name", r.program);
            mine.Set(L"program", std::move(program));
        }
        FakeNotices notices;
        FakeShell shell;
        Services services{settings, state, notices, shell};
        const auto replay = std::make_shared<FakeReplay>(settings);
        ReplayOutside outside = ReplayOutside::Real();
        outside.clock = [] { return kClock; };
        const std::unique_ptr<Panel> panel = MakeReplayPanel(services, replay, sessions, outside);
        const auto pump = [&] { sessions->Pump(); };
        return Draw(folder_, dpi_, name, *panel, Fit(*panel, size), pump, [&](Stage&) {
            if (r.held > 0) {
                if (replay->state.waiting) replay->Start({audio::CaptureSource::Kind::Program, {}, 7}, r.program, false);
                replay->Hold(r.held, [&](double ago) { return r.gain * Speech(ago); });
            }
            if (r.then) r.then(*replay);
            replay->Tell();
        });
    }

    bool Listen(const std::wstring& name, const std::vector<Made>& made, double recorded, ui::Size size, bool shared, bool output,
                std::unique_ptr<Panel> (*make)(Services&, std::shared_ptr<Listening>)) {
        const auto sessions = std::make_shared<FakeSessions>();
        DWORD pid = 100;
        for (const Made& m : made) {
            if (m.gone) continue;
            FakeSessions::Session& s = sessions->Play(m.path, ++pid);
            s.name = m.name;
            s.muted = m.muted;
        }
        const auto listening = std::make_shared<FakeListening>(sessions, recorded);
        listening->shared = shared;
        listening->anyOutput = output;
        for (const Made& m : made) listening->Add(m.path, m.sounds, m.loudness, m.since, m.system, m.name);
        Store settings, state;
        FakeNotices notices;
        FakeShell shell;
        Services services{settings, state, notices, shell};
        const std::unique_ptr<Panel> panel = make(services, listening);
        return Draw(folder_, dpi_, name, *panel, Fit(*panel, size), [&] { sessions->Pump(); });
    }
    // Nothing for the size it opens with; too small for the least it can have.
    static ui::Size Fit(const Panel& panel, ui::Size size) {
        if (size.w <= 0) return panel.Info().size;
        return {std::max(size.w, panel.Info().least.w), std::max(size.h, panel.Info().least.h)};
    }

    const std::wstring folder_;
    const int dpi_;
};

int DrawAll() {
    if (g_args.size() < 2) return -1;
    wchar_t folder[MAX_PATH];
    if (!GetFullPathNameW(g_args[1].c_str(), MAX_PATH, folder, nullptr)) return 1;
    SHCreateDirectoryExW(nullptr, folder, nullptr);
    const std::wstring* dpi = Option(L"--dpi");
    return Pictures(folder, dpi ? _wtoi(dpi->c_str()) : 96).All() ? 0 : 1;
}

// ---------------------------------------------------------------- the real ones

double Ms() {
    return static_cast<double>(audio::Now()) / (audio::kSecond / 1000);
}

// Runs the message loop for so long.
void Pump(double ms) {
    for (const double end = Ms() + ms;;) {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        const double left = end - Ms();
        if (left <= 0) return;
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(left) + 1, QS_ALLINPUT);
    }
}

bool OnTheDesktopPeopleSee() {
    wchar_t name[256] = L"";
    GetUserObjectInformationW(GetThreadDesktop(GetCurrentThreadId()), UOI_NAME, name, sizeof(name), nullptr);
    return _wcsicmp(name, L"Default") == 0;
}

// Calls f for every visible view of a type in a tree.
template <class T, class F>
void Each(ui::View& v, const F& f) {
    if (!v.Visible()) return;
    if (T* t = dynamic_cast<T*>(&v)) f(*t);
    for (const auto& child : v.Children()) Each<T>(*child, f);
}

// One panel as the overlay runs it, in a window of its own.
class Live {
public:
    // Null if the arguments are no good.
    static std::unique_ptr<Live> Make() {
        const std::wstring *data = Option(L"--data"), *in = Option(L"--in");
        if (g_args.size() < 3 || !data || !in) return nullptr;
        if (OnTheDesktopPeopleSee()) {
            fwprintf(stderr, L"listeners: this has a window; run it through tools\\run-hidden.ps1\n");
            return nullptr;
        }
        SetDataDir(*data);
        LogInit(*data + L"\\listeners.log");
        audio::LimitSessionsTo(*in);
        auto live = std::unique_ptr<Live>(new Live(*data));
        return live->panel_ ? std::move(live) : nullptr;
    }
    ~Live() {
        Away();
        Close();
    }

    void Open() {
        if (!open_) panel_->Start();
        open_ = true;
    }
    void Close() {
        Away();
        if (open_) panel_->Stop();
        open_ = false;
    }
    void Look() {
        if (layer_) return;
        Open();
        if (!window_.Handle()) window_.Create({.renderer = ui::Renderer::Hardware});
        const ui::Size size = panel_->Info().size;
        const float scale = ui::MonitorScale(MonitorFromPoint({0, 0}, MONITOR_DEFAULTTOPRIMARY));
        window_.SetBounds({0, 0, std::lround((size.w + 64) * scale), std::lround((size.h + 60) * scale)});
        layer_ = &PutInFrame(window_.GetScene(), panel_->Info(), panel_->CreateView(), {32, 24, size.w, size.h});
        panel_->Refresh();
        window_.Show();
    }
    void Away() {
        if (!layer_) return;
        panel_->DestroyView();
        window_.GetScene().RemoveLayer(*layer_);
        layer_ = nullptr;
        window_.Hide();
    }

    // See the beginning of this file.
    void Do(const std::wstring& what) {
        const size_t space = what.find(L' ');
        const std::wstring verb = what.substr(0, space), object = space == std::wstring::npos ? L"" : what.substr(space + 1);
        if (verb == L"open") Open();
        else if (verb == L"close") Close();
        else if (verb == L"look") Look();
        else if (verb == L"away") Away();
        if (!layer_) return;
        ui::View* target = nullptr;
        float across = 0.5f;
        if (verb == L"save") Each<ui::Button>(layer_->Root(), [&](ui::Button& b) { target = &b; });
        if (verb == L"length") {
            Each<ui::Segmented>(layer_->Root(), [&](ui::Segmented& s) { target = &s; });
            across = (_wtoi(object.c_str()) - 0.5f) / 4;
        }
        if (verb == L"mute") {
            Each<ui::ListRow>(layer_->Root(), [&](ui::ListRow& row) {
                bool this_ = false;
                Each<ui::Label>(row, [&](ui::Label& l) { this_ |= l.Text() == object; });
                if (this_) Each<ui::IconButton>(row, [&](ui::IconButton& b) { target = &b; });
            });
        }
        if (!target) return;
        ui::Scene& scene = window_.GetScene();
        scene.Layout();
        const ui::Rect r = target->WindowBounds();
        const ui::Point at{r.x + r.w * across, r.Center().y};
        scene.PointerMove(at);
        scene.PointerDown(at);
        scene.PointerUp(at);
        scene.PointerLeave();
    }

    // What has changed since the last call.
    void Report() {
        std::vector<std::wstring> texts;
        if (layer_) Each<ui::Label>(layer_->Root(), [&](ui::Label& l) { texts.push_back(l.Text()); });
        if (texts == said_) return;
        said_ = texts;
        std::wstring line = Fmt(L"%.0f", Ms());
        for (size_t i = 1; i < texts.size(); ++i) line += L" | " + texts[i];  // not the title
        Print(line);
    }

private:
    explicit Live(const std::wstring& data) {
        settings_.Section(L"replay").Set(L"folder", data + L"\\saved");
        if (const std::wstring* keep = Option(L"--keep")) settings_.Section(L"replay").Set(L"seconds", _wtoi(keep->c_str()));
        if (const std::wstring* path = Option(L"--program")) {
            json::Value program = json::Value::Object();
            std::wstring key = *path;
            CharLowerW(key.data());
            const size_t name = path->rfind(L'\\') + 1;
            program.Set(L"key", key);
            program.Set(L"name", path->substr(name, path->rfind(L'.') - name));
            state_.Section(L"panels").At(L"replay").Set(L"program", std::move(program));
        }
        const std::shared_ptr<audio::Sessions> sessions = audio::OpenSessions();
        const auto listening = std::make_shared<Listening>(sessions);
        if (g_args[1] == L"who") panel_ = MakeWhoPanel(services_, listening);
        if (g_args[1] == L"noise") panel_ = MakeNoisePanel(services_, listening);
        if (g_args[1] == L"replay") panel_ = MakeReplayPanel(services_, std::make_shared<Replay>(settings_), sessions);
    }

    Store settings_, state_;
    FakeNotices notices_;
    FakeShell shell_;
    Services services_{settings_, state_, notices_, shell_};
    std::unique_ptr<Panel> panel_;
    ui::Window window_;
    ui::Layer* layer_ = nullptr;
    bool open_ = false;
    std::vector<std::wstring> said_;
};

int RunLive() {
    const std::unique_ptr<Live> live = Live::Make();
    if (!live) return -1;
    std::multimap<double, std::wstring> plan;
    for (size_t i = 0; i + 2 < g_args.size(); ++i)
        if (g_args[i] == L"--do") plan.insert({_wtof(g_args[i + 1].c_str()), g_args[i + 2]});
    live->Look();
    const double start = Ms(), seconds = _wtof(g_args[2].c_str());
    while (Ms() - start < seconds * 1000) {
        while (!plan.empty() && Ms() - start >= plan.begin()->first * 1000) {
            Print(Fmt(L"%.0f * %ls", Ms(), plan.begin()->second.c_str()));
            live->Do(plan.begin()->second);
            plan.erase(plan.begin());
        }
        live->Report();
        Pump(10);
    }
    return 0;
}

// The CPU time this process has used, in ms. GetProcessTimes only counts whole clock ticks of 16 ms.
double CpuMs() {
    static const double perMs = [] {
        double most = 0;
        for (int i = 0; i < 20; ++i) {
            ULONG64 before = 0, after = 0;
            const double start = Ms();
            QueryThreadCycleTime(GetCurrentThread(), &before);
            while (Ms() - start < 2) {}
            QueryThreadCycleTime(GetCurrentThread(), &after);
            most = std::max(most, static_cast<double>(after - before) / (Ms() - start));
        }
        return most;
    }();
    ULONG64 used = 0;
    QueryProcessCycleTime(GetCurrentProcess(), &used);
    return static_cast<double>(used) / perMs;
}

int RunCost() {
    const std::unique_ptr<Live> live = Live::Make();
    if (!live) return -1;
    const double seconds = _wtof(g_args[2].c_str());
    const auto measure = [&](const wchar_t* when) {
        Pump(3000);
        const double cpu = CpuMs(), since = Ms();
        Pump(seconds * 1000);
        const double used = CpuMs() - cpu, passed = Ms() - since;
        int threads = 0;
        const HANDLE all = CreateToolhelp32Snapshot(TH32CS_SNAPTHREAD, 0);
        THREADENTRY32 t{sizeof(t)};
        for (BOOL more = Thread32First(all, &t); more; more = Thread32Next(all, &t)) threads += t.th32OwnerProcessID == GetCurrentProcessId();
        CloseHandle(all);
        DWORD handles = 0;
        GetProcessHandleCount(GetCurrentProcess(), &handles);
        PROCESS_MEMORY_COUNTERS_EX m{};
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&m), sizeof(m));
        Print(Fmt(L"%-22ls %8.2f ms CPU in %5.1f s = %.3f %% of a core | %2d threads | %4u handles | %6.1f MB private", when, used,
                  passed / 1000, used / passed * 100, threads, handles, static_cast<double>(m.PrivateUsage) / (1 << 20)));
    };
    measure(L"never opened");
    live->Look();  // once before counting: what Windows loads for drawing and recording stays loaded
    Pump(1000);
    live->Close();
    measure(L"closed");
    live->Open();
    measure(L"open, not seen");
    live->Look();
    measure(L"seen");
    live->Away();
    measure(L"out of sight again");
    live->Close();
    measure(L"closed again");
    return 0;
}

}  // namespace

int wmain(int argc, wchar_t** argv) {
    for (int i = 1; i < argc; ++i) g_args.emplace_back(argv[i]);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    ui_thread::Init();
    int result = -1;
    const std::wstring what = g_args.empty() ? L"" : g_args[0];
    if (what == L"draw") result = DrawAll();
    if (what == L"live") result = RunLive();
    if (what == L"cost") result = RunCost();
    if (result < 0) {
        fwprintf(stderr, L"usage: see the beginning of tools\\listeners\\listeners.cpp\n");
        result = 2;
    }
    ui_thread::Shutdown();
    CoUninitialize();
    return result;
}
