# Contributing

## Build and test

Needs the C++ build tools of Visual Studio 2022 or later (with the Windows SDK) and CMake 3.25 or later, nothing else.

```
cmake --preset x64
cmake --build build\x64 --config Release
build\x64\bin\Release\mixbar_tests.exe
```

- While Mixbar runs, its exe is locked: exit it with `mixbar.exe --quit` before building.
- For ARM64, `cmake --preset arm64`. CI (`.github/workflows/build.yml`) builds x64 and ARM64 and runs the x64 tests.
- The unit tests are in `tests/`; a new `tests/<name>_tests.cpp` is picked up by itself. Tests need no sound card, no desktop and no network, and don't wait.
- `mixbar.exe --render-wheel out.png --dpi 144 --select 2` paints the wheel into a PNG without showing a window; `--render-ui <folder>` and `--render-overlay <folder>` paint the controls, the notices and the overlay. All of them are in English unless given `--lang zh-CN`. Look at these after changing how anything looks, in both languages.
- `docs/banner.png`, the picture at the top of the README, is drawn by the real panels, wheel, notices and widgets with made-up data: `build\x64\bin\Release\banner.exe docs\banner.png --cover <photo>`. Draw it again after changing how they look; the cover photo is not in the repository, and without `--cover` the media panels show a drawn one.
- `tools/` holds small programs and scripts for checks on the real sound stack. They don't ship with Mixbar; each says how to use it at the top. Checks with a window run on a hidden desktop through `tools\run-hidden.ps1`, kept apart from the Mixbar in use with `--data <temporary folder>`; the `check-*.ps1` scripts run Mixbar in English, or in Chinese with `-Language zh-CN`.
- Checks don't change what anyone is listening to: a Mixbar started with any argument doesn't switch the output device or change the master volume, and controls only the test player; mute and Solo are used only on test programs of its own (`--sessions-under <folder>`), and test tones stay at or below -50 dBFS.
- The log is `%LOCALAPPDATA%\Mixbar\mixbar.log`, in English.

## Conventions

- C++20 and Win32, the Windows SDK only, static CRT, no third-party dependencies. Write in the style of the file you are in; indentation and line breaks are in `.editorconfig`. Builds use `/W4` and leave no warnings.
- Windows 10 2004 (19041) and later, and Windows 11. Where an interface needs a later version, a comment says which, and what happens on earlier ones.
- Comments and identifiers in English. Comments say what the code does and why, for someone who reads it for the first time.
- What deals with Windows is kept apart from pure logic, and pure logic has unit tests.
- **Idle means idle**: nothing resident polls, runs timers or holds devices. Recording and analysis run only while their panel or widget is open.
- Bringing up the wheel and doing what a sector does take less than a frame; whatever is slow goes to a thread. The interface is on the UI thread, and callbacks come back to it through `ui_thread::Post`.
- `libs/wheel` depends on nothing in `src/`: it is a general wheel and knows nothing about sound.
- A change people can notice gets a line under "Unreleased" in `CHANGELOG.md`, written for them.

## Words in the interface

Everything the interface says is in English and in Simplified Chinese, on one line of `src/core/strings.inc`: an identifier, the English text, the Chinese text. Code asks for it with `Tr(Str::Identifier)`; numbers and names go where `{0}`, `{1}` … are, with `Tr(Str::Identifier, number, name)`, so that each language puts them where it needs them. Never put a sentence together from pieces. Made-up data for the check modes (track titles, names of apps) uses `Sample(english, chinese)`, not the table. `tests/language_tests.cpp` checks that every identifier has both texts with the same placeholders, and the wording rules below as far as they can be checked.

English is the reference, and comes first. It follows the English Windows 11 Settings app: sentence case, nouns or verb phrases, no "please", exclamation marks or ellipses, and no full stop at the end of a label; contractions as Windows writes them (Couldn't, isn't).

| Use | Not |
| --- | --- |
| app | program, software, application |
| System audio | whole computer, default device |
| Save replay / Replay saved / Couldn't save | Store, Keep / Failed to save, Error |
| Mute app | Mute current |
| No app in front, No output devices, Nothing playing | No focused program |

Overlay, Replay buffer, Widgets and Solo are the names of features. A number and its unit have a space between them: "12 s ago", "36 s", "1 h 5 min".

The Chinese follows the Chinese Windows Settings app: nouns or verb-object phrases, no personal pronouns, particles or ellipses, no full stop at the end.

| 用 | 不用 |
| --- | --- |
| 应用 | 程序、软件 |
| 系统音频 | 整台电脑、默认输出设备的声音 |
| 保存回放 / 已保存回放 / 保存失败 | 存下回放 / 已存下 / 没能存下 |
| 静音应用 | 静音当前 |
| 无前台应用、无输出设备、无媒体播放 | 没有聚焦的程序、没有输出设备、没有正在播放的内容 |
| 发声、正在发声 | 出声、响、在响 |

「叠层」「回放缓冲」「挂件」「Solo」are the names of the features. Relative times are 「12 秒前」, lengths 「36 秒」「1 小时 5 分」, with a space between a number and a Chinese character; `Tr` puts the same space round a name of Latin letters.

Text takes room: English is often longer than the Chinese. A new string is looked at in both languages, at the least size of its panel.

## Commits

- The subject is a plain English sentence saying what now happens, such as `Open the overlay with Win+Shift+X, the wheel or the tray icon`. No attribution lines.
- Small commits, each of which builds. Before committing, the build has no warnings and `mixbar_tests.exe` passes.
