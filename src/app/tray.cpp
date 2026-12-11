#include "app/tray.h"

#include <shellapi.h>

#include "core/tr.h"

namespace mixbar {

namespace {

// Mixbar's mark from the resources (res/mixbar.ico, drawn by tools/icon), at the size the tray wants at this scale.
HICON LoadMark() {
    const int n = GetSystemMetricsForDpi(SM_CXSMICON, GetDpiForSystem());
    return static_cast<HICON>(LoadImageW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1), IMAGE_ICON, n, n, LR_DEFAULTCOLOR));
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

bool Tray::Add(HWND owner, const std::wstring& tip) {
    owner_ = owner;
    tip_ = tip;
    if (!icon_) icon_ = LoadMark();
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
