// The notification-area icon: Mixbar's one permanent presence, and the way to quit it.
#pragma once

#include <windows.h>

#include <string>

namespace mixbar {

class Tray {
public:
    static constexpr UINT kCallback = WM_APP + 1;  // the icon's messages to the owner window

    bool Add(HWND owner, const std::wstring& tip);
    void Remove();
    // Call when the owner gets the TaskbarCreated message: Explorer restarted and lost the icon.
    void Restore();
    // Another tip, for example in another language.
    void SetTip(const std::wstring& tip);
    // The item Start at sign-in: whether there is a task that starts Mixbar at sign-in (src/core/logon_task.h), whether signing in
    // starts it now, and whether this Mixbar may change that (only an elevated one may).
    struct AtLogon {
        bool shown = false, on = false, changeable = false;
    };

    // Shows the context menu and returns the chosen command id, or 0.
    UINT ShowMenu(POINT at, const AtLogon& atLogon);

    static UINT TaskbarCreatedMessage();

    enum Command : UINT { kExit = 100, kAtLogon = 101 };

private:
    HWND owner_ = nullptr;
    HICON icon_ = nullptr;
    std::wstring tip_;
};

}  // namespace mixbar
