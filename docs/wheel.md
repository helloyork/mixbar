# The wheel and the hotkeys

## Hotkeys

| Hotkey | What it does |
| --- | --- |
| Hold Win+Shift+Z | Brings up the wheel. Point at a sector with the mouse, or press I / J / K / L (up / left / down / right; two neighbours together for a diagonal), then let go of the hotkey |
| Hold Win+Shift+Z and scroll | Changes the master volume, 1% a notch |
| Esc | Cancels the wheel; puts the overlay away |
| Win+Shift+X | Opens or puts away the overlay; `overlay.hotkey` in `settings.json` changes it |
| Win+Shift+M | Mutes the app in front, and unmutes it the next time, without the wheel; the same as the Mute app sector. `mute.hotkey` in `settings.json` changes it |

Letting go of the hotkey with no sector chosen cancels too. The wheel's hotkey can't be changed.

The wheel doesn't take the focus: the app in front goes on as before. If a UAC prompt comes up, the screen locks or an administrator window comes to the front while the hotkey is held, the wheel goes away and does nothing.

## Sectors

| Direction | Sector | When the hotkey is let go |
| --- | --- | --- |
| Up | Output device | Switches to the next one; scroll on the sector to pick one |
| Up right | Play/pause | Controls the current player; the sector shows what is playing |
| Right | Solo | Only the app in front is heard, every other app is muted; choose it again to undo |
| Down right | Mute app | Mutes the app in front; choose it again to unmute |
| Down | Hide widgets | Hides all widgets; choose it again to show them. Add widget while there are none |
| Down left | Save replay | Saves the last 30 seconds as WAV; opens the replay buffer's panel while it is off |
| Left | Overlay | Opens or puts away the overlay |
| Up left | Sound history | Opens the Sound history panel |

The centre of the wheel shows the current output device and the master volume; sectors that are on are lit. `wheel.sectors` in `settings.json` changes the sectors, with Next and Previous to choose from as well; see [the settings file](settings.md).

## Solo

While Solo is on, apps that were muted stay muted, and apps that start playing are muted too. When the app heard exits, Mixbar exits or you sign out of Windows, everything is as it was again; if Mixbar ends unexpectedly, the next start puts it back.

Each fader in the App volume panel has a Solo button too, which starts, moves or ends Solo.

## Known limitations

- Without the installation, or for another user than the one who installed it, the hotkeys don't work while an app that runs as administrator is in front. That is how Windows works, and what the scheduled task of the installation is for.
- Mixbar doesn't take the mouse. In a game, moving the mouse or scrolling while the hotkey is held reaches the game as well.
