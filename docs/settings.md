# 设置文件

多数设置在面板上更改。以下各项在 `%LOCALAPPDATA%\Mixbar\settings.json` 中，没有该文件时新建，只写需要更改的项。**先退出 Mixbar 再编辑**，它只在启动时读取。

```json
{
  "wheel": { "sectors": ["output", "media.previous", "media.play_pause", "media.next", "solo", "overlay"] },
  "overlay": { "hotkey": "ctrl+alt+m" },
  "replay": { "seconds": 60, "folder": "D:\\录音" }
}
```

| 键 | 内容 | 默认 |
| --- | --- | --- |
| `wheel.sectors` | 轮盘上的扇区，从正上方起顺时针，最多 8 个：`output`、`media.play_pause`、`media.next`、`media.previous`、`solo`、`mute.foreground`、`widgets`、`replay.save`、`overlay`、`who` | [轮盘和热键](wheel.md#扇区)中的 8 个 |
| `overlay.hotkey` | 叠层的热键：`ctrl`、`alt`、`shift`、`win` 加一个字母、数字或 F1～F24；`none` 表示不使用热键 | `win+shift+x` |
| `mute.hotkey` | 静音前台应用的热键，写法同 `overlay.hotkey`；`none` 表示不使用热键，Win+Shift+M 交还 Windows（还原最小化的窗口） | `win+shift+m` |
| `overlay.background` | 叠层背景：`dim`（变暗）或 `blur`（模糊），在「设置」面板上更改 | `dim` |
| `output.skip` | 不参与轮盘切换的输出设备，在「输出设备」面板上更改 | 无 |
| `media.player` | 轮盘控制的播放器，在「媒体」面板上更改 | 系统当前的播放器 |
| `replay.seconds` | 回放缓冲的时长，5～300 秒；常用时长在「设置」面板上选择 | 30 |
| `replay.folder` | 保存回放的文件夹 | 「音乐」中的 `Mixbar` |

反斜杠需要写两个。文件有错误时，错误之前的设置照常生效，屏幕下方提示错误所在的行；扇区或热键无效时也有提示。改写该文件之前，有错误的或者运行期间被手动编辑过的版本另存为 `settings.json.bak`。

## 其他文件

同一文件夹中：

- `state.json`：叠层的布局、挂件和 Solo 的恢复记录。
- `mixbar.log`：日志，超过 1 MB 时在下次启动时换新。

退出 Mixbar 后删除整个文件夹，即可恢复初始状态。保存的回放在 `replay.folder` 中，不受影响。
