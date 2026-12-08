// The wheel's keyboard model: hold a chord to open the wheel, steer with four keys, let go of the
// chord to choose. Next to it, hotkeys that do one thing each time they are pressed, and Esc for something
// else of the program's that is open.
//
// ChordTracker is a pure state machine. It is fed every key event the low-level hook sees and says
// what to do with each one, so the hook around it stays a thin shell and the behaviour can be tested
// without a keyboard.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "wheel/geometry.h"

namespace wheel {

enum Mod : uint32_t { kModCtrl = 1, kModAlt = 2, kModShift = 4, kModWin = 8 };

struct Chord {
    uint32_t mods = 0;  // Mod bits; all of them must be held, and no others
    uint32_t vk = 0;    // the trigger key, a Windows virtual-key code
    bool operator==(const Chord&) const = default;
};

// "win+shift+z" -> {kModWin | kModShift, 'Z'}. Case-insensitive. Accepts letters, digits and F1-F24
// as the trigger. Returns false for anything else.
bool ParseChord(const std::wstring& text, Chord* out);
std::wstring FormatChord(const Chord& chord);  // "Win+Shift+Z"

// The keys that steer the wheel while it is open, as virtual-key codes.
struct SteerKeys {
    uint32_t up = 'I', left = 'J', down = 'K', right = 'L';
};

enum class Event {
    None,
    Open,    // the chord went down: show the wheel
    Steer,   // the steering keys now spell `direction` (None when they cancel out)
    Commit,  // part of the chord was let go: run the selection, if there is one
    Cancel,  // Esc, or the chord's release was lost: close without running anything
    Hotkey,  // hotkey number `hotkey` was pressed
    Escape,  // Esc, while TakeEscape asks for it
};

struct Verdict {
    bool swallow = false;  // keep this key from the system and from the foreground program
    Event event = Event::None;
    Direction direction = Direction::None;  // with Steer
    int hotkey = 0;                         // with Hotkey
};

class ChordTracker {
public:
    explicit ChordTracker(Chord chord, SteerKeys keys = {}, std::vector<Chord> hotkeys = {});

    // vk as the low-level hook reports it, with left and right modifiers told apart (VK_LSHIFT,
    // VK_RSHIFT, ...). `down` is true for key-down and auto-repeat. `time` is when, in milliseconds on any
    // clock, or 0 when that is not known; it tells a key that is held from one whose release was never
    // reported, which would otherwise swallow the key's next press.
    Verdict OnKey(uint32_t vk, bool down, uint32_t time = 0);

    // Whether the next press of Esc without modifiers is reported (Event::Escape) and kept from the program in
    // front. An open wheel comes first: its Esc is Cancel.
    void TakeEscape(bool take) { takeEscape_ = take; }

    // Whether what a press of this key does depends on the modifiers that are held.
    bool IsTrigger(uint32_t vk) const;

    // Corrects what the tracker believes about one modifier key (VK_LSHIFT, VK_RWIN, ...; other
    // keys are ignored). Its belief comes from the events it is shown, and some releases never
    // reach a low-level hook: the one after Win+L happens on the lock screen, and one made while
    // an elevated window is in front is withheld from a hook that is not elevated. Left alone, a
    // missed release keeps the modifier "held" for good and the chord opens without it (Shift+Z,
    // or Z alone, opening a Win+Shift+Z wheel). So before a press of the trigger key is judged,
    // the hook asks the system which modifiers are really down and passes each of them here.
    void SyncModifier(uint32_t vk, bool down);

    // The same for a wheel that is open: if a UAC prompt, the lock screen or an elevated window comes to the
    // front while the chord is held, its release is never reported and the wheel would stay open for good.
    // So while it is open the hook syncs the modifiers every now and then and calls this. When those of the
    // chord are no longer held, the wheel closes and this returns Cancel: whatever was selected, the user
    // has been somewhere else since. Otherwise None.
    //
    // Only modifiers can be checked. The system never saw the trigger go down, because its press was
    // swallowed. A chord without modifiers therefore stays open until its key or Esc is pressed again.
    Event CheckHeld();

    // Ends an open wheel from outside. Keys whose press was swallowed still have their release
    // swallowed, so the foreground program never sees half a keystroke.
    void Close();

    bool IsOpen() const { return open_; }
    const Chord& chord() const { return chord_; }
    const std::vector<Chord>& hotkeys() const { return hotkeys_; }

private:
    Verdict OnKeyWhileOpen(uint32_t vk, bool down, bool fresh);
    int HotkeyIndex(uint32_t vk) const;
    bool ChordModsHeld() const;
    uint32_t HeldMods() const;
    int SteerIndex(uint32_t vk) const;
    bool Owned(uint32_t vk) const;
    void Own(uint32_t vk);
    void Disown(uint32_t vk);

    Chord chord_;
    SteerKeys keys_;
    std::vector<Chord> hotkeys_;
    bool takeEscape_ = false;
    bool open_ = false;
    bool steer_[4] = {};
    uint8_t modDown_ = 0;     // bits: LCtrl RCtrl LAlt RAlt LShift RShift LWin RWin
    uint32_t owned_[8] = {};  // keys whose press we swallowed and whose release is ours too
    // Every key's physical state, so an auto-repeat can be told from a fresh press. A key that was
    // already down before the wheel opened belongs to the foreground program: we never take its
    // repeats or its release, or the program would be left with a key it thinks is stuck.
    bool held_[256] = {};
    uint32_t downAt_[256] = {};  // when each key was last reported down
};

}  // namespace wheel
