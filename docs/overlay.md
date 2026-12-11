# The overlay, panels and widgets

## Overlay

Open the overlay with Win+Shift+X, the Overlay sector of the wheel or a click on the tray icon; press it again, press Esc or click an empty spot to put it away, and the focus goes back to the app it came from.

The rail on the left opens and closes panels; the first time the overlay opens, the first three are open. Panels can be moved, resized and collapsed, and snap to the edges of the screen and to each other. Which panels are open, and where, is kept across restarts, separately for each size of screen. Buttons with only an icon, and the shorter names on the rail, show the whole name when the pointer rests on them.

**Putting the overlay away doesn't close the panels**: open panels keep working, after a restart too.

## Panels

| Panel | What it is for |
| --- | --- |
| App volume | A mixer: a fader for the master volume and one for each app, with the level shown in it, and Mute and Solo under it. Scroll on a fader to change it 1% at a time |
| Output devices | A tile for each device; a click switches to it. The button at the top right decides whether the device takes part in the wheel's switching |
| Media | Play, change tracks, move through the track; the player the wheel controls is chosen on the title bar |
| Sound history | When each app was heard in the last 60 seconds, with a button to mute it. Only loudness and times are kept, no sound |
| Live sources | The apps playing now, the loudest first; those playing for more than 10 seconds show for how long |
| Replay buffer | Keeps the last stretch of sound, and writes a WAV file only when you select Save; while it records, the line through the waveform has the accent color. The source (System audio or one app) is chosen on the title bar, the length in the Settings panel. The line under the button has the latest outcome: why saving failed, the sound from before the source changed (which can still be saved for a minute) or the file saved last (a click selects it in File Explorer). It records only while the panel is open, and closing the panel clears it |
| Widgets | Select + to add a waveform, a tile to open its settings; the switch on the title bar shows or hides all widgets |
| Settings | The gear at the bottom of the rail. Overlay background: Dim or Blur; blur keeps the GPU busy while the overlay is shown, and without a discrete GPU you are asked first. Replay buffer length: 15 seconds to 2 minutes, at once while it records. Language / 语言: Auto (the Windows display language), English or 中文, at once |

Sound history, Live sources and Replay buffer listen only while their panel is open, and use no processor time once it is closed.

## Widgets

A widget shows what is playing as a waveform: the source is System audio or one app, the style Line, Filled or Bars, and the color, thickness, smoothing and opacity can be changed. The sound is only shown, never kept.

Widgets are above other windows, out of the way of the mouse, never take the focus, and fade out in silence. While the overlay is open they can be dragged, and their edges resize them; where they are is kept for each arrangement of displays. Each widget can be set to Hide in full screen or Hide from screen capture (screenshots don't show it either). Hide widgets on the wheel hides them all, and hidden widgets stop completely.

## Notices

After muting, Solo, switching the output device or saving a replay, a line at the bottom of the screen says what happened, then goes away. Notices never take the focus and are out of the way of the mouse.

## Known limitations

- While an app uses an output device in exclusive mode, Sound history, Live sources and Replay buffer can't get its sound.
- Windows sometimes doesn't give the overlay the focus when it opens. The panels and Esc still work, but a game may keep the mouse until the overlay is clicked.
- Waveform is the only widget.
- Not yet tried on real hardware: games in exclusive full screen, unplugging headphones and Bluetooth disconnecting, two displays with different scaling, multichannel devices.
