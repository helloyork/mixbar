// Runs a low-level keyboard hook on its own thread and drives a ChordTracker with it.
//
// A low-level hook rather than RegisterHotKey, because the wheel needs what RegisterHotKey cannot
// give: the chord's release, the steering keys while it is held, and first claim on combinations
// the system or another program already registered. The hook has its own thread so that nothing
// the UI thread does can delay keystrokes system-wide or make Windows drop the hook for being slow.
#pragma once

#include <windows.h>

#include "wheel/chord.h"

namespace wheel {

class KeyboardHook {
public:
    KeyboardHook() = default;
    ~KeyboardHook() { Stop(); }
    KeyboardHook(const KeyboardHook&) = delete;
    KeyboardHook& operator=(const KeyboardHook&) = delete;

    // Events are posted to `target` as `message`, with wParam = Event and lParam:
    //   Open   the foreground window at the moment the chord went down (an HWND), captured before
    //          anything of ours can appear, so actions aimed at "the current program" hit the right one
    //   Steer  the Direction, as an int
    // Only one hook may run per process. Returns false if the hook could not be installed.
    bool Start(const Chord& chord, HWND target, UINT message, SteerKeys keys = {});
    void Stop();

    // Tells the tracker the wheel was closed some other way, from any thread.
    void CloseWheel();

private:
    static LRESULT CALLBACK Proc(int code, WPARAM wp, LPARAM lp);
    static DWORD WINAPI ThreadMain(void* param);
    void Dispatch(const Verdict& v);
    void SyncModifiers();
    void WatchWhileOpen();

    ChordTracker tracker_{Chord{}};
    HWND target_ = nullptr;
    UINT message_ = 0;
    HANDLE thread_ = nullptr;
    DWORD threadId_ = 0;
    HANDLE ready_ = nullptr;
    bool installed_ = false;
    UINT_PTR watch_ = 0;  // hook thread's timer, only while the wheel is open
};

}  // namespace wheel
