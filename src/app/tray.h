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
    // Shows the context menu and returns the chosen command id, or 0.
    UINT ShowMenu(POINT at);

    static UINT TaskbarCreatedMessage();

    enum Command : UINT { kExit = 100 };

private:
    HWND owner_ = nullptr;
    HICON icon_ = nullptr;
    std::wstring tip_;
};

}  // namespace mixbar
