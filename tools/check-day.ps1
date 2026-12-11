# A day with Mixbar in a few minutes, as a whole: ten programs with three sounds each, the wheel and its sectors, the
# overlay with every panel, a widget, a restart, and Windows logging off in the middle of a Solo. The other checks look
# at one part closely; this one looks at whether the parts get along.
#
#   tools\check-day.ps1 -Work D:\tmp\mixbar-day [-Screen 3840x2160@192] [-Openings 800] [-Language en|zh-CN]
#
# Mixbar runs on a hidden desktop with data of its own and sees no programs but copies of tone.exe (--sessions-under),
# at 90 dB below full scale. Its windows get the messages that the keyboard hook and the mouse would send. It does not
# touch the output device or the master volume (src\core\reach.h), and the sector of the devices is not in this wheel.
#
# -Openings measures each panel alone, then opens everything that many times, the wheel, the overlay, every panel, a
# notice and the widget, and says now and then what Mixbar holds. The screen must have room for all panels side by
# side, as the one above and the usual one have; the rail brings a panel behind another forward instead of closing it.
# 800 take about a quarter of an hour. These numbers are for reading, not checked.
#
# Prints a line for each step and ends with the number of steps that went wrong. Pictures are in <Work>\*.png.
param(
    [Parameter(Mandatory)][string]$Work,
    [string]$Bin = '',  # build\x64\bin\Release of this checkout
    [ValidatePattern('^\d+x\d+@\d+$')][string]$Screen = '1920x1080@96',
    [int]$Openings = 0,
    [ValidateSet('en', 'zh-CN')][string]$Language = 'en',  # what Mixbar speaks: written into its settings.json
    [switch]$Inner
)
$ErrorActionPreference = 'Stop'
if (-not $Bin) { $Bin = Join-Path $PSScriptRoot '..\build\x64\bin\Release' }
$Bin = (Resolve-Path -LiteralPath $Bin).Path
New-Item -ItemType Directory -Force "$Work\tones", "$Work\data", "$Work\saved" | Out-Null
$Work = (Resolve-Path -LiteralPath $Work).Path
$tones = "$Work\tones"
$data = "$Work\data"
$names = 'browser', 'chat', 'editor', 'game', 'mail', 'meeting', 'music', 'notes', 'radio', 'video'

. "$PSScriptRoot\sound-watch.ps1"
$heard = Get-Sound  # both here and on the hidden desktop: what Mixbar must leave alone

if (-not $Inner) {
    foreach ($name in $names) { Copy-Item "$Bin\tone.exe" "$tones\$name.exe" -Force }
    foreach ($old in 'result.txt', 'data\state.json', 'data\mixbar.log') { if (Test-Path "$Work\$old") { Remove-Item "$Work\$old" } }
    Get-ChildItem $Work -Filter *.png | Remove-Item
    Get-ChildItem "$Work\saved" -Filter *.wav | Remove-Item
    & "$PSScriptRoot\run-hidden.ps1" -Exe powershell.exe -Seconds (600 + 2 * $Openings) -WorkingDirectory $Work `
        -Arguments "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Work `"$Work`" -Bin `"$Bin`" -Screen $Screen -Openings $Openings -Language $Language -Inner"
    $said = @(Get-Content -LiteralPath "$Work\result.txt" -Encoding utf8)
    $said
    if ($said[-1] -notmatch '^\d+ wrong$') { 'WRONG it was ended before it was through'; '1 wrong' }
    Show-Sound $heard
    return
}

# ---------------------------------------------------------------- on the hidden desktop

Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Collections.Generic;
using System.Drawing;
using System.Drawing.Imaging;
using System.Runtime.InteropServices;
using System.Text;
public static class Win {
    [StructLayout(LayoutKind.Sequential)] struct RECT { public int l, t, r, b; }
    delegate bool EnumProc(IntPtr h, IntPtr p);
    [DllImport("user32")] static extern bool EnumDesktopWindows(IntPtr d, EnumProc f, IntPtr p);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] public static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c);
    [DllImport("user32")] public static extern int GetGuiResources(IntPtr process, int which);
    [DllImport("kernel32")] static extern bool QueryProcessCycleTime(IntPtr process, out ulong cycles);
    [DllImport("kernel32")] static extern bool QueryThreadCycleTime(IntPtr thread, out ulong cycles);
    [DllImport("kernel32")] static extern IntPtr GetCurrentThread();
    [DllImport("dwmapi")] static extern int DwmFlush();
    public static void Aware() { SetThreadDpiAwarenessContext((IntPtr)(-4)); }
    static double Now() { return System.Diagnostics.Stopwatch.GetTimestamp() * 1000.0 / System.Diagnostics.Stopwatch.Frequency; }
    // The windows of a process with this class that are at least this high, or lower than that when it is negative.
    public static IntPtr[] All(int pid, string cls, int height) {
        var found = new List<IntPtr>();
        EnumDesktopWindows(IntPtr.Zero, (h, p) => {
            int owner; GetWindowThreadProcessId(h, out owner);
            if (owner != pid) return true;
            var s = new StringBuilder(256); GetClassNameW(h, s, 256);
            RECT r; GetWindowRect(h, out r);
            if (s.ToString() == cls && (height >= 0 ? r.b - r.t >= height : r.b - r.t < -height)) found.Add(h);
            return true;
        }, IntPtr.Zero);
        return found.ToArray();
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
    // Client pixels. The answer comes back when the window has dealt with it.
    static IntPtr Pack(int x, int y) { return (IntPtr)((y << 16) | (x & 0xFFFF)); }
    public static void Move(IntPtr h, int x, int y, bool held) { SendMessageW(h, 0x200, (IntPtr)(held ? 1 : 0), Pack(x, y)); }
    public static void Down(IntPtr h, int x, int y) { SendMessageW(h, 0x201, (IntPtr)1, Pack(x, y)); }
    public static void Up(IntPtr h, int x, int y) { SendMessageW(h, 0x202, IntPtr.Zero, Pack(x, y)); }
    public static double FlushMs() {
        DwmFlush();
        double from = Now();
        for (int i = 0; i < 10; ++i) DwmFlush();
        return (Now() - from) / 10;
    }
    public static double Cycles(IntPtr process) { ulong n; QueryProcessCycleTime(process, out n); return n; }
    // That a running thread counts in a millisecond: the most of a few tries, as another thread may get in between.
    public static double CyclesPerMs() {
        double most = 0;
        for (int i = 0; i < 9; ++i) {
            ulong a, b; QueryThreadCycleTime(GetCurrentThread(), out a);
            double from = Now(), now = from;
            while (now - from < 4) now = Now();
            QueryThreadCycleTime(GetCurrentThread(), out b);
            most = Math.Max(most, (b - a) / (now - from));
        }
        return most;
    }
}
'@
[Win]::Aware()

# The rail is 12 from the left edge and 76 wide, in the middle of the height: from that middle, down to the middle of each
# button. Between two groups of panels there is a line. The numbers are those of src\overlay\rail.cpp.
function Get-Rail([string[][]]$groups) {
    $padding = 6; $button = 58; $gap = 2; $line = 9
    $at = [ordered]@{}
    $y = $padding
    foreach ($group in $groups) {
        if ($at.Count) { $y += $line + $gap }
        foreach ($id in $group) { $at[$id] = $y + $button / 2; $y += $button + $gap }
    }
    $half = ($y - $gap + $padding) / 2
    foreach ($id in @($at.Keys)) { $at[$id] -= $half }
    $at
}
$rail = Get-Rail @(@('volume', 'output', 'media'), @('who', 'noise'), @('replay'), @('widgets'), @('settings'))
# On a title bar, from the right edge of the panel and from its top.
$chevron = 50; $bar = 20

$null = $Screen -match '^(\d+)x(\d+)@(\d+)$'
$width = [int]$Matches[1]; $height = [int]$Matches[2]; $scale = [int]$Matches[3] / 96

$script:wrong = 0
$script:read = 0
function Say([string]$line) { Add-Content -LiteralPath "$Work\result.txt" -Value $line -Encoding utf8 }
function Check([string]$what, $ok, [string]$saw = '') {
    Assert-Sound $heard
    if (-not $ok) { $script:wrong++ }
    Say ("{0,-5} {1}{2}" -f $(if ($ok) { 'ok' } else { 'WRONG' }), $what, $(if ($saw) { "   [$saw]" }))
}
function Read-Shared([string]$path) {
    $file = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite, Delete')
    $reader = New-Object IO.StreamReader($file, [Text.Encoding]::UTF8)
    try { $reader.ReadToEnd() } finally { $reader.Close() }
}
# The new lines of the log.
function LogSince {
    $lines = @((Read-Shared "$data\mixbar.log") -split "`r?`n" | Where-Object { $_ })
    $new = @($lines | Select-Object -Skip $script:read)
    $script:read = $lines.Count
    $new -join "`n"
}

# ---- Mixbar

# In the places the default wheel has them, so that a number means the same should these settings not be read. The first
# is never chosen here: there it is the output devices.
$sectors = 'media.next', 'media.play_pause', 'solo', 'mute.foreground', 'widgets', 'replay.save', 'overlay', 'who'
function Start-Mixbar {
    Assert-Sound $heard
    $script:mixbar = Start-Guarded "$Bin\mixbar.exe" "--data `"$data`" --sessions-under `"$tones`" --screen $Screen" "$data\mixbar.log"
    for ($i = 0; $i -lt 400 -and -not $script:mixbar.HasExited; ++$i) {
        $script:main = @([Win]::All($script:mixbar.Id, 'Mixbar.Host', 0))[0]
        if ($script:main) {
            Start-Sleep -Milliseconds 1500
            if ((Get-StartLog) -notmatch [regex]::Escape("sectors: $($sectors -join ', ')")) { throw 'these are not the sectors it was given' }
            return
        }
        Start-Sleep -Milliseconds 25
    }
    throw 'Mixbar did not start'
}
function Stop-Mixbar {
    [void][Win]::SendMessageW($script:main, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    $script:mixbar.WaitForExit(8000)
}
# What the keyboard hook sends (kMsgHook in src\app\main.cpp, wheel::Event): 1 the wheel opens, 2 a sector is chosen,
# 3 let go, 4 Esc while the wheel is open, 5 the overlay's hotkey, 6 Esc.
function Hook([int]$event, [IntPtr]$param = [IntPtr]::Zero, [int]$wait = 400) {
    [void][Win]::SendMessageW($script:main, 0x8000 + 10, [IntPtr]$event, $param)
    if ($wait) { Start-Sleep -Milliseconds $wait }
}
function Choose([string]$id, [IntPtr]$over, [int]$wait = 400) {
    $sector = [Array]::IndexOf($sectors, $id)
    if ($sector -lt 1) { throw "$id is not to be chosen" }
    Assert-Sound $heard
    Hook 1 $over $wait; Hook 2 ([IntPtr]$sector) 0; Hook 3 ([IntPtr]::Zero) $wait
}
function Overlay { $h = @([Win]::All($script:mixbar.Id, 'Mixbar.Ui', $height))[0]; if ($h) { $h } else { [IntPtr]::Zero } }
function Seen { $h = Overlay; $h -ne [IntPtr]::Zero -and [Win]::IsWindowVisible($h) }
# The notice and the widget have the class of the overlay and are lower.
function Small { , @([Win]::All($script:mixbar.Id, 'Mixbar.Ui', -$height) | Where-Object { [Win]::IsWindowVisible($_) }) }
function Picture([string]$name) { [Win]::Shot((Overlay), "$Work\$name.png") }
function Picture-Small([string]$name) { $n = 0; foreach ($h in (Small)) { [Win]::Shot($h, "$Work\$name-$((++$n)).png") } }
# Until the changes of the last action are in the file.
function State { Start-Sleep -Milliseconds 800; (Read-Shared "$data\state.json") | ConvertFrom-Json }
function Places($state) { (@($state.overlay.places)[0].panels | Sort-Object id | ForEach-Object { "$($_.id) $($_.x),$($_.y) $($_.w)x$($_.h) $($_.collapsed)" }) -join '; ' }
# In DIPs; the file has pixels.
function Place([string]$id) {
    $p = @(@((State).overlay.places)[0].panels | Where-Object { $_.id -eq $id })[0]
    foreach ($side in 'x', 'y', 'w', 'h') { $p.$side /= $scale }
    $p
}

# ---- the mouse, in DIPs

function Px([double]$dips) { [int][Math]::Round($dips * $scale) }
function Click([double]$x, [double]$y, [int]$wait = 300) {
    $h = Overlay
    [Win]::Move($h, (Px $x), (Px $y), $false); [Win]::Down($h, (Px $x), (Px $y)); [Win]::Up($h, (Px $x), (Px $y))
    if ($wait) { Start-Sleep -Milliseconds $wait }
}
function Drag([double[]]$from, [double[]]$to) {
    $h = Overlay
    [Win]::Move($h, (Px $from[0]), (Px $from[1]), $false); [Win]::Down($h, (Px $from[0]), (Px $from[1]))
    foreach ($i in 1..40) { [Win]::Move($h, (Px ($from[0] + ($to[0] - $from[0]) * $i / 40)), (Px ($from[1] + ($to[1] - $from[1]) * $i / 40)), $true); Start-Sleep -Milliseconds 8 }
    [Win]::Up($h, (Px $to[0]), (Px $to[1])); Start-Sleep -Milliseconds 300
}
function Leave { [Win]::Move((Overlay), ($width - 4), ($height - 4), $false); Start-Sleep -Milliseconds 500 }
function Click-Rail([string]$id, [int]$wait = 300) { Click 50 ($height / $scale / 2 + $rail[$id]) $wait }

# ---- the programs

$script:tone = @{}
function Start-Tone([string]$name, [string]$arguments) {
    $p = Start-Process "$tones\$name.exe" "--seconds $(580 + 2 * $Openings) --db -90 $arguments" -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Work\$name.out"
    $null = $p.Handle
    $script:tone[$name] = $p
}
function Sessions { @(& "$Bin\sessions.exe" | Where-Object { $_ -like "*$tones*" }) }
function Muted { @(Sessions | Where-Object { $_ -match 'MUTED' }).Count }
function Wait-Muted([int]$count) {
    for ($i = 0; $i -lt 60; ++$i) { $now = Muted; if ($now -eq $count) { break }; Start-Sleep -Milliseconds 50 }
    $now
}

# What it holds and uses when nobody does anything.
function Say-Held([string]$what, [int]$seconds = 0) {
    Start-Sleep -Seconds 3
    $p = $script:mixbar
    $cpu = ''
    if ($seconds) {
        $cycles = [Win]::Cycles($p.Handle); Start-Sleep -Seconds $seconds
        $cpu = ' | {0:0.0} ms of CPU in {1} s' -f (([Win]::Cycles($p.Handle) - $cycles) / $perMs), $seconds
    }
    $p.Refresh()
    Say ("      {0,-44} {1,6:0.0} MB | {2,3} threads | {3,4} handles | {4,3} GDI, {5,3} USER{6}" -f $what, ($p.PrivateMemorySize64 / 1MB), $p.Threads.Count, $p.HandleCount, [Win]::GetGuiResources($p.Handle, 0), [Win]::GetGuiResources($p.Handle, 1), $cpu)
}

function Test-Day {
    foreach ($name in $names) { Start-Tone $name "--streams 3 --hz $(300 + 40 * $script:tone.Count)$(if ($name -eq 'game') { ' --window' })" }
    for ($i = 0; $i -lt 100 -and (Sessions).Count -lt 30; ++$i) { Start-Sleep -Milliseconds 100 }
    & "$Bin\sessions.exe" --under $tones --set $script:tone['game'].Id unmute | Out-Null  # Windows remembers the last run
    Say "$((Sessions).Count) sessions of $($names.Count) programs; DWM has a frame every $('{0:0.0}' -f [Win]::FlushMs()) ms; $Screen"
    for ($i = 0; $i -lt 100 -and (Get-Content "$Work\game.out" -Raw) -notmatch 'window 0x'; ++$i) { Start-Sleep -Milliseconds 20 }
    $game = [IntPtr][Convert]::ToInt64([regex]::Match((Get-Content "$Work\game.out" -Raw), 'window (0x\S+)').Groups[1].Value, 16)
    foreach ($name in $names) { & "$Bin\sessions.exe" --under $tones --set $script:tone[$name].Id unmute | Out-Null }

    Say '-- the morning'
    Start-Mixbar
    Check 'it starts with the widget and without a panel' ((Small).Count -eq 1 -and -not (Seen) -and (LogSince) -notmatch 'panel \S+ starts') "$((Small).Count)"
    Say-Held 'one widget, nothing opened yet' 10
    Hook 1 $game
    [Win]::Shot(@([Win]::All($script:mixbar.Id, 'Wheel.Window', 0))[0], "$Work\1-wheel.png")
    Hook 4
    Check 'the wheel comes and goes' ((LogSince) -match 'wheel cancelled')

    Say '-- the sectors'
    Choose 'mute.foreground' $game
    Picture-Small '2-muted'
    Check 'the program in front is muted, all three of its sounds' ((Wait-Muted 3) -eq 3) "$(Muted)"
    Choose 'mute.foreground' $game
    Check 'and heard again' ((Wait-Muted 0) -eq 0) "$(Muted)"
    Choose 'solo' $game
    Picture-Small '3-solo'
    Check 'Solo: all but the program in front are muted' ((Wait-Muted 27) -eq 27) "$(Muted)"
    Hook 1 $game
    [Win]::Shot(@([Win]::All($script:mixbar.Id, 'Wheel.Window', 0))[0], "$Work\4-wheel-solo.png")
    Hook 4
    Choose 'solo' $game
    Check 'and all are back' ((Wait-Muted 0) -eq 0) "$(Muted)"
    Choose 'replay.save' $game 700
    Check 'with the replay off, its panel comes up and nothing is saved' ((Seen) -and (LogSince) -match 'panel replay starts' -and @(Get-ChildItem "$Work\saved" -Filter *.wav).Count -eq 0)
    Leave; Picture '5-replay'
    Click-Rail 'replay'; Hook 6
    Choose 'media.play_pause' $game 900
    Picture-Small '6-no-player'

    Say '-- the overlay'
    Choose 'overlay' $game
    Check 'its sector shows it' (Seen)
    Leave; Picture '7-overlay-empty'
    foreach ($id in $rail.Keys) { Click-Rail $id }
    $open = @((State).overlay.open)
    Check 'the rail opens every panel' ($open.Count -eq $rail.Count) ($open -join ' ')
    Start-Sleep -Seconds 4
    Leave; Picture '8-everything'
    Choose 'replay.save' $game 900
    Check 'the replay is saved over it' (@(Get-ChildItem "$Work\saved" -Filter *.wav).Count -eq 1)
    Leave; Picture '9-saved'
    $p = Place 'who'
    Click ($p.x + $p.w - $chevron) ($p.y + $bar)
    Check 'a panel is folded up' ((Place 'who').collapsed)
    Click ($p.x + $p.w - $chevron) ($p.y + $bar)
    Check 'and opened again' (-not (Place 'who').collapsed)
    $n = Place 'noise'
    Drag @(($n.x + 100), ($n.y + $bar)) @($(if ($n.x -lt 500) { 1000 } else { 260 }), ($n.y + 260))  # to the other side of the screen
    $moved = Place 'noise'
    Check 'another is moved' ($moved.x -ne $n.x -and $moved.w -eq $n.w -and $moved.h -eq $n.h) "$($n.x),$($n.y) to $($moved.x),$($moved.y)"
    Drag @(($moved.x + $moved.w - 1), ($moved.y + $moved.h / 2)) @(($moved.x + $moved.w + 60), ($moved.y + $moved.h / 2))
    $wider = Place 'noise'
    Check 'and made wider' ($wider.w -gt $moved.w -and $wider.h -eq $moved.h -and $wider.x -eq $moved.x) "$($moved.w) to $($wider.w)"
    Leave; Picture '10-arranged'
    Say-Held 'the overlay with every panel on the screen' 10
    Hook 6
    Check 'Esc puts it away' (-not (Seen))
    Say-Held 'the same out of sight' 10

    Say '-- the afternoon'
    Choose 'widgets' $game
    Check 'the widget is hidden' ((State).widgets.hidden)
    $before = State
    Check 'Mixbar ends' (Stop-Mixbar)
    [void](LogSince)
    Start-Mixbar
    $log = LogSince
    Check 'it starts again, and every panel goes on before anybody looks' ([regex]::Matches($log, 'panel \S+ starts; it was open').Count -eq $rail.Count -and -not (Seen))
    Check 'the widget is still hidden' ($log -match '1 widgets, hidden')
    Hook 5 $game
    Check 'the hotkey shows the overlay' (Seen)
    $after = State
    Check 'everything is where it was' ((Places $after) -eq (Places $before) -and "$($after.overlay.open)" -eq "$($before.overlay.open)") (Places $after)
    Leave; Picture '11-again'
    # What the icon in the tray sends for a click (Tray::kCallback, NIN_SELECT). There is no taskbar here to click on.
    foreach ($seen in $false, $true) {
        [void][Win]::SendMessageW($script:main, 0x8001, [IntPtr]::Zero, [IntPtr]0x400); Start-Sleep -Milliseconds 400
        Check "a click on the icon in the tray $(if ($seen) { 'shows it' } else { 'puts it away' })" ((Seen) -eq $seen)
    }
    foreach ($id in $rail.Keys) { Click-Rail $id; if (@((State).overlay.open) -contains $id) { Click-Rail $id } }  # one behind others comes forward first
    Check 'the rail closes every panel' (@((State).overlay.open | Where-Object { $_ }).Count -eq 0)
    Hook 5 $game
    Choose 'widgets' $game
    Check 'the widget is back' ((Small).Count -ge 1 -and -not (State).widgets.hidden)
    Say-Held 'all panels closed, one widget' 10

    if ($Openings) { Test-Openings $game }

    Say '-- the evening'
    Choose 'solo' $game
    Check 'Solo is on' ((Wait-Muted 27) -eq 27) "$(Muted)"
    # As Windows does when somebody logs off: it asks, says so, and ends the process once that has been answered.
    $asked = [Win]::SendMessageW($script:main, 0x11, [IntPtr]::Zero, [IntPtr]::Zero)
    [void][Win]::SendMessageW($script:main, 0x16, [IntPtr]1, [IntPtr]::Zero)
    $muted = Muted
    $script:mixbar.Kill()
    [void]$script:mixbar.WaitForExit(5000)
    Check 'Windows logs off: it has no objection, and nobody stays muted' ([int64]$asked -eq 1 -and $muted -eq 0) "$muted"
    Start-Mixbar
    Check 'the next day it starts without Solo' ((Muted) -eq 0 -and (Read-Shared "$data\state.json") -notmatch '"solo"\s*:\s*\{[^}]*\w') "$(Muted)"
    Check 'and ends' (Stop-Mixbar)
    $complaints = @((Read-Shared "$data\mixbar.log") -split "`r?`n" | Where-Object { $_ -match 'could not|failed|refused|no such' })
    Check 'nothing in the log is a complaint' ($complaints.Count -eq 0) (($complaints | Select-Object -First 3) -join ' / ')
}

function Test-Openings([IntPtr]$game) {
    Say '-- each panel alone'
    Hook 5 $game
    foreach ($id in $rail.Keys) { Click-Rail $id; Leave; Say-Held "$id on the screen" 10; Click-Rail $id }
    Hook 5 $game
    Say "-- everything, $Openings times"
    $step = [Math]::Max(1, [int]($Openings / 8))
    foreach ($i in 1..$Openings) {
        Hook 1 $game 30; Hook 4 ([IntPtr]::Zero) 10
        Choose 'mute.foreground' $game 20  # a notice each time; after an even number the program is heard
        Choose 'widgets' $game 20
        Hook 5 $game 40
        foreach ($id in $rail.Keys) { Click-Rail $id 0 }
        Start-Sleep -Milliseconds 60
        foreach ($id in $rail.Keys) { Click-Rail $id 0 }
        Hook 5 $game 40
        if ($i % $step -eq 0) { Say-Held "after $i" }
    }
    if ($Openings % 2) { Choose 'mute.foreground' $game; Choose 'widgets' $game }
    Check 'nobody is muted, the overlay is away and the widget is there' ((Wait-Muted 0) -eq 0 -and -not (Seen) -and -not (State).widgets.hidden) "$(Muted)"
    Start-Sleep -Seconds 60
    Say-Held 'a minute later' 10
}

$perMs = [Win]::CyclesPerMs()
$script:mixbar = $null
try {
    $folder = "$Work\saved".Replace('\', '\\')
    $key = "$tones\music.exe".ToLower().Replace('\', '\\')
    [IO.File]::WriteAllText("$data\settings.json", "{ `"language`": `"$Language`", `"wheel`": { `"sectors`": [ `"$($sectors -join '", "')`" ] }, `"media`": { `"player`": `"Mixbar.Test.Day`" }, `"replay`": { `"folder`": `"$folder`" } }")
    # The widget and the replay listen to one of the programs, not to what the user hears.
    $program = "`"program`": { `"key`": `"$key`", `"name`": `"music`" }"
    $widget = "{ `"id`": 1, `"type`": `"waveform`", `"settings`": { `"program`": `"$key`", `"programName`": `"music`" } }"
    $monitor = "{ `"x`": 0, `"y`": 0, `"width`": $width, `"height`": $height, `"dpi`": $($scale * 96) }"
    $at = "{ `"id`": 1, `"monitor`": 0, `"x`": $(Px 1300), `"y`": $(Px 850), `"w`": $(Px 360), `"h`": $(Px 96) }"
    [IO.File]::WriteAllText("$data\state.json", "{ `"overlay`": { `"open`": [] }, `"panels`": { `"replay`": { $program } }, `"widgets`": { `"hidden`": false, `"all`": [ $widget ], `"arrangements`": [ { `"monitors`": [ $monitor ], `"places`": [ $at ] } ] } }")
    Test-Day
} catch {
    $script:wrong++
    Say "WRONG $_ at line $($_.InvocationInfo.ScriptLineNumber)"
} finally {
    if ($script:mixbar -and -not $script:mixbar.HasExited) { [void](Stop-Mixbar); if (-not $script:mixbar.HasExited) { $script:mixbar.Kill() } }
    foreach ($p in $script:tone.Values) { if (-not $p.HasExited) { $p.Kill() } }
    Say "$script:wrong wrong"
}
