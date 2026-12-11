# MixbarSetup.exe and the task that starts Mixbar elevated at sign-in, through the real window, the mouse and the UAC
# prompt. For a virtual machine (see desk.ps1) whose user is an administrator, as most are: signed in, they run without
# elevation and are asked before anything gets it. In parts, because some end with the session and some need somebody
# outside the machine:
#
#   check-install.ps1 -Bin <programs> -Out <folder> -Part <part> [-Setup <MixbarSetup.exe>] [-Want on|off] [-Tick]
#
#   install      the setup window from Downloads: the prompt declined once, then answered; then its button that starts Mixbar
#   apps         Settings > Apps shows Mixbar: name, version, icon, size
#   hand         --quit from this shell; Mixbar from Start, no prompt; from Start again while it runs, nothing new
#   front        ELEVATED: an elevated window in front, the wheel and a sector, the overlay
#   tray         ELEVATED: the tray's item for starting at sign-in set to -Want
#   update       the setup window over a running Mixbar: settings, layout and the choice kept, Mixbar running again
#   uninstall    ELEVATED: from Settings > Apps, which may itself ask for administrator rights and then starts the
#                uninstaller elevated; -Tick for also removing the settings and the layout
#   leave        panels open in an elevated Mixbar; -Want signout signs out, otherwise somebody restarts the machine
#   after        in the next session: -Want running or none
#
# Somebody outside: when <folder>\outside.txt appears, do what it says and delete it. "uac yes" or "uac no": answer the
# prompt with Yes or No; "start mixbar": press Win, type mixbar, press Enter; "look <name>": take a picture of the screen.
# ASCII only: Windows PowerShell reads a file without a byte order mark in the code page of the machine.
param(
    [Parameter(Mandatory)][string]$Bin,
    [Parameter(Mandatory)][string]$Out,
    [Parameter(Mandatory)][string]$Part,
    [string]$Setup = '',
    [string]$Want = '',
    [switch]$Tick
)
. "$PSScriptRoot\desk.ps1" -Bin $Bin -Out $Out
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Drawing
$UIA = [Windows.Automation.AutomationElement]
$Folder = "$env:ProgramFiles\Mixbar"
$Link = "$env:ProgramData\Microsoft\Windows\Start Menu\Programs\Mixbar.lnk"
$Entry = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\Mixbar'
$Me = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
function Words([int[]]$codes) { -join ($codes | ForEach-Object { [char]$_ }) }
# The tray's item, in English or in Chinese: Mixbar speaks the language Windows is displayed in, unless told otherwise.
$AtLogonSaid = @('Start at sign-in', (Words 0x767B, 0x5F55, 0x65F6, 0x542F, 0x52A8))
$AtLogon = 'Start at sign-in'

# ---- somebody outside, and what is seen of the machine

function Ask-Outside([string]$wish, [int]$seconds = 180) {
    Note "asks outside: $wish"
    [IO.File]::WriteAllText("$Out\outside.tmp", $wish)
    Move-Item "$Out\outside.tmp" "$Out\outside.txt" -Force
    if (-not (Wait-For { -not (Test-Path "$Out\outside.txt") } ($seconds * 1000))) { throw "nobody outside did: $wish" }
}
function Get-Task { try { $s = New-Object -ComObject Schedule.Service; $s.Connect(); $s.GetFolder('\').GetTask('Mixbar') } catch { $null } }
function Get-TaskXml { $t = Get-Task; if ($t) { [xml]($t.Xml -replace '^\s*<\?xml[^>]*\?>', '') } }
function Get-AtLogon { $x = Get-TaskXml; if (-not $x) { 'no task' } elseif ($x.Task.Triggers.LogonTrigger.Enabled -eq 'false') { 'off' } else { 'on' } }
function Get-Consent { @(Get-Process consent -ErrorAction SilentlyContinue).Count }
# Who started a process, with what, at which level. Windows does not tell a process that is not elevated the command line
# of one that is: then Mixbar's log says it (the line it writes when it has started).
function Describe([int]$id) {
    $p = Get-CimInstance Win32_Process -Filter "ProcessId = $id"
    $parent = Get-CimInstance Win32_Process -Filter "ProcessId = $($p.ParentProcessId)"
    "pid $id, $([Desk]::Elevation($id)); command line [$($p.CommandLine)]; started by $($parent.Name) ($($p.ParentProcessId))"
}
function Get-Started { @((Read-Shared "$MixbarData\mixbar.log") -split "`r?`n" | Where-Object { $_ -match 'started (with|without) full rights' })[-1] }
function Without-Arguments([int]$id) {
    $line = (Get-CimInstance Win32_Process -Filter "ProcessId = $id").CommandLine
    if (-not $line -and (Get-Started) -match 'command line (.*)$') { $line = $Matches[1] }
    $line = "$line".Trim()
    $line -eq "`"$Folder\mixbar.exe`"" -or $line -eq "$Folder\mixbar.exe"
}
function Is-Elevated([int]$id) {
    $e = [Desk]::Elevation($id)
    ($e -match '^elevated') -or ($e -match '^unknown' -and (Get-Started) -match 'started with full rights')
}
function Note-Log([int]$last = 12) { foreach ($line in @((Get-NewLog) -split "`n" | Select-Object -Last $last)) { if ($line) { Note "log: $line" } } }
# What the installer puts there, and what of it is there.
function Check-Installed([string]$version) {
    $files = @(Get-ChildItem $Folder -Force -ErrorAction SilentlyContinue | ForEach-Object { $_.Name } | Sort-Object)
    Check 'Program Files\Mixbar has mixbar.exe and MixbarSetup.exe, nothing else' (($files -join ' ') -eq 'mixbar.exe MixbarSetup.exe') ($files -join ' ')
    $target = if (Test-Path $Link) { (New-Object -ComObject WScript.Shell).CreateShortcut($Link).TargetPath } else { 'no link' }
    Check 'Start has Mixbar, for everybody, pointing at it' ($target -eq "$Folder\mixbar.exe") $target
    $e = Get-ItemProperty $Entry -ErrorAction SilentlyContinue
    $said = if ($e) { "$($e.DisplayName) | $($e.DisplayVersion) | $($e.DisplayIcon) | $($e.UninstallString) | $($e.InstallLocation) | $($e.EstimatedSize) KB | NoModify $($e.NoModify) NoRepair $($e.NoRepair) | $($e.InstallDate)" } else { 'no entry' }
    Check 'Settings > Apps has its entry: name, version, icon, size, uninstall; no modify, no repair' ($e -and $e.DisplayName -eq 'Mixbar' -and $e.DisplayVersion -eq $version -and $e.DisplayIcon -eq "$Folder\mixbar.exe,0" -and $e.UninstallString -eq "`"$Folder\MixbarSetup.exe`" --uninstall" -and $e.EstimatedSize -gt 100 -and $e.NoModify -eq 1 -and $e.NoRepair -eq 1) $said
    $x = Get-TaskXml
    if (-not $x) { Check 'the task Mixbar is there' $false ''; return }
    (Get-Task).Xml | Set-Content "$Out\task-xml.txt" -Encoding UTF8
    $t = $x.Task
    $s = $t.Settings
    $exec = $t.Actions.Exec
    $said = "user $($t.Principals.Principal.UserId), $($t.Principals.Principal.LogonType), $($t.Principals.Principal.RunLevel); logon trigger for $($t.Triggers.LogonTrigger.UserId) enabled $($t.Triggers.LogonTrigger.Enabled); priority $($s.Priority), limit $($s.ExecutionTimeLimit), $($s.MultipleInstancesPolicy), batteries $($s.DisallowStartIfOnBatteries)/$($s.StopIfGoingOnBatteries); [$($exec.Command)] in [$($exec.WorkingDirectory)] arguments [$($exec.Arguments)]"
    Check 'the task: this user, interactive, highest available, at their sign-in, priority 4, no limit, IgnoreNew, on batteries too, the installed exe in its folder, no arguments' (
        $t.Principals.Principal.UserId -eq $Me -and $t.Principals.Principal.LogonType -eq 'InteractiveToken' -and $t.Principals.Principal.RunLevel -eq 'HighestAvailable' -and
        ($t.Triggers.LogonTrigger.UserId -eq $Me -or $t.Triggers.LogonTrigger.UserId -eq "$env:USERDOMAIN\$env:USERNAME") -and $s.Priority -eq '4' -and $s.ExecutionTimeLimit -eq 'PT0S' -and $s.MultipleInstancesPolicy -eq 'IgnoreNew' -and
        $s.DisallowStartIfOnBatteries -eq 'false' -and $s.StopIfGoingOnBatteries -eq 'false' -and $exec.Command -eq "$Folder\mixbar.exe" -and
        $exec.WorkingDirectory -eq $Folder -and -not $exec.Arguments) $said
}
function Check-Gone {
    Check 'Program Files\Mixbar is gone, the uninstaller with it' (-not (Test-Path $Folder)) "$(@(Get-ChildItem $Folder -Force -ErrorAction SilentlyContinue).Name -join ' ')"
    Check 'the Start entry is gone' (-not (Test-Path $Link)) ''
    Check 'the entry in Settings > Apps is gone' (-not (Test-Path $Entry)) ''
    Check 'the task is gone' (-not (Get-Task)) ''
    Check 'Mixbar does not run' (-not (Get-Process mixbar -ErrorAction SilentlyContinue)) ''
}
# The installed Mixbar, started by the task: elevated, no arguments, its tray icon there.
function Check-Running([string]$how) {
    if (-not (Wait-For { Find-Mixbar } 60000)) { Check "$how, Mixbar runs" $false ''; return }
    Start-Sleep -Seconds 2
    $id = $script:mixbar.Id
    Check "$how, Mixbar runs elevated, without arguments, from Program Files" ((Is-Elevated $id) -and (Without-Arguments $id) -and [Desk]::ImageOf($id) -eq "$Folder\mixbar.exe") "$(Describe $id); log: $(Get-Started)"
    $tray = [Desk]::TrayIcon($script:hostWindow, 1)
    Check 'its tray icon is there' ($tray -match '^at ') $tray
}

# ---- the setup window: found by its class, its main button by the band of colour in the middle of the card

function Get-SetupWindow {
    foreach ($p in @(Get-Process | Where-Object { $_.ProcessName -like 'MixbarSetup*' })) {
        foreach ($w in [Desk]::Windows($p.Id, 'Mixbar.Ui')) { if ([Desk]::IsWindowVisible($w)) { return $w } }
    }
}
function Get-Setups { @(Get-Process | Where-Object { $_.ProcessName -like 'MixbarSetup*' }).Count }
# The card is 360 wide in a window 420 wide (its shadow round it). The main button is the first band in the middle of
# the card that differs from the card beside it and is at least 40 high.
function Find-Main {
    $w = Get-SetupWindow
    if (-not $w) { throw 'no setup window' }
    $r = [Desk]::RectOf($w)
    $s = $r[2] / 420.0
    [Desk]::Shot("$Out\scan.png", $r[0], $r[1], $r[2], $r[3])
    $b = New-Object Drawing.Bitmap "$Out\scan.png"
    try {
        $cx = [int]($r[2] / 2); $bx = [int](36 * $s); $tall = [int](40 * $s); $run = 0; $start = -1
        for ($y = [int](34 * $s); $y -lt $r[3] - 2; $y++) {
            $a = $b.GetPixel($cx, $y); $g = $b.GetPixel($bx, $y)
            if ([Math]::Abs($a.R - $g.R) + [Math]::Abs($a.G - $g.G) + [Math]::Abs($a.B - $g.B) -gt 30) { if ($start -lt 0) { $start = $y }; $run++ }
            elseif ($run -ge $tall) { break }
            else { $run = 0; $start = -1 }
        }
        if ($run -lt $tall) { throw 'no main button in the setup window' }
        @(($r[0] + $cx), ($r[1] + $start + [int]($run / 2)))
    } finally { $b.Dispose() }
}
# In front, as a person brings it there: a click on its title, where it can be dragged and nothing else happens.
# Under another window, its button on the taskbar.
function Get-Taskbar { $h = @([Desk]::Windows(0, 'Shell_TrayWnd'))[0]; if ($h) { $UIA::FromHandle($h) } }
function Get-FrontName { (Get-Process -Id ([Desk]::PidOf([Desk]::GetForegroundWindow())) -ErrorAction SilentlyContinue).Name }
# Search or Start open over everything (a first sign-in can leave the shell so): put away as a person would, with Esc.
function Close-ShellFlyout {
    $name = Get-FrontName
    if ($name -match '^(SearchHost|SearchApp|SearchUI|StartMenuExperienceHost|ShellExperienceHost)$') { Note "$name is in front: Esc"; [Desk]::Tap($VK.Esc); Start-Sleep -Milliseconds 800 }
}
function Front-Setup {
    $w = Get-SetupWindow
    if ([Desk]::GetForegroundWindow() -eq $w) { return }
    Close-ShellFlyout
    $r = [Desk]::RectOf($w); $s = $r[2] / 420.0
    $x = $r[0] + [int](150 * $s); $y = $r[1] + [int](50 * $s)
    if ([Desk]::At($x, $y) -eq $w) { Click-At $x $y }
    else {
        $bar = Get-Taskbar
        $button = if ($bar) { Find-Ui $bar { param($e) $e.Current.ControlType -eq [Windows.Automation.ControlType]::Button -and $e.Current.Name -match '^Mixbar' } 3000 }
        Note "the setup window is under another; its taskbar button: $(if ($button) { $button.Current.Name } else { 'not found' })"
        if ($button) { Click-Ui $button }
    }
    $null = Wait-For { [Desk]::GetForegroundWindow() -eq $w } 2000
}
function Click-Main { Front-Setup; $at = Find-Main; Note "the main button at $($at -join ',')"; Click-At $at[0] $at[1] }
# The switch of the card's one choice, at the right of its row (the first row under the title, in a window that shows
# nothing installed above it).
function Click-Choice { Front-Setup; $r = [Desk]::RectOf((Get-SetupWindow)); $s = $r[2] / 420.0; Click-At ($r[0] + [int](356 * $s)) ($r[1] + [int](90 * $s)) }
function Look-Setup([string]$name, [string]$shows) { Front-Setup; $r = [Desk]::RectOf((Get-SetupWindow)); Look $name $shows $r }
# The window asks for administrator rights: somebody outside answers, and the part that does the work ends. A window
# that is elevated already (Settings may start the uninstaller so) asks nobody.
function Answer([string]$answer) {
    $before = Get-Setups
    $high = [Desk]::Elevation([Desk]::PidOf((Get-SetupWindow))) -match '^elevated'
    Click-Main
    if ($high) { Check 'the window is elevated already: no prompt comes' (-not (Wait-For { Get-Consent } 6000)) '' }
    else { Ask-Outside "uac $answer" }
    if ($answer -eq 'yes') {
        Check 'the elevated part ran and ended' (Wait-For { (Get-Setups) -le 1 } 120000) "setups running: $(Get-Setups), before: $before"
    }
    Start-Sleep -Milliseconds 1500
}
function Open-Setup([string]$path) {
    $p = Start-Process $path -PassThru -WorkingDirectory (Split-Path $path)
    if (-not (Wait-For { Get-SetupWindow } 20000)) { throw "$path showed no window" }
    Start-Sleep -Milliseconds 800
    Note "setup window of $(Describe $p.Id)"
    $p
}

# ---- Settings > Apps, through UI Automation and the mouse

function Find-Ui($root, [scriptblock]$which, [int]$ms = 10000) {
    $script:found = $null
    $null = Wait-For {
        $script:found = @($root.FindAll([Windows.Automation.TreeScope]::Descendants, [Windows.Automation.Condition]::TrueCondition) | Where-Object { -not $_.Current.IsOffscreen -and (& $which $_) }) | Select-Object -Last 1
        [bool]$script:found
    } $ms
    $script:found
}
function Click-Ui($e) { $r = $e.Current.BoundingRectangle; Click-At ([int]($r.X + $r.Width / 2)) ([int]($r.Y + $r.Height / 2)) }
# What UI Automation sees under an element, for when something was not found.
function Dump-Ui($root, [string]$name) {
    $lines = @($root.FindAll([Windows.Automation.TreeScope]::Descendants, [Windows.Automation.Condition]::TrueCondition) | Select-Object -First 600 | ForEach-Object {
        "$($_.Current.ControlType.ProgrammaticName) | $($_.Current.Name) | $($_.Current.AutomationId) | $($_.Current.ClassName) | $($_.Current.BoundingRectangle) | offscreen $($_.Current.IsOffscreen)"
    })
    [IO.File]::WriteAllLines("$Out\uia-$name.txt", $lines)
    Look "uia-$name" "the screen when UI Automation was asked ($($lines.Count) elements in uia-$name.txt)"
}
function Open-Apps {
    Start-Process 'ms-settings:appsfeatures'
    $settings = $null
    $null = Wait-For { $script:settings = $UIA::RootElement.FindFirst([Windows.Automation.TreeScope]::Children, (New-Object Windows.Automation.PropertyCondition($UIA::NameProperty, 'Settings'))); [bool]$script:settings } 20000
    if (-not $script:settings) { throw 'Settings did not open' }
    Start-Sleep -Seconds 4
    Set-Front ([IntPtr]$script:settings.Current.NativeWindowHandle)
    # The list's own search box, not the one for settings.
    $box = Find-Ui $script:settings { param($e) $e.Current.ControlType -eq [Windows.Automation.ControlType]::Edit -and $e.Current.Name -match 'Search (apps|this list)' } 15000
    if (-not $box) { $box = Find-Ui $script:settings { param($e) $e.Current.ControlType -eq [Windows.Automation.ControlType]::Edit -and $e.Current.Name -notmatch 'setting' } 3000 }
    if (-not $box) { Dump-Ui $script:settings 'apps-page'; throw 'no search box in the list of apps' }
    Note "the search box: $($box.Current.Name) | $($box.Current.AutomationId)"
    Click-Ui $box
    [Desk]::Down($VK.Ctrl); [Desk]::Tap(0x41); [Desk]::Up($VK.Ctrl)  # what is in it already goes
    foreach ($k in 0x4D, 0x49, 0x58, 0x42, 0x41, 0x52) { [Desk]::Tap($k) }  # mixbar
    Start-Sleep -Seconds 3
    $script:app = Find-Ui $script:settings { param($e) $e.Current.Name -match '^Mixbar' -and $e.Current.ControlType -ne [Windows.Automation.ControlType]::Edit } 15000
    if (-not $script:app) { Dump-Ui $script:settings 'apps-list'; throw 'Mixbar is not in the list of apps' }
    $script:settings
}
function Close-Apps { if ($script:settings) { [Desk]::PostMessageW([IntPtr]$script:settings.Current.NativeWindowHandle, 0x10, [IntPtr]::Zero, [IntPtr]::Zero) | Out-Null } }

try {
    Note "$([Environment]::OSVersion.Version), $env:USERNAME ($Me), this check $([Desk]::Elevation($PID)), part $Part"
    switch ($Part) {
        'install' {
            $data = Test-Path $MixbarData
            $copy = "$env:USERPROFILE\Downloads\MixbarSetup.exe"
            Copy-Item $Setup $copy -Force
            $window = Open-Setup $copy
            Look-Setup 'install-window' 'the setup window: Mixbar and its version, start at sign-in on, the button Install'
            Answer 'no'
            foreach ($line in @((Read-Shared "$env:TEMP\MixbarSetup.log") -split "`r?`n" | Where-Object { $_ } | Select-Object -Last 3)) { Note "setup log: $line" }
            Check 'declined: the window stays, alone, no message box' ((Get-Setups) -eq 1 -and (Get-SetupWindow) -and -not @([Desk]::Windows($window.Id, '#32770')).Count) "setups $(Get-Setups)"
            # The window asks for the front back (its log says whether Windows let it); a flyout of the shell can keep it.
            Note "in front after the prompt: $(if ([Desk]::GetForegroundWindow() -eq (Get-SetupWindow)) { 'the setup window' } else { Get-Front })"
            Look-Setup 'install-declined' 'one line under the button: needs administrator rights; no message box'
            Check 'nothing was installed' (-not (Test-Path $Folder) -and -not (Get-Task)) ''
            Answer 'yes'
            Look-Setup 'install-done' 'the button Start Mixbar, and Installed under it'
            Check-Installed ((Get-ItemProperty $Entry -ErrorAction SilentlyContinue).DisplayVersion)
            Check 'installing left the user data alone' ((Test-Path $MixbarData) -eq $data) "there before: $data"
            Check 'Mixbar does not run yet' (-not (Get-Process mixbar -ErrorAction SilentlyContinue)) ''
            $consents = 0
            Click-Main
            $null = Wait-For { if (Get-Consent) { $script:consents++ }; Find-Mixbar } 30000
            Check-Running 'from the setup window'
            Check 'no prompt came for it' ($consents -eq 0) ''
            Check 'the setup window went' (Wait-For { -not (Get-SetupWindow) } 5000) ''
            Note-Log 8
        }
        'apps' {
            $null = Open-Apps
            Start-Sleep -Seconds 1
            Look 'apps-entry' 'Settings > Apps: Mixbar with its icon, version and size'
            Note "list entry: $($script:app.Current.Name)"
            Close-Apps
        }
        'hand' {
            if (-not (Find-Mixbar)) { throw 'Mixbar does not run' }
            $was = $script:mixbar.Id
            Note "running: $(Describe $was)"
            & "$Folder\mixbar.exe" --quit | Out-Null
            Check 'mixbar.exe --quit from a shell that is not elevated ends the elevated one' (Wait-For { -not (Get-Process -Id $was -ErrorAction SilentlyContinue) } 10000) ''
            $null = Get-NewLog
            $consents = 0
            Ask-Outside 'start mixbar'
            $null = Wait-For { if (Get-Consent) { $script:consents++ }; Find-Mixbar } 30000
            Check-Running 'from Start'
            Check 'no prompt came for it' ($consents -eq 0) ''
            Look 'from-start' 'the desktop; no prompt, no message'
            Note-Log 6
            $first = $script:mixbar.Id
            $windows = @([Desk]::Windows(0, '') | Where-Object { [Desk]::IsWindowVisible($_) }).Count
            Ask-Outside 'start mixbar'
            Start-Sleep -Seconds 8
            $all = @(Get-Process mixbar -ErrorAction SilentlyContinue)
            $boxes = @($all | ForEach-Object { [Desk]::Windows($_.Id, '#32770') } | Where-Object { [Desk]::IsWindowVisible($_) })
            Check 'from Start again while it runs: still the one Mixbar, no box' ($all.Count -eq 1 -and $all[0].Id -eq $first -and -not $boxes.Count) "mixbar $($all.Id -join ','), boxes $($boxes.Count)"
            Note "visible windows before $windows, after $(@([Desk]::Windows(0, '') | Where-Object { [Desk]::IsWindowVisible($_) }).Count)"
            Look 'from-start-again' 'the same desktop: nothing new'
            Note-Log 6
        }
        'front' {
            Check 'this part runs elevated' $Elevated ([Desk]::Elevation($PID))
            if (-not (Find-Mixbar)) { throw 'Mixbar does not run' }
            Note "Mixbar: $(Describe $script:mixbar.Id)"
            $null = New-Item -ItemType Directory -Force $Tones
            Add-Type -TypeDefinition ([IO.File]::ReadAllText("$PSScriptRoot\program.cs")) -ReferencedAssemblies System.Windows.Forms, System.Drawing -OutputAssembly "$Tones\admin.exe" -OutputType WindowsApplication
            $admin = Start-Process "$Tones\admin.exe" "--text `"$Out\admin.txt`" --at 900,250 --title Administrator" -PassThru
            $null = Wait-For { Test-Path "$Out\admin.txt" } 15000
            $admin.Refresh()
            Set-Front $admin.MainWindowHandle
            $front = { [Desk]::GetForegroundWindow() -eq $admin.MainWindowHandle }
            Check 'an elevated window is in front' ((& $front) -and ([Desk]::Elevation($admin.Id) -match '^elevated')) "$(Get-Front); $([Desk]::Elevation($admin.Id))"
            foreach ($k in 0x41, 0x42) { [Desk]::Tap($k) }
            Check 'what is typed goes to it' ((Get-Typed 'admin') -eq 'ab') (Get-Typed 'admin')
            $was = [Sound]::Defaults()[0]
            Hold-Wheel
            Check 'Win+Shift+Z opens the wheel over it' (Test-Wheel) (Get-Front)
            Steer 0
            Look 'front-wheel' 'the wheel over the window Administrator, the sector at the top chosen'
            Release-Wheel
            $null = Wait-For { [Sound]::Defaults()[0] -ne $was } 3000
            Check 'letting go runs the sector: another output' ([Sound]::Defaults()[0] -ne $was) "$was -> $([Sound]::Defaults()[0])"
            Check 'the wheel closes, the window keeps the front' ((Wait-For { -not (Test-Wheel) } 2000) -and (& $front)) (Get-Front)
            [Desk]::Tap(0x43)
            Check 'the next key goes to it, and no Z did' ((Get-Typed 'admin') -eq 'abc') (Get-Typed 'admin')
            Check 'Win+Shift+X opens the overlay over it' (Show-Overlay) ''
            Look 'front-overlay' 'the overlay over the window Administrator'
            Check 'Esc puts it away, and the window has the keyboard again' ((Hide-Overlay) -and (& $front)) (Get-Front)
            [Desk]::Tap(0x31)
            Check 'what is typed next arrives there' ((Get-Typed 'admin') -eq 'abc1') (Get-Typed 'admin')
            Check 'no key is held' (-not (Get-KeysDown)) (Get-KeysDown)
            Stop-Process -Id $admin.Id -Force
        }
        'tray' {
            Check 'this part runs elevated' $Elevated ([Desk]::Elevation($PID))
            # Signing in may not have started it (the item was off): then it is started from Start's file.
            if (-not (Find-Mixbar)) { Start-Process "$Folder\mixbar.exe"; $null = Wait-For { Find-Mixbar } 30000; Start-Sleep -Seconds 2 }
            if (-not (Find-Mixbar)) { throw 'Mixbar does not run' }
            $before = Get-AtLogon
            $script:menu = [IntPtr]::Zero
            # The icon may be among the hidden ones. Windows 10 says so, and gives the place of the button that shows them:
            # that is pressed, and the icon asked for again. Windows 11 does not say so: the second time its button
            # "Show Hidden Icons" is pressed first.
            for ($try = 1; $try -le 2 -and $script:menu -eq [IntPtr]::Zero; $try++) {
                if ($try -eq 2) {
                    $bar = Get-Taskbar
                    $chevron = if ($bar) { Find-Ui $bar { param($e) $e.Current.Name -match 'hidden icons' } 5000 }
                    Note "the button for the hidden icons: $(if ($chevron) { $chevron.Current.Name } else { 'not found' })"
                    if ($chevron) { Click-Ui $chevron; Start-Sleep -Milliseconds 1500 }
                }
                $tray = [Desk]::TrayIcon($script:hostWindow, 1)
                Note "signing in starts it: $before; the icon $tray"
                if ($tray -match 'in the overflow' -and $tray -match '^at (-?\d+),(-?\d+) (\d+)x(\d+)') {
                    Click-At ([int]$Matches[1] + [int]([int]$Matches[3] / 2)) ([int]$Matches[2] + [int]([int]$Matches[4] / 2))
                    Start-Sleep -Milliseconds 1500
                    $tray = [Desk]::TrayIcon($script:hostWindow, 1)
                    Note "the hidden icons shown; the icon $tray"
                }
                if ($tray -notmatch '^at (-?\d+),(-?\d+) (\d+)x(\d+)') { continue }
                $x = [int]$Matches[1] + [int]([int]$Matches[3] / 2); $y = [int]$Matches[2] + [int]([int]$Matches[4] / 2)
                [Desk]::MoveTo($x, $y); Start-Sleep -Milliseconds 300
                [Desk]::RightButton($true); Start-Sleep -Milliseconds 50; [Desk]::RightButton($false)
                # Its own menu window: other programs keep hidden ones of the same class about. UI Automation sees
                # nothing inside it, so the menu is read from the window itself.
                $null = Wait-For {
                    $script:menu = @([Desk]::Windows($script:mixbar.Id, '#32768') | Where-Object { [Desk]::IsWindowVisible($_) })[0]
                    if (-not $script:menu) { $script:menu = [IntPtr]::Zero }
                    $script:menu -ne [IntPtr]::Zero
                } 3000
                if ($script:menu -eq [IntPtr]::Zero) { Look "tray-try-$try" 'what a right click on the tray icon brought'; [Desk]::Tap($VK.Esc) }
            }
            if ($script:menu -eq [IntPtr]::Zero) { throw 'no menu came from the tray icon' }
            Start-Sleep -Milliseconds 400
            $items = @([Desk]::MenuItems($script:menu))
            Note "the menu: $($items -join ' / ')"
            Look 'tray-menu' "the tray menu with $AtLogon $(if ($before -eq 'on') { 'checked' } else { 'not checked' })"
            $line = @($items | Where-Object { $AtLogonSaid -contains ($_ -split '\|')[0] })[0]
            if (-not $line) { throw "the menu has no $AtLogon" }
            $parts = $line -split '\|'
            $state = [int]$parts[1]
            $box = @($parts[2] -split ',' | ForEach-Object { [int]$_ })
            Check 'the item is there and can be chosen' (($state -band 3) -eq 0) "state $state"
            Check 'its tick says what the task says' ((($state -band 8) -ne 0) -eq ($before -eq 'on')) "state $state, task $before"
            if (($Want -eq 'on') -ne ($before -eq 'on')) { Click-At ($box[0] + [int]($box[2] / 2)) ($box[1] + [int]($box[3] / 2)) } else { [Desk]::Tap($VK.Esc) }
            Start-Sleep -Seconds 2
            $now = Get-AtLogon
            Check "signing in starts it: $now, as chosen" ($now -eq $Want) "before $before"
            Check 'and the task is otherwise the same' ((Get-TaskXml).Task.Actions.Exec.Command -eq "$Folder\mixbar.exe") ''
            Note-Log 4
        }
        'update' {
            if (-not (Find-Mixbar)) { Start-Process "$Folder\mixbar.exe"; $null = Wait-For { Find-Mixbar } 30000 }
            if (-not (Find-Mixbar)) { throw 'Mixbar does not run' }
            $was = $script:mixbar.Id
            $choice = Get-AtLogon
            $version = (Get-ItemProperty $Entry).DisplayVersion
            [IO.File]::WriteAllText("$MixbarData\mine.txt", 'left here by the check')
            $kept = @{}
            foreach ($f in Get-ChildItem $MixbarData -File -Filter *.json) { $kept[$f.Name] = (Read-Shared $f.FullName) }
            Note "before: $version, Mixbar $(Describe $was), signing in starts it: $choice; data $(@($kept.Keys) -join ' ')"
            $copy = "$env:USERPROFILE\Downloads\MixbarSetup.exe"
            Copy-Item $Setup $copy -Force
            $null = Open-Setup $copy
            Look-Setup 'update-window' "the button Update, Installed $version above it, start at sign-in $choice"
            Answer 'yes'
            Look-Setup 'update-done' 'the button Done, and Updated under it'
            $new = (Get-ItemProperty $Entry).DisplayVersion
            Check-Installed $new
            Check 'the version is the new one' ($new -ne $version) "$version -> $new"
            Check 'the choice is kept' ((Get-AtLogon) -eq $choice) "$choice -> $(Get-AtLogon)"
            Check 'the Mixbar that ran was ended' (-not (Get-Process -Id $was -ErrorAction SilentlyContinue)) ''
            Check-Running 'after the update'
            Check 'it is another process' ($script:mixbar.Id -ne $was) ''
            Check 'a file of the user in its data stays' ((Read-Shared "$MixbarData\mine.txt") -eq 'left here by the check') ''
            foreach ($name in $kept.Keys) {
                $now = Read-Shared "$MixbarData\$name"
                if ($name -eq 'state.json') {
                    $a = ($kept[$name] | ConvertFrom-Json).overlay; $b = ($now | ConvertFrom-Json).overlay
                    Check 'the layout is kept' ((($a.open | Sort-Object) -join ' ') -eq (($b.open | Sort-Object) -join ' ') -and ($a.places | ConvertTo-Json -Depth 6 -Compress) -eq ($b.places | ConvertTo-Json -Depth 6 -Compress)) "open: $($b.open -join ' ')"
                } else {
                    Check "$name is kept" ($now -eq $kept[$name]) ''
                }
            }
            Click-Main
            Check 'the button closes the window' (Wait-For { -not (Get-SetupWindow) } 5000) ''
            Note-Log 8
        }
        'uninstall' {
            $music = [Environment]::GetFolderPath('MyMusic')
            $replay = "$music\Mixbar\Mixbar 2026-12-10 08.00.00.wav"
            $null = New-Item -ItemType Directory -Force (Split-Path $replay)
            [IO.File]::WriteAllText($replay, 'a saved replay')
            $null = New-Item -ItemType Directory -Force $MixbarData
            $running = Find-Mixbar
            Note "Mixbar running: $running; data: $(@(Get-ChildItem $MixbarData -Name) -join ' ')"
            $null = Open-Apps
            Look 'uninstall-apps' 'Settings > Apps, Mixbar found'
            # Windows 11: the button with three dots beside it, then Uninstall. Windows 10: the entry itself opens.
            $item = $script:app
            $walker = [Windows.Automation.TreeWalker]::ControlViewWalker
            $more = $null
            $up = $item
            for ($level = 0; $level -lt 3 -and $up -and -not $more; $level++) {
                $more = @($up.FindAll([Windows.Automation.TreeScope]::Descendants, (New-Object Windows.Automation.PropertyCondition($UIA::ControlTypeProperty, [Windows.Automation.ControlType]::Button))) | Where-Object { $_.Current.Name -match 'More' -and -not $_.Current.IsOffscreen })[0]
                $up = $walker.GetParent($up)
            }
            if ($more) { Note "the button $($more.Current.Name)"; Click-Ui $more } else { Note 'the entry itself'; Click-Ui $item }
            Start-Sleep -Seconds 2
            $clicked = @()
            $started = { (Get-SetupWindow) -or (Get-Consent) }
            for ($i = 0; $i -lt 4 -and -not (& $started); $i++) {
                $u = Find-Ui $script:settings { param($e) $e.Current.Name -eq 'Uninstall' -and $e.Current.IsEnabled -and $clicked -notcontains "$($e.Current.BoundingRectangle)" } 6000
                if (-not $u) { break }
                $modify = Find-Ui $script:settings { param($e) $e.Current.Name -eq 'Modify' } 500
                Look "uninstall-step-$i" "Settings: $($u.Current.ControlType.ProgrammaticName) Uninstall; Modify $(if ($modify) { "there, enabled $($modify.Current.IsEnabled)" } else { 'not there' })"
                $clicked += "$($u.Current.BoundingRectangle)"
                Click-Ui $u
                $null = Wait-For $started 4000
            }
            $null = Wait-For $started 20000
            # Settings may ask for administrator rights itself before it starts the uninstaller: then that is answered.
            if (Get-Consent) { Note 'Settings asks for administrator rights before the uninstaller starts'; Ask-Outside 'uac yes' }
            if (-not (Wait-For { Get-SetupWindow } 20000)) { throw 'Settings did not start the uninstaller' }
            Start-Sleep -Milliseconds 800
            $copy = Get-Process -Id ([Desk]::PidOf((Get-SetupWindow)))
            $image = [Desk]::ImageOf($copy.Id)
            Note "the uninstaller: $(Describe $copy.Id), from $image"
            Check 'it runs from a copy outside Program Files' ($image -and $image -notlike "$Folder\*") $image
            if ([Desk]::Elevation($copy.Id) -match '^elevated') {
                if (-not $Elevated) { throw 'the uninstall window is elevated: this part has to run elevated to reach it' }
                $holder = Split-Path $image
                $sddl = (Get-Acl $holder).Sddl
                Check 'elevated, the copy is in a folder of its own in Windows\Temp that only SYSTEM and administrators can write to' ($holder -like "$env:SystemRoot\Temp\Mixbar-{*}" -and $sddl -match 'D:P\(A;OICI;FA;;;SY\)\(A;OICI;FA;;;BA\)\(A;OICI;0x1200a9;;;BU\)$') "$holder $sddl"
            }
            Look-Setup 'uninstall-window' 'the uninstall window: also remove settings and layout off, the button Uninstall'
            if ($Tick) { Click-Choice; Start-Sleep -Milliseconds 500; Look-Setup 'uninstall-ticked' 'also remove settings and layout on' }
            Answer 'yes'
            Look-Setup 'uninstall-done' 'the button Done, and Uninstalled under it'
            Check-Gone
            if ($Tick) { Check 'the settings and the layout went, as asked' (-not (Test-Path $MixbarData)) "$(@(Get-ChildItem $MixbarData -Name -ErrorAction SilentlyContinue) -join ' ')" }
            else { Check 'the settings and the layout stay' (Test-Path $MixbarData) "$(@(Get-ChildItem $MixbarData -Name -ErrorAction SilentlyContinue) -join ' ')" }
            Check 'the saved replay stays' ((Get-Content $replay -Raw) -eq 'a saved replay') ''
            $pending = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager' -ErrorAction SilentlyContinue).PendingFileRenameOperations
            Note "removed at the next restart: $(@($pending | Where-Object { $_ -match 'Mixbar' }) -join ' ')"
            Click-Main
            Check 'the button closes the window' (Wait-For { -not (Get-SetupWindow) } 5000) ''
            Close-Apps
            Remove-Item (Split-Path $replay) -Recurse -Force
        }
        'leave' {
            if (Find-Mixbar) { & "$Folder\mixbar.exe" --quit | Out-Null; $null = Wait-For { -not (Get-Process mixbar -ErrorAction SilentlyContinue) } 10000 }
            Set-Panels @('volume', 'who') @{ volume = 100, 60, 560, 400; who = 680, 60, 440, 420 }
            Remove-Item "$MixbarData\mixbar.log" -ErrorAction SilentlyContinue
            Start-Process "$Folder\mixbar.exe"
            Check-Running 'started by hand'
            Start-Sleep -Seconds 2
            $log = Get-NewLog
            Check 'the two panels are open in it' ($log -match 'panel volume starts; it was open' -and $log -match 'panel who starts; it was open') ''
            Say "$wrong wrong"
            if ($Want -eq 'signout') { shutdown /l; Start-Sleep -Seconds 60; Say 'WRONG the session did not end' }
            return
        }
        'after' {
            if ($Want -eq 'none') {
                Start-Sleep -Seconds 40
                Check 'signing in did not start Mixbar' (-not (Get-Process mixbar -ErrorAction SilentlyContinue)) "$(@(Get-Process mixbar -ErrorAction SilentlyContinue | ForEach-Object { Describe $_.Id }) -join '; ')"
                break
            }
            Check-Running 'after signing in'
            $log = Get-NewLog
            foreach ($line in @($log -split "`n" | Select-Object -Last 10)) { if ($line) { Note "log: $line" } }
            Check 'the panels that were open are open again' ($log -match 'panel volume starts; it was open' -and $log -match 'panel who starts; it was open') ''
            Look 'after-signin' 'the desktop after signing in, Mixbar in the tray'
        }
        default { throw "no part $Part" }
    }
} catch {
    Check "the script came to its end: $_ at line $($_.InvocationInfo.ScriptLineNumber)" $false ''
}
Close-Apps
Say "$wrong wrong"
