// A UI thread for tests of what answers later: make one of these, and handle what has been posted to it.
#pragma once

#include <windows.h>

#include "core/ui_thread.h"

struct UiThread {
    UiThread() { mixbar::ui_thread::Init(); }
    ~UiThread() { mixbar::ui_thread::Shutdown(); }
};

// Handles what is posted to this thread until `done`. Returns false if nothing more comes for 5 s.
template <typename F>
bool HandleUntil(F done) {
    while (!done()) {
        if (MsgWaitForMultipleObjects(0, nullptr, FALSE, 5000, QS_ALLINPUT) == WAIT_TIMEOUT) return false;
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    return true;
}

// Everything posted before this has been handled once it returns.
inline void HandlePosted() {
    bool reached = false;
    mixbar::ui_thread::Post([&] { reached = true; });
    HandleUntil([&] { return reached; });
}
