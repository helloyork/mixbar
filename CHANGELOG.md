# Changelog

The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/), and versions follow [Semantic Versioning](https://semver.org/). Only changes people can notice are here; refactoring, tests and CI are not.

## Unreleased

Nothing has been released yet; everything below is new.

### Wheel

- Hold Win+Shift+Z to bring it up: I / J / K / L or the direction of the mouse chooses a sector, letting go does it, Esc cancels. The wheel doesn't take the focus. If a UAC prompt comes up, the screen locks or an administrator window comes to the front while the hotkey is held, the wheel goes away and does nothing.
- The centre shows the current output device and the master volume, and the scroll wheel changes the volume 1% at a time. If the volume or the output device changes elsewhere while the wheel is open, the centre follows. Sectors that are on are lit.
- Output device: letting go switches to the next one; scrolling on the sector picks one.
- Play/pause: shows whether letting go will play or pause, and what is playing. It controls the current player of Windows, or one that is chosen.
- Solo: only the app in front is heard, every other app is muted; choosing it again undoes it. Apps that were muted stay muted, and apps that start playing during Solo are muted too. When the app heard exits, Mixbar exits or you sign out of Windows, everything is as it was; if Mixbar ends unexpectedly, the next start puts it back.
- Mute app: mutes the app in front, and unmutes it the next time. While it is muted the sector says Unmute.
- Win+Shift+M: mutes the app in front without the wheel, and unmutes it the next time, with the same notice as the Mute app sector. `mute.hotkey` in `settings.json` changes it; with `none` Win+Shift+M stays with Windows (which restores minimized windows with it). The tip of the tray icon lists this hotkey.
- Hide widgets: hides all widgets, and shows them the next time. Hidden widgets stop completely, and stay hidden after a restart. While there are no widgets the sector says Add widget and opens the Widgets panel.
- Save replay: while the replay buffer is on, saves the last 30 seconds of sound as a WAV file in the `Mixbar` folder in Music. While it is off nothing is recorded, the sector says Off, and letting go opens its panel.
- Overlay and Sound history: open the overlay, or that panel directly.
- `wheel.sectors` in `settings.json` changes the sectors; Next and Previous (`media.next`, `media.previous`) can be chosen as well.

### Overlay and panels

- Win+Shift+X, the Overlay sector or a click on the tray icon opens the overlay; pressing it again, Esc or a click on an empty spot puts it away. The focus then goes back to the app it came from. `overlay.hotkey` in `settings.json` changes the hotkey, and `none` means no hotkey.
- The rail on the left has the panels in order of what they are for, each button with an icon and a name. Panels can be moved, resized and collapsed, and snap to the edges of the screen and to other panels. Open panels keep working after the overlay is put away; which panels are open, and where, is kept across restarts, separately for each size of screen.
- Choices that affect a whole panel are on its title bar. Buttons with only an icon, names that are cut short and exact values have tips.
- App volume: a mixer. A vertical fader for the master volume and one for each app, with the level shown in it. The app in front comes first, then those playing; while the pointer is on the panel the order stays. Under each fader are Mute and Solo, which start, move or end Solo. Scrolling on a fader changes it 1% at a time; with many apps the panel scrolls sideways.
- Output devices: a tile for each device, a click switches to it, and the current one is filled with the accent color. The button at the top right of a tile leaves the device out of the wheel's switching or brings it back. When calls use another device, that one has a phone.
- Media: the cover, the title, play, pause, changing tracks and moving through the track. The player can be chosen on the title bar, and the wheel's media sectors follow.
- Sound history: the last 60 seconds as tracks, one for each app, the one heard last at the top and marked with the accent color, with a button to mute it. It records only while the panel is open, and only loudness and times, no sound.
- Live sources: the apps playing now, the loudest first, the length of a bar showing how loud; those playing for more than 10 seconds are marked with the accent color and show for how long, with a button to mute them.
- Replay buffer: keeps the last stretch of sound and shows its waveform; Save last 30 s writes a WAV file. While it records, the line through the waveform has the accent color, in silence too; when it can't record, the reason is in the middle of the waveform and the button is grey. The source (System audio or one app) is chosen on the title bar. The line under the button shows only the latest outcome: that saving failed, and why; the sound from before the source changed, which a click saves for at least a minute; or the file saved last, which a click selects in File Explorer. It records while the panel is open, after a restart of Mixbar too; closing the panel stops it, and what wasn't saved is gone. `replay.folder` in `settings.json` chooses the folder.
- Settings: the gear at the bottom of the rail. Overlay background is Dim (the default) or Blur, at once, also while the overlay is shown. Windows draws the blur all the time the overlay is shown, and stops when it is put away; without a discrete GPU you are asked before it is chosen. `overlay.background` in `settings.json` (`dim` or `blur`) chooses it too. Replay buffer length is 15 seconds, 30 seconds, 1 minute or 2 minutes; a replay buffer that records goes on with the new length at once and keeps what it holds. `replay.seconds` in `settings.json` (5 to 300) chooses it too.

### Widgets

- Waveform: what is playing, as a waveform above other windows, out of the way of the mouse and never taking the focus. The source is System audio or one app; the style is Line, Filled or Bars; the color, thickness, smoothing and opacity can be changed. It fades out in silence. The sound is only shown, never kept.
- The Widgets panel: a tile for each widget, in its own style. Select + to add one and a tile to open its settings, as many as you like; the switch on the title bar shows or hides all widgets. While the overlay is open, widgets can be dragged, and their edges resize them. Where they are is kept for each arrangement of displays.
- Each widget can be set to Hide in full screen or Hide from screen capture (screenshots don't show it either); both are off by default.

### Installation

- The installer `MixbarSetup.exe`: one file, one for x64 and one for ARM64. Select Install and answer Yes when Windows asks for administrator permission; if you don't, the window stays and says Administrator permission required. It installs to `%ProgramFiles%\Mixbar`, Mixbar appears in the Start menu and in Settings > Apps, and Start Mixbar starts it at the end.
- Once installed, Mixbar runs with administrator rights and without a prompt: at sign-in, and when started from the Start menu too. Its hotkeys work while an app that runs as administrator is in front.
- Start at sign-in: changed in the setup window or in the tray icon's menu; on by default.
- Update: run the installer of the new version and select Update. A running Mixbar exits and starts again; settings, layouts and Start at sign-in stay as they are.
- Uninstall: in Settings > Apps, which asks for administrator permission first; after Yes, select Uninstall in the setup window. No files are left behind. `%LOCALAPPDATA%\Mixbar` is removed only with Also remove settings and layouts selected, and saved replays are never removed.
- Mixbar's icon is five bars of a waveform with the middle one lit. `mixbar.exe` and the installer have it in colour, and the Start menu and Settings > Apps show it. In the notification area it is white on a dark taskbar and black on a light one, and changes as soon as the Windows mode does.

### Other

- Mixbar speaks English and Simplified Chinese: every word of the wheel, the overlay, the notices, the tray, the widgets and the installer. It follows the Windows display language (Chinese for Chinese of any kind, English otherwise); Language / 语言 in the Settings panel, or `language` in `settings.json` (`auto`, `en` or `zh-CN`), chooses another, at once. The installer follows the Windows display language.
- Open source under the Mozilla Public License 2.0.
- Starting Mixbar while it already runs shows nothing, no longer "Mixbar is already running".
- Notices: after muting, Solo, switching the output device or saving a replay, a line at the bottom of the screen shows the outcome, then goes away. They never take the focus and are out of the way of the mouse.
- Solo is the letter S on the wheel, in App volume and on notices, as on mixing desks and in audio software; the headphones icon stands only for headphones.
- With the processor fully busy, the wheel, the overlay and the notices still come at once.
- Mixbar starts with an error in `settings.json`: the settings before the error apply, and a notice says on which line it is; an invalid sector or hotkey gets a notice too. Before Mixbar writes the file, a version with an error, or one edited by hand while Mixbar ran, is kept as `settings.json.bak`. When the disk is full or there is no permission to write, a notice says that the settings or the layout couldn't be saved.
