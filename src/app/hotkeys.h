// The hotkeys next to the wheel's chord, as settings.json names them: the overlay's and the one that mutes the program in
// front. Each does one thing when it is pressed. This reads the entries, gives the keyboard hook its list and says what
// to tell the user about an entry that cannot be used.
#pragma once

#include <string>
#include <vector>

#include "core/store.h"
#include "ui/notice.h"
#include "wheel/chord.h"

namespace mixbar {

// What holds a combination of keys.
enum class Hotkey { Wheel, Overlay, Mute };

struct Hotkeys {
    std::vector<wheel::Chord> chords;  // for KeyboardHook::Start; Event::Hotkey carries a place in this list
    std::vector<Hotkey> uses;          // what the chord at the same place does
    std::vector<ui::Notice> wrong;     // what to tell the user, in the order the entries are read

    // The chord that does this, or null when there is none.
    const wheel::Chord* Of(Hotkey use) const;
    // What the hotkey at this place in `chords` does, or Hotkey::Wheel for a place that is not there.
    Hotkey Use(int place) const;
};

// "overlay": { "hotkey": "win+shift+x" } and "mute": { "hotkey": "win+shift+m" }; "none" means none. A value that cannot be
// a hotkey falls back to the default. A hotkey that has the keys of the wheel, or of a hotkey read before it (the overlay's
// comes first), is not used. Each of these is logged and has a notice.
Hotkeys ReadHotkeys(const Store& settings, const wheel::Chord& wheel);

}  // namespace mixbar
