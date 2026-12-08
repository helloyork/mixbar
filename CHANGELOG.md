# 更新日志

格式参照 [Keep a Changelog](https://keepachangelog.com/zh-CN/1.1.0/)，版本号遵循[语义化版本](https://semver.org/lang/zh-CN/)。只记使用者能察觉的变化；重构、测试、CI 不记。

## 未发布

### 新增

- 按住 Win+Shift+Z 呼出声音轮盘：I / J / K / L 或鼠标方向选择扇区，松开执行，Esc 取消。轮盘不抢焦点。
- 轮盘中心显示当前输出设备和主音量，滚轮以 1% 为步长调节。轮盘打开时在别处改了音量或输出设备，中心会跟着变。
- 「输出设备」扇区：松开切换到下一个输出设备；在扇区上滚动滚轮可以先挑一个，松开切换过去。不想切到的设备可以在 `settings.json` 的 `output.skip` 里列出。
- 「播放暂停」扇区：显示松开后会播放还是暂停，以及正在播放的内容。默认控制系统当前的播放器，也可以用 `settings.json` 的 `media.player` 指定一个。「下一首」和「上一首」可以通过 `wheel.sectors` 放上轮盘（`media.next`、`media.previous`）。
