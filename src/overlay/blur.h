// DWM's blur behind a window: wherever the window's own content is transparent, what is under it shows blurred.
//
// Through the accent policy of SetWindowCompositionAttribute, which user32 has exported since Windows 10 1507 without
// documenting it; the taskbar and the Start menu of Windows 10 use it. The same call on 10 and 11, and it works for a
// window whose content is a DirectComposition tree. Nothing is captured or read back: DWM blurs while it composes the
// screen, for as long as the window is shown, and a hidden window costs nothing. This is the only file that knows the
// call; when it is not there or Windows refuses it, the caller is told why and goes on without a blur.
#pragma once

#include <windows.h>

#include <string>

namespace mixbar::overlay {

// Turns the blur behind `window` on or off. False, with the reason in `why`, when Windows would not.
bool SetBlurBehind(HWND window, bool on, std::wstring* why);

}  // namespace mixbar::overlay
