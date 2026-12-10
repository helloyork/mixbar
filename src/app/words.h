// What Mixbar itself says to the user: on notice cards, in message boxes and beside the tray icon. What a feature says
// about itself is in the feature. How it is worded: CONTRIBUTING.md.
#pragma once

#include <string>
#include <vector>

#include "app/hotkeys.h"
#include "core/store.h"
#include "ui/notice.h"

namespace mixbar::words {

// What the user has to know about the two files as they were found at the start; nothing (an empty title) when all is
// well. One card at most, and the one they can do something about comes first. `line` is where settings.json is broken.
ui::Notice Files(Store::Trouble settings, int line, Store::Trouble state);

// What was changed is only in memory, because it could not be written down.
enum class Kept { Settings, Layout };
ui::Notice NotSaved(Kept what, unsigned long error);

// A hotkey as it stands in settings.json cannot be one, and `used` is used instead; nothing is when `used` is empty.
ui::Notice HotkeyInvalid(Hotkey which, const std::wstring& text, const std::wstring& used);
// It has the keys of `holder`, which keeps them, and there is none.
ui::Notice HotkeyTaken(Hotkey which, Hotkey holder);
// "wheel.sectors" in settings.json names something that there is not.
ui::Notice NoSuchSector(const std::wstring& id);
// The tray's 登录时启动 was chosen, and the task could not be changed.
ui::Notice AtLogonNotChanged();

// Each of the above, for looking at them.
std::vector<ui::Notice> All();

// Beside the tray icon. `overlay` and `mute` are empty when there is no such hotkey.
std::wstring TrayTip(const std::wstring& wheel, const std::wstring& overlay, const std::wstring& mute);

// In message boxes.
inline constexpr wchar_t kNoHotkeys[] = L"无法安装键盘钩子，热键不可用";
std::wstring CannotStart(const std::wstring& log);

}  // namespace mixbar::words
