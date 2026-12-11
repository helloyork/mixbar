#include "widgets/outside.h"

#include <algorithm>
#include <cmath>
#include <iterator>
#include <tuple>
#include <utility>
#include <vector>

#include "core/log.h"
#include "core/tr.h"
#include "ui/window.h"

namespace mixbar::widgets {

namespace {

// ---------------------------------------------------------------- a window

class WidgetWindow : public Float {
public:
    WidgetWindow() {
        window_.Create({.mouseThrough = true, .title = Tr(Str::WidgetWindow).c_str()});
        window_.onMonitorsChanged = [this] { ui::Call(onMonitorsChanged); };
    }
    ui::Scene& GetScene() override { return window_.GetScene(); }
    void SetBounds(const RECT& pixels, float scale) override { window_.SetBounds(pixels, scale); }
    void SetHiddenFromCapture(bool hidden) override {
        if (hidden == hidden_) return;
        if (SetWindowDisplayAffinity(window_.Handle(), hidden ? WDA_EXCLUDEFROMCAPTURE : WDA_NONE)) hidden_ = hidden;
        else Log(L"a widget could not be kept out of screenshots (%u)", GetLastError());
    }
    void Show() override { window_.Show(); }
    void Hide() override { window_.Hide(); }
    bool Shown() const override { return window_.Shown(); }

private:
    ui::Window window_;
    bool hidden_ = false;
};

// ---------------------------------------------------------------- the monitors

Monitors FindMonitors(const std::optional<overlay::Screen>& pretended) {
    struct Found {
        bool main;
        Monitor monitor;
    };
    std::vector<Found> all;
    EnumDisplayMonitors(
        nullptr, nullptr,
        [](HMONITOR monitor, HDC, RECT*, LPARAM param) -> BOOL {
            MONITORINFO info{sizeof(info)};
            if (!GetMonitorInfoW(monitor, &info)) return TRUE;
            const RECT& r = info.rcMonitor;
            reinterpret_cast<std::vector<Found>*>(param)->push_back(
                {(info.dwFlags & MONITORINFOF_PRIMARY) != 0,
                 {r.left, r.top, r.right - r.left, r.bottom - r.top, static_cast<int>(std::lround(ui::MonitorScale(monitor) * 96))}});
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&all));
    std::ranges::sort(all, {}, [](const Found& f) { return std::tuple(!f.main, f.monitor.x, f.monitor.y); });
    Monitors monitors;
    for (const Found& f : all) {
        monitors.push_back(f.monitor);
        if (pretended) std::tie(monitors.back().width, monitors.back().height, monitors.back().dpi) = std::tuple(pretended->width, pretended->height, pretended->dpi);
    }
    return monitors;
}

ui::Rect WorkOn(const Monitor& m) {
    MONITORINFO info{sizeof(info)};
    if (!GetMonitorInfoW(MonitorFromPoint({m.x, m.y}, MONITOR_DEFAULTTONEAREST), &info)) return m.Room();
    const RECT& w = info.rcWork;
    const float scale = m.Scale();
    const ui::Rect work{(w.left - m.x) / scale, (w.top - m.y) / scale, (w.right - w.left) / scale, (w.bottom - w.top) / scale};
    const ui::Rect inside = Intersect(work, m.Room());
    return inside.Empty() ? m.Room() : inside;
}

// ---------------------------------------------------------------- full screen

// The desktop fills every monitor, and the windows of input methods and tools are no programs.
bool IsProgram(HWND window) {
    DWORD pid = 0;
    GetWindowThreadProcessId(window, &pid);
    if (pid == GetCurrentProcessId() || window == GetShellWindow()) return false;
    if (GetWindowLongPtrW(window, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return false;
    wchar_t name[32] = L"";
    GetClassNameW(window, name, static_cast<int>(std::size(name)));
    return wcscmp(name, L"WorkerW") && wcscmp(name, L"Progman");
}

class FrontWatch;
FrontWatch* g_watch = nullptr;  // for the event hooks, which take no argument; there is one at a time

class FrontWatch : public FullScreen {
public:
    explicit FrontWatch(std::function<void()> changed) : changed_(std::move(changed)) {
        g_watch = this;
        front_ = Hook(EVENT_SYSTEM_FOREGROUND, 0, 0);
        Look();
    }
    ~FrontWatch() override {
        g_watch = nullptr;
        if (front_) UnhookWinEvent(front_);
        if (moves_) UnhookWinEvent(moves_);
    }

    bool Fills(const Monitor& monitor) override {
        Look();
        return std::ranges::any_of(filled_, [&](const Filled& f) { return f.origin.x == monitor.x && f.origin.y == monitor.y; });
    }

private:
    struct Filled {
        POINT origin{};  // of the monitor
        HWND by = nullptr;
        bool operator==(const Filled& o) const { return origin.x == o.origin.x && origin.y == o.origin.y && by == o.by; }
    };

    static HWINEVENTHOOK Hook(DWORD event, DWORD process, DWORD thread) {
        return SetWinEventHook(event, event, nullptr, OnEvent, process, thread, WINEVENT_OUTOFCONTEXT | WINEVENT_SKIPOWNPROCESS);
    }
    static void CALLBACK OnEvent(HWINEVENTHOOK, DWORD event, HWND window, LONG object, LONG, DWORD, DWORD) {
        if (!g_watch || !window || object != OBJID_WINDOW) return;
        if (event == EVENT_OBJECT_LOCATIONCHANGE && window != g_watch->window_) return;
        if (g_watch->Look()) ui::Call(g_watch->changed_);
    }

    // The monitor that this window fills, if it does that.
    static std::optional<POINT> FilledBy(HWND window) {
        RECT r;
        MONITORINFO info{sizeof(info)};
        if (!IsWindowVisible(window) || IsIconic(window) || !GetWindowRect(window, &r)) return std::nullopt;
        if (!GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &info)) return std::nullopt;
        if (!IsFullScreen(r, info.rcMonitor, GetWindowLongPtrW(window, GWL_STYLE), IsZoomed(window) != FALSE)) return std::nullopt;
        return POINT{info.rcMonitor.left, info.rcMonitor.top};
    }

    // Finds out how things are now. True if that is different from before.
    bool Look() {
        const std::vector<Filled> before = filled_;
        // Somebody who works on another monitor leaves the film where it is.
        std::erase_if(filled_, [](const Filled& f) {
            const std::optional<POINT> at = FilledBy(f.by);
            return !at || at->x != f.origin.x || at->y != f.origin.y;
        });
        const HWND front = GetForegroundWindow();
        if (front && IsProgram(front)) {
            MONITORINFO info{sizeof(info)};
            GetMonitorInfoW(MonitorFromWindow(front, MONITOR_DEFAULTTONEAREST), &info);
            const POINT origin{info.rcMonitor.left, info.rcMonitor.top};
            std::erase_if(filled_, [&](const Filled& f) { return f.origin.x == origin.x && f.origin.y == origin.y; });
            if (FilledBy(front)) filled_.push_back({origin, front});
            Follow(front);
        }
        return filled_ != before;
    }

    // A player goes to full screen without ever leaving the front: its window changes its size.
    void Follow(HWND window) {
        if (window == window_) return;
        window_ = window;
        if (moves_) UnhookWinEvent(moves_);
        DWORD process = 0;
        const DWORD thread = GetWindowThreadProcessId(window, &process);
        moves_ = Hook(EVENT_OBJECT_LOCATIONCHANGE, process, thread);
    }

    const std::function<void()> changed_;
    HWINEVENTHOOK front_ = nullptr, moves_ = nullptr;
    HWND window_ = nullptr;  // in front, and followed by `moves_`
    std::vector<Filled> filled_;
};

}  // namespace

bool IsFullScreen(const RECT& window, const RECT& monitor, LONG_PTR style, bool maximised) {
    const bool fills = window.left <= monitor.left && window.top <= monitor.top && window.right >= monitor.right && window.bottom >= monitor.bottom;
    return fills && !(maximised && (style & WS_CAPTION) == WS_CAPTION);
}

Outside Outside::Real(std::optional<overlay::Screen> pretended) {
    return {.open = []() -> std::unique_ptr<Float> { return std::make_unique<WidgetWindow>(); },
            .monitors = [pretended] { return FindMonitors(pretended); },
            .work =
                [pretended](const Monitor& m) {
                    if (!pretended) return WorkOn(m);
                    const ui::Rect room = m.Room();
                    return ui::Rect{0, 0, room.w, room.h - 48};
                },
            .watch = [](std::function<void()> changed) -> std::unique_ptr<FullScreen> {
                return std::make_unique<FrontWatch>(std::move(changed));
            }};
}

}  // namespace mixbar::widgets
