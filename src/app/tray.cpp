#include "app/tray.h"

#include <shellapi.h>

#include "core/log.h"
#include "core/tr.h"

namespace mixbar {

namespace {

// The system's mode as Settings stores it for this user; nothing when the value is not there.
std::optional<DWORD> SystemUsesLightTheme() {
    DWORD value = 0, size = sizeof(value);
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                     L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size) != ERROR_SUCCESS)
        return std::nullopt;
    return value;
}

// Mixbar's mark in one colour from the resources (res/tray-white.ico and res/tray-black.ico, drawn by tools/icon, are
// icons 2 and 3; icon 1 is the program icon in colour), at the size the tray wants at this scale.
HICON LoadMark(TrayMark mark) {
    const int n = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    const WORD id = mark == TrayMark::Black ? 3 : 2;
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(id), IMAGE_ICON, n, n, LR_DEFAULTCOLOR));
}

// For the log: what the taskbar is, and which icon goes with it.
const wchar_t* Taskbar(TrayMark mark) {
    return mark == TrayMark::Black ? L"light; the icon is the black mark" : L"dark; the icon is the white mark";
}

NOTIFYICONDATAW Data(HWND owner) {
    NOTIFYICONDATAW nid{};
    nid.cbSize = sizeof(nid);
    nid.hWnd = owner;
    nid.uID = 1;
    return nid;
}

}  // namespace

UINT Tray::TaskbarCreatedMessage() {
    static const UINT msg = RegisterWindowMessageW(L"TaskbarCreated");
    return msg;
}

bool Tray::Follow(HICON* old) {
    *old = nullptr;
    const TrayMark wanted = MarkForTaskbar(SystemUsesLightTheme());
    if (icon_ && wanted == mark_) return false;
    const HICON loaded = LoadMark(wanted);
    if (!loaded) return false;
    *old = icon_;
    icon_ = loaded;
    mark_ = wanted;
    return true;
}

bool Tray::Add(HWND owner, const std::wstring& tip) {
    owner_ = owner;
    tip_ = tip;
    // At start, and when Explorer restarted: the mode may have changed while there was no taskbar to tell us.
    HICON old = nullptr;
    Follow(&old);
    if (old) DestroyIcon(old);
    Log(L"tray: the taskbar is %ls", Taskbar(mark_));
    NOTIFYICONDATAW nid = Data(owner_);
    nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP | NIF_SHOWTIP;
    nid.uCallbackMessage = kCallback;
    nid.hIcon = icon_;
    wcsncpy_s(nid.szTip, tip_.c_str(), _TRUNCATE);
    if (!Shell_NotifyIconW(NIM_ADD, &nid)) return false;
    nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &nid);
    return true;
}

void Tray::Restore() {
    if (owner_) Add(owner_, tip_);
}

void Tray::SettingChanged(LPARAM lp) {
    if (!owner_ || !SaysModeChanged(reinterpret_cast<const wchar_t*>(lp))) return;
    HICON old = nullptr;
    if (!Follow(&old)) return;  // the same mode as before: the accent colour or the apps' mode changed
    NOTIFYICONDATAW nid = Data(owner_);
    nid.uFlags = NIF_ICON;
    nid.hIcon = icon_;
    const BOOL shown = Shell_NotifyIconW(NIM_MODIFY, &nid);
    if (old) DestroyIcon(old);
    Log(L"tray: the taskbar is %ls now%ls", Taskbar(mark_), shown ? L"" : L" (the shell did not take it)");
}

void Tray::SetTip(const std::wstring& tip) {
    tip_ = tip;
    if (!owner_) return;
    NOTIFYICONDATAW nid = Data(owner_);
    nid.uFlags = NIF_TIP | NIF_SHOWTIP;
    wcsncpy_s(nid.szTip, tip_.c_str(), _TRUNCATE);
    Shell_NotifyIconW(NIM_MODIFY, &nid);
}

void Tray::Remove() {
    if (!owner_) return;
    NOTIFYICONDATAW nid = Data(owner_);
    Shell_NotifyIconW(NIM_DELETE, &nid);
    if (icon_) DestroyIcon(icon_);
    icon_ = nullptr;
    owner_ = nullptr;
}

UINT Tray::ShowMenu(POINT at, const AtLogon& atLogon) {
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING | MF_GRAYED, 0, L"Mixbar");
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    if (atLogon.shown)
        AppendMenuW(menu, MF_STRING | (atLogon.on ? MF_CHECKED : MF_UNCHECKED) | (atLogon.changeable ? 0 : MF_GRAYED), kAtLogon,
                    Tr(Str::StartAtSignIn).c_str());
    AppendMenuW(menu, MF_STRING, kExit, Tr(Str::Exit).c_str());
    // The menu only dismisses on an outside click if its owner is in front.
    SetForegroundWindow(owner_);
    const UINT cmd = static_cast<UINT>(
        TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY, at.x, at.y, 0, owner_, nullptr));
    PostMessageW(owner_, WM_NULL, 0, 0);
    DestroyMenu(menu);
    return cmd;
}

}  // namespace mixbar
