// The hotkeys next to the wheel's chord as settings.json names them, and what the keyboard hook makes of them.
#include <windows.h>

#include <string>

#include "app/hotkeys.h"
#include "check.h"
#include "wheel/chord.h"

using namespace mixbar;
using wheel::ChordTracker;
using wheel::Event;
using wheel::Verdict;

namespace {

wheel::Chord Keys(const wchar_t* text) {
    wheel::Chord c;
    wheel::ParseChord(text, &c);
    return c;
}

wheel::Chord Wheel() { return Keys(L"win+shift+z"); }

// The hotkeys of a settings.json with these two entries; null leaves an entry out.
Hotkeys Read(const wchar_t* overlay, const wchar_t* mute) {
    Store settings;
    if (overlay) settings.Section(L"overlay").Set(L"hotkey", overlay);
    if (mute) settings.Section(L"mute").Set(L"hotkey", mute);
    return ReadHotkeys(settings, Wheel());
}

bool Is(const ui::Notice& n, const std::wstring& title, const std::wstring& text) {
    return n.title == title && n.text == text && n.glyph && n.tone == ui::Notice::Tone::Quiet;
}

bool Has(const Hotkeys& h, Hotkey use, const wchar_t* keys) {
    return h.Of(use) && *h.Of(use) == Keys(keys);
}

}  // namespace

TEST(HotkeysAreTheOverlaysAndTheMutesByDefault) {
    const Hotkeys h = Read(nullptr, nullptr);
    CHECK(h.chords.size() == 2 && h.uses.size() == 2 && h.wrong.empty());
    CHECK(Has(h, Hotkey::Overlay, L"win+shift+x") && Has(h, Hotkey::Mute, L"win+shift+m"));
    // The overlay's comes first: the checks that post the hook's messages by hand send place 0 for it.
    CHECK(h.Use(0) == Hotkey::Overlay && h.Use(1) == Hotkey::Mute);
    CHECK(h.Use(2) == Hotkey::Wheel && h.Use(-1) == Hotkey::Wheel && !h.Of(Hotkey::Wheel));
}

TEST(TheMuteHotkeyCanBeChangedOrNone) {
    Hotkeys h = Read(nullptr, L" Ctrl + Alt + F7 ");
    CHECK(h.wrong.empty() && Has(h, Hotkey::Mute, L"ctrl+alt+f7") && Has(h, Hotkey::Overlay, L"win+shift+x"));
    h = Read(nullptr, L"none");
    CHECK(h.wrong.empty() && !h.Of(Hotkey::Mute) && h.chords.size() == 1 && h.Use(0) == Hotkey::Overlay);
    h = Read(L"None", L"NONE");
    CHECK(h.wrong.empty() && h.chords.empty());
    // With no hotkey for the overlay, the mute's is the only one.
    h = Read(L"none", nullptr);
    CHECK(h.wrong.empty() && h.chords.size() == 1 && h.Use(0) == Hotkey::Mute && Has(h, Hotkey::Mute, L"win+shift+m"));
}

TEST(AnInvalidMuteHotkeyFallsBackAndSaysSo) {
    for (const wchar_t* text : {L"m", L"shift+m", L"win+shift", L"hyper+m", L"", L"win+m+n", L"win+shift+f25"}) {
        const Hotkeys h = Read(nullptr, text);
        CHECK(Has(h, Hotkey::Mute, L"win+shift+m") && h.chords.size() == 2 && h.wrong.size() == 1);
        CHECK(h.wrong.size() == 1 && Is(h.wrong[0], L"静音应用热键「" + std::wstring(text) + L"」无效", L"使用 Win+Shift+M"));
    }
    // A value that is not a string counts as not written, as everywhere in settings.json.
    Store settings;
    settings.Section(L"mute").Set(L"hotkey", 5);
    const Hotkeys h = ReadHotkeys(settings, Wheel());
    CHECK(h.wrong.empty() && Has(h, Hotkey::Mute, L"win+shift+m"));
}

TEST(AMuteHotkeyWithTheWheelsKeysIsNotUsed) {
    const Hotkeys h = Read(nullptr, L"win+shift+z");
    CHECK(!h.Of(Hotkey::Mute) && h.chords.size() == 1 && h.wrong.size() == 1);
    CHECK(h.wrong.size() == 1 && Is(h.wrong[0], L"静音应用热键与轮盘相同", L"静音应用热键未启用"));
}

TEST(AMuteHotkeyWithTheOverlaysKeysIsNotUsed) {
    Hotkeys h = Read(nullptr, L"Win+Shift+X");
    CHECK(!h.Of(Hotkey::Mute) && Has(h, Hotkey::Overlay, L"win+shift+x") && h.wrong.size() == 1);
    CHECK(h.wrong.size() == 1 && Is(h.wrong[0], L"静音应用热键与叠层热键相同", L"静音应用热键未启用"));
    // The overlay was moved to the mute's default: the overlay keeps it, and the user hears why there is no mute.
    h = Read(L"win+shift+m", nullptr);
    CHECK(Has(h, Hotkey::Overlay, L"win+shift+m") && !h.Of(Hotkey::Mute) && h.chords.size() == 1);
    CHECK(h.wrong.size() == 1 && Is(h.wrong[0], L"静音应用热键与叠层热键相同", L"静音应用热键未启用"));
    // An invalid one whose default is taken too: there is none, and that is what the notice says.
    h = Read(L"win+shift+m", L"q");
    CHECK(!h.Of(Hotkey::Mute) && h.wrong.size() == 1);
    CHECK(h.wrong.size() == 1 && Is(h.wrong[0], L"静音应用热键「q」无效", L"静音应用热键未启用"));
    // The overlay's that falls back to its default keeps that from the mute as well; its own notice comes first.
    h = Read(L"q", L"win+shift+x");
    CHECK(Has(h, Hotkey::Overlay, L"win+shift+x") && !h.Of(Hotkey::Mute) && h.wrong.size() == 2);
    CHECK(h.wrong.size() == 2 && Is(h.wrong[0], L"叠层热键「q」无效", L"使用 Win+Shift+X") &&
          Is(h.wrong[1], L"静音应用热键与叠层热键相同", L"静音应用热键未启用"));
}

TEST(TheOverlayHotkeyIsReadAsBefore) {
    Hotkeys h = Read(L"ctrl+alt+m", nullptr);
    CHECK(h.wrong.empty() && Has(h, Hotkey::Overlay, L"ctrl+alt+m"));
    h = Read(L"shift+m", nullptr);
    CHECK(Has(h, Hotkey::Overlay, L"win+shift+x") && h.wrong.size() == 1 &&
          Is(h.wrong[0], L"叠层热键「shift+m」无效", L"使用 Win+Shift+X"));
    h = Read(L"win+shift+z", nullptr);
    CHECK(!h.Of(Hotkey::Overlay) && h.wrong.size() == 1 && Is(h.wrong[0], L"叠层热键与轮盘相同", L"叠层热键未启用"));
    CHECK(h.chords.size() == 1 && h.Use(0) == Hotkey::Mute);
}

// ---- what the keyboard hook makes of them

TEST(WinShiftMIsTheMuteAndWindowsGetsNoneOfIt) {
    const Hotkeys h = Read(nullptr, nullptr);
    ChordTracker t(Wheel(), {}, h.chords);
    CHECK(!t.OnKey(VK_LWIN, true).swallow);
    CHECK(!t.OnKey(VK_LSHIFT, true).swallow);
    for (int press = 0; press < 2; ++press) {
        const Verdict v = t.OnKey('M', true);
        CHECK(v.swallow && v.event == Event::Hotkey && h.Use(v.hotkey) == Hotkey::Mute);
        CHECK(!t.IsOpen());
        // Held: neither its repeats nor its release reach Windows, which therefore restores no windows.
        for (int repeat = 0; repeat < 3; ++repeat) {
            const Verdict r = t.OnKey('M', true);
            CHECK(r.swallow && r.event == Event::None);
        }
        const Verdict up = t.OnKey('M', false);
        CHECK(up.swallow && up.event == Event::None);
    }
    // The modifiers' releases always reach it; after them M is a letter again.
    CHECK(!t.OnKey(VK_LSHIFT, false).swallow);
    CHECK(!t.OnKey(VK_LWIN, false).swallow);
    CHECK(!t.OnKey('M', true).swallow);
    CHECK(!t.OnKey('M', false).swallow);
}

TEST(OtherCombinationsWithMStayWithWindows) {
    ChordTracker t(Wheel(), {}, Read(nullptr, nullptr).chords);
    t.OnKey(VK_LWIN, true);
    const Verdict winM = t.OnKey('M', true);  // minimizes every window
    CHECK(!winM.swallow && winM.event == Event::None);
    CHECK(!t.OnKey('M', false).swallow);
    t.OnKey(VK_LSHIFT, true);
    t.OnKey(VK_LCONTROL, true);
    const Verdict more = t.OnKey('M', true);  // a modifier more is another combination
    CHECK(!more.swallow && more.event == Event::None);
    CHECK(!t.OnKey('M', false).swallow);
}

TEST(WithNoneWinShiftMReachesWindowsUntouched) {
    const Hotkeys h = Read(nullptr, L"none");
    ChordTracker t(Wheel(), {}, h.chords);
    t.OnKey(VK_LWIN, true);
    t.OnKey(VK_LSHIFT, true);
    CHECK(!t.IsTrigger('M'));
    const Verdict v = t.OnKey('M', true);
    CHECK(!v.swallow && v.event == Event::None);
    CHECK(!t.OnKey('M', true).swallow);
    CHECK(!t.OnKey('M', false).swallow);
    // The overlay's hotkey still is one, and the wheel still opens.
    const Verdict x = t.OnKey('X', true);
    CHECK(x.swallow && x.event == Event::Hotkey && h.Use(x.hotkey) == Hotkey::Overlay);
    CHECK(t.OnKey('X', false).swallow);
    CHECK(t.OnKey('Z', true).event == Event::Open);
    CHECK(t.OnKey('Z', false).event == Event::Commit);
}

TEST(TheMuteHotkeyDoesNothingWhileTheWheelIsOpen) {
    const Hotkeys h = Read(nullptr, nullptr);
    ChordTracker t(Wheel(), {}, h.chords);
    t.OnKey(VK_LWIN, true);
    t.OnKey(VK_LSHIFT, true);
    CHECK(t.OnKey('Z', true).event == Event::Open);
    const Verdict m = t.OnKey('M', true);
    CHECK(m.swallow && m.event == Event::None);  // nor does the program in front get an M
    CHECK(t.OnKey('M', false).swallow);
    CHECK(t.IsOpen());
    CHECK(t.OnKey('Z', false).event == Event::Commit);
    const Verdict after = t.OnKey('M', true);
    CHECK(after.swallow && after.event == Event::Hotkey && h.Use(after.hotkey) == Hotkey::Mute);
}

// Win+L locks the machine, and Win's release happens on the lock screen, where the hook never sees it. Back at the desktop
// the system says Win is up, so Shift+M types a capital M.
TEST(TheMuteHotkeyNeedsWinReallyHeld) {
    ChordTracker t(Wheel(), {}, Read(nullptr, nullptr).chords);
    t.OnKey(VK_LWIN, true);
    CHECK(!t.OnKey('L', true).swallow);
    t.OnKey('L', false);
    t.OnKey(VK_LSHIFT, true);
    t.SyncModifier(VK_LWIN, false);
    t.SyncModifier(VK_LSHIFT, true);
    const Verdict v = t.OnKey('M', true);
    CHECK(!v.swallow && v.event == Event::None);
}
