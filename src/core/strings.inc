// Everything Mixbar says to the user: an identifier, the English text, the Simplified Chinese text. Included by
// core/tr.h and core/tr.cpp only; see there for how they are looked up and filled in.
//
// English is the reference. How it is worded: CONTRIBUTING.md, in the spirit of Windows 11's Settings: sentence case,
// nouns and verb phrases, no full stop at the end, no "please". {0}, {1} … are the numbers and names that the code puts
// in; each language has them where it needs them. Identifiers ending in InSentence are for the middle of a sentence.
//
// MIXBAR_STR(Identifier, L"English", L"中文")

// ---- What the features and the panels are called

MIXBAR_STR(AppVolume, L"App volume", L"应用音量")
MIXBAR_STR(OutputDevices, L"Output devices", L"输出设备")
MIXBAR_STR(OutputDevice, L"Output device", L"输出设备")
// The wheel's sector of the outputs: "Output device" is wider than the top sector leaves room for.
MIXBAR_STR(WheelOutput, L"Output", L"输出设备")
MIXBAR_STR(Media, L"Media", L"媒体")
MIXBAR_STR(SoundHistory, L"Sound history", L"发声记录")
MIXBAR_STR(LiveSources, L"Live sources", L"实时声源")
MIXBAR_STR(ReplayBuffer, L"Replay buffer", L"回放缓冲")
MIXBAR_STR(Widgets, L"Widgets", L"挂件")
MIXBAR_STR(Settings, L"Settings", L"设置")
MIXBAR_STR(Overlay, L"Overlay", L"叠层")
MIXBAR_STR(Wheel, L"Wheel", L"轮盘")
MIXBAR_STR(Solo, L"Solo", L"Solo")
MIXBAR_STR(Waveform, L"Waveform", L"波形")
// On the overlay's rail, which has room for a word: the panels whose names are longer. Their titles are the tips there.
MIXBAR_STR(RailAppVolume, L"Volume", L"应用音量")
MIXBAR_STR(RailOutputDevices, L"Outputs", L"输出设备")
MIXBAR_STR(RailSoundHistory, L"History", L"发声记录")
MIXBAR_STR(RailLiveSources, L"Live", L"实时声源")
MIXBAR_STR(RailReplayBuffer, L"Replay", L"回放缓冲")

// ---- The sectors of the wheel, and its centre

MIXBAR_STR(PlayPause, L"Play/pause", L"播放/暂停")
MIXBAR_STR(Play, L"Play", L"播放")
MIXBAR_STR(Pause, L"Pause", L"暂停")
MIXBAR_STR(Previous, L"Previous", L"上一首")
MIXBAR_STR(Next, L"Next", L"下一首")
MIXBAR_STR(MuteApp, L"Mute app", L"静音应用")
MIXBAR_STR(Mute, L"Mute", L"静音")
MIXBAR_STR(Unmute, L"Unmute", L"取消静音")
MIXBAR_STR(HideWidgets, L"Hide widgets", L"隐藏挂件")
MIXBAR_STR(ShowWidgets, L"Show widgets", L"显示挂件")
MIXBAR_STR(AddWidget, L"Add widget", L"添加挂件")
MIXBAR_STR(SaveReplay, L"Save replay", L"保存回放")
MIXBAR_STR(MutedValue, L"Muted", L"静音")
MIXBAR_STR(NoOutputDevices, L"No output devices", L"无输出设备")
// In the centre of the wheel, under the value, where 88 DIPs are all there is; in a notice it is NoOutputDevices.
MIXBAR_STR(NoDevices, L"No devices", L"无输出设备")
MIXBAR_STR(NoOtherDevices, L"No other devices", L"无其他设备")
MIXBAR_STR(DeviceDisconnected, L"Disconnected", L"设备已断开")
// Under the sector of Sound history, 68 DIPs wide: who was heard last, when that was the system.
MIXBAR_STR(SystemShort, L"System", L"系统声音")
MIXBAR_STR(Off, L"Off", L"未开启")
MIXBAR_STR(NothingYet, L"Nothing yet", L"暂无记录")
MIXBAR_STR(Waiting, L"Waiting", L"等待播放")
MIXBAR_STR(Empty, L"Empty", L"缓冲为空")

// ---- Notices: what an action just did

MIXBAR_STR(NoAppInFront, L"No app in front", L"无前台应用")
MIXBAR_STR(NotUsingAudio, L"Not using audio", L"未使用音频")
MIXBAR_STR(Muted, L"Muted", L"已静音")
MIXBAR_STR(Unmuted, L"Unmuted", L"已取消静音")
MIXBAR_STR(CouldNotMute, L"Couldn't mute", L"静音失败")
MIXBAR_STR(CouldNotUnmute, L"Couldn't unmute", L"取消静音失败")
MIXBAR_STR(SoloOff, L"Solo off", L"Solo 已关闭")
MIXBAR_STR(CouldNotTurnOnSolo, L"Couldn't turn on Solo", L"Solo 开启失败")
MIXBAR_STR(ClosedSoloOff, L"Closed, Solo off", L"已退出，Solo 已关闭")
MIXBAR_STR(NotSwitchedForCommunications, L"Not switched for communications", L"通话设备未切换")
MIXBAR_STR(CouldNotSwitch, L"Couldn't switch", L"切换失败")
MIXBAR_STR(OtherDevicesExcluded, L"Other devices excluded", L"其他设备已排除")
MIXBAR_STR(CurrentDevice, L"Current device", L"当前设备")
MIXBAR_STR(Disconnected, L"Disconnected", L"已断开")
MIXBAR_STR(NothingPlaying, L"Nothing playing", L"无媒体播放")
MIXBAR_STR(NoNextTrack, L"No next track", L"无下一首")
MIXBAR_STR(NoPreviousTrack, L"No previous track", L"无上一首")
MIXBAR_STR(CannotSeek, L"Can't change the position", L"无法调整进度")
MIXBAR_STR(CannotPlay, L"Can't play", L"无法播放")
MIXBAR_STR(CannotPause, L"Can't pause", L"无法暂停")
MIXBAR_STR(CannotPlayOrPause, L"Can't play or pause", L"无法播放或暂停")
MIXBAR_STR(NotResponding, L"Not responding", L"无响应")
MIXBAR_STR(ReplaySaved, L"Replay saved", L"已保存回放")
MIXBAR_STR(LengthSilent, L"{0}, silent", L"{0}，无声")
MIXBAR_STR(ReplayBufferOff, L"Replay buffer is off", L"回放缓冲未开启")
MIXBAR_STR(ReplayBufferEmpty, L"Replay buffer is empty", L"回放缓冲为空")
MIXBAR_STR(CouldNotSave, L"Couldn't save", L"保存失败")
MIXBAR_STR(DiskFull, L"Not enough disk space", L"磁盘空间不足")
MIXBAR_STR(CannotWriteToFolder, L"Can't write to the folder", L"无法写入文件夹")
MIXBAR_STR(FolderNotThere, L"Folder doesn't exist", L"文件夹不存在")
MIXBAR_STR(WriteError, L"Write error {0}", L"写入错误 {0}")
MIXBAR_STR(LessThanASecond, L"Less than 1 s", L"不足 1 秒")
// The names of the files the replay buffer saves, before the date: 「Replay 2026-12-07 14-03-22.wav」.
MIXBAR_STR(ReplayFile, L"Replay", L"回放")
MIXBAR_STR(ReplayFileOf, L"Replay {0}", L"回放 {0}")

// ---- What Mixbar says about its files and its hotkeys

MIXBAR_STR(SettingsBrokenAt, L"settings.json has an error on line {0}", L"settings.json 第 {0} 行有错误")
MIXBAR_STR(SettingsAfterItIgnored, L"Settings after it aren't applied", L"其后的设置未生效")
MIXBAR_STR(CannotOpenSettings, L"Couldn't open settings.json", L"无法打开 settings.json")
MIXBAR_STR(UsingDefaultSettings, L"Using defaults; changes won't be saved", L"使用默认设置，更改不会保存")
MIXBAR_STR(StateBroken, L"state.json is damaged", L"state.json 已损坏")
MIXBAR_STR(LayoutMayBeIncomplete, L"Layout may be incomplete", L"布局可能不完整")
MIXBAR_STR(CannotOpenState, L"Couldn't open state.json", L"无法打开 state.json")
MIXBAR_STR(LayoutNotRestored, L"Layout not restored; changes won't be saved", L"布局未恢复，更改不会保存")
MIXBAR_STR(NoPermissionToWrite, L"No permission to write", L"无写入权限")
MIXBAR_STR(ErrorNumber, L"Error {0}", L"错误 {0}")
MIXBAR_STR(CouldNotSaveSettings, L"Couldn't save settings", L"设置保存失败")
MIXBAR_STR(CouldNotSaveLayout, L"Couldn't save layout", L"布局保存失败")
// {0} is what the hotkey is for: Overlay, Mute app.
MIXBAR_STR(HotkeyInvalid, L"{0} hotkey “{1}” isn't valid", L"{0}热键「{1}」无效")
MIXBAR_STR(HotkeyOff, L"{0} hotkey is off", L"{0}热键未启用")
MIXBAR_STR(UsingKeys, L"Using {0}", L"使用 {0}")
MIXBAR_STR(HotkeySameAsWheel, L"{0} hotkey is the same as the wheel's", L"{0}热键与轮盘相同")
// {1} is the other hotkey, in the middle of a sentence: overlay. A notice has room for this and HotkeyOff in one line.
MIXBAR_STR(HotkeySameAsHotkey, L"{0} hotkey is the same as the {1}'s", L"{0}热键与{1}热键相同")
MIXBAR_STR(OverlayInSentence, L"overlay", L"叠层")
MIXBAR_STR(MuteAppInSentence, L"mute app", L"静音应用")
MIXBAR_STR(UnknownSector, L"Unknown sector “{0}”", L"未知扇区「{0}」")
MIXBAR_STR(WheelSectorsInSettings, L"wheel.sectors in settings.json", L"settings.json 的 wheel.sectors")
MIXBAR_STR(StartAtSignIn, L"Start at sign-in", L"登录时启动")
MIXBAR_STR(CouldNotChange, L"Couldn't change", L"更改失败")
MIXBAR_STR(Exit, L"Exit", L"退出")
// In message boxes, which stay until they are answered.
MIXBAR_STR(NoHotkeys, L"Couldn't install the keyboard hook; hotkeys aren't available", L"无法安装键盘钩子，热键不可用")
MIXBAR_STR(CannotStart, L"Mixbar couldn't start: the wheel window or the graphics device couldn't be created\n\nLog: {0}",
           L"Mixbar 无法启动：创建轮盘窗口或图形设备失败\n\n日志：{0}")

// ---- In the panels

// App volume
MIXBAR_STR(MasterVolume, L"Master volume", L"主音量")
MIXBAR_STR(Closed, L"Closed", L"已退出")
MIXBAR_STR(NoAppsUsingAudio, L"No apps using audio", L"无应用使用音频")
MIXBAR_STR(TurnOffSolo, L"Turn off Solo", L"关闭 Solo")
// Output devices
MIXBAR_STR(DefaultForCommunications, L"Default for communications", L"通话设备")
MIXBAR_STR(IncludeInWheelSwitching, L"Include in wheel switching", L"加入轮盘切换")
MIXBAR_STR(ExcludeFromWheelSwitching, L"Exclude from wheel switching", L"从轮盘切换中排除")
MIXBAR_STR(Display, L"Display", L"显示器")
// Media
MIXBAR_STR(Auto, L"Auto", L"自动")
// Sound history and live sources
MIXBAR_STR(PlayingNow, L"Playing now", L"正在发声")
MIXBAR_STR(Since, L"Since {0}", L"自 {0} 起")
MIXBAR_STR(SinceOrEarlier, L"Since {0} or earlier", L"至少自 {0} 起")
MIXBAR_STR(EndedLastedAtLeast, L"Ended {0}, lasted at least {1}", L"{0} 结束，至少持续 {1}")
MIXBAR_STR(AtLasted, L"{0}, lasted {1}", L"{0}，持续 {1}")
MIXBAR_STR(Now, L"Now", L"现在")
MIXBAR_STR(NoAppsPlaying, L"No apps playing", L"无应用发声")
// Replay buffer
MIXBAR_STR(SystemAudio, L"System audio", L"系统音频")
MIXBAR_STR(WaitingFor, L"Waiting for {0} to play", L"等待{0}播放")
MIXBAR_STR(DeviceInExclusiveUse, L"Output device in exclusive use", L"输出设备被独占")
MIXBAR_STR(CannotRecordOneApp, L"This version of Windows can't record a single app", L"此版本 Windows 不支持录制单个应用")
MIXBAR_STR(CouldNotRecord, L"Couldn't record", L"录制出错")
MIXBAR_STR(AppClosed, L"{0} closed", L"{0}已退出")
MIXBAR_STR(AppMuted, L"{0} muted", L"{0}已静音")
MIXBAR_STR(RecordingMutedByAnotherApp, L"Recording muted by another app", L"录制被其他应用静音")
MIXBAR_STR(Save, L"Save", L"保存")
MIXBAR_STR(SaveLast, L"Save last {0}", L"保存最近 {0}")
MIXBAR_STR(Saving, L"Saving", L"正在保存")
MIXBAR_STR(OpenFolder, L"Open folder", L"打开文件夹")
MIXBAR_STR(SourceIs, L"Source: {0}", L"来源：{0}")
MIXBAR_STR(BeforeSwitching, L"{0} before switching", L"切换前的 {0}")
MIXBAR_STR(FileNotThere, L"File not found", L"文件不存在")
MIXBAR_STR(Silent, L"Silent", L"无声")
MIXBAR_STR(Saved, L"Saved", L"已保存")
// Settings
MIXBAR_STR(OverlayBackground, L"Overlay background", L"叠层背景")
MIXBAR_STR(Dim, L"Dim", L"变暗")
MIXBAR_STR(Blur, L"Blur", L"模糊")
MIXBAR_STR(NoDiscreteGpu, L"No discrete GPU found; blur keeps the GPU busy while the overlay is shown",
           L"未检测到独立显卡　模糊背景在叠层显示期间持续占用显卡")
MIXBAR_STR(UseBlur, L"Use blur", L"使用模糊")
MIXBAR_STR(Cancel, L"Cancel", L"取消")
MIXBAR_STR(ReplayBufferLength, L"Replay buffer length", L"回放缓冲时长")
// Named in both languages, so that whoever cannot read the one of the moment finds it.
MIXBAR_STR(LanguageBoth, L"Language / 语言", L"Language / 语言")
MIXBAR_STR(English, L"English", L"English")
MIXBAR_STR(Chinese, L"中文", L"中文")
// Around every panel
MIXBAR_STR(Close, L"Close", L"关闭")
MIXBAR_STR(Expand, L"Expand", L"展开")
MIXBAR_STR(Collapse, L"Collapse", L"折叠")

// ---- Widgets

MIXBAR_STR(MoveToThisDisplay, L"Move to this display", L"移到此显示器")
MIXBAR_STR(AddWaveform, L"Add waveform", L"添加波形")
MIXBAR_STR(Remove, L"Remove", L"删除")
MIXBAR_STR(Opacity, L"Opacity", L"不透明度")
MIXBAR_STR(Background, L"Background", L"背景")
MIXBAR_STR(HideInFullScreen, L"Hide in full screen", L"全屏时隐藏")
MIXBAR_STR(HideFromScreenCapture, L"Hide from screen capture", L"录屏时隐藏")
MIXBAR_STR(NoEffectWhileOverlayIsOpen, L"No effect while the overlay is open", L"叠层打开时不生效")
MIXBAR_STR(Line, L"Line", L"线条")
MIXBAR_STR(Filled, L"Filled", L"填充")
MIXBAR_STR(Bars, L"Bars", L"柱状")
MIXBAR_STR(Source, L"Source", L"来源")
MIXBAR_STR(Color, L"Color", L"颜色")
MIXBAR_STR(AccentColor, L"Accent color", L"强调色")
MIXBAR_STR(White, L"White", L"白色")
MIXBAR_STR(Thickness, L"Thickness", L"粗细")
MIXBAR_STR(Smoothing, L"Smoothing", L"平滑")
MIXBAR_STR(Mirror, L"Mirror", L"镜像")
MIXBAR_STR(FadeWhenSilent, L"Fade out when silent", L"无声时淡出")
MIXBAR_STR(WaitingForPlayback, L"Waiting for playback", L"等待播放")
// Beside the name of a widget on its card, where there is room for a few words.
MIXBAR_STR(CannotCaptureOneApp, L"Single app not supported", L"此版本 Windows 不支持单个应用")
MIXBAR_STR(CouldNotGetAudio, L"Couldn't get audio", L"无法获取音频")
MIXBAR_STR(CaptureMutedByAnotherApp, L"Capture muted by another app", L"音频采集被其他应用静音")

// ---- What Windows shows of Mixbar, and what it calls the sounds it makes itself

MIXBAR_STR(OverlayWindow, L"Mixbar overlay", L"Mixbar 叠层")
MIXBAR_STR(WidgetWindow, L"Mixbar widget", L"Mixbar 挂件")
MIXBAR_STR(SystemSounds, L"System sounds", L"系统声音")
MIXBAR_STR(ProcessNumber, L"Process {0}", L"进程 {0}")

// ---- Times and lengths, with a space between the number and the unit

MIXBAR_STR(Seconds, L"{0} s", L"{0} 秒")
MIXBAR_STR(MinutesAndSeconds, L"{0} min {1} s", L"{0} 分 {1} 秒")
MIXBAR_STR(Minutes, L"{0} min", L"{0} 分钟")
MIXBAR_STR(HoursAndMinutes, L"{0} h {1} min", L"{0} 小时 {1} 分")
MIXBAR_STR(Hours, L"{0} h", L"{0} 小时")
MIXBAR_STR(DaysAndHours, L"{0} d {1} h", L"{0} 天 {1} 小时")
MIXBAR_STR(Days, L"{0} d", L"{0} 天")
MIXBAR_STR(JustNow, L"Just now", L"刚刚")
MIXBAR_STR(SecondsAgo, L"{0} s ago", L"{0} 秒前")
MIXBAR_STR(MinuteAgo, L"1 min ago", L"1 分钟前")
// {0} is the month as below, {1} the day, {2} the time on the clock.
MIXBAR_STR(MonthDay, L"{0} {1}", L"{0} {1} 日")
MIXBAR_STR(MonthDayTime, L"{0} {1}, {2}", L"{0} {1} 日 {2}")
MIXBAR_STR(January, L"Jan", L"1 月")
MIXBAR_STR(February, L"Feb", L"2 月")
MIXBAR_STR(March, L"Mar", L"3 月")
MIXBAR_STR(April, L"Apr", L"4 月")
MIXBAR_STR(May, L"May", L"5 月")
MIXBAR_STR(June, L"Jun", L"6 月")
MIXBAR_STR(July, L"Jul", L"7 月")
MIXBAR_STR(August, L"Aug", L"8 月")
MIXBAR_STR(September, L"Sep", L"9 月")
MIXBAR_STR(October, L"Oct", L"10 月")
MIXBAR_STR(November, L"Nov", L"11 月")
MIXBAR_STR(December, L"Dec", L"12 月")

// ---- The setup program

MIXBAR_STR(Install, L"Install", L"安装")
MIXBAR_STR(Reinstall, L"Reinstall", L"重新安装")
MIXBAR_STR(Update, L"Update", L"更新")
MIXBAR_STR(Uninstall, L"Uninstall", L"卸载")
MIXBAR_STR(Installing, L"Installing", L"正在安装")
MIXBAR_STR(Uninstalling, L"Uninstalling", L"正在卸载")
MIXBAR_STR(StartMixbar, L"Start Mixbar", L"启动 Mixbar")
MIXBAR_STR(Done, L"Done", L"完成")
MIXBAR_STR(Installed, L"Installed", L"已安装")
MIXBAR_STR(InstalledVersion, L"Version {0} installed", L"已安装 {0}")
MIXBAR_STR(Updated, L"Updated", L"已更新")
MIXBAR_STR(Uninstalled, L"Uninstalled", L"已卸载")
MIXBAR_STR(AlsoRemoveSettings, L"Also remove settings and layouts", L"同时删除设置和布局")
MIXBAR_STR(AdministratorPermissionRequired, L"Administrator permission required", L"需要管理员权限")
MIXBAR_STR(CouldNotInstall, L"Couldn't install", L"安装失败")
MIXBAR_STR(CouldNotUninstall, L"Couldn't uninstall", L"卸载失败")
MIXBAR_STR(CouldNotCloseMixbar, L"Couldn't close Mixbar", L"Mixbar 未能退出")
MIXBAR_STR(CouldNotCreateInstallFolder, L"Couldn't create the install folder", L"无法创建安装文件夹")
MIXBAR_STR(CouldNotWriteInstallFolder, L"Couldn't write to the install folder", L"无法写入安装文件夹")
MIXBAR_STR(CouldNotCreateTask, L"Couldn't create the scheduled task", L"无法创建计划任务")
MIXBAR_STR(CouldNotRemoveTask, L"Couldn't remove the scheduled task", L"无法删除计划任务")
MIXBAR_STR(CouldNotCreateShortcut, L"Couldn't create the Start menu entry", L"无法创建开始菜单项")
MIXBAR_STR(CouldNotRemoveShortcut, L"Couldn't remove the Start menu entry", L"无法删除开始菜单项")
MIXBAR_STR(CouldNotAddToApps, L"Couldn't add Mixbar to installed apps", L"无法添加到应用列表")
MIXBAR_STR(CouldNotRemoveFromApps, L"Couldn't remove Mixbar from installed apps", L"无法从应用列表中删除")
MIXBAR_STR(CouldNotRemoveInstallFolder, L"Couldn't remove the install folder", L"无法删除安装文件夹")
MIXBAR_STR(CouldNotRemoveSettings, L"Couldn't remove settings and layouts", L"无法删除设置和布局")
// What went wrong: {0} is Couldn't install or Couldn't uninstall, {1} the step that went wrong, {2} what Windows says.
// The step says enough in English by itself.
MIXBAR_STR(ProblemAt, L"{1}", L"{0}　{1}")
MIXBAR_STR(ProblemAtBecause, L"{1}: {2}", L"{0}　{1}：{2}")
MIXBAR_STR(ProblemBecause, L"{0}: {1}", L"{0}　{1}")

// ---- The sample panels, for the check modes only

MIXBAR_STR(SampleSettings, L"Sample settings", L"示例设置")
MIXBAR_STR(SampleList, L"Sample list", L"示例列表")
MIXBAR_STR(SampleRecording, L"Sample recording", L"示例录制")
