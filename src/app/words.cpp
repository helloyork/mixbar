#include "app/words.h"

#include <windows.h>

#include <utility>

#include "core/tr.h"

namespace mixbar::words {

namespace {

constexpr wchar_t kGear = 0xE713, kUnknown = 0xE9CE;

ui::Notice Say(std::wstring title, std::wstring text, wchar_t glyph = kGear) {
    return {std::move(title), std::move(text), {}, glyph, ui::Notice::Tone::Quiet};
}

}  // namespace

ui::Notice Files(Store::Trouble settings, int line, Store::Trouble state) {
    using Trouble = Store::Trouble;
    if (settings == Trouble::Broken) return Say(Tr(Str::SettingsBrokenAt, line), Tr(Str::SettingsAfterItIgnored));
    if (settings == Trouble::Locked) return Say(Tr(Str::CannotOpenSettings), Tr(Str::UsingDefaultSettings));
    if (state == Trouble::Broken) return Say(Tr(Str::StateBroken), Tr(Str::LayoutMayBeIncomplete));
    if (state == Trouble::Locked) return Say(Tr(Str::CannotOpenState), Tr(Str::LayoutNotRestored));
    return {};
}

ui::Notice NotSaved(Kept what, unsigned long error) {
    std::wstring why;
    switch (error) {
    case ERROR_DISK_FULL:
    case ERROR_HANDLE_DISK_FULL: why = Tr(Str::DiskFull); break;
    case ERROR_ACCESS_DENIED:
    case ERROR_WRITE_PROTECT: why = Tr(Str::NoPermissionToWrite); break;
    default: why = Tr(Str::ErrorNumber, error);
    }
    return Say(Tr(what == Kept::Settings ? Str::CouldNotSaveSettings : Str::CouldNotSaveLayout), std::move(why));
}

namespace {

// What a hotkey is for, as the tray's tip and the notices call it: at the start of a line, and in the middle of a
// sentence. The wheel is never in the middle of one: "the same as the wheel's" has a text of its own.
Str NameOf(Hotkey h) {
    switch (h) {
    case Hotkey::Wheel: return Str::Wheel;
    case Hotkey::Overlay: return Str::Overlay;
    case Hotkey::Mute: return Str::MuteApp;
    }
    return Str::Wheel;
}

Str NameInSentence(Hotkey h) {
    return h == Hotkey::Mute ? Str::MuteAppInSentence : Str::OverlayInSentence;
}

}  // namespace

ui::Notice HotkeyInvalid(Hotkey which, const std::wstring& text, const std::wstring& used) {
    const std::wstring& name = Tr(NameOf(which));
    return Say(Tr(Str::HotkeyInvalid, name, text), used.empty() ? Tr(Str::HotkeyOff, name) : Tr(Str::UsingKeys, used));
}

ui::Notice HotkeyTaken(Hotkey which, Hotkey holder) {
    const std::wstring& name = Tr(NameOf(which));
    return Say(holder == Hotkey::Wheel ? Tr(Str::HotkeySameAsWheel, name) : Tr(Str::HotkeySameAsHotkey, name, Tr(NameInSentence(holder))),
               Tr(Str::HotkeyOff, name));
}

ui::Notice NoSuchSector(const std::wstring& id) {
    return Say(Tr(Str::UnknownSector, id), Tr(Str::WheelSectorsInSettings), kUnknown);  // the glyph it has on the wheel
}

ui::Notice AtLogonNotChanged() {
    return Say(Tr(Str::StartAtSignIn), Tr(Str::CouldNotChange));
}

std::vector<ui::Notice> All() {
    using Trouble = Store::Trouble;
    return {Files(Trouble::Broken, 3, Trouble::None),
            Files(Trouble::Locked, 0, Trouble::None),
            Files(Trouble::None, 0, Trouble::Broken),
            Files(Trouble::None, 0, Trouble::Locked),
            NotSaved(Kept::Settings, ERROR_DISK_FULL),
            NotSaved(Kept::Layout, ERROR_ACCESS_DENIED),
            NotSaved(Kept::Layout, ERROR_SHARING_VIOLATION),
            HotkeyInvalid(Hotkey::Overlay, L"shift+m", L"Win+Shift+X"),
            HotkeyInvalid(Hotkey::Mute, L"m", L""),
            HotkeyTaken(Hotkey::Overlay, Hotkey::Wheel),
            HotkeyTaken(Hotkey::Mute, Hotkey::Overlay),
            NoSuchSector(L"output.next"),
            AtLogonNotChanged()};
}

std::wstring TrayTip(const std::wstring& wheel, const std::wstring& overlay, const std::wstring& mute) {
    std::wstring tip = L"Mixbar";
    for (const auto& [which, keys] : {std::pair<Hotkey, const std::wstring&>{Hotkey::Wheel, wheel}, {Hotkey::Overlay, overlay}, {Hotkey::Mute, mute}})
        if (!keys.empty()) tip += L"\n" + Tr(NameOf(which)) + L"  " + keys;
    return tip;
}

std::wstring NoHotkeys() {
    return Tr(Str::NoHotkeys);
}

std::wstring CannotStart(const std::wstring& log) {
    return Tr(Str::CannotStart, log);
}

}  // namespace mixbar::words
