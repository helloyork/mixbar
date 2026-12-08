#include "wheel/hook.h"

#include <utility>

namespace wheel {

namespace {

// The hook callback has no context argument, so the one running hook is kept here.
KeyboardHook* g_active = nullptr;

// Marks keys we inject ourselves, so the hook lets them through untouched.
constexpr ULONG_PTR kInjectTag = 0x4D584252;  // "MXBR"

// Thread message asking the hook thread to close the tracker.
constexpr UINT kMsgCloseWheel = WM_APP + 1;

// How often an open wheel checks that its chord is still held: the longest it outlives a release that the
// hook was not shown.
constexpr UINT kWatchMs = 50;

// Win pressed and released with nothing in between opens the Start menu. Any key event while it is
// held prevents that, so after taking a Win chord we send an unassigned key (0xE8) down and up.
void GuardStartMenu() {
    INPUT in[2] = {};
    in[0].type = in[1].type = INPUT_KEYBOARD;
    in[0].ki.wVk = in[1].ki.wVk = 0xE8;
    in[1].ki.dwFlags = KEYEVENTF_KEYUP;
    in[0].ki.dwExtraInfo = in[1].ki.dwExtraInfo = kInjectTag;
    SendInput(2, in, sizeof(INPUT));
}

}  // namespace

LRESULT CALLBACK KeyboardHook::Proc(int code, WPARAM wp, LPARAM lp) {
    if (code == HC_ACTION && g_active) {
        const auto* k = reinterpret_cast<const KBDLLHOOKSTRUCT*>(lp);
        if (k->dwExtraInfo != kInjectTag) {
            const bool down = wp == WM_KEYDOWN || wp == WM_SYSKEYDOWN;
            if (down && k->vkCode == VK_ESCAPE) g_active->tracker_.TakeEscape(g_active->EscapeIsOurs());
            if (down && g_active->tracker_.IsTrigger(k->vkCode)) {
                // What this press does depends on the modifiers, so ask the system
                // rather than trust our own count, which misses releases (see SyncModifier). The
                // asynchronous state is updated after the hook runs, but only for the key being
                // reported; the modifiers pressed before it are already current.
                g_active->SyncModifiers();
            }
            const Verdict v = g_active->tracker_.OnKey(k->vkCode, down, k->time);
            if (v.event != Event::None) g_active->Dispatch(v);
            g_active->WatchWhileOpen();
            if (v.swallow) return 1;
        }
    }
    return CallNextHookEx(nullptr, code, wp, lp);
}

bool KeyboardHook::EscapeIsOurs() const {
    const HWND window = escapeFor_;
    if (!window) return false;
    const HWND front = GetForegroundWindow();
    if (!front || front == window || front == escapeFrom_) return true;
    if (MonitorFromWindow(front, MONITOR_DEFAULTTONEAREST) != MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST)) return false;
    // Few windows are ever above one that is always on top. The limit is for a stack that changes meanwhile.
    HWND above = window;
    for (int i = 0; i < 100 && (above = GetWindow(above, GW_HWNDPREV)) != nullptr; ++i)
        if (above == front) return false;
    return true;
}

// While another desktop has the keyboard (a UAC prompt, the lock screen) the system reports every key as up,
// which is what the tracker should believe then.
void KeyboardHook::SyncModifiers() {
    static constexpr int kModifiers[] = {VK_LCONTROL, VK_RCONTROL, VK_LMENU, VK_RMENU,
                                         VK_LSHIFT,   VK_RSHIFT,   VK_LWIN,  VK_RWIN};
    for (int m : kModifiers) tracker_.SyncModifier(m, GetAsyncKeyState(m) < 0);
}

// Starts or stops the check for a lost release (see ChordTracker::CheckHeld). It cannot overtake a release
// that does reach the hook: the system calls the hook, on this thread, before it counts the key as up.
void KeyboardHook::WatchWhileOpen() {
    if (tracker_.IsOpen() == (watch_ != 0)) return;
    if (watch_) {
        KillTimer(nullptr, watch_);
        watch_ = 0;
    } else {
        watch_ = SetTimer(nullptr, 0, kWatchMs, nullptr);
    }
}

void KeyboardHook::Dispatch(const Verdict& v) {
    LPARAM lp = 0;
    if (v.event == Event::Open || v.event == Event::Hotkey) {
        const Chord& pressed = v.event == Event::Open ? tracker_.chord() : tracker_.hotkeys()[v.hotkey];
        if (pressed.mods & kModWin) GuardStartMenu();
        lp = reinterpret_cast<LPARAM>(GetForegroundWindow());
    } else if (v.event == Event::Steer) {
        lp = static_cast<LPARAM>(v.direction);
    }
    PostMessageW(target_, message_, MAKEWPARAM(v.event, v.hotkey), lp);
}

DWORD WINAPI KeyboardHook::ThreadMain(void* param) {
    auto* self = static_cast<KeyboardHook*>(param);
    // Every keystroke on the machine waits on this thread while the hook runs, so it must never
    // queue behind ordinary work, least of all a game's.
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_HIGHEST);
    MSG msg;
    PeekMessageW(&msg, nullptr, WM_USER, WM_USER, PM_NOREMOVE);  // create the queue before Start returns
    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, Proc, GetModuleHandleW(nullptr), 0);
    self->installed_ = hook != nullptr;
    SetEvent(self->ready_);
    if (!hook) return 1;
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        if (msg.hwnd) continue;
        if (msg.message == kMsgCloseWheel) {
            self->tracker_.Close();
        } else if (msg.message == WM_TIMER && msg.wParam == self->watch_) {
            self->SyncModifiers();
            Verdict v;
            v.event = self->tracker_.CheckHeld();
            if (v.event != Event::None) self->Dispatch(v);
        }
        self->WatchWhileOpen();
    }
    UnhookWindowsHookEx(hook);
    return 0;
}

bool KeyboardHook::Start(const Chord& chord, HWND target, UINT message, SteerKeys keys, std::vector<Chord> hotkeys) {
    if (g_active) return false;
    tracker_ = ChordTracker(chord, keys, std::move(hotkeys));
    target_ = target;
    message_ = message;
    g_active = this;
    ready_ = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    thread_ = CreateThread(nullptr, 0, ThreadMain, this, 0, &threadId_);
    if (!thread_) {
        g_active = nullptr;
        return false;
    }
    WaitForSingleObject(ready_, 5000);
    if (!installed_) {
        Stop();
        return false;
    }
    return true;
}

void KeyboardHook::Stop() {
    if (thread_) {
        PostThreadMessageW(threadId_, WM_QUIT, 0, 0);
        WaitForSingleObject(thread_, 2000);
        CloseHandle(thread_);
        thread_ = nullptr;
    }
    if (ready_) {
        CloseHandle(ready_);
        ready_ = nullptr;
    }
    if (g_active == this) g_active = nullptr;
    installed_ = false;
    watch_ = 0;  // went with the thread
}

void KeyboardHook::CloseWheel() {
    if (thread_) PostThreadMessageW(threadId_, kMsgCloseWheel, 0, 0);
}

}  // namespace wheel
