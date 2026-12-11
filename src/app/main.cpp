// Mixbar: a hotkey-summoned sound wheel for Windows.
//
// This file ties the pieces together: the keyboard hook reports the hotkeys, the host window turns
// them into calls of the wheel, the overlay and the mute on the UI thread, and the wheel's choices become actions.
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
#include "app/hotkeys.h"
#include "app/tray.h"
#include "app/words.h"
#include "audio/master_volume.h"
#include "audio/sessions.h"
#include "core/language.h"
#include "core/log.h"
#include "core/logon_task.h"
#include "core/reach.h"
#include "core/store.h"
#include "core/tr.h"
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
constexpr wchar_t kMuteAction[] = L"mute.foreground";  // what the mute hotkey runs, as the wheel's sector does
constexpr UINT kMsgHook = WM_APP + 10;  // from the keyboard hook, see hook.h
constexpr wchar_t kSingleton[] = L"Local\\Mixbar.Singleton";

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
    Hotkeys hotkeys;                    // the hook's other hotkeys, and what each does
    std::vector<std::wstring> sectors;  // action ids, clockwise from the top
    audio::MasterVolume volume;
    HWND foreground = nullptr;  // in front when the wheel was summoned
    int scrollRemainder = 0;    // high-resolution wheels send less than a notch at a time
    SectorAction* scrolled = nullptr;  // the sector whose candidate the centre shows instead of the volume
    std::vector<wheel::Item> items;    // what the wheel was last given, so that it is not redrawn for nothing
    wheel::Center center;
    std::unique_ptr<logon_task::Scheduler> tasks;  // from the first time the tray menu opens
};

App* g_app = nullptr;

// The wheel's centre shows the master volume and the device it belongs to, by the name that the sector of the output
// devices has for it too; nothing until they are known.
wheel::Center CenterFor(const audio::MasterVolume& volume) {
    if (!volume.Known()) return {};
    if (!volume.Ok()) return {L"—", Tr(Str::NoDevices)};
    const int percent = volume.Percent();
    if (percent < 0) return {L"—", volume.ShortDeviceName()};  // unplugged a moment ago
    return {volume.Muted() ? Tr(Str::MutedValue) : Fmt(L"%d%%", percent), volume.ShortDeviceName()};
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

// The mute hotkey: what the sector Mute app does when the wheel is let go on it, at once and without the wheel. For the
// window that was in front when the keys went down, or the one behind the overlay if that was the overlay, so the same
// program as the sector's; the same notice when it is done, or when there is nothing to mute.
void MuteFront(App& app, HWND front) {
    const HWND meant = app.overlay->Meant(front);
    SectorAction* mute = app.actions.Find(kMuteAction);
    Log(L"mute hotkey for %ls%ls", DescribeWindow(meant).c_str(), mute ? L"" : L": there is nothing to run");
    if (mute) mute->Run(meant);
}

// `hotkey` is the hotkey's place in app.hotkeys, with Event::Hotkey.
void OnHookEvent(App& app, wheel::Event event, int hotkey, LPARAM lp) {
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
    case wheel::Event::Hotkey:
        switch (app.hotkeys.Use(hotkey)) {
        case Hotkey::Overlay: app.overlay->Toggle(reinterpret_cast<HWND>(lp)); break;
        case Hotkey::Mute: MuteFront(app, reinterpret_cast<HWND>(lp)); break;
        case Hotkey::Wheel: break;  // no such place
        }
        break;
    case wheel::Event::Escape:
        app.overlay->Escape();
        break;
    case wheel::Event::None:
        break;
    }
}

// The tray's Start at sign-in: there when the installer's task is there for this user. Only an elevated Mixbar may change the
// task, and never one that runs for a check.
Tray::AtLogon AtLogonNow(App& app) {
    if (!app.tasks) app.tasks = logon_task::OpenScheduler();
    const std::optional<logon_task::Found> task = app.tasks->Read();
    Tray::AtLogon a;
    a.shown = task && _wcsicmp(task->user.c_str(), logon_task::OwnSid().c_str()) == 0;
    a.on = a.shown && task->atLogon;
    a.changeable = logon_task::OwnToken() == logon_task::Token::Elevated && CurrentReach() == Reach::Everything;
    return a;
}

void SetAtLogon(App& app, bool on) {
    const HRESULT hr = logon_task::SetAtLogon(*app.tasks, on);
    Log(L"tray: signing in %ls Mixbar from now on: 0x%08X", on ? L"starts" : L"no longer starts", static_cast<unsigned>(hr));
    if (FAILED(hr)) app.notices.Show(words::AtLogonNotChanged());
}

LRESULT CALLBACK HostProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    App* app = g_app;
    if (app && msg == Tray::TaskbarCreatedMessage()) {
        app->tray.Restore();
        return 0;
    }
    switch (msg) {
    case kMsgHook:
        if (app) OnHookEvent(*app, static_cast<wheel::Event>(LOWORD(wp)), HIWORD(wp), lp);
        return 0;
    case Tray::kCallback:
        if (!app) return 0;
        if (LOWORD(lp) == WM_CONTEXTMENU) {
            const POINT at{GET_X_LPARAM(wp), GET_Y_LPARAM(wp)};
            const Tray::AtLogon atLogon = AtLogonNow(*app);
            const UINT chosen = app->tray.ShowMenu(at, atLogon);
            if (chosen == Tray::kExit) DestroyWindow(hwnd);
            else if (chosen == Tray::kAtLogon) SetAtLogon(*app, !atLogon.on);
        } else if (LOWORD(lp) == NIN_SELECT || LOWORD(lp) == NIN_KEYSELECT) {
            app->overlay->ToggleFromTray();
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_SETTINGCHANGE:
        // The system's light or dark mode, which the tray icon follows. Windows passes this message on to an elevated
        // Mixbar from Settings, which is not elevated, without the message filter below.
        if (app) app->tray.SettingChanged(lp);
        break;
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

// --quit: asks a running Mixbar to exit and waits for it, so a fresh build can replace the exe. An elevated Mixbar takes
// the message from here too (see Run); waiting for it goes by its window when its process cannot be opened from here.
int QuitRunning() {
    const HWND h = FindWindowW(kHostClass, nullptr);
    if (!h) return 1;
    DWORD pid = 0;
    GetWindowThreadProcessId(h, &pid);
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!PostMessageW(h, WM_CLOSE, 0, 0)) {
        if (process) CloseHandle(process);
        return 2;
    }
    if (process) {
        WaitForSingleObject(process, 5000);
        CloseHandle(process);
    } else {
        for (const ULONGLONG end = GetTickCount64() + 5000; IsWindow(h) && GetTickCount64() < end;) Sleep(20);
    }
    return 0;
}

// Another Mixbar of this user in this session, elevated or not. The mutex of an elevated one cannot be opened from a
// process that is not, which says just as well that it is there.
bool OtherMixbarRunning() {
    if (FindWindowW(kHostClass, nullptr)) return true;
    if (const HANDLE m = OpenMutexW(SYNCHRONIZE, FALSE, kSingleton)) {
        CloseHandle(m);
        return true;
    }
    return GetLastError() == ERROR_ACCESS_DENIED;
}

// Started by hand without arguments (from Start, after installing) and not elevated, while the installer's task is
// there for this user and this very file: the task starts Mixbar with the user's full rights and without a prompt,
// and this one ends. Otherwise, or when the task does not bring Mixbar up, this one goes on as it is.
bool HandOverToTask() {
    logon_task::Situation s;
    s.token = logon_task::OwnToken();
    s.othersRunning = OtherMixbarRunning();
    std::unique_ptr<logon_task::Scheduler> tasks;
    // Task Scheduler is only asked when its answer can make a difference.
    if (s.token == logon_task::Token::Limited && !s.othersRunning) {
        tasks = logon_task::OpenScheduler();
        s.task = tasks->Read();
    }
    s.user = logon_task::OwnSid();
    s.self = logon_task::OwnPath();
    std::wstring why;
    if (logon_task::Decide(s, &why) == logon_task::Start::Here) {
        Log(L"started by hand, and runs here: %ls", why.c_str());
        return false;
    }
    if (const HRESULT hr = tasks->Run(); FAILED(hr)) {
        Log(L"the task %ls did not start (0x%08X); Mixbar runs here, without full rights", logon_task::kName,
            static_cast<unsigned>(hr));
        return false;
    }
    for (const ULONGLONG end = GetTickCount64() + 10000; GetTickCount64() < end; Sleep(50))
        if (OtherMixbarRunning()) {
            Log(L"started by hand; the task %ls started Mixbar with full rights, and this one ends", logon_task::kName);
            return true;
        }
    Log(L"the task %ls did not bring Mixbar up within 10 s; it runs here, without full rights", logon_task::kName);
    return false;
}

// --aim <degrees>: where the preview modes point the direction indicator; negative for nowhere.
float AimArg(const std::vector<std::wstring>& args) {
    const std::wstring* aim = Arg(args, L"--aim");
    return aim ? static_cast<float>(_wtof(aim->c_str())) : -1.0f;
}

// --render-wheel <png> [--dpi N] [--select N] [--aim DEG] [--on N,N] [--lang en|zh-CN]: paints the wheel that settings.json
// asks for into a PNG and exits. --on paints these sectors as switches that are on. Like the other pictures, in English
// unless --lang says otherwise.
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
        OnHookEvent(app, wheel::Event::Open, 0, 0);
        visible.push_back(now() - start);
        // Not Pump, whose clock moves in steps of 16 ms.
        MSG msg;
        while (!app.volume.Known() && MsgWaitForMultipleObjects(0, nullptr, FALSE, 2000, QS_ALLINPUT) != WAIT_TIMEOUT)
            while (!app.volume.Known() && PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
        filled.push_back(now() - start);
        Pump(150);
        OnHookEvent(app, wheel::Event::Cancel, 0, 0);
        Pump(200);  // the fade, and whatever was started in the background
    }
    for (auto& [what, times] : {std::pair<const wchar_t*, std::vector<double>&>{L"visible", visible}, {L"volume shown", filled}}) {
        const double first = times.front();
        std::sort(times.begin(), times.end());
        Log(L"wheel, %d openings, %ls after: median %.2f ms, worst %.2f ms, first %.2f ms", n, what, times[n / 2],
            times.back(), first);
    }
}

// --render-ui <folder> [--dpi N] [--lang en|zh-CN]: paints the controls, a sample panel and the notices into PNGs.
int RenderUi(const std::vector<std::wstring>& args) {
    const std::wstring& folder = *Arg(args, L"--render-ui");
    const std::wstring* text = Arg(args, L"--dpi");
    const int dpi = text ? _wtoi(text->c_str()) : 96;
    return ui::RenderGallery(folder, dpi) && ui::RenderNotices(folder, dpi, words::All()) ? 0 : 3;
}

// --render-overlay <folder> [--screen WxH@DPI] [--lang en|zh-CN]: paints the whole overlay with the sample panels into PNGs, for this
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
    // One Mixbar at a time; a second one ends without a word, so that starting it from Start while it runs shows
    // nothing new. The mutex of an elevated Mixbar cannot be taken by one that is not: that is "running" as well.
    HANDLE singleton = checks.separate ? nullptr : CreateMutexW(nullptr, TRUE, kSingleton);
    if (const DWORD made = GetLastError();
        !checks.separate && (made == ERROR_ALREADY_EXISTS || (!singleton && made == ERROR_ACCESS_DENIED))) {
        Log(L"another Mixbar is running; this one ends");
        if (singleton) CloseHandle(singleton);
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
    // Before anything says a word. The settings panel changes it later, and everything that can be seen follows.
    const LanguageChoice language = ReadLanguageChoice(app.settings.Root());
    const std::wstring display = DisplayLanguage();
    SetLanguage(Resolve(language, display));
    Log(L"language: %ls, Windows is displayed in %ls; speaking %ls", LanguageChoiceText(language), display.empty() ? L"?" : display.c_str(),
        CurrentLanguage() == Language::Chinese ? L"Chinese" : L"English");

    WNDCLASSEXW wc{sizeof(wc)};
    wc.lpfnWndProc = HostProc;
    wc.hInstance = instance;
    wc.lpszClassName = kHostClass;
    RegisterClassExW(&wc);
    // A real (hidden) window rather than a message-only one: only top-level windows receive the
    // TaskbarCreated broadcast that tells us to put the tray icon back after Explorer restarts.
    app.host = CreateWindowExW(WS_EX_TOOLWINDOW, kHostClass, L"Mixbar", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                               instance, nullptr);
    // An elevated Mixbar still hears the three messages that come to it from other processes: Explorer's about the tray
    // icon, and its TaskbarCreated after a restart, and the WM_CLOSE of a --quit from a shell that is not elevated. On
    // this window and for these alone; Windows blocks the rest from processes with lower rights, as it should.
    for (const UINT crossing : {static_cast<UINT>(Tray::kCallback), Tray::TaskbarCreatedMessage(), static_cast<UINT>(WM_CLOSE)})
        if (app.host && !ChangeWindowMessageFilterEx(app.host, crossing, MSGFLT_ALLOW, nullptr))
            Log(L"could not let message 0x%X through to the host window (%u)", crossing, GetLastError());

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
        MessageBoxW(nullptr, words::CannotStart(DataDir() + L"\\mixbar.log").c_str(), L"Mixbar", MB_OK | MB_ICONERROR);
        return 1;
    }
    app.wheel.onCommit = [&app](int sector) {
        if (sector < 0 || sector >= static_cast<int>(app.sectors.size())) return;
        const std::wstring& id = app.sectors[sector];
        SectorAction* action = app.actions.Find(id);
        Log(L"%ls for %ls%ls", id.c_str(), DescribeWindow(app.foreground).c_str(), action ? L"" : L": there is no such sector");
        if (action) return action->Run(app.foreground);
        app.notices.Show(words::NoSuchSector(id));
    };
    app.wheel.onSelect = [&app](int) { OnSelect(app); };
    app.wheel.onScroll = [&app](int delta) { OnScroll(app, delta); };

    app.hotkeys = ReadHotkeys(app.settings, app.chord);
    const auto keysOf = [&app](Hotkey use) {
        const wheel::Chord* chord = app.hotkeys.Of(use);
        return chord ? wheel::FormatChord(*chord) : std::wstring();
    };
    const std::wstring chordText = wheel::FormatChord(app.chord), overlayText = keysOf(Hotkey::Overlay), muteText = keysOf(Hotkey::Mute);
    if (!app.hook.Start(app.chord, app.host, kMsgHook, {}, app.hotkeys.chords)) {
        Log(L"keyboard hook failed (%u)", GetLastError());
        MessageBoxW(nullptr, words::NoHotkeys().c_str(), L"Mixbar", MB_OK | MB_ICONWARNING);
    }
    app.tray.Add(app.host, words::TrayTip(chordText, overlayText, muteText));
    // Another language from the settings panel: what is on the screen now says it again at once. The wheel, the notices
    // and the tray's menu ask for their words each time they are shown.
    app.services.languageChanged = [&app, chordText, overlayText, muteText] {
        Log(L"language: speaking %ls from now on", CurrentLanguage() == Language::Chinese ? L"Chinese" : L"English");
        app.tray.SetTip(words::TrayTip(chordText, overlayText, muteText));
        app.overlay->GetDesk().Retell();
    };
    Log(L"Mixbar %hs started %ls; wheel on %ls, overlay on %ls, mute on %ls; command line %ls", MIXBAR_VERSION,
        logon_task::OwnToken() == logon_task::Token::Elevated ? L"with full rights" : L"without full rights", chordText.c_str(),
        overlayText.empty() ? L"no hotkey" : overlayText.c_str(), muteText.empty() ? L"no hotkey" : muteText.c_str(),
        GetCommandLineW());
    app.settings.OnLost([&app](unsigned long error) { app.notices.Show(words::NotSaved(words::Kept::Settings, error)); });
    app.state.OnLost([&app](unsigned long error) { app.notices.Show(words::NotSaved(words::Kept::Layout, error)); });
    app.overlay->StartPanels();
    app.widgets->Start();
    // One notice: the files first, then the first hotkey that could not be had. The log has all of them.
    ui::Notice trouble = words::Files(app.settings.Found(), app.settings.BrokenLine(), app.state.Found());
    if (trouble.title.empty() && !app.hotkeys.wrong.empty()) trouble = app.hotkeys.wrong.front();
    if (!trouble.title.empty()) app.notices.Show(trouble);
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
    if (args.empty() && HandOverToTask()) {
        CoUninitialize();
        return 0;
    }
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
    // The pictures are in English, or in the language --lang names.
    const bool picture = Arg(args, L"--render-wheel") || Arg(args, L"--render-ui") || Arg(args, L"--render-overlay");
    if (picture) SetLanguage(LanguageArgument(args));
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
