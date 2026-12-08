#include "wheel/chord.h"

#include <windows.h>

#include <cwctype>

namespace wheel {

namespace {

// Which bit of ChordTracker::modDown_ a modifier key sets, or -1 if it is not a modifier.
int ModifierBit(uint32_t vk) {
    switch (vk) {
    case VK_LCONTROL: return 0;
    case VK_RCONTROL: return 1;
    case VK_LMENU: return 2;
    case VK_RMENU: return 3;
    case VK_LSHIFT: return 4;
    case VK_RSHIFT: return 5;
    case VK_LWIN: return 6;
    case VK_RWIN: return 7;
    default: return -1;
    }
}

}  // namespace

bool ParseChord(const std::wstring& text, Chord* out) {
    Chord c;
    std::wstring t;
    for (wchar_t ch : text)
        if (!std::iswspace(ch)) t += static_cast<wchar_t>(std::towlower(ch));
    size_t start = 0;
    for (;;) {
        const size_t plus = t.find(L'+', start);
        const std::wstring tok = t.substr(start, plus == std::wstring::npos ? std::wstring::npos : plus - start);
        if (tok == L"ctrl" || tok == L"control") c.mods |= kModCtrl;
        else if (tok == L"alt") c.mods |= kModAlt;
        else if (tok == L"shift") c.mods |= kModShift;
        else if (tok == L"win") c.mods |= kModWin;
        else if (tok.size() >= 2 && tok[0] == L'f' && std::iswdigit(tok[1])) {
            const int n = _wtoi(tok.c_str() + 1);
            if (n < 1 || n > 24 || c.vk) return false;
            c.vk = VK_F1 + n - 1;
        } else if (tok.size() == 1 && std::iswalnum(tok[0]) && tok[0] < 0x80) {
            if (c.vk) return false;
            c.vk = std::towupper(tok[0]);
        } else {
            return false;
        }
        if (plus == std::wstring::npos) break;
        start = plus + 1;
    }
    if (!c.vk) return false;
    *out = c;
    return true;
}

std::wstring FormatChord(const Chord& chord) {
    std::wstring s;
    if (chord.mods & kModWin) s += L"Win+";
    if (chord.mods & kModCtrl) s += L"Ctrl+";
    if (chord.mods & kModAlt) s += L"Alt+";
    if (chord.mods & kModShift) s += L"Shift+";
    if (chord.vk >= VK_F1 && chord.vk <= VK_F24) s += L"F" + std::to_wstring(chord.vk - VK_F1 + 1);
    else s += static_cast<wchar_t>(chord.vk);
    return s;
}

ChordTracker::ChordTracker(Chord chord, SteerKeys keys) : chord_(chord), keys_(keys) {}

uint32_t ChordTracker::HeldMods() const {
    uint32_t m = 0;
    if (modDown_ & 0x03) m |= kModCtrl;
    if (modDown_ & 0x0C) m |= kModAlt;
    if (modDown_ & 0x30) m |= kModShift;
    if (modDown_ & 0xC0) m |= kModWin;
    return m;
}

bool ChordTracker::ChordModsHeld() const {
    return (HeldMods() & chord_.mods) == chord_.mods;
}

int ChordTracker::SteerIndex(uint32_t vk) const {
    if (vk == keys_.up) return 0;
    if (vk == keys_.left) return 1;
    if (vk == keys_.down) return 2;
    if (vk == keys_.right) return 3;
    return -1;
}

bool ChordTracker::Owned(uint32_t vk) const {
    for (uint32_t k : owned_)
        if (k == vk) return true;
    return false;
}

void ChordTracker::Own(uint32_t vk) {
    if (Owned(vk)) return;
    for (uint32_t& k : owned_)
        if (!k) {
            k = vk;
            return;
        }
}

void ChordTracker::Disown(uint32_t vk) {
    for (uint32_t& k : owned_)
        if (k == vk) k = 0;
}

void ChordTracker::SyncModifier(uint32_t vk, bool down) {
    const int bit = ModifierBit(vk);
    if (bit < 0) return;
    held_[vk] = down;
    if (down) modDown_ |= static_cast<uint8_t>(1u << bit);
    else modDown_ &= static_cast<uint8_t>(~(1u << bit));
}

Event ChordTracker::CheckHeld() {
    if (!open_ || ChordModsHeld()) return Event::None;
    Close();
    // The releases of the keys we took are lost as well. Still waiting for them would swallow the next press
    // of each, and the chord would not open the next time. Keys that belong to the foreground program are
    // left as they are.
    for (uint32_t& k : owned_) {
        if (k < 256) held_[k] = false;
        k = 0;
    }
    return Event::Cancel;
}

void ChordTracker::Close() {
    open_ = false;
    for (bool& s : steer_) s = false;
}

Verdict ChordTracker::OnKey(uint32_t vk, bool down) {
    Verdict v;
    bool wasHeld = false;
    if (vk < 256) {
        wasHeld = held_[vk];
        held_[vk] = down;
    }
    const bool freshPress = down && !wasHeld;

    // Modifiers are never swallowed: the system has to see them go up as well as down, or it
    // would think they are still held. Letting go of one the chord needs is what commits.
    if (const int bit = ModifierBit(vk); bit >= 0) {
        if (down) modDown_ |= static_cast<uint8_t>(1u << bit);
        else modDown_ &= static_cast<uint8_t>(~(1u << bit));
        if (open_ && !down && !ChordModsHeld()) {
            Close();
            v.event = Event::Commit;
        }
        return v;
    }

    if (vk == chord_.vk) {
        if (down) {
            if (Owned(vk)) {  // auto-repeat while held
                v.swallow = true;
            } else if (freshPress && !open_ && HeldMods() == chord_.mods) {
                open_ = true;
                for (bool& s : steer_) s = false;
                Own(vk);
                v.swallow = true;
                v.event = Event::Open;
            }
        } else if (Owned(vk)) {
            Disown(vk);
            v.swallow = true;
            if (open_) {
                Close();
                v.event = Event::Commit;
            }
        }
        return v;
    }

    if (open_) {
        if (const int i = SteerIndex(vk); i >= 0 && (freshPress || Owned(vk))) {
            v.swallow = true;
            if (down) {
                Own(vk);
                if (!steer_[i]) {
                    // Only presses change the direction. Releases do not: two keys are never let
                    // go of at exactly the same moment, and the diagonal they spelled must survive.
                    steer_[i] = true;
                    v.event = Event::Steer;
                    v.direction = DirectionFromKeys(steer_[0], steer_[1], steer_[2], steer_[3]);
                }
            } else {
                steer_[i] = false;
                Disown(vk);
            }
            return v;
        }
        if (vk == VK_ESCAPE && freshPress) {
            Close();
            Own(vk);
            v.swallow = true;
            v.event = Event::Cancel;
            return v;
        }
        return v;  // anything else passes through, so a game keeps getting its movement keys
    }

    // The wheel is closed, but this key's press was swallowed while it was open: its repeats and
    // its release are ours too.
    if (Owned(vk)) {
        if (!down) Disown(vk);
        v.swallow = true;
    }
    return v;
}

}  // namespace wheel
