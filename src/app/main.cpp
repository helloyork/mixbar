// Mixbar: a hotkey-summoned sound wheel for Windows.
//
// This file ties the pieces together: the keyboard hook reports the hotkeys, the host window turns
// them into calls of the wheel and the overlay on the UI thread, and the wheel's choices become actions.
// Between uses the process does nothing but wait in GetMessage: no timers, no polling, nothing bound.
// Only the features of open panels and the widgets that are shown run on.

#include <windows.h>
#include <windowsx.h>
#include <imm.h>
#include <objbase.h>
#include <shellapi.h>

#include <algorithm>
#include <cmath>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "app/actions.h"
#include "app/tray.h"
#include "audio/master_volume.h"
#include "audio/sessions.h"
#include "core/log.h"
#include "core/reach.h"
#include "core/store.h"
#include "core/ui_thread.h"
#include "features/features.h"
#include "features/replay.h"
#include "mixbar/version.h"
#include "overlay/check.h"
#include "overlay/overlay.h"
#include "overlay/samples.h"
#include "ui/gallery.h"
#include "ui/notice_card.h"
#include "ui/notice_check.h"
#include "wheel/chord.h"
#include "wheel/hook.h"
#include "wheel/wheel.h"
#include "widgets/host.h"
#include "widgets/panel.h"
#include "widgets/waveform.h"

namespace mixbar {

namespace {

constexpr wchar_t kHostClass[] = L"Mixbar.Host";
constexpr wchar_t kDefaultChord[] = L"win+shift+z";
constexpr wchar_t kDefaultOverlayHotkey[] = L"win+shift+x";
constexpr UINT kMsgHook = WM_APP + 10;  // from the keyboard hook, see hook.h
constexpr wchar_t kGear = 0xE713;       // Settings

class AppShell : public Shell {
public:
    overlay::Overlay* overlay = nullptr;  // from when there are panels to put on it
    widgets::Host* widgets = nullptr;

    void ToggleOverlay() override {
        if (overlay) overlay->Toggle();
    }
    void ShowPanel(const std::wstring& panel) override {
        if (overlay) overlay->ShowPanel(panel);
    }
    HWND Foreground() const override { return overlay ? overlay->Foreground() : GetForegroundWindow(); }
    void ToggleWidgets() override {
        if (!HasWidgets()) return ShowPanel(widgets::kPanelId);
        widgets->SetShown(!widgets->Shown());
    }
    bool WidgetsShown() const override { return widgets && widgets->Shown(); }
    bool HasWidgets() const override { return widgets && !widgets->Empty(); }
};

struct App {
    HWND host = nullptr;
    Store settings, state;
    ui::NoticeCard notices;
    AppShell shell;
    Services services{settings, state, notices, shell};
    widgets::WidgetTypes widgetTypes;
    std::unique_ptr<widgets::Host> widgets;
    Panels panels;
    std::unique_ptr<overlay::Overlay> overlay;
    Actions actions;
    Tray tray;
    wheel::Wheel wheel;
    wheel::KeyboardHook hook;
    wheel::Chord chord;
    std::vector<std::wstring> sectors;  // action ids, clockwise from the top
    audio::MasterVolume volume;
    HWND foreground = nullptr;  // in front when the wheel was summoned
    int scrollRemainder = 0;    // high-resolution wheels send less than a notch at a time
    SectorAction* scrolled = nullptr;  // the sector whose candidate the centre shows instead of the volume
    std::vector<wheel::Item> items;    // what the wheel was last given, so that it is not redrawn for nothing
    wheel::Center center;
};

App* g_app = nullptr;

// The wheel's centre shows the master volume and the device it belongs to, by the name that the sector of the output
// devices has for it too; nothing until they are known.
wheel::Center CenterFor(const audio::MasterVolume& volume) {
    if (!volume.Known()) return {};
    if (!volume.Ok()) return {L"—", L"没有输出设备"};
    const int percent = volume.Percent();
    if (percent < 0) return {L"—", volume.ShortDeviceName()};  // unplugged a moment ago
    return {volume.Muted() ? std::wstring(L"静音") : Fmt(L"%d%%", percent), volume.ShortDeviceName()};
}

void RefreshCenter(App& app) {
    wheel::Center center;
    if (app.scrolled && app.scrolled->Scroll(0, &center)) {
        if (center.value.empty() && center.caption.empty()) return;  // what is there stays until there is a candidate
    } else {
        center = CenterFor(app.volume);
    }
    if (center.value == app.center.value && center.caption == app.center.caption) return;
    app.center = center;
    app.wheel.SetCenter(std::move(center));
}

void RefreshSectors(App& app) {
    std::vector<wheel::Item> items = DescribeSectors(app.sectors, app.actions, app.foreground);
    const auto same = [](const wheel::Item& a, const wheel::Item& b) {
        return a.label == b.label && a.glyph == b.glyph && a.on == b.on && a.detail == b.detail;
    };
    if (std::equal(items.begin(), items.end(), app.items.begin(), app.items.end(), same)) return;
    app.items = items;
    app.wheel.SetItems(std::move(items));
}

// Runs the message loop for `ms` milliseconds.
void Pump(DWORD ms) {
    const ULONGLONG end = GetTickCount64() + ms;
    for (ULONGLONG now = GetTickCount64(); now < end; now = GetTickCount64()) {
        MsgWaitForMultipleObjects(0, nullptr, FALSE, static_cast<DWORD>(end - now), QS_ALLINPUT);
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
}

SectorAction* SelectedAction(App& app) {
    const int i = app.wheel.Selected();
    return i >= 0 && i < static_cast<int>(app.sectors.size()) ? app.actions.Find(app.sectors[i]) : nullptr;
}

// Every sector but the one that runs (null when none does) forgets what was scrolled to in it.
void DismissOthers(App& app, const SectorAction* running) {
    for (const std::wstring& id : app.sectors)
        if (SectorAction* a = app.actions.Find(id); a && a != running) a->Dismiss();
}

// The mouse wheel turned by `delta` (WHEEL_DELTA per notch) while the wheel is open.
void OnScroll(App& app, int delta) {
    // One percent per notch: the design asks for fine steps for sensitive headphones.
    app.scrollRemainder += delta;
    const int steps = app.scrollRemainder / WHEEL_DELTA;
    if (!steps) return;
    wheel::Center candidate;
    if (SectorAction* a = SelectedAction(app); a && a->Scroll(steps, &candidate)) {
        app.scrollRemainder -= steps * WHEEL_DELTA;
        app.scrolled = a;
        RefreshCenter(app);
        return;
    }
    if (!app.volume.Known()) return;  // these notches wait for the volume to be found
    app.scrollRemainder -= steps * WHEEL_DELTA;
    if (app.volume.Step(steps)) RefreshCenter(app);
}

// Once the sector that was scrolled in is left, its candidate is forgotten and the centre goes back to the
// volume.
void OnSelect(App& app) {
    if (!app.scrolled || SelectedAction(app) == app.scrolled) return;
    std::exchange(app.scrolled, nullptr)->Dismiss();
    RefreshCenter(app);
}

void OnHookEvent(App& app, wheel::Event event, LPARAM lp) {
    switch (event) {
    case wheel::Event::Open: {
        // The wheel comes first and fills in as the answers arrive. Finding the output device and its volume
        // takes longer than everything else here together, so that happens on another thread, and
        // the sectors answer with what they know. Until then the centre is empty rather than what it was
        // at the last opening. Both are set before the wheel opens, so that it is drawn once and old values
        // are never on screen.
        app.foreground = app.overlay->Meant(reinterpret_cast<HWND>(lp));
        app.scrollRemainder = 0;
        app.scrolled = nullptr;
        app.volume.Watch([&app] {
            RefreshCenter(app);
            OnScroll(app, 0);
        });
        RefreshCenter(app);
        RefreshSectors(app);
        POINT at;
        GetCursorPos(&at);
        app.wheel.Open(at);
        Log(L"wheel open over %ls; mouse %ls", DescribeWindow(app.foreground).c_str(),
            app.wheel.MouseLocked() ? L"locked (cursor hidden or pinned: raw movement)" : L"follows the cursor");
        break;
    }
    case wheel::Event::Steer:
        app.wheel.Steer(static_cast<wheel::Direction>(lp));
        break;
    case wheel::Event::Commit:
        if (app.wheel.Selected() < 0) Log(L"wheel released with nothing selected");
        DismissOthers(app, SelectedAction(app));
        app.scrolled = nullptr;
        app.wheel.Close(true);
        app.volume.Release();
        break;
    case wheel::Event::Cancel:
        Log(L"wheel cancelled");
        DismissOthers(app, nullptr);
        app.scrolled = nullptr;
        app.wheel.Close(false);
        app.volume.Release();
        break;
    case wheel::Event::Hotkey:  // there is one
        app.overlay->Toggle(reinterpret_cast<HWND>(lp));
        break;
    case wheel::Event::Escape:
        app.overlay->Escape();
        break;
    case wheel::Event::None:
        break;
    }
}

LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App* app = g_app;
    if (app && msg == Tray::TaskbarCreatedMessage()) {
        app->tray.Restore();
        return 0;
    }
    switch (msg) {
    case kMsgHook:
        if (app) OnHookEvent(*app, static_cast<wheel::Event>(LOWORD(wp)), lp);
        return 0;
    case Tray::kCallback:
        if (!app) return 0;
        if (LOWORD(lp) == WM_CONTEXTMENU) {
            const POINT at{GET_X_LPARAM(wp), GET_Y_LPARAM(wp)};
            if (app->tray.ShowMenu(at) == Tray::kExit) DestroyWindow(hwnd);
        } else if (LOWORD(lp) == NIN_SELECT || LOWORD(lp) == NIN_KEYSELECT) {
            app->overlay->ToggleFromTray();
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_ENDSESSION:
        // Windows ends the process as soon as this returns, without the rest of Run. Features undo now what
        // they undo on exit, or a Solo would outlast the restart, and the panels end what they are writing.
        if (app && wp) {
            app->scrolled = nullptr;
            app->actions = Actions();
            app->widgets->Stop();
            app->overlay->StopPanels();
            app->settings.Finish();
            app->state.Finish();
        }
        return 0;
    case WM_DESTROY:
        if (app) app->tray.Remove();
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

const std::wstring* Arg(const std::vector<std::wstring>& args, const wchar_t* name) {
    for (size_t i = 0; i + 1 < args.size(); ++i)
        if (args[i] == name) return &args[i + 1];
    return nullptr;
}

bool Flag(const std::vector<std::wstring>& args, const wchar_t* name) {
    for (const std::wstring& a : args)
        if (a == name) return true;
    return false;
}

// --quit: asks a running Mixbar to exit and waits for it, so a fresh build can replace the exe.
int QuitRunning() {
    const HWND h = FindWindowW(kHostClass, nullptr);
    if (!h) return 1;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    PostMessageW(h, WM_CLOSE, 0, 0);
    if (process) {
        WaitForSingleObject(process, 5000);
        CloseHandle(process);
    }
    return 0;
}

// --aim <degrees>: where the preview modes point the direction indicator; negative for nowhere.
float AimArg(const std::vector<std::wstring>& args) {
    const std::wstring* aim = Arg(args, L"--aim");
    return aim ? static_cast<float>(_wtof(aim->c_str())) : -1.0f;
}

// --render-wheel <png> [--dpi N] [--select N] [--aim DEG] [--on N,N]: paints the wheel that settings.json
// asks for into a PNG and exits. --on paints these sectors as switches that are on.
int RenderWheel(HINSTANCE instance, const std::vector<std::wstring>& args) {
    wheel::Wheel w;
    if (!w.Create(instance)) {
        Log(L"render: could not create the wheel");
        return 2;
    }
    Store settings;
    settings.Load(DataDir() + L"\\settings.json");
    std::vector<wheel::Item> items = DescribeSectors(SectorIds(settings), Actions(), nullptr);
    if (const std::wstring* on = Arg(args, L"--on"))
        for (const wchar_t digit : *on)
            if (digit >= L'0' && digit < L'0' + static_cast<int>(items.size())) items[digit - L'0'].on = true;
    w.SetItems(std::move(items));
    audio::MasterVolume volume;
    volume.Acquire();
    w.SetCenter(CenterFor(volume));
    const std::wstring* dpi = Arg(args, L"--dpi");
    const std::wstring* select = Arg(args, L"--select");
    std::wstring error;
    if (!w.RenderPng(*Arg(args, L"--render-wheel"), dpi ? _wtoi(dpi->c_str()) : 96,
                     select ? _wtoi(select->c_str()) : -1, AimArg(args), true, &error)) {
        Log(L"render: %ls", error.c_str());
        return 3;
    }
    return 0;
}

// --show-wheel <ms> [--select N] [--aim DEG]: shows the real wheel window in the middle of the
// primary monitor for a while, then exits. It does not take focus; moving the mouse still moves
// the selection, as in use. For checking the live composition path, which the PNG does not go
// through. --aim points it as a mouse would, 80 DIPs out from the centre at that angle.
int ShowWheel(HINSTANCE instance, const std::vector<std::wstring>& args, wheel::Renderer renderer) {
    wheel::Wheel w;
    if (!w.Create(instance, renderer)) {
        Log(L"show: could not create the wheel");
        return 2;
    }
    w.SetItems(DescribeSectors(SectorIds(Store()), Actions(), nullptr));
    audio::MasterVolume volume;
    volume.Acquire();
    w.SetCenter(CenterFor(volume));
    MONITORINFO mi{sizeof(mi)};
    GetMonitorInfoW(MonitorFromPoint(POINT{0, 0}, MONITOR_DEFAULTTOPRIMARY), &mi);
    w.Open(POINT{(mi.rcMonitor.left + mi.rcMonitor.right) / 2, (mi.rcMonitor.top + mi.rcMonitor.bottom) / 2});
    if (const std::wstring* select = Arg(args, L"--select"))
        w.Steer(static_cast<wheel::Direction>(_wtoi(select->c_str()) % 8));
    if (const float aim = AimArg(args); aim >= 0) {
        const float r = aim * 3.14159265f / 180.0f;
        w.Aim(80.0f * std::sin(r), -80.0f * std::cos(r));
    }
    Pump(static_cast<DWORD>(_wtoi(Arg(args, L"--show-wheel")->c_str())));
    w.Close(false);
    Pump(200);
    return 0;
}

// --time-wheel <n>: opens and closes the wheel n times as the hotkey would, and logs how long it took to
// appear and how long until the centre showed the volume. For comparing builds, on a hidden desktop
// (tools\run-hidden.ps1) and with --data.
void TimeWheel(App& app, int n) {
    LARGE_INTEGER frequency;
    QueryPerformanceFrequency(&frequency);
    const auto now = [&] {
        LARGE_INTEGER t;
        QueryPerformanceCounter(&t);
        return static_cast<double>(t.QuadPart) * 1000.0 / static_cast<double>(frequency.QuadPart);
    };
    std::vector<double> visible, filled;
    Pump(500);
    for (int i = 0; i < n; ++i) {
        const double start = now();
        OnHookEvent(app, wheel::Event::Open, 0);
        visible.push_back(now() - start);
        // Not Pump, whose clock moves in steps of 16 ms.
        MSG msg;
        while (!app.volume.Known() && MsgWaitForMultipleObjects(0, nullptr, FALSE, 2000, QS_ALLINPUT) != WAIT_TIMEOUT)
            while (!app.volume.Known() && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        filled.push_back(now() - start);
        Pump(150);
        OnHookEvent(app, wheel::Event::Cancel, 0);
        Pump(200);  // the fade, and whatever was started in the background
    }
    for (auto& [what, times] : {std::pair<const wchar_t*, std::vector<double>&>{L"visible", visible}, {L"volume shown", filled}}) {
        const double first = times.front();
        std::sort(times.begin(), times.end());
        Log(L"wheel, %d openings, %ls after: median %.2f ms, worst %.2f ms, first %.2f ms", n, what, times[n / 2],
            times.back(), first);
    }
}

// --render-ui <folder> [--dpi N]: paints the controls, a sample panel and the notice card into PNGs.
int RenderUi(const std::vector<std::wstring>& args) {
    const std::wstring* dpi = Arg(args, L"--dpi");
    return ui::RenderGallery(*Arg(args, L"--render-ui"), dpi ? _wtoi(dpi->c_str()) : 96) ? 0 : 3;
}

// --render-overlay <folder> [--screen WxH@DPI]: paints the whole overlay with the sample panels into PNGs, for this
// screen or for three usual ones.
int RenderOverlay(const std::vector<std::wstring>& args, const std::optional<overlay::Screen>& screen) {
    std::vector<overlay::Screen> screens{{1920, 1080, 96}, {2560, 1440, 144}, {3840, 2160, 192}};
    if (screen) screens = {*screen};
    return overlay::RenderOverlay(*Arg(args, L"--render-overlay"), screens) ? 0 : 3;
}

// How Mixbar runs when it is not the user's.
struct Checks {
    bool separate = false;      // with a data directory of its own (--data), so apart from the user's Mixbar
    int openings = 0;           // of the wheel, to measure (--time-wheel)
    int notices = 0;            // to show and measure (--show-notices)
    int overlayOpenings = 0;    // to measure (--time-overlay)
    bool samplePanels = false;  // --sample-panels, and whenever the overlay is measured
    std::optional<overlay::Screen> screen;  // --screen WxH@DPI: the overlay takes every monitor for this one
};

// What the user has to know about the two files as they were found at the start; nothing (an empty title) when all is
// well. One card at most, and the one they can do something about comes first.
ui::Notice AboutFiles(const Store& settings, const Store& state) {
    ui::Notice n;
    n.glyph = kGear;
    n.tone = ui::Notice::Tone::Quiet;
    if (settings.Found() == Store::Trouble::Broken) {
        n.title = Fmt(L"settings.json 第 %d 行有错误", settings.BrokenLine());
        n.text = L"从这里开始的设置没有生效，改正后请重新启动 Mixbar";
    } else if (settings.Found() == Store::Trouble::Locked) {
        n.title = L"打不开 settings.json";
        n.text = L"这次使用默认设置，修改不会保存";
    } else if (state.Found() == Store::Trouble::Broken) {
        n.title = L"state.json 已损坏";
        n.text = L"面板和挂件可能没有全部恢复";
    } else if (state.Found() == Store::Trouble::Locked) {
        n.title = L"打不开 state.json";
        n.text = L"面板和挂件没有恢复，这次的布局不会保存";
    }
    return n;
}

// Says that what was changed is only in memory.
void TellWhenLost(Store& store, const wchar_t* title, ui::Notices& notices) {
    store.OnLost([title, &notices](unsigned long error) {
        ui::Notice n;
        n.title = title;
        n.text = error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL ? L"磁盘空间不足"
                 : error == ERROR_ACCESS_DENIED || error == ERROR_WRITE_PROTECT
                     ? L"没有写入 Mixbar 数据文件夹的权限"
                     : Fmt(L"写入文件时出错（错误 %u）", error);
        n.glyph = kGear;
        n.tone = ui::Notice::Tone::Quiet;
        notices.Show(n);
    });
}

// The overlay's hotkey from settings.json: "overlay": { "hotkey": "win+shift+x" }, or "none" for none. When what it
// says cannot be used, `wrong` becomes what to tell the user.
std::vector<wheel::Chord> OverlayHotkey(const Store& settings, const wheel::Chord& wheelChord, ui::Notice* wrong) {
    const std::wstring text = settings.Root()[L"overlay"][L"hotkey"].AsString(kDefaultOverlayHotkey);
    if (text == L"none") return {};
    const auto tell = [&](std::wstring instead) {
        *wrong = {L"叠层的热键不能是「" + text + L"」", std::move(instead), {}, kGear, ui::Notice::Tone::Quiet};
    };
    wheel::Chord chord;
    // A letter or a digit that is also typed could not be typed any more.
    const auto typed = [](const wheel::Chord& c) { return !(c.mods & ~wheel::kModShift) && (c.vk < VK_F1 || c.vk > VK_F24); };
    if (!wheel::ParseChord(text, &chord) || typed(chord)) {
        Log(L"settings: %ls cannot be the overlay's hotkey; it stays %ls", text.c_str(), kDefaultOverlayHotkey);
        wheel::ParseChord(kDefaultOverlayHotkey, &chord);
        tell(L"仍然使用 " + wheel::FormatChord(chord));
    }
    if (chord == wheelChord) {
        Log(L"settings: the overlay's hotkey is the wheel's, and the wheel keeps it");
        tell(L"轮盘在用它，叠层现在没有热键");
        return {};
    }
    return {chord};
}

// Somebody has pressed a key and is waiting, often while a game or a build takes every processor. Mixbar has only
// milliseconds of work to do then, but at the usual priority it queues for them with everybody else, and twice: what
// is drawn in software is finished by threads of the renderer, and the UI thread waits for those when it hands a
// picture to DWM. With all processors taken, a notice took 90 ms instead of 2 and the overlay up to 0.5 s instead of
// 10 ms. The whole process goes one step ahead, because the renderer's threads are not ours to set. Started with
// another priority than the usual one, it keeps that.
void GoAheadOfOthers() {
    if (GetPriorityClass(GetCurrentProcess()) == NORMAL_PRIORITY_CLASS)
        SetPriorityClass(GetCurrentProcess(), ABOVE_NORMAL_PRIORITY_CLASS);
}

int Run(HINSTANCE instance, wheel::Renderer renderer, const Checks& checks) {
    HANDLE singleton = checks.separate ? nullptr : CreateMutexW(nullptr, TRUE, L"Local\\Mixbar.Singleton");
    if (singleton && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"Mixbar 已经在运行了（看任务栏右下角的托盘）。", L"Mixbar", MB_OK | MB_ICONINFORMATION);
        return 0;
    }

    GoAheadOfOthers();

    // There is nothing to type into. When the overlay takes the focus, Windows would load the input method into this
    // process, for good: some 200 handles, 45 GDI objects and 3 MB. Whoever adds a text box has to do without this.
    ImmDisableIME(0);

    App app;
    g_app = &app;
    ui_thread::Init();
    app.settings.Load(DataDir() + L"\\settings.json");
    app.state.Load(DataDir() + L"\\state.json");

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = HostProc;
    wc.hInstance = instance;
    wc.lpszClassName = kHostClass;
    RegisterClassExW(&wc);
    // A real (hidden) window rather than a message-only one: only top-level windows receive the
    // TaskbarCreated broadcast that tells us to put the tray icon back after Explorer restarts.
    app.host = CreateWindowExW(WS_EX_TOOLWINDOW, kHostClass, L"Mixbar", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                               instance, nullptr);

    wheel::ParseChord(kDefaultChord, &app.chord);
    app.services.sectorsChanged = [&app] {
        if (!app.wheel.IsOpen()) return;
        RefreshSectors(app);
        RefreshCenter(app);
    };
    const std::shared_ptr<audio::Sessions> sessions = audio::OpenSessions();
    RegisterFeatures(app.services, app.actions, app.panels, sessions);
    app.widgetTypes.Add(widgets::MakeWaveform(sessions));
    app.widgets = std::make_unique<widgets::Host>(app.state, app.widgetTypes, widgets::Outside::Real(checks.screen));
    app.panels.Add(widgets::MakeWidgetsPanel(app.services, *app.widgets));
    if (checks.samplePanels) RegisterSamplePanels(app.services, app.panels);
    app.overlay = std::make_unique<overlay::Overlay>(app.state, app.panels);
    app.overlay->onTakeEscape = [&app](HWND window, HWND from) { app.hook.TakeEscapeFor(window, from); };
    if (checks.screen) app.overlay->Pretend(*checks.screen);
    app.overlay->GetDesk().SetGuests(app.widgets.get());
    app.shell.overlay = app.overlay.get();
    app.shell.widgets = app.widgets.get();
    app.sectors = SectorIds(app.settings);
    std::wstring sectors;
    for (const std::wstring& id : app.sectors) sectors += (sectors.empty() ? L"" : L", ") + id;
    Log(L"sectors: %ls", sectors.c_str());
    // Create draws the wheel once, so that the first opening finds the glyphs rasterised. These are the
    // plain sectors: the actions are only asked when the wheel opens.
    app.wheel.SetItems(DescribeSectors(app.sectors, Actions(), nullptr));
    if (!app.host || !app.wheel.Create(instance, renderer)) {
        Log(L"startup failed: could not create the wheel window or its graphics device");
        MessageBoxW(nullptr, L"Mixbar 启动失败：轮盘窗口或图形设备创建不了。详情见日志。", L"Mixbar",
                    MB_OK | MB_ICONERROR);
        return 1;
    }
    app.wheel.onCommit = [&app](int sector) {
        if (sector < 0 || sector >= static_cast<int>(app.sectors.size())) return;
        const std::wstring& id = app.sectors[sector];
        SectorAction* action = app.actions.Find(id);
        Log(L"%ls for %ls%ls", id.c_str(), DescribeWindow(app.foreground).c_str(), action ? L"" : L": there is no such sector");
        if (action) return action->Run(app.foreground);
        ui::Notice n;
        n.glyph = 0xE9CE;  // Unknown, as in the wheel
        n.title = L"没有名为 " + id + L" 的扇区";
        n.text = L"请检查 settings.json 里的 wheel.sectors";
        app.notices.Show(n);
    };
    app.wheel.onSelect = [&app](int) { OnSelect(app); };
    app.wheel.onScroll = [&app](int delta) { OnScroll(app, delta); };

    const std::wstring chordText = wheel::FormatChord(app.chord);
    ui::Notice wrongHotkey;
    const std::vector<wheel::Chord> hotkeys = OverlayHotkey(app.settings, app.chord, &wrongHotkey);
    const std::wstring overlayText = hotkeys.empty() ? L"" : wheel::FormatChord(hotkeys[0]);
    if (!app.hook.Start(app.chord, app.host, kMsgHook, {}, hotkeys)) {
        Log(L"keyboard hook failed (%u)", GetLastError());
        MessageBoxW(nullptr, L"Mixbar 没能装上键盘钩子，热键用不了。", L"Mixbar", MB_OK | MB_ICONWARNING);
    }
    app.tray.Add(app.host, L"Mixbar\n" + chordText + L"  呼出轮盘" + (hotkeys.empty() ? L"" : L"\n" + overlayText + L"  打开叠层"));
    Log(L"Mixbar %hs started; wheel on %ls, overlay on %ls", MIXBAR_VERSION, chordText.c_str(),
        hotkeys.empty() ? L"no hotkey" : overlayText.c_str());
    TellWhenLost(app.settings, L"设置没能保存", app.notices);
    TellWhenLost(app.state, L"布局没能保存", app.notices);
    app.overlay->StartPanels();
    app.widgets->Start();
    if (ui::Notice n = AboutFiles(app.settings, app.state); !n.title.empty() || !(n = wrongHotkey).title.empty())
        app.notices.Show(n);
    if (checks.openings > 0) TimeWheel(app, checks.openings);
    if (checks.overlayOpenings > 0) overlay::TimeOverlay(*app.overlay, app.panels, checks.overlayOpenings);
    if (checks.openings > 0 || checks.overlayOpenings > 0) DestroyWindow(app.host);
    if (checks.notices > 0) ui::StartNoticeCheck(app.notices, checks.notices);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    app.hook.Stop();
    app.widgets->Stop();
    app.overlay->StopPanels();
    ui_thread::Shutdown();
    g_app = nullptr;
    Log(L"Mixbar exited");
    if (singleton) CloseHandle(singleton);
    return 0;
}

}  // namespace

}  // namespace mixbar

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int) {
    using namespace mixbar;

    int argc = 0;
    wchar_t** argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::vector<std::wstring> args;
    for (int i = 1; i < argc; ++i) args.emplace_back(argv[i]);
    LocalFree(argv);

    if (Flag(args, L"--quit")) return QuitRunning();
    // Before anything else: whatever goes wrong from here on, a Mixbar that runs for a check changes nothing that
    // somebody is listening to.
    SetReach(ReachFor(args));

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::wstring* data = Arg(args, L"--data");
    if (data) {
        wchar_t full[MAX_PATH];
        if (GetFullPathNameW(data->c_str(), MAX_PATH, full, nullptr)) SetDataDir(full);
    }
    LogInit(DataDir() + L"\\mixbar.log");
    if (!args.empty())
        Log(L"started for a check; %ls", CurrentReach() == Reach::OwnOnly
                                             ? L"the output device, the master volume and what others play stay as they are"
                                             : L"--change-sound: it can change the output device and everything that plays");
    // --sessions-under <folder>: for checks on a computer somebody is listening to. Only the sound of
    // programs inside this folder is seen or changed.
    if (const std::wstring* folder = Arg(args, L"--sessions-under")) audio::LimitSessionsTo(*folder);
    // --replay <pid>: for checks. The replay buffer runs from the start, on this program; 0 is everything that plays.
    if (const std::wstring* text = Arg(args, L"--replay")) {
        const DWORD pid = wcstoul(text->c_str(), nullptr, 10);
        StartReplayWithMixbar({pid ? audio::CaptureSource::Kind::Program : audio::CaptureSource::Kind::DefaultOutput, {}, pid});
    }
    // --hardware draws the wheel on the GPU instead of WARP, for comparing the two.
    const wheel::Renderer renderer = Flag(args, L"--hardware") ? wheel::Renderer::Hardware : wheel::Renderer::Software;
    const std::wstring* screenText = Arg(args, L"--screen");
    const std::optional<overlay::Screen> screen = screenText ? overlay::ParseScreen(*screenText) : std::nullopt;
    if (screenText && !screen) Log(L"--screen %ls makes no sense; it wants 2560x1440@144", screenText->c_str());
    int rc;
    if (Arg(args, L"--render-wheel")) rc = RenderWheel(instance, args);
    else if (Arg(args, L"--show-wheel")) rc = ShowWheel(instance, args, renderer);
    else if (Arg(args, L"--render-ui")) rc = RenderUi(args);
    else if (Arg(args, L"--render-overlay")) rc = RenderOverlay(args, screen);
    else {
        const auto count = [&](const wchar_t* name) {
            const std::wstring* n = Arg(args, name);
            return n ? _wtoi(n->c_str()) : 0;
        };
        Checks checks;
        checks.separate = data != nullptr;
        checks.openings = count(L"--time-wheel");
        checks.notices = count(L"--show-notices");
        checks.overlayOpenings = count(L"--time-overlay");
        checks.samplePanels = Flag(args, L"--sample-panels") || checks.overlayOpenings > 0;
        checks.screen = screen;
        rc = Run(instance, renderer, checks);
    }
    CoUninitialize();
    return rc;
}
