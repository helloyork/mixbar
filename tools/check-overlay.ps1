# Checks the overlay, the panel of the programs' volumes and that of the player as they are used, on the real sound
# stack, with programs of its own.
#
#   tools\check-overlay.ps1 -Work D:\tmp\mixbar-overlay
#
# Mixbar runs on a hidden desktop with its own data folder and with --sessions-under, so that it sees the sound of
# copies of tone.exe only, 60 dB below full scale. Its windows get the messages that the mouse and the keyboard hook
# would send; nothing is pressed or moved on the user's desktop. After each step volumes and mutes are read back
# from Core Audio by sessions.exe. The sessions of everybody else, the output devices and the master volume are
# listed before and after.
#
# --sessions-under does not cover two things in the panels, and nothing here may touch them: the first slider of the
# volume panel is the real master volume, and a click on a row of the output panel switches the real device. So the
# output panel stays closed, and every point in the volume panel goes through RowPoint, which refuses when the panel
# is not where this script expects it.
#
# Windows gives no window of a hidden desktop the focus. So no program is in front for the panel, and none is first in
# its list; that is left to the unit tests.
#
# The player is tools\player, without a window or a sound. Windows only lists players of the desktop in use, so it runs
# there, and the keyboard's media keys may reach it meanwhile. settings.json names it as the one to control, so that
# Mixbar sends nothing to any other.
#
# Prints a line for each step and ends with the number of steps that went wrong. Pictures of the overlay are in
# <Work>\*.png.
param(
    [Parameter(Mandatory)][string]$Work,
    [string]$Bin = '',  # build\x64\bin\Release of this checkout
    [switch]$Inner
)
$ErrorActionPreference = 'Stop'
if (-not $Bin) { $Bin = Join-Path $PSScriptRoot '..\build\x64\bin\Release' }
$Bin = (Resolve-Path -LiteralPath $Bin).Path
. "$PSScriptRoot\sound-watch.ps1"
$heard = Get-Sound  # both here and on the hidden desktop: what Mixbar must leave alone

if (-not $Inner) {
    New-Item -ItemType Directory -Force "$Work\tones", "$Work\data" | Out-Null
    $Work = (Resolve-Path -LiteralPath $Work).Path
    $tones = "$Work\tones"
    foreach ($name in 'game', 'music', 'chat', 'late') { Copy-Item "$Bin\tone.exe" "$tones\$name.exe" -Force }
    foreach ($old in 'result.txt', 'data\state.json', 'data\mixbar.log') { if (Test-Path "$Work\$old") { Remove-Item "$Work\$old" } }
    # Who else has sound: device, process, mute, volume. Not the peak, which is their business.
    function Others {
        & "$Bin\sessions.exe" | Where-Object { $_ -notlike "*$tones*" } | ForEach-Object { $_ -replace '  (playing|-      )  peak \S+', '' }
        & "$Bin\probe.exe" outputs
        & "$Bin\probe.exe" volume watch 1 | Select-Object -Last 1 | ForEach-Object { $_ -replace '^\s*\S+ ms\s+', '' }
    }
    $before = @(Others)
    $player = Start-Process "$Bin\player.exe" "--id Mixbar.Test.Overlay --log `"$Work\player.log`" --seconds 230 --title Nocturne --duration 600000 --position 30000" -PassThru -WindowStyle Hidden
    & "$PSScriptRoot\run-hidden.ps1" -Exe powershell.exe -Seconds 240 -WorkingDirectory $Work `
        -Arguments "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Work `"$Work`" -Bin `"$Bin`" -Inner"
    if (-not $player.HasExited) { Stop-Process -Id $player.Id -Force }
    $after = @(Others)
    $changed = @(Compare-Object $before $after)
    if ($changed) { "`nEverybody else, differences (programs that came or went, or were changed by somebody):"; $changed | ForEach-Object { "$($_.SideIndicator) $($_.InputObject)" } }
    else { "`nEverybody else, the devices and the master volume: $($before.Count) lines, identical.`n" }
    Get-Content -LiteralPath "$Work\result.txt" -Encoding utf8
    Show-Sound $heard
    return
}

# ---------------------------------------------------------------- on the hidden desktop

Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;
public static class Win {
    [StructLayout(LayoutKind.Sequential)] struct RECT { public int l, t, r, b; }
    [StructLayout(LayoutKind.Sequential)] struct POINT { public int x, y; }
    delegate bool EnumProc(IntPtr h, IntPtr p);
    [DllImport("user32")] static extern bool EnumDesktopWindows(IntPtr d, EnumProc f, IntPtr p);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32")] static extern bool ClientToScreen(IntPtr h, ref POINT p);
    [DllImport("user32")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c);
    public static void Aware() { SetThreadDpiAwarenessContext((IntPtr)(-4)); }
    // The overlay and the notices have the same class; the overlay is as high as the screen.
    public static IntPtr Find(int pid, string cls, int height) {
        IntPtr found = IntPtr.Zero;
        EnumDesktopWindows(IntPtr.Zero, (h, p) => {
            int owner; GetWindowThreadProcessId(h, out owner);
            var s = new StringBuilder(256); GetClassNameW(h, s, 256);
            RECT r; GetWindowRect(h, out r);
            if (owner == pid && s.ToString() == cls && r.b - r.t >= height) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    public static void Shot(IntPtr h, string path) {
        Aware();
        RECT r; GetWindowRect(h, out r);
        using (var bmp = new Bitmap(r.r - r.l, r.b - r.t, PixelFormat.Format32bppRgb)) {
            using (var g = Graphics.FromImage(bmp)) {
                IntPtr dc = g.GetHdc();
                PrintWindow(h, dc, 2);
                g.ReleaseHdc(dc);
            }
            bmp.Save(path, ImageFormat.Png);
        }
    }
    static IntPtr At(int x, int y) { return (IntPtr)((y << 16) | (x & 0xFFFF)); }
    // Client pixels. The answer comes back when the window has dealt with it.
    public static void Move(IntPtr h, int x, int y, bool held) { SendMessageW(h, 0x200, (IntPtr)(held ? 1 : 0), At(x, y)); }
    public static void Down(IntPtr h, int x, int y) { SendMessageW(h, 0x201, (IntPtr)1, At(x, y)); }
    public static void Up(IntPtr h, int x, int y) { SendMessageW(h, 0x202, IntPtr.Zero, At(x, y)); }
    public static void Wheel(IntPtr h, int x, int y, int notches) {
        Aware();
        var p = new POINT { x = x, y = y };
        ClientToScreen(h, ref p);
        SendMessageW(h, 0x20A, (IntPtr)((notches * 120) << 16), At(p.x, p.y));
    }
}
'@
[Win]::Aware()

$tones = "$Work\tones"
$data = "$Work\data"
$script:wrong = 0
$script:read = 0
$script:tone = @{}
function Say([string]$line) { Add-Content -LiteralPath "$Work\result.txt" -Value $line -Encoding utf8 }
function Check([string]$what, $ok, [string]$saw = '') {
    Assert-Sound $heard
    if (-not $ok) { $script:wrong++ }
    Say ("{0,-5} {1}{2}" -f $(if ($ok) { 'ok' } else { 'WRONG' }), $what, $(if ($saw) { "   [$saw]" }))
}

# ---- sound

function Start-Tone([string]$name, [string]$arguments = '', [string]$key = $name) {
    $out = "$Work\$key.out"
    $p = Start-Process "$tones\$name.exe" "--seconds 230 $arguments" -PassThru -WindowStyle Hidden -RedirectStandardOutput $out
    $want = 1 + [int]($arguments -match 'window')
    for ($i = 0; $i -lt 200 -and @(Get-Content $out).Count -lt $want; ++$i) { Start-Sleep -Milliseconds 20 }
    $info = @{}
    foreach ($line in Get-Content $out) { $k, $v = $line -split ' '; $info[$k] = $v }
    $script:tone[$key] = $info
}
function Set-Tone([string]$key, [string]$to) { & "$Bin\sessions.exe" --under $tones --set $script:tone[$key].pid $to | Out-Null }
# "0.400", "0.400 MUTED" or "gone", from Core Audio.
function Get-Tone([string]$key) {
    $row = @(& "$Bin\sessions.exe" | Where-Object { $_ -like "*$tones*" -and $_ -match "pid $($script:tone[$key].pid) " })
    if (-not $row) { return 'gone' }
    $volume = [regex]::Match($row[0], 'volume (\S+)').Groups[1].Value
    if ($row[0] -match 'MUTED') { "$volume MUTED" } else { $volume }
}
# Waits for what is expected, then makes sure that it stays.
function Expect([string]$what, [hashtable]$want) {
    $look = { $now = [ordered]@{}; foreach ($key in $want.Keys | Sort-Object) { $now[$key] = Get-Tone $key }; $now }
    $differs = { param($now) @($want.Keys | Where-Object { $now[$_] -ne $want[$_] }) }
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do { $now = & $look; $bad = & $differs $now; if ($bad) { Start-Sleep -Milliseconds 30 } } while ($bad -and $clock.ElapsedMilliseconds -lt 4000)
    if (-not $bad) { Start-Sleep -Milliseconds 300; $now = & $look; $bad = & $differs $now }
    Check $what (-not $bad) ((($now.Keys | ForEach-Object { "$_ $($now[$_])" }) -join ', ') + $(if ($bad) { '; expected ' + (($bad | ForEach-Object { "$_ $($want[$_])" }) -join ', ') }))
}

# ---- Mixbar

# The new lines of the log.
function LogSince {
    $stream = [IO.File]::Open("$data\mixbar.log", 'Open', 'Read', 'ReadWrite, Delete')
    $reader = New-Object IO.StreamReader($stream, [Text.Encoding]::UTF8)
    $lines = @($reader.ReadToEnd() -split "`r?`n" | Where-Object { $_ })
    $reader.Close()
    $new = @($lines | Select-Object -Skip $script:read)
    $script:read = $lines.Count
    $new -join "`n"
}
function Start-Mixbar {
    Assert-Sound $heard
    $script:mixbar = Start-Guarded "$Bin\mixbar.exe" "--data `"$data`" --sessions-under `"$tones`" --screen 1920x1080@96" "$data\mixbar.log"
    for ($i = 0; $i -lt 400 -and -not $script:mixbar.HasExited; ++$i) {
        $script:hostWindow = [Win]::Find($script:mixbar.Id, 'Mixbar.Host', 0)
        if ($script:hostWindow -ne [IntPtr]::Zero) { Start-Sleep -Milliseconds 800; return }
        Start-Sleep -Milliseconds 25
    }
    throw 'Mixbar did not start'
}
function Stop-Mixbar {
    [void][Win]::PostMessageW($script:hostWindow, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    $script:mixbar.WaitForExit(8000)
}
function Overlay { [Win]::Find($script:mixbar.Id, 'Mixbar.Ui', 1080) }
function Seen { $h = Overlay; $h -ne [IntPtr]::Zero -and [Win]::IsWindowVisible($h) }
# What the keyboard hook sends (kMsgHook in src\app\main.cpp, wheel::Event): 1 the wheel opens, 2 a sector is chosen,
# 3 let go, 5 the overlay's hotkey, 6 Esc.
function Hook([int]$event, [IntPtr]$param = [IntPtr]::Zero) { Assert-Sound $heard; [void][Win]::PostMessageW($script:hostWindow, 0x8000 + 10, [IntPtr]$event, $param); Start-Sleep -Milliseconds 500 }
function GameWindow { [IntPtr][Convert]::ToInt64($script:tone.game.window, 16) }
# Until the changes of the last action are in the file.
function State { Start-Sleep -Milliseconds 800; ([IO.File]::ReadAllText("$data\state.json") | ConvertFrom-Json).overlay }
function Place([string]$id) {
    $p = (State).screens[0].panels | Where-Object { $_.id -eq $id }
    "$($p.x),$($p.y) $($p.w)x$($p.h) $(if ($p.collapsed) { 'folded' } else { 'open' })"
}

# ---- the mouse. The screen is at 96 dpi, so these are pixels and DIPs.

$panelAt = '76,12 380x460 open'
$px = 76; $py = 12
function Click([int]$x, [int]$y) { Assert-Sound $heard; $h = Overlay; [Win]::Move($h, $x, $y, $false); [Win]::Down($h, $x, $y); [Win]::Up($h, $x, $y); Start-Sleep -Milliseconds 500 }
# The pointer beside everything, so that the rows may move.
function Leave { [Win]::Move((Overlay), 1500, 900, $false); Start-Sleep -Milliseconds 600 }
# The pointer on a row, to stay there. After a move Windows says at once that the pointer has left, because the real one
# is somewhere else. A wheel that does not turn says where the pointer is, and Windows has nothing to add.
function Rest([int]$row) {
    $at = RowPoint $row 'name'
    [Win]::Move((Overlay), $at[0], $at[1], $false); Start-Sleep -Milliseconds 200
    [Win]::Wheel((Overlay), $at[0], $at[1], 0); Start-Sleep -Milliseconds 200
}
# A point in the n-th program's row. The master volume is above the first: see the top of this file.
function RowPoint([int]$row, [string]$part, [double]$value = 0) {
    if ($row -lt 1 -or $row -gt 6) { throw "there is no row $row" }
    if (-not (Seen)) { throw 'the overlay is not there' }
    $saved = ([IO.File]::ReadAllText("$data\state.json") | ConvertFrom-Json).overlay
    $p = $saved.screens[0].panels | Where-Object { $_.id -eq 'volume' }
    if ("$($p.x),$($p.y) $($p.w)x$($p.h)" -ne '76,12 380x460' -or $p.collapsed -or ($saved.open -contains 'output')) { throw 'the panels are not where they should be' }
    $top = $py + 125 + 54 * ($row - 1)
    switch ($part) {
        'name' { return @(($px + 120), ($top + 14)) }
        'slider' { return @([int][Math]::Round($px + 61 + 258 * $value), ($top + 36)) }  # 264 wide, with a cap of 6
        'mute' { return @(($px + 350), ($top + 27)) }
    }
}
function Turn([int]$row, [int]$notches) {
    $at = RowPoint $row 'name'
    [Win]::Move((Overlay), $at[0], $at[1], $false)
    foreach ($i in 1..[Math]::Abs($notches)) { [Win]::Wheel((Overlay), $at[0], $at[1], [Math]::Sign($notches)) }
}
function Drag-Volume([int]$row, [double]$from, [double]$to) {
    $a = RowPoint $row 'slider' $from; $b = RowPoint $row 'slider' $to; $h = Overlay
    [Win]::Move($h, $a[0], $a[1], $false); [Win]::Down($h, $a[0], $a[1])
    for ($i = 1; $i -le 40; ++$i) { [Win]::Move($h, [int]($a[0] + ($b[0] - $a[0]) * $i / 40), $a[1], $true); Start-Sleep -Milliseconds 8 }
    [Win]::Up($h, $b[0], $b[1])
}
# What the player was told, in order.
function Told {
    $stream = [IO.File]::Open("$Work\player.log", 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader $stream
    $lines = $reader.ReadToEnd() -split "`r?`n"
    $reader.Close()
    @($lines | Where-Object { $_ -match '^command' } | ForEach-Object { $_ -replace '^command ', '' })
}
# Clicks in the media panel, and the player must have got one command more, the right one.
function Expect-Told([string]$what, [int]$x, [int]$y, [scriptblock]$right) {
    $before = @(Told).Count
    Click ($px + $x) ($py + $y)
    Start-Sleep -Milliseconds 700
    $new = @(@(Told) | Select-Object -Skip $before)
    Check $what ($new.Count -eq 1 -and (& $right $new[0])) ($new -join ', ')
}
function Click-Mute([int]$row) { $at = RowPoint $row 'mute'; Click $at[0] $at[1] }

try {
    # The wheel has the overlay and Solo; other sectors would reach what the user is listening to.
    Set-Content -LiteralPath "$data\settings.json" -Encoding ascii -Value '{ "wheel": { "sectors": ["overlay", "none", "solo", "none", "none", "none", "none", "none"] }, "media": { "player": "Mixbar.Test.Overlay" } }'
    Set-Content -LiteralPath "$data\state.json" -Encoding ascii -Value ('{ "overlay": { "open": ["volume"], "screens": [ { "width": 1920, "height": 1080, "dpi": 96, "panels": [' +
        ' { "id": "volume", "x": 76, "y": 12, "w": 380, "h": 460, "collapsed": false } ] } ] } }')
    Start-Tone game '--window --hz 300'
    Start-Tone chat '--hz 500'
    Start-Tone music '--hz 400'
    Start-Tone music '--hz 440' 'music2'
    Start-Sleep -Milliseconds 500
    foreach ($key in 'game', 'chat', 'music', 'music2') { Set-Tone $key 'unmute'; Set-Tone $key '1' }  # Windows remembers the last run
    Set-Tone music 0.8; Set-Tone music2 0.4

    Say '-- opening'
    Start-Mixbar
    $log = LogSince
    Check 'the panel that was open runs before the overlay is shown' (($log -match 'panel volume starts; it was open') -and -not (Seen))
    Check 'the others do not' (-not ($log -match 'panel (output|media|who|noise|replay|widgets) starts'))
    Hook 5 (GameWindow)
    Check 'the hotkey shows the overlay' (Seen)
    Check 'on the screen it was told' ((LogSince) -match 'overlay shown on 1920x1080 at 96 dpi')
    Leave
    [Win]::Shot((Overlay), "$Work\1-open.png")
    Expect 'showing it changes nobody' @{ game = '1.000'; chat = '1.000'; music = '0.800'; music2 = '0.400' }

    Say '-- volumes: the rows are chat, game, and music with its two processes'
    Drag-Volume 3 0.8 0.4
    Expect 'music dragged from 80% to 40%: both by the same share' @{ game = '1.000'; chat = '1.000'; music = '0.400'; music2 = '0.200' }
    Turn 1 -7
    Expect 'seven notches down on the name of chat' @{ game = '1.000'; chat = '0.930'; music = '0.400' }
    Set-Tone chat 0.5; Start-Sleep -Milliseconds 400
    Turn 1 -1
    Expect 'chat set to 50% from outside, then one notch down: the panel had followed' @{ chat = '0.490' }
    Drag-Volume 2 1 0; Expect 'game dragged to 0' @{ game = '0.000'; chat = '0.490' }
    Drag-Volume 2 0 1; Expect 'and back to 100%' @{ game = '1.000'; chat = '0.490' }

    Say '-- mute'
    Click-Mute 1; Expect 'the button of chat' @{ game = '1.000'; chat = '0.490 MUTED'; music = '0.400' }
    Leave; [Win]::Shot((Overlay), "$Work\2-muted.png")
    Click-Mute 1; Expect 'again' @{ chat = '0.490' }
    Set-Tone chat 'mute'; Start-Sleep -Milliseconds 400
    Click-Mute 1; Expect 'muted from outside, then the button: the panel had followed' @{ chat = '0.490' }
    Click-Mute 3; Expect 'music: both processes' @{ music = '0.400 MUTED'; music2 = '0.200 MUTED'; chat = '0.490' }
    Click-Mute 3; Expect 'again' @{ music = '0.400'; music2 = '0.200' }

    Say '-- Solo'
    Leave
    Hook 1 (Overlay); Hook 2 ([IntPtr]2); Hook 3
    Expect 'from the wheel over the overlay: for game, which is behind it' @{ game = '1.000'; chat = '0.490 MUTED'; music = '0.400 MUTED'; music2 = '0.200 MUTED' }
    Check 'the overlay stays' (Seen)
    Leave; [Win]::Shot((Overlay), "$Work\3-solo.png")
    [void](RowPoint 1 'name')
    Click ($px + 338) ($py + 428)
    Expect 'ended with the button in the panel: everything back' @{ game = '1.000'; chat = '0.490'; music = '0.400'; music2 = '0.200' }
    Leave; [Win]::Shot((Overlay), "$Work\4-solo-ended.png")

    Say '-- programs that come and go'
    Rest 3
    Start-Tone late '--hz 600'
    Set-Tone late 'unmute'; Set-Tone late '1'
    Start-Sleep -Milliseconds 1000
    [Win]::Shot((Overlay), "$Work\5-resting.png")
    Turn 3 -1
    Expect 'the pointer rests on music, late starts: the third row is still music' @{ music = '0.390'; music2 = '0.195'; late = '1.000' }
    Leave  # late takes its place, and music is the fourth
    $at = RowPoint 4 'slider' 0.39; $to = RowPoint 4 'slider' 0.3
    [Win]::Move((Overlay), $at[0], $at[1], $false); [Win]::Down((Overlay), $at[0], $at[1])
    Stop-Process -Id $script:tone.chat.pid -Force; Start-Sleep -Milliseconds 1000
    [Win]::Shot((Overlay), "$Work\6-held.png")
    [Win]::Move((Overlay), $to[0], $to[1], $true); [Win]::Up((Overlay), $to[0], $to[1])
    Expect 'the slider of music is held, chat exits, then it goes to 30%' @{ chat = 'gone'; game = '1.000'; music = '0.300'; music2 = '0.150'; late = '1.000' }
    Leave
    Turn 2 -1
    Expect 'the pointer was away: the rows are game, late, music' @{ music = '0.300'; late = '0.990'; game = '1.000' }
    Leave; [Win]::Shot((Overlay), "$Work\7-sorted.png")

    Say '-- put away and shown again'
    [void](LogSince)
    Hook 6; Check 'Esc puts it away' (-not (Seen))
    Set-Tone late 0.6; Start-Sleep -Milliseconds 300
    Hook 5 (GameWindow); Check 'the hotkey shows it' (Seen)
    Check 'the panel ran on' (-not ((LogSince) -match 'panel'))
    Start-Sleep -Milliseconds 500
    Turn 2 -1; Expect 'late was set to 60% meanwhile, then one notch down' @{ late = '0.590' }

    Say '-- closed and opened again'
    [void](RowPoint 1 'name')
    Click ($px + 356) ($py + 24)
    $open = (State).open
    Check 'its cross closes the panel' (((LogSince) -match 'panel volume stops') -and @($open) -notcontains 'volume')
    [Win]::Shot((Overlay), "$Work\8-closed.png")
    # The first button of the rail, which is in the middle of the left edge: four groups with a name each, and seven
    # buttons of 44 in all. It moves when a panel is added.
    Click 38 377
    $open = (State).open
    Check 'its button on the rail opens it' (((LogSince) -match 'panel volume starts') -and (@($open) -join ' ') -eq 'volume') (@($open) -join ' ')
    Check 'where it was' ((Place 'volume') -eq $panelAt) (Place 'volume')
    Leave; [Win]::Shot((Overlay), "$Work\9-opened.png")
    Turn 2 -1; Expect 'and it works' @{ late = '0.580' }

    Say '-- Mixbar ends and starts'
    Leave
    Check 'it ends with the overlay up' (Stop-Mixbar)
    Check 'the panel stays open for the next time' ((LogSince) -match 'panel volume stops; it stays open')
    Start-Mixbar
    Check 'the panel runs, and the overlay is not there' (((LogSince) -match 'panel volume starts; it was open') -and -not (Seen))
    Hook 5 (GameWindow)
    Check 'it is where it was' ((Place 'volume') -eq $panelAt) (Place 'volume')
    Turn 2 1; Expect 'and it works' @{ late = '0.590'; game = '1.000'; music = '0.300' }
    Leave
    Hook 1 (Overlay); Hook 2 ([IntPtr]2); Hook 3
    Expect 'Solo for game' @{ game = '1.000'; late = '0.590 MUTED'; music = '0.300 MUTED' }
    Check 'Mixbar ends' (Stop-Mixbar)
    Expect 'and gives everything back' @{ game = '1.000'; late = '0.590'; music = '0.300' }

    Say '-- the player'
    Set-Content -LiteralPath "$data\state.json" -Encoding ascii -Value ('{ "overlay": { "open": ["media"], "screens": [ { "width": 1920, "height": 1080, "dpi": 96, "panels": [' +
        ' { "id": "media", "x": 76, "y": 12, "w": 360, "h": 290, "collapsed": false } ] } ] } }')
    Start-Mixbar
    Hook 5 (GameWindow)
    Check 'its panel is there' ((Seen) -and (LogSince) -match 'panel media starts; it was open')
    Start-Sleep -Milliseconds 800
    [Win]::Shot((Overlay), "$Work\10-media.png")
    Expect-Told 'pause' 180 208 { param($c) $c -eq 'pause' }
    [Win]::Shot((Overlay), "$Work\11-paused.png")
    Expect-Told 'play' 180 208 { param($c) $c -eq 'play' }
    Expect-Told 'next' 231 208 { param($c) $c -eq 'next' }
    Expect-Told 'previous' 127 208 { param($c) $c -eq 'previous' }
    Expect-Told 'a click in the middle of the position, of 10 minutes' 180 172 { param($c) $c -match '^seek (\d+)$' -and [Math]::Abs([int]$Matches[1] - 300000) -lt 6000 }
    Leave; [Win]::Shot((Overlay), "$Work\12-sought.png")
    Check 'Mixbar ends' (Stop-Mixbar)
} catch {
    $script:wrong++
    Say "WRONG $_ at line $($_.InvocationInfo.ScriptLineNumber)"
}
# Windows remembers these for the next program at the same path.
foreach ($key in @($script:tone.Keys)) { Set-Tone $key 'unmute'; Set-Tone $key '1' }
Say "$script:wrong wrong"
