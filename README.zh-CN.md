![Mixbar：Windows 上的所有声音，一个热键就能掌控](docs/banner.png)

# Mixbar

[English](README.md)

Windows 上的「声音 Game Bar」。按住热键呼出轮盘，指向一个方向再松开，即可切换输出设备、静音前台应用、只保留它的声音，或者保存最近 30 秒的声音。更细的操作在叠层上，波形挂件可以常驻屏幕。闲置时不占用处理器。

支持 64 位的 Windows 11 和 Windows 10 2004 及以上版本，x64 和 ARM64。界面有英文和简体中文，默认跟随 Windows 的显示语言。尚未发布，需要[自行编译](#构建)。

## 功能

- **轮盘**：按住 Win+Shift+Z 呼出，切换输出设备、播放/暂停、Solo、静音前台应用、隐藏挂件、保存回放、打开叠层和面板，松开热键执行。按住热键滚动滚轮调节主音量。Win+Shift+M 不打开轮盘，直接静音前台应用。
- **叠层**：Win+Shift+X 或单击托盘图标打开。应用音量、输出设备、媒体、发声记录、实时声源、回放缓冲、挂件和设置，每块面板都可以拖动、缩放和折叠，收起叠层后继续工作。
- **挂件**：把正在播放的声音显示为波形，位于其他窗口之上，不影响鼠标操作。

不控制麦克风，也没有按应用自动切换、自动静音之类的规则。

用法（英文）：[轮盘和热键](docs/wheel.md)、[叠层、面板和挂件](docs/overlay.md)、[设置文件](docs/settings.md)。界面语言在「设置」面板的「Language / 语言」一行更改，立即生效。

## 安装

运行 `MixbarSetup.exe`，点「安装」，在管理员权限提示中选「是」，完成后点「启动 Mixbar」。安装程序的语言跟随 Windows 的显示语言。Mixbar 没有主窗口，只在任务栏右下角显示托盘图标；退出时右键单击托盘图标，选「退出」。

- 文件装在 `%ProgramFiles%\Mixbar`，开始菜单和「设置 → 应用」中出现 Mixbar。
- 安装后 Mixbar 在登录时以管理员权限启动，不弹提示，因此以管理员身份运行的应用在前台时热键照样可用。不想随 Windows 启动，在托盘菜单中取消「登录时启动」。
- 更新：运行新版本的 `MixbarSetup.exe`，点「更新」，设置和布局不变。
- 卸载：在「设置 → 应用」中卸载。勾选「同时删除设置和布局」时才删除 `%LOCALAPPDATA%\Mixbar`；保存的回放从不删除。

不安装、直接运行 `mixbar.exe` 也可以，但它不以管理员权限运行，也不随 Windows 启动。

## 构建

需要 Visual Studio 2022 或更新版本的 C++ 生成工具（含 Windows SDK）和 CMake 3.25 以上，没有其他依赖。

```
cmake --preset x64
cmake --build build\x64 --config Release
build\x64\bin\Release\mixbar_tests.exe
```

生成 `build\x64\bin\Release\mixbar.exe` 和内含它的安装程序 `MixbarSetup.exe`；ARM64 用 `cmake --preset arm64`。参与开发见 [CONTRIBUTING.md](CONTRIBUTING.md)，各版本的变化见 [CHANGELOG.md](CHANGELOG.md)（均为英文）。

## 许可证

[Mozilla Public License 2.0](LICENSE)
