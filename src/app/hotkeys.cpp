#include "app/hotkeys.h"

#include <windows.h>

#include "app/words.h"
#include "core/log.h"

namespace mixbar {

namespace {

struct Entry {
    Hotkey use;
    const wchar_t* section;  // in settings.json; the key is "hotkey"
    const wchar_t* fallback;
};

// In the order they are read: when two have the same keys, the first keeps them.
constexpr Entry kEntries[] = {
    {Hotkey::Overlay, L"overlay", L"win+shift+x"},
    // Win+Shift+M is also Windows' own "restore minimized windows": Mixbar takes it, and "none" gives it back.
    {Hotkey::Mute, L"mute", L"win+shift+m"},
};

// A letter or a digit that is also typed could not be typed any more.
bool Typed(const wheel::Chord& c) {
    return !(c.mods & ~wheel::kModShift) && (c.vk < VK_F1 || c.vk > VK_F24);
}

// Who has these keys already: the wheel, a hotkey read before, or nobody (`use` itself).
Hotkey Holder(const Hotkeys& h, const wheel::Chord& wheel, const wheel::Chord& chord, Hotkey use) {
    if (chord == wheel) return Hotkey::Wheel;
    for (size_t i = 0; i < h.chords.size(); ++i)
        if (h.chords[i] == chord) return h.uses[i];
    return use;
}

}  // namespace

const wheel::Chord* Hotkeys::Of(Hotkey use) const {
    for (size_t i = 0; i < uses.size(); ++i)
        if (uses[i] == use) return &chords[i];
    return nullptr;
}

Hotkey Hotkeys::Use(int place) const {
    return place >= 0 && place < static_cast<int>(uses.size()) ? uses[place] : Hotkey::Wheel;
}

Hotkeys ReadHotkeys(const Store& settings, const wheel::Chord& wheel) {
    Hotkeys h;
    for (const Entry& e : kEntries) {
        const std::wstring text = settings.Root()[e.section][L"hotkey"].AsString(e.fallback);
        if (_wcsicmp(text.c_str(), L"none") == 0) continue;
        wheel::Chord chord;
        const bool valid = wheel::ParseChord(text, &chord) && !Typed(chord);
        if (!valid) wheel::ParseChord(e.fallback, &chord);
        const Hotkey holder = Holder(h, wheel, chord, e.use);
        const std::wstring keys = wheel::FormatChord(chord);
        if (!valid && holder == e.use) {
            Log(L"settings: %ls cannot be the %ls hotkey; it stays %ls", text.c_str(), e.section, keys.c_str());
            h.wrong.push_back(words::HotkeyInvalid(e.use, text, keys));
        } else if (!valid) {
            // The default is taken as well, so there is no hotkey, and that is what the user is told.
            Log(L"settings: %ls cannot be the %ls hotkey, and %ls is taken; there is none", text.c_str(), e.section, keys.c_str());
            h.wrong.push_back(words::HotkeyInvalid(e.use, text, L""));
        } else if (holder != e.use) {
            Log(L"settings: the %ls hotkey %ls is taken, and there is none", e.section, keys.c_str());
            h.wrong.push_back(words::HotkeyTaken(e.use, holder));
        }
        if (holder != e.use) continue;
        h.chords.push_back(chord);
        h.uses.push_back(e.use);
    }
    return h;
}

}  // namespace mixbar
