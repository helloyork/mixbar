// How far this process may reach into what somebody is listening to.
//
// Checks run Mixbar beside a person who is using the computer. What such a Mixbar may change must not depend on its
// settings, because it has others than the check meant as soon as it cannot read them, and the default wheel has a
// sector that switches the output device. So the functions below are asked right where Windows is told to change
// something, and whatever is above them (sectors, panels, scripts that press them) cannot get past.
//
// A refusal is logged, and to the caller it looks like a device or a player that refuses.
#pragma once

#include <string>
#include <vector>

namespace mixbar {

enum class Reach {
    Everything,  // the user's own Mixbar
    OwnOnly,     // one started for a check: no output device, no master volume, and only the check's programs and players
};

// The user's Mixbar is started without arguments, so any argument at all, even a misspelt one, makes it one for a
// check. --change-sound takes that back, for checks on a virtual machine that have to switch a device; but not
// together with --sessions-under, which is for computers in use.
Reach ReachFor(const std::vector<std::wstring>& args);

// Everything until it is set. From any thread, but before anything that could change a sound.
void SetReach(Reach reach);
Reach CurrentReach();

// Whether the output device or its volume may be changed. `what` is for the log: "the master volume".
bool MayChangeOutput(const wchar_t* what);
// Whether the sound of a program may be changed. `limited`: only programs of the check are visible in the first place.
bool MayChangeProgram(const std::wstring& name, bool limited);
// Whether this player may be told something. Those of checks have ids that begin with "Mixbar.Test.".
bool MayCommandPlayer(const std::wstring& id);

}  // namespace mixbar
