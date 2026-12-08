// Mixbar: a hotkey-summoned sound wheel for Windows.
//
// This file ties the pieces together: the keyboard hook reports the chord, the host window turns
// that into wheel calls on the UI thread, and the wheel's choices become actions. Between uses
// the process does nothing but wait in GetMessage: no timers, no polling, nothing bound.

#include <windows.h>
#include <windowsx.h>
#include <objbase.h>
#include <shellapi.h>

#include <cmath>
#include <string>
#include <vector>

#include "app/actions.h"
#include "app/tray.h"
#include "audio/master_volume.h"
#include "audio/sessions.h"
#include "core/log.h"
#include "core/store.h"
#include "core/ui_thread.h"
#include "features/features.h"
#include "mixbar/version.h"
#include "wheel/chord.h"
#include "wheel/hook.h"
#include "wheel/wheel.h"

namespace mixbar {

namespace {

constexpr wchar_t kHostClass[] = L"Mixbar.Host";
constexpr wchar_t kDefaultChord[] = L"win+shift+z";
constexpr UINT kMsgWheel = WM_APP + 10;  // from the keyboard hook: wParam = wheel::Event

// Until there is a card to show, a notice is a line in the log.
class LogNotices : public ui::Notices {
public:
    void Show(const ui::Notice& n) override { Log(L"notice: %ls: %ls", n.title.c_str(), n.text.c_str()); }
};

// Until there is an overlay and there are widgets.
class NoShell : public Shell {
public:
    void ToggleOverlay() override { Log(L"there is no overlay yet"); }
    void ShowPanel(const std::wstring& panel) override { Log(L"there is no overlay yet to show %ls in", panel.c_str()); }
    void ToggleWidgets() override { Log(L"there are no widgets yet"); }
    bool WidgetsShown() const override { return true; }
};

struct App {
    HWND host = nullptr;
    Store settings, state;
    LogNotices notices;
    NoShell shell;
    Services services{settings, state, notices, shell};
    Actions actions;
    Tray tray;
    wheel::Wheel wheel;
    wheel::KeyboardHook hook;
    wheel::Chord chord;
    std::vector<std::wstring> sectors;  // action ids, clockwise from the top
    audio::MasterVolume volume;
    HWND foreground = nullptr;  // in front when the wheel was summoned
    int scrollRemainder = 0;    // high-resolution wheels send less than a notch at a time
};

App* g_app = nullptr;

// The wheel's centre shows the master volume and the device it belongs to.
wheel::Center CenterFor(const audio::MasterVolume& volume) {
    if (!volume.Ok()) return {L"—", L"没有输出设备"};
    return {volume.Muted() ? std::wstring(L"静音") : Fmt(L"%d%%", volume.Percent()), volume.DeviceName()};
}

void RefreshCenter(App& app) {
    app.wheel.SetCenter(CenterFor(app.volume));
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

void OnWheelEvent(App& app, wheel::Event event, LPARAM lp) {
    switch (event) {
    case wheel::Event::Open: {
        app.foreground = reinterpret_cast<HWND>(lp);
        app.scrollRemainder = 0;
        app.volume.Acquire();
        RefreshCenter(app);
        POINT at;
        GetCursorPos(&at);
        app.wheel.Open(at);
        app.wheel.SetItems(DescribeSectors(app.sectors, app.actions, app.foreground));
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
        app.wheel.Close(true);
        app.volume.Release();
        break;
    case wheel::Event::Cancel:
        Log(L"wheel cancelled");
        DismissOthers(app, nullptr);
        app.wheel.Close(false);
        app.volume.Release();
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
    case kMsgWheel:
        if (app) OnWheelEvent(*app, static_cast<wheel::Event>(wp), lp);
        return 0;
    case Tray::kCallback:
        if (app && LOWORD(lp) == WM_CONTEXTMENU) {
            const POINT at{GET_X_LPARAM(wp), GET_Y_LPARAM(wp)};
            if (app->tray.ShowMenu(at) == Tray::kExit) DestroyWindow(hwnd);
        }
        return 0;
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_ENDSESSION:
        // Windows ends the process as soon as this returns, without the rest of Run. Features undo now what
        // they undo on exit, or a Solo would outlast the restart.
        if (app && wp) app->actions = Actions();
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

// --render-wheel <png> [--dpi N] [--select N] [--aim DEG] [--on N,N]: paints the default wheel into a PNG and
// exits. --on paints these sectors as switches that are on.
int RenderWheel(HINSTANCE instance, const std::vector<std::wstring>& args) {
    wheel::Wheel w;
    if (!w.Create(instance)) {
        Log(L"render: could not create the wheel");
        return 2;
    }
    std::vector<wheel::Item> items = DescribeSectors(SectorIds(Store()), Actions(), nullptr);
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

int Run(HINSTANCE instance, wheel::Renderer renderer, bool separate) {
    // A run with a data directory of its own (--data) is apart from the user's Mixbar.
    HANDLE singleton = separate ? nullptr : CreateMutexW(nullptr, TRUE, L"Local\\Mixbar.Singleton");
    if (singleton && GetLastError() == ERROR_ALREADY_EXISTS) {
        MessageBoxW(nullptr, L"Mixbar 已经在运行了（看任务栏右下角的托盘）。", L"Mixbar", MB_OK | MB_ICONINFORMATION);
        return 0;
    }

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
        if (app.wheel.IsOpen()) app.wheel.SetItems(DescribeSectors(app.sectors, app.actions, app.foreground));
    };
    RegisterFeatures(app.services, app.actions);
    app.sectors = SectorIds(app.settings);
    if (!app.host || !app.wheel.Create(instance, renderer)) {
        Log(L"startup failed: could not create the wheel window or its graphics device");
        MessageBoxW(nullptr, L"Mixbar 启动失败：轮盘窗口或图形设备创建不了。详情见日志。", L"Mixbar",
                    MB_OK | MB_ICONERROR);
        return 1;
    }
    app.wheel.SetItems(DescribeSectors(app.sectors, app.actions, nullptr));
    app.wheel.onCommit = [&app](int sector) {
        if (sector < 0 || sector >= static_cast<int>(app.sectors.size())) return;
        const std::wstring& id = app.sectors[sector];
        SectorAction* action = app.actions.Find(id);
        Log(L"%ls for %ls%ls", id.c_str(), DescribeWindow(app.foreground).c_str(), action ? L"" : L": not implemented yet");
        if (action) action->Run(app.foreground);
    };
    app.wheel.onScroll = [&app](int delta) {
        // One percent per notch: the design asks for fine steps for sensitive headphones.
        app.scrollRemainder += delta;
        const int steps = app.scrollRemainder / WHEEL_DELTA;
        if (!steps) return;
        app.scrollRemainder -= steps * WHEEL_DELTA;
        wheel::Center candidate;
        if (SectorAction* a = SelectedAction(app); a && a->Scroll(steps, &candidate)) {
            app.wheel.SetCenter(candidate);
            return;
        }
        if (app.volume.Step(steps)) RefreshCenter(app);
    };

    const std::wstring chordText = wheel::FormatChord(app.chord);
    if (!app.hook.Start(app.chord, app.host, kMsgWheel)) {
        Log(L"keyboard hook failed (%u)", GetLastError());
        MessageBoxW(nullptr, L"Mixbar 没能装上键盘钩子，热键用不了。", L"Mixbar", MB_OK | MB_ICONWARNING);
    }
    app.tray.Add(app.host, L"Mixbar\n" + chordText + L"  呼出轮盘");
    Log(L"Mixbar %hs started; wheel on %ls", MIXBAR_VERSION, chordText.c_str());

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    app.hook.Stop();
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

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    const std::wstring* data = Arg(args, L"--data");
    if (data) {
        wchar_t full[MAX_PATH];
        if (GetFullPathNameW(data->c_str(), MAX_PATH, full, nullptr)) SetDataDir(full);
    }
    LogInit(DataDir() + L"\\mixbar.log");
    // --sessions-under <folder>: for checks on a computer somebody is listening to. Only the sound of
    // programs inside this folder is seen or changed.
    if (const std::wstring* folder = Arg(args, L"--sessions-under")) audio::LimitSessionsTo(*folder);
    // --hardware draws the wheel on the GPU instead of WARP, for comparing the two.
    const wheel::Renderer renderer = Flag(args, L"--hardware") ? wheel::Renderer::Hardware : wheel::Renderer::Software;
    int rc;
    if (Arg(args, L"--render-wheel")) rc = RenderWheel(instance, args);
    else if (Arg(args, L"--show-wheel")) rc = ShowWheel(instance, args, renderer);
    else rc = Run(instance, renderer, data != nullptr);
    CoUninitialize();
    return rc;
}
