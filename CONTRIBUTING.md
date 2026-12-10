# 参与开发

## 构建和测试

需要 Visual Studio 2022 或更新版本的 C++ 生成工具（含 Windows SDK）和 CMake 3.25 以上，没有其他依赖。

```
cmake --preset x64
cmake --build build\x64 --config Release
build\x64\bin\Release\mixbar_tests.exe
```

- Mixbar 正在运行时 exe 被占用，先用 `mixbar.exe --quit` 退出再编译。
- ARM64 用 `cmake --preset arm64`。CI（`.github/workflows/build.yml`）编译 x64 和 ARM64，运行 x64 的测试。
- 单元测试在 `tests/`，新建的 `tests/<名称>_tests.cpp` 自动加入。测试不需要声卡、桌面和网络，也不等待。
- `mixbar.exe --render-wheel out.png --dpi 144 --select 2` 把轮盘画进 PNG，不显示窗口；`--render-ui <目录>` 和 `--render-overlay <目录>` 画控件、提示和叠层。改了外观先看这些图。
- `tools/` 里是在真实声音栈上检查用的小程序和脚本，不随 Mixbar 发布，用法写在各自的开头。带窗口的检查用 `tools\run-hidden.ps1` 在隐藏的桌面上运行，并用 `--data <临时目录>` 和正在使用的 Mixbar 分开。
- 检查不改变正在听的声音：带任何参数启动的 Mixbar 不切换输出设备、不改主音量，只控制测试用的播放器；静音和 Solo 只用在自己的测试程序上（`--sessions-under <目录>`），测试音不高于 -50 dBFS。
- 日志在 `%LOCALAPPDATA%\Mixbar\mixbar.log`。

## 约定

- C++20 和 Win32，只用 Windows SDK，静态 CRT，不引入第三方依赖。照所在文件的风格写，缩进和换行见 `.editorconfig`。编译开着 `/W4`，不留警告。
- 支持 Windows 10 2004（19041）及以上和 Windows 11。用到更新版本才有的接口时，注释写明需要哪个版本、在旧版本上会怎样。
- 注释和标识符用英文。注释写代码做什么、为什么这样做，写给第一次读这段代码的人。
- 和 Windows 打交道的部分与纯逻辑分开，纯逻辑写单元测试。
- **闲置就是闲置**：常驻的部分不轮询、不开定时器、不占着设备。录音和分析只在它的面板或挂件打开时运行。
- 呼出轮盘、执行扇区的动作都在一帧之内完成，慢的事放到线程上。界面在 UI 线程上，回调经 `ui_thread::Post` 回到 UI 线程。
- `libs/wheel` 不依赖 `src/` 中的任何东西：它是通用的轮盘组件，不知道声音是什么。
- 用户能察觉的变化，在 `CHANGELOG.md` 的「未发布」下加一行，写给使用者看。

## 界面上的文字

界面上的文字用中文，写法参照 Windows 设置：名词或动宾短语，不用人称、语气词和省略号，句末不加句号。`tests/app_words_tests.cpp` 检查其中能检查的部分。

| 用 | 不用 |
| --- | --- |
| 应用 | 程序、软件 |
| 系统音频 | 整台电脑、默认输出设备的声音 |
| 保存回放 / 已保存回放 / 保存失败 | 存下回放 / 已存下 / 没能存下 |
| 静音应用 | 静音当前 |
| 无前台应用、无输出设备、无媒体播放 | 没有聚焦的程序、没有输出设备、没有正在播放的内容 |
| 发声、正在发声 | 出声、响、在响 |

「叠层」「回放缓冲」「挂件」「Solo」是功能的名字，照用。相对时间写「12 秒前」，时长写「36 秒」「1 小时 5 分」，数字和汉字之间空一格。

## 提交

- 提交标题是一句平实的英文，说明现在会发生什么，例如 `Open the overlay with Win+Shift+X, the wheel or the tray icon`。不加署名行。
- 小提交，每个都能编译。提交前编译没有警告，`mixbar_tests.exe` 全部通过。
