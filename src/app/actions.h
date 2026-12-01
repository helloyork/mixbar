// What the wheel's sectors do. The wheel only reports "sector N was chosen"; this maps sectors to
// Mixbar's actions.
#pragma once

#include <windows.h>

#include <vector>

#include "wheel/wheel.h"

namespace mixbar {

// Every action a sector can point at. The design's four kinds of sector target (a one-shot action,
// a panel in the overlay, a widget toggle, a scene preset) all end up as an Action.
enum class Action {
    SwitchOutput,    // control: next output device
    PlayPause,       // control: media play / pause
    Solo,            // control: mute everything but the foreground program
    MuteForeground,  // control: mute the foreground program (Win+Shift+M)
    MicMute,         // control: global microphone mute
    SaveReplay,      // capture: save the replay buffer
    WhoWasThat,      // diagnose: open the overlay on "who was that"
    HideWidgets,     // widgets: hide / show every widget
};

struct Sector {
    Action action;
    wheel::Item item;
};

// The out-of-the-box wheel: the most used control actions, one diagnostic entry and the
// widget toggle. Will come from settings once there are settings.
std::vector<Sector> DefaultSectors();

std::vector<wheel::Item> ItemsOf(const std::vector<Sector>& sectors);

// Runs an action. `foreground` is the window that was in front when the wheel was summoned.
void RunAction(Action action, HWND foreground);

}  // namespace mixbar
