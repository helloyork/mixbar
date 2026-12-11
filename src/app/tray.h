// The notification-area icon: Mixbar's one permanent presence, and the way to quit it.
#pragma once

#include <windows.h>

#include <cwchar>
#include <optional>
#include <string>

namespace mixbar {

// Which of the two one-colour marks suits the taskbar. The taskbar follows the system's mode, not the apps' (Settings >
// Personalization > Colours, "Choose your mode"): it is dark unless SystemUsesLightTheme is set. Before Windows 10 1903
// the value does not exist and the taskbar is always dark.
enum class TrayMark { White, Black };
inline TrayMark MarkForTaskbar(std::optional<DWORD> systemUsesLightTheme) {
    return systemUsesLightTheme.value_or(0) ? TrayMark::Black : TrayMark::White;
}
// Whether a WM_SETTINGCHANGE, by the name it carries, says that the system's light or dark mode may have changed.
inline bool SaysModeChanged(const wchar_t* setting) {
    return setting && _wcsicmp(setting, L"ImmersiveColorSet") == 0;
}

class Tray {
public:
    static constexpr UINT kCallback = WM_APP + 1;  // the icon's messages to the owner window

    bool Add(HWND owner, const std::wstring& tip);
    void Remove();
    // Call when the owner gets the TaskbarCreated message: Explorer restarted and lost the icon. The icon put back is the
    // mark that suits the taskbar then.
    void Restore();
    // Call when the owner gets WM_SETTINGCHANGE, with its lParam: when the system's light or dark mode changed, the icon
    // becomes the mark that suits the taskbar now.
    void SettingChanged(LPARAM lp);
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
    // Makes icon_ the mark that suits the taskbar now, unless it already is. Returns whether it changed; the icon it
    // replaced, if there was one, goes to *old for the caller to destroy once the shell has the new one.
    bool Follow(HICON* old);

    HWND owner_ = nullptr;
    HICON icon_ = nullptr;
    TrayMark mark_ = TrayMark::White;  // which mark icon_ is
    std::wstring tip_;
};

}  // namespace mixbar
