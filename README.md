![Mixbar: every sound on Windows, one hotkey away](docs/banner.png)

# Mixbar

[简体中文](README.zh-CN.md)

A Game Bar for sound on Windows. Hold a hotkey to bring up the wheel, point in a direction and let go: switch the output device, mute the app in front, hear only that app, or save the last 30 seconds of sound. The overlay has the finer controls, and a waveform widget can stay on the screen. Idle, it uses no processor time.

For 64-bit Windows 11 and Windows 10 version 2004 or later, x64 and ARM64. In English or Simplified Chinese, following the Windows display language. Not released yet: [build it yourself](#build).

## Features

- **Wheel**: hold Win+Shift+Z to bring it up. Switch the output device, play/pause, Solo, mute the app in front, hide widgets, save a replay, open the overlay and its panels; letting go of the hotkey does it. Scroll while holding the hotkey to change the master volume. Win+Shift+M mutes the app in front without the wheel.
- **Overlay**: open it with Win+Shift+X or a click on the tray icon. App volume, Output devices, Media, Sound history, Live sources, Replay buffer, Widgets and Settings: every panel can be moved, resized and collapsed, and keeps working after the overlay is put away.
- **Widgets**: what is playing, as a waveform above other windows, out of the way of the mouse.

Mixbar doesn't control microphones, and has no rules that switch or mute by app.

How to use it: [the wheel and the hotkeys](docs/wheel.md), [the overlay, panels and widgets](docs/overlay.md), [the settings file](docs/settings.md).

## Install

Run `MixbarSetup.exe`, select **Install**, answer **Yes** when Windows asks for administrator permission, then select **Start Mixbar**. Mixbar has no main window, only an icon in the notification area at the right of the taskbar. To exit, right-click the icon and select **Exit**.

- The files go to `%ProgramFiles%\Mixbar`; Mixbar appears in the Start menu and in Settings > Apps.
- Once installed, Mixbar starts at sign-in with administrator rights and without a prompt, so its hotkeys work while an app that runs as administrator is in front. To keep it from starting with Windows, clear **Start at sign-in** in the tray icon's menu.
- Update: run `MixbarSetup.exe` of the new version and select **Update**. Settings and layouts stay as they are.
- Uninstall: in Settings > Apps. `%LOCALAPPDATA%\Mixbar` is removed only with **Also remove settings and layouts** selected; saved replays are never removed.

`mixbar.exe` also runs without being installed, but then without administrator rights and without starting with Windows.

## Build

Needs the C++ build tools of Visual Studio 2022 or later (with the Windows SDK) and CMake 3.25 or later, nothing else.

```
cmake --preset x64
cmake --build build\x64 --config Release
build\x64\bin\Release\mixbar_tests.exe
```

This makes `build\x64\bin\Release\mixbar.exe` and the installer `MixbarSetup.exe` that contains it; for ARM64, `cmake --preset arm64`. To take part, see [CONTRIBUTING.md](CONTRIBUTING.md); what changed in each version is in [CHANGELOG.md](CHANGELOG.md).

## License

[Mozilla Public License 2.0](LICENSE)
