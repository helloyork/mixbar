# Mixbar

Windows 上的「声音 Game Bar」：一个热键呼出轮盘，一层叠层完成操作，任意面板可以钉成常驻挂件。只管声音。

- 策划：[docs/design.md](docs/design.md)
- 技术方案：[docs/architecture.md](docs/architecture.md)
- 更新日志：[CHANGELOG.md](CHANGELOG.md)

## 现状

项目骨架。轮盘这一层已经能用：

- 按住 **Win+Shift+Z** 呼出轮盘，不抢焦点；
- 右手 I / J / K / L 选方向（两个一起按是斜向），或者鼠标往扇区的方向一指，中心的弧线指示当前方向；
- 轮盘中心显示当前输出设备和主音量，滚轮以 1% 为步长调主音量；
- 松开热键执行选中的扇区，Esc 取消。

扇区的动作大多已经接上。**Win+Shift+X** 打开叠层，上面的面板还在逐个接入。挂件和规则还没开始。

## 构建

需要 Visual Studio 2022 或更新版本的 C++ 生成工具（含 Windows SDK）和 CMake 3.25+。

```
cmake --preset x64
cmake --build build\x64 --config Release
build\x64\bin\Release\mixbar_tests.exe
```

产物是 `build\x64\bin\Release\mixbar.exe`。重新编译前先退出正在运行的实例：`mixbar.exe --quit`。

其他开发用的命令行参数见技术方案。日志在 `%LOCALAPPDATA%\Mixbar\mixbar.log`。
