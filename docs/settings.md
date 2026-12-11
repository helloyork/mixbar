# The settings file

Most settings are changed in the panels. These are in `%LOCALAPPDATA%\Mixbar\settings.json`, which is made when there is none, with only what differs from the defaults. **Exit Mixbar before editing it**: Mixbar reads it only when it starts.

```json
{
  "language": "en",
  "wheel": { "sectors": ["output", "media.previous", "media.play_pause", "media.next", "solo", "overlay"] },
  "overlay": { "hotkey": "ctrl+alt+m" },
  "replay": { "seconds": 60, "folder": "D:\\Recordings" }
}
```

| Key | What it holds | Default |
| --- | --- | --- |
| `language` | The language of the interface: `auto` (Chinese when Windows is displayed in Chinese of any kind, English otherwise), `en` or `zh-CN`. Changed in the Settings panel, at once | `auto` |
| `wheel.sectors` | The sectors of the wheel, clockwise from the top, at most 8: `output`, `media.play_pause`, `media.next`, `media.previous`, `solo`, `mute.foreground`, `widgets`, `replay.save`, `overlay`, `who` | The 8 in [the wheel and the hotkeys](wheel.md#sectors) |
| `overlay.hotkey` | The overlay's hotkey: `ctrl`, `alt`, `shift`, `win` and a letter, a digit or F1 to F24; `none` for no hotkey | `win+shift+x` |
| `mute.hotkey` | The hotkey that mutes the app in front, written like `overlay.hotkey`; with `none` there is no hotkey and Win+Shift+M goes back to Windows (which restores minimized windows with it) | `win+shift+m` |
| `overlay.background` | The overlay's background: `dim` or `blur`; changed in the Settings panel | `dim` |
| `output.skip` | Output devices left out of the wheel's switching; changed in the Output devices panel | None |
| `media.player` | The player the wheel controls; changed in the Media panel | The current player of Windows |
| `replay.seconds` | How long the replay buffer is, 5 to 300 seconds; the usual lengths are chosen in the Settings panel | 30 |
| `replay.folder` | Where replays are saved | `Mixbar` in Music |

Backslashes are written twice. When the file has an error, the settings before it apply, and a notice at the bottom of the screen says on which line it is; an invalid sector or hotkey gets a notice too. Before Mixbar writes the file, a version with an error, or one edited by hand while Mixbar ran, is kept as `settings.json.bak`.

## Other files

In the same folder:

- `state.json`: the layout of the overlay, the widgets, and what Solo has to put back.
- `mixbar.log`: the log, in English, started anew at the next start once it is over 1 MB.

Delete the whole folder after exiting Mixbar to start from scratch. Saved replays are in `replay.folder` and stay where they are.
