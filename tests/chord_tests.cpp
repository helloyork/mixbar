#include <windows.h>

#include "check.h"
#include "wheel/chord.h"

using namespace wheel;

namespace {

wheel::Chord WinShiftZ() {
    wheel::Chord c;
    ParseChord(L"win+shift+z", &c);
    return c;
}

// Presses Win+Shift+Z and checks the wheel opened.
void Summon(ChordTracker& t) {
    CHECK(!t.OnKey(VK_LWIN, true).swallow);
    CHECK(!t.OnKey(VK_LSHIFT, true).swallow);
    const Verdict v = t.OnKey('Z', true);
    CHECK(v.swallow && v.event == Event::Open);
    CHECK(t.IsOpen());
}

}  // namespace

TEST(ChordsParseAndFormat) {
    wheel::Chord c;
    CHECK(ParseChord(L"Win+Shift+Z", &c) && c.mods == (kModWin | kModShift) && c.vk == 'Z');
    CHECK(FormatChord(c) == L"Win+Shift+Z");
    CHECK(ParseChord(L" ctrl + alt + f13 ", &c) && c.mods == (kModCtrl | kModAlt) && c.vk == VK_F13);
    CHECK(FormatChord(c) == L"Ctrl+Alt+F13");
    CHECK(ParseChord(L"9", &c) && c.mods == 0 && c.vk == '9');
    CHECK(!ParseChord(L"win+shift", &c));
    CHECK(!ParseChord(L"win+z+x", &c));
    CHECK(!ParseChord(L"win+f25", &c));
    CHECK(!ParseChord(L"hyper+z", &c));
    CHECK(!ParseChord(L"", &c));
}

TEST(ReleasingTheTriggerCommits) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    CHECK(t.OnKey('Z', true).swallow);  // auto-repeat
    CHECK(t.OnKey('Z', true).event == Event::None);
    const Verdict up = t.OnKey('Z', false);
    CHECK(up.swallow && up.event == Event::Commit);
    CHECK(!t.IsOpen());
    // The modifiers' releases always reach the system.
    CHECK(!t.OnKey(VK_LSHIFT, false).swallow);
    CHECK(!t.OnKey(VK_LWIN, false).swallow);
}

TEST(ReleasingAModifierFirstCommitsAndTheTriggerStaysOurs) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    const Verdict shiftUp = t.OnKey(VK_LSHIFT, false);
    CHECK(!shiftUp.swallow && shiftUp.event == Event::Commit);
    CHECK(!t.IsOpen());
    // Z's press was swallowed, so its repeats and release must be too.
    CHECK(t.OnKey('Z', true).swallow);
    const Verdict zUp = t.OnKey('Z', false);
    CHECK(zUp.swallow && zUp.event == Event::None);
    // And after that Z is an ordinary key again.
    CHECK(!t.OnKey('Z', true).swallow);
}

TEST(EitherSideOfAModifierCounts) {
    ChordTracker t(WinShiftZ());
    t.OnKey(VK_RWIN, true);
    t.OnKey(VK_RSHIFT, true);
    CHECK(t.OnKey('Z', true).event == Event::Open);
    // Holding the other Shift as well and letting go of one keeps the chord held.
    t.OnKey(VK_LSHIFT, true);
    CHECK(t.OnKey(VK_RSHIFT, false).event == Event::None);
    CHECK(t.IsOpen());
}

TEST(TheChordMustMatchExactly) {
    ChordTracker t(WinShiftZ());
    t.OnKey(VK_LWIN, true);
    const Verdict noShift = t.OnKey('Z', true);
    CHECK(!noShift.swallow && noShift.event == Event::None);
    t.OnKey('Z', false);
    t.OnKey(VK_LSHIFT, true);
    t.OnKey(VK_LCONTROL, true);
    CHECK(t.OnKey('Z', true).event == Event::None);  // an extra Ctrl is a different chord
    CHECK(!t.IsOpen());
}

TEST(SteeringKeysSpellAndLatchADirection) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    Verdict v = t.OnKey('J', true);
    CHECK(v.swallow && v.event == Event::Steer && v.direction == Direction::Left);
    v = t.OnKey('K', true);
    CHECK(v.swallow && v.event == Event::Steer && v.direction == Direction::DownLeft);
    // Repeats and releases are swallowed but do not change the direction: the diagonal survives
    // the two keys not being let go of at the same instant.
    v = t.OnKey('K', true);
    CHECK(v.swallow && v.event == Event::None);
    v = t.OnKey('J', false);
    CHECK(v.swallow && v.event == Event::None);
    v = t.OnKey('K', false);
    CHECK(v.swallow && v.event == Event::None);
    // A fresh press starts over from what is held now.
    v = t.OnKey('I', true);
    CHECK(v.event == Event::Steer && v.direction == Direction::Up);
}

TEST(OppositeSteeringKeysCancel) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    t.OnKey('J', true);
    const Verdict v = t.OnKey('L', true);
    CHECK(v.event == Event::Steer && v.direction == Direction::None);
}

TEST(SteeringKeysHeldPastTheCommitStayOurs) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    t.OnKey('L', true);
    CHECK(t.OnKey('Z', false).event == Event::Commit);
    CHECK(t.OnKey('L', true).swallow);   // its auto-repeat after the wheel closed
    CHECK(t.OnKey('L', false).swallow);  // and its release
    CHECK(!t.OnKey('L', true).swallow);  // then it types again
}

TEST(KeysHeldBeforeTheWheelOpenedStayWithTheirProgram) {
    ChordTracker t(WinShiftZ());
    // A game has J held down when the wheel opens.
    CHECK(!t.OnKey('J', true).swallow);
    Summon(t);
    const Verdict repeat = t.OnKey('J', true);
    CHECK(!repeat.swallow && repeat.event == Event::None);
    CHECK(!t.OnKey('J', false).swallow);  // the game must see J come back up
    // A fresh press while open steers as usual.
    CHECK(t.OnKey('J', true).event == Event::Steer);
}

TEST(EscCancels) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    t.OnKey('I', true);
    const Verdict esc = t.OnKey(VK_ESCAPE, true);
    CHECK(esc.swallow && esc.event == Event::Cancel);
    CHECK(!t.IsOpen());
    CHECK(t.OnKey(VK_ESCAPE, false).swallow);
    // The trigger's release after a cancel commits nothing.
    const Verdict zUp = t.OnKey('Z', false);
    CHECK(zUp.swallow && zUp.event == Event::None);
}

TEST(OtherKeysPassThroughWhileOpen) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    const Verdict w = t.OnKey('W', true);
    CHECK(!w.swallow && w.event == Event::None);
    CHECK(!t.OnKey('W', false).swallow);
    CHECK(t.IsOpen());
}

TEST(ClosingFromOutsideKeepsHeldKeysSwallowed) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    t.OnKey('K', true);
    t.Close();
    CHECK(!t.IsOpen());
    CHECK(t.OnKey('K', false).swallow);
    const Verdict zUp = t.OnKey('Z', false);
    CHECK(zUp.swallow && zUp.event == Event::None);
}

TEST(TheTriggerHeldBeforeTheModifiersDoesNotOpen) {
    ChordTracker t(WinShiftZ());
    CHECK(!t.OnKey('Z', true).swallow);  // typing a z
    t.OnKey(VK_LWIN, true);
    t.OnKey(VK_LSHIFT, true);
    const Verdict repeat = t.OnKey('Z', true);  // its auto-repeat, now with the modifiers held
    CHECK(!repeat.swallow && repeat.event == Event::None);
    CHECK(!t.IsOpen());
}

// Win+L locks the machine, and Win's release happens on the lock screen where the hook never sees
// it. The hook checks the modifiers with the system before judging the trigger, so Shift+Z on its
// own (or Z on its own, if Shift was lost the same way) must not open a Win+Shift+Z wheel.
TEST(AMissedModifierReleaseDoesNotOpenTheChordWithoutIt) {
    ChordTracker t(WinShiftZ());
    t.OnKey(VK_LWIN, true);
    t.OnKey(VK_LSHIFT, true);
    CHECK(!t.OnKey('L', true).swallow);  // locks; neither release is ever reported
    t.OnKey('L', false);
    // Back at the desktop: Z alone. The system says no modifier is down.
    t.SyncModifier(VK_LWIN, false);
    t.SyncModifier(VK_LSHIFT, false);
    const Verdict z = t.OnKey('Z', true);
    CHECK(!z.swallow && z.event == Event::None);
    t.OnKey('Z', false);
    // Shift+Z.
    t.OnKey(VK_LSHIFT, true);
    t.SyncModifier(VK_LWIN, false);
    t.SyncModifier(VK_LSHIFT, true);
    const Verdict shiftZ = t.OnKey('Z', true);
    CHECK(!shiftZ.swallow && shiftZ.event == Event::None);
    t.OnKey('Z', false);
    t.OnKey(VK_LSHIFT, false);
    // The real chord still works.
    Summon(t);
}

// The opposite: Win went down while an elevated window was in front, so the hook missed the press.
// The system knows it is held, and the chord opens; letting go of Win then commits as usual.
TEST(AMissedModifierPressStillOpensTheChord) {
    ChordTracker t(WinShiftZ());
    t.OnKey(VK_LSHIFT, true);
    t.SyncModifier(VK_LWIN, true);
    t.SyncModifier(VK_LSHIFT, true);
    const Verdict z = t.OnKey('Z', true);
    CHECK(z.swallow && z.event == Event::Open);
    const Verdict winUp = t.OnKey(VK_LWIN, false);
    CHECK(!winUp.swallow && winUp.event == Event::Commit);
}

TEST(SyncingIgnoresKeysThatAreNotModifiers) {
    ChordTracker t(WinShiftZ());
    t.SyncModifier('Z', true);  // would otherwise make the next press look like a repeat
    t.SyncModifier(VK_LWIN, true);
    t.SyncModifier(VK_LSHIFT, true);
    CHECK(t.OnKey('Z', true).event == Event::Open);
}

// A UAC prompt comes up while the chord is held, and everything is let go there. The hook is shown none of
// it; the system says, when asked, that no modifier is down.
TEST(AReleaseThatIsNeverReportedClosesTheWheelWithoutRunningAnything) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    t.OnKey('L', true);  // something is selected
    t.SyncModifier(VK_LWIN, false);
    t.SyncModifier(VK_LSHIFT, false);
    CHECK(t.CheckHeld() == Event::Cancel);
    CHECK(!t.IsOpen());
    CHECK(t.CheckHeld() == Event::None);  // said once
}

TEST(TheChordOpensAgainAfterALostRelease) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    t.OnKey('L', true);
    t.SyncModifier(VK_LWIN, false);
    t.SyncModifier(VK_LSHIFT, false);
    t.CheckHeld();
    // The keys that were ours type again at once.
    CHECK(!t.OnKey('L', true).swallow);
    CHECK(!t.OnKey('L', false).swallow);
    // The first Win+Shift+Z from here opens the wheel, and it steers and commits.
    Summon(t);
    CHECK(t.OnKey('L', true).event == Event::Steer);
    CHECK(t.OnKey('Z', false).event == Event::Commit);
}

// Only one of the modifiers was let go of where the hook could not see it.
TEST(OneLostModifierIsEnoughToClose) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    t.SyncModifier(VK_LWIN, true);
    t.SyncModifier(VK_LSHIFT, false);
    CHECK(t.CheckHeld() == Event::Cancel);
    // Win comes up where it can be seen, and commits nothing.
    CHECK(t.OnKey(VK_LWIN, false).event == Event::None);
}

TEST(AHeldChordPassesEveryCheck) {
    ChordTracker t(WinShiftZ());
    CHECK(t.CheckHeld() == Event::None);  // closed
    Summon(t);
    for (int i = 0; i < 3; ++i) {
        t.SyncModifier(VK_LWIN, true);
        t.SyncModifier(VK_LSHIFT, true);
        CHECK(t.CheckHeld() == Event::None);
    }
    CHECK(t.IsOpen());
    CHECK(t.OnKey('J', true).event == Event::Steer);
    CHECK(t.OnKey('Z', false).event == Event::Commit);
}

// The other Shift was pressed as well, and the first one let go of unseen: the chord is still held.
TEST(TheOtherSideOfAModifierKeepsTheWheelOpen) {
    ChordTracker t(WinShiftZ());
    Summon(t);
    t.SyncModifier(VK_LSHIFT, false);
    t.SyncModifier(VK_RSHIFT, true);
    CHECK(t.CheckHeld() == Event::None);
    CHECK(t.IsOpen());
}

// A game had J down before the wheel opened and still has it after the lost release: its repeats must not
// steer the next wheel.
TEST(ALostReleaseLeavesTheProgramsOwnKeysAlone) {
    ChordTracker t(WinShiftZ());
    t.OnKey('J', true);
    Summon(t);
    t.SyncModifier(VK_LWIN, false);
    t.SyncModifier(VK_LSHIFT, false);
    t.CheckHeld();
    Summon(t);
    const Verdict repeat = t.OnKey('J', true);
    CHECK(!repeat.swallow && repeat.event == Event::None);
}

TEST(AChordWithoutModifiersIsNeverCheckedAway) {
    wheel::Chord f9;
    ParseChord(L"f9", &f9);
    ChordTracker t(f9);
    CHECK(t.OnKey(VK_F9, true).event == Event::Open);
    CHECK(t.CheckHeld() == Event::None);
    CHECK(t.OnKey(VK_F9, false).event == Event::Commit);
}
