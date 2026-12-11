# Checks the panels that listen and record where they belong: on the overlay of a real Mixbar.
#
#   tools\check-listeners-overlay.ps1 -Work D:\tmp\mixbar-listeners [-Cost] [-Language en|zh-CN]
#
# Mixbar runs on a hidden desktop with data of its own, sees no programs but copies of tone.exe at -55 dBFS and below
# (--sessions-under), and gets the messages that its keyboard hook, the tray icon and the mouse would send it. What the
# panels say is in the pictures (<work>\*.png): next to each, result.txt has what it must show. What they do is checked
# here: the log, state.json, the mute in the volume mixer, the files that were saved.
#
# Replay buffer records one program here, never everything: nobody's own sound gets into the files.
#
# About a minute and a half. -Cost measures instead what Mixbar uses while each panel is seen, open but not seen, and
# closed, with a tone playing (about five minutes).
param(
    [Parameter(Mandatory)][string]$Work,
    [string]$Bin = '',  # build\x64\bin\Release of this checkout
    [switch]$Cost,
    [ValidateSet('en', 'zh-CN')][string]$Language = 'en',  # what Mixbar speaks: written into its settings.json
    [switch]$Inner
)
$ErrorActionPreference = 'Stop'
if (-not $Bin) { $Bin = Join-Path $PSScriptRoot '..\build\x64\bin\Release' }
$Bin = (Resolve-Path -LiteralPath $Bin).Path
New-Item -ItemType Directory -Force "$Work\tones" | Out-Null
$Work = (Resolve-Path -LiteralPath $Work).Path
$result = "$Work\result.txt"
$data = "$Work\data"
$tones = "$Work\tones"

. "$PSScriptRoot\sound-watch.ps1"
$heard = Get-Sound  # both here and on the hidden desktop: what Mixbar must leave alone

if (-not $Inner) {
    foreach ($name in 'ding', 'hum', 'one') { Copy-Item "$Bin\tone.exe" "$tones\$name.exe" -Force }
    foreach ($old in $result, $data) { if (Test-Path $old) { Remove-Item $old -Recurse } }
    Get-ChildItem $Work -Filter *.png | Remove-Item
    $more = if ($Cost) { '-Cost' } else { '' }
    & "$PSScriptRoot\run-hidden.ps1" -Exe powershell.exe -Seconds 400 -WorkingDirectory $Work `
        -Arguments "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Work `"$Work`" -Bin `"$Bin`" -Language $Language $more -Inner"
    Get-Content -LiteralPath $result -Encoding utf8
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
    delegate bool EnumProc(IntPtr h, IntPtr p);
    [DllImport("user32")] static extern bool EnumDesktopWindows(IntPtr d, EnumProc f, IntPtr p);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c);
    [DllImport("kernel32")] static extern bool QueryProcessCycleTime(IntPtr process, out ulong cycles);
    [DllImport("kernel32")] static extern bool QueryThreadCycleTime(IntPtr thread, out ulong cycles);
    [DllImport("kernel32")] static extern IntPtr GetCurrentThread();
    public static double Now() { return System.Diagnostics.Stopwatch.GetTimestamp() * 1000.0 / System.Diagnostics.Stopwatch.Frequency; }
    public static IntPtr Find(int pid, string cls) {
        IntPtr found = IntPtr.Zero;
        EnumDesktopWindows(IntPtr.Zero, (h, p) => {
            int owner; GetWindowThreadProcessId(h, out owner);
            var s = new StringBuilder(256); GetClassNameW(h, s, 256);
            if (owner == pid && s.ToString() == cls) { found = h; return false; }
            return true;
        }, IntPtr.Zero);
        return found;
    }
    // Without this Windows scales the pixels of every message and picture by the zoom of the real screen.
    public static void Aware() { SetThreadDpiAwarenessContext((IntPtr)(-4)); }
    // Returns when it was taken.
    public static double Shot(IntPtr h, string path, int x, int y, int w, int t) {
        RECT r; GetWindowRect(h, out r);
        using (var all = new Bitmap(r.r - r.l, r.b - r.t, PixelFormat.Format32bppRgb)) {
            using (var g = Graphics.FromImage(all)) {
                IntPtr dc = g.GetHdc();
                PrintWindow(h, dc, 2);
                g.ReleaseHdc(dc);
            }
            double when = Now();
            if (w <= 0) all.Save(path, ImageFormat.Png);
            else using (var part = all.Clone(new Rectangle(x, y, w, t), all.PixelFormat)) part.Save(path, ImageFormat.Png);
            return when;
        }
    }
    // Client pixels. Comes back when the window has dealt with it.
    public static void Click(IntPtr h, int x, int y) {
        IntPtr at = (IntPtr)((y << 16) | (x & 0xFFFF));
        SendMessageW(h, 0x200, IntPtr.Zero, at);
        SendMessageW(h, 0x201, (IntPtr)1, at);
        SendMessageW(h, 0x202, IntPtr.Zero, at);
    }
    public static void Point(IntPtr h, int x, int y) { SendMessageW(h, 0x200, IntPtr.Zero, (IntPtr)((y << 16) | (x & 0xFFFF))); }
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

$script:wrong = 0
$script:read = 0
function Say([string]$line) { Add-Content -LiteralPath $result -Value $line -Encoding utf8 }
function Check([string]$what, [bool]$good, [string]$detail = '') {
    Assert-Sound $heard
    if (-not $good) { $script:wrong++ }
    Say ("{0,-5} {1}{2}" -f $(if ($good) { 'ok' } else { 'WRONG' }), $what, $(if ($detail) { ": $detail" }))
}
function Read-Shared([string]$path) {
    $file = [IO.File]::Open($path, 'Open', 'Read', 'ReadWrite, Delete')
    $reader = New-Object IO.StreamReader($file, [Text.Encoding]::UTF8)
    try { $reader.ReadToEnd() } finally { $reader.Close() }
}
# The lines that are new in the log.
function Get-Log {
    $lines = @((Read-Shared "$data\mixbar.log") -split "`r?`n" | Where-Object { $_ })
    $new = @($lines | Select-Object -Skip $script:read)
    $script:read = $lines.Count
    $new -join "`n"
}
function Start-Mixbar {
    Assert-Sound $heard
    $script:mixbar = Start-Guarded "$Bin\mixbar.exe" "--data `"$data`" --sessions-under `"$tones`" --screen 1920x1080@96" "$data\mixbar.log"
    for ($i = 0; $i -lt 100; $i++) {
        Start-Sleep -Milliseconds 50
        $script:main = [Win]::Find($script:mixbar.Id, 'Mixbar.Host')
        if ($script:main -ne [IntPtr]::Zero) { break }
    }
    Start-Sleep -Milliseconds 800
}
function Stop-Mixbar {
    [void][Win]::PostMessageW($script:main, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    $script:mixbar.WaitForExit(8000)
}
# What the keyboard hook sends: 1 the wheel opens, 2 a direction, 3 it is let go, 5 the overlay's hotkey, 6 Esc.
function Send-Hook([int]$event, [int]$what = 0) { [void][Win]::PostMessageW($script:main, 0x8000 + 10, [IntPtr]$event, [IntPtr]$what) }
function Get-Overlay { [Win]::Find($script:mixbar.Id, 'Mixbar.Ui') }
function Test-Seen { $h = Get-Overlay; $h -ne [IntPtr]::Zero -and [Win]::IsWindowVisible($h) }
function Wait-Seen([bool]$seen) { for ($i = 0; $i -lt 300 -and (Test-Seen) -ne $seen; $i++) { Start-Sleep -Milliseconds 10 }; (Test-Seen) -eq $seen }
function Get-State { Start-Sleep -Milliseconds 800; (Read-Shared "$data\state.json") | ConvertFrom-Json }
# Where a panel is, in pixels: the screen has 96 DPI.
function Get-Place([string]$id) { (Get-State).overlay.places[0].panels | Where-Object { $_.id -eq $id } }
function Save-Shot([string]$name, $place, [string]$shows) {
    $p = if ($place) { $place } else { @{ x = 0; y = 0; w = 0; h = 0 } }
    $when = [Win]::Shot((Get-Overlay), "$Work\$name.png", $p.x, $p.y, $p.w, $p.h)
    if ($shows) { Say "look  $name.png must show: $shows" }
    $when
}
function Start-Tone([string]$name, [string]$arguments) {
    $p = Start-Process "$tones\$name.exe" "--say-when $arguments" -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Work\$name.out"
    $null = $p.Handle
    $p
}
# When it was heard, from and to, after it has ended.
function Get-Heard($tone, [string]$name) {
    $tone.WaitForExit()
    if ((Get-Content -LiteralPath "$Work\$name.out" -Raw) -notmatch 'heard (\S+) (\S+)') { throw "$name did not play" }
    @([double]$Matches[1], [double]$Matches[2])
}
# The mute of a tone in the volume mixer, read without Mixbar.
function Test-Muted([int]$id) { [bool](@(& "$Bin\sessions.exe") | Where-Object { $_ -match "\b$id\b" -and $_ -match 'muted' }) }

# Where the button of a panel is on the rail: eight of them in groups of 3, 2, 1, 1 and 1 (the gear of the settings), in
# the middle of the height of this screen. Each is 60 high, and a line between two groups takes 11.
function Get-RailButton([string]$id) {
    $nth, $lines = switch ($id) { 'who' { 3, 1 } 'noise' { 4, 1 } 'replay' { 5, 2 } }
    @(50, [int]((1080 - 534) / 2 + 35 + 60 * $nth + 11 * $lines))
}
function Click-Rail([string]$id) { Assert-Sound $heard; $x, $y = Get-RailButton $id; [Win]::Click((Get-Overlay), $x, $y); Start-Sleep -Milliseconds 300 }
function Click-In($place, [double]$x, [double]$y) { Assert-Sound $heard; [Win]::Click((Get-Overlay), $place.x + $x, $place.y + $y) }
# The button at the right end of the title bar.
function Close-Panel([string]$id) { $p = Get-Place $id; Click-In $p ($p.w - 20) 20; Start-Sleep -Milliseconds 600 }
function Wait-Until([double]$when) { $left = $when - [Win]::Now(); if ($left -gt 0) { Start-Sleep -Milliseconds $left } }
# The other panels act on the devices and players of whoever uses this computer. They stay closed, and nothing is
# clicked on if one of them is not.
function Assert-OnlyOurs([string]$log) {
    if ($log -match 'panel (volume|output|media) starts') { throw "$($Matches[1]) is open, and nothing may be clicked on" }
    $open = @((Get-State).overlay.open)
    if ($open | Where-Object { $_ -and $_ -notin 'who', 'noise', 'replay' }) { throw "open: $open" }
}
function Get-Saved { @(Get-ChildItem "$Work\saved" -Filter *.wav -ErrorAction SilentlyContinue | Sort-Object LastWriteTime) }

function Test-Panels {
    Say 'Sound history (发声记录), from its sector'
    Start-Mixbar
    $log = Get-Log
    Check 'nothing is open at first' (-not ($log -match 'panel \S+ starts'))
    Send-Hook 1; Start-Sleep -Milliseconds 300; Send-Hook 2 0; Start-Sleep -Milliseconds 200; Send-Hook 3
    Check 'the sector brings up the overlay' (Wait-Seen $true)
    Start-Sleep -Milliseconds 400
    $log = Get-Log
    Check 'and opens the panel, which starts' ($log -match 'panel who starts')
    Assert-OnlyOurs $log
    $who = Get-Place 'who'
    [void](Save-Shot 'who-1-opened' $who 'Nothing yet (暂无记录), nearly all of the minute hatched')
    Send-Hook 6
    Check 'Esc puts the overlay away' (Wait-Seen $false)
    $ding = Get-Heard (Start-Tone 'ding' '--seconds 0.08 --db -55') 'ding'
    Wait-Until ($ding[1] + 1200)
    $from = [Win]::Now()
    Send-Hook 5
    $seen = Wait-Seen $true
    $after = [Win]::Now() - $from
    Check 'the hotkey brings it back' $seen ("a visible window after {0:0} ms" -f $after)
    $when = Save-Shot 'who-2-ding' $who ''
    Say ("look  who-2-ding.png must show: ding with one mark in the accent, {0:0.00} s ago; taken {1:0} ms after the hotkey" -f (($when - $ding[1]) / 1000), ($when - $from))
    Wait-Until ($ding[1] + 7500)
    $when = Save-Shot 'who-3-later' $who ''
    Say ("look  who-3-later.png must show: the same, {0:0.00} s ago" -f (($when - $ding[1]) / 1000))
    Check 'the panel went on while nobody saw it' (-not ((Get-Log) -match 'panel'))

    Say "`nLive sources (实时声源), from the rail, next to it"
    Click-Rail 'noise'
    Check 'starts' ((Get-Log) -match 'panel noise starts')
    $noise = Get-Place 'noise'
    $tone = Start-Tone 'hum' '--seconds 24 --db -55'
    $began = [Win]::Now()
    Wait-Until ($began + 8500)
    $early = Save-Shot 'noise-1-before' $noise ''
    Wait-Until ($began + 14000)
    $late = Save-Shot 'noise-2-steady' $noise ''
    # The button of the first row, below the title bar: 8 from the edges of the list, and the row is 44 high.
    Click-In $noise ($noise.w - 32) 62
    Start-Sleep -Milliseconds 400
    Check 'its button mutes the program in the volume mixer' (Test-Muted $tone.Id)
    [void](Save-Shot 'noise-3-muted' $noise 'the same row without a bar, its button red')
    Click-In $noise ($noise.w - 32) 62
    Start-Sleep -Milliseconds 400
    Check 'and takes that back' (-not (Test-Muted $tone.Id))
    [void](Save-Shot 'both' $null 'the overlay with both panels, hum in each')
    $hummed = Get-Heard $tone 'hum'
    Say ("look  noise-1-before.png must show: hum with a short grey bar, and no number; {0:0.00} s" -f (($early - $hummed[0]) / 1000))
    Say ("look  noise-2-steady.png must show: hum with a short bar in the accent, {0:0.00} s in whole seconds" -f (($late - $hummed[0]) / 1000))
    [void](Get-Log)
    Close-Panel 'noise'
    $log = Get-Log
    Check 'closing it stops it, and not the other' ($log -match 'panel noise stops' -and -not ($log -match 'panel who stops'))
    Close-Panel 'who'
    Check 'closing the other stops that' ((Get-Log) -match 'panel who stops')

    Say "`nReplay buffer (回放缓冲), of one program"
    Click-Rail 'replay'
    Check 'starts' ((Get-Log) -match 'panel replay starts')
    $replay = Get-Place 'replay'
    [void](Save-Shot 'replay-1-waits' $replay 'Waiting for one to play (等待 one 播放) where the wave would be, nothing drawn, the button grey, nothing under it')
    $other = Start-Tone 'hum' '--seconds 16 --hz 3000'
    $tone = Start-Tone 'one' '--seconds 16 --hz 1000 --on 300 --off 200'
    Start-Sleep -Milliseconds 6000
    [void](Save-Shot 'replay-2-records' $replay 'its pulses at the right on a line in the accent colour, no red dot, Save last (保存最近) about 5 s')
    # The large button: above it the wave, and below it the line of what happened last, 36 high, 8 from the edge.
    Click-In $replay ($replay.w / 2) ($replay.h - 1 - 52 - 24)
    Start-Sleep -Milliseconds 900
    [void](Save-Shot 'replay-3-saved' $replay 'under the button one line, lit: Saved (已保存), the time, about 5 s, and the folder icon')
    Check 'its button saves a file' ((Get-Saved).Count -eq 1) ((Get-Saved).Name -join ', ')
    # Pressing the line would open Explorer on the desktop people look at: what it would ask for is read from state.json,
    # where the line takes it from (the tests press it with Explorer left out).
    $line = @((Get-State).panels.replay.files)
    Check 'the line under the button is that file' ($line.Count -eq 1 -and $line[0].path -eq (Get-Saved)[-1].FullName) $line[0].path
    Send-Hook 6
    [void](Wait-Seen $false)
    Start-Sleep -Milliseconds 2500
    Send-Hook 1; Start-Sleep -Milliseconds 300; Send-Hook 2 2; Start-Sleep -Milliseconds 200; Send-Hook 3
    Start-Sleep -Milliseconds 1200
    Check 'with the overlay away it records on, and the sector saves' ((Get-Saved).Count -eq 2) ((Get-Saved).Name -join ', ')
    foreach ($file in Get-Saved) {
        $said = @(& "$Bin\record.exe" analyse $file.FullName --hz 1000 --on 300 --off 200 --not 3000)
        Check "$($file.Name) holds the tone, and not that of the other program" ($LASTEXITCODE -eq 0)
        $said | ForEach-Object { Say "        $_" }
    }
    Send-Hook 5
    [void](Wait-Seen $true)
    Start-Sleep -Milliseconds 300
    [void](Save-Shot 'replay-4-both' $replay 'under the button the file the sector saved, not lit')
    $line = @((Get-State).panels.replay.files)
    Check 'the line is now the file the sector saved' ($line.Count -eq 1 -and $line[0].path -eq (Get-Saved)[-1].FullName) $line[0].path
    [void](Get-Log)
    Close-Panel 'replay'
    Check 'closing it stops it' ((Get-Log) -match 'panel replay stops')
    foreach ($t in $tone, $other) { if (-not $t.HasExited) { Stop-Process -Id $t.Id } }

    Say "`nMixbar ends with a panel open, and starts again"
    Click-Rail 'who'
    Send-Hook 6
    [void](Wait-Seen $false)
    [void](Get-Log)
    Check 'it ends' (Stop-Mixbar)
    Check 'the panel stays open' ((Get-Log) -match 'panel who stops; it stays open')
    Start-Mixbar
    $log = Get-Log
    Check 'and records again before anybody looks' ($log -match 'panel who starts; it was open' -and -not (Test-Seen))
    Check 'the closed ones stay closed' (-not ($log -match 'panel (noise|replay|volume|output|media) starts'))
    [void](Stop-Mixbar)
}

function Measure-Mixbar([string]$what) {
    Start-Sleep -Seconds 3
    $cycles = [Win]::Cycles($script:mixbar.Handle)
    $from = [Win]::Now()
    Start-Sleep -Seconds 10
    $ms = ([Win]::Cycles($script:mixbar.Handle) - $cycles) / $perMs
    $took = [Win]::Now() - $from
    $script:mixbar.Refresh()
    Say ("  {0,-34} {1,8:0.00} ms CPU in {2:0.0} s = {3:0.000} % of a core | {4,3} threads | {5,4} handles | {6,6:0.0} MB private" -f `
        $what, $ms, ($took / 1000), ($ms / $took * 100), $script:mixbar.Threads.Count, $script:mixbar.HandleCount, ($script:mixbar.PrivateMemorySize64 / 1MB))
}
function Measure-Panels {
    $perMs = [Win]::CyclesPerMs()
    $tone = Start-Tone 'one' '--seconds 380 --db -60'
    Start-Mixbar
    Measure-Mixbar 'started, the overlay never shown'
    Send-Hook 5; [void](Wait-Seen $true)
    Assert-OnlyOurs (Get-Log)
    Measure-Mixbar 'overlay shown, nothing open'
    Send-Hook 6; [void](Wait-Seen $false)
    Measure-Mixbar 'overlay away, nothing open'
    foreach ($id in 'who', 'noise', 'replay') {
        Say "$id"
        Send-Hook 5; [void](Wait-Seen $true); Start-Sleep -Milliseconds 300
        Click-Rail $id
        if (-not ((Get-Log) -match "panel $id starts")) { throw "$id did not open" }
        Measure-Mixbar 'seen'
        Send-Hook 6; [void](Wait-Seen $false)
        Measure-Mixbar 'open, not seen'
        Send-Hook 5; [void](Wait-Seen $true); Start-Sleep -Milliseconds 300
        Close-Panel $id
        Send-Hook 6; [void](Wait-Seen $false)
        Check 'closed' ((Get-Log) -match "panel $id stops")
        Measure-Mixbar 'closed, overlay away'
    }
    # What is left behind may be there once. It must not grow, and it must come to rest.
    Say 'all three'
    Start-Sleep -Seconds 25
    Measure-Mixbar 'closed, half a minute later'
    foreach ($round in 1, 2) {
        Send-Hook 5; [void](Wait-Seen $true); Start-Sleep -Milliseconds 300
        foreach ($i in 1..10) { foreach ($id in 'who', 'noise', 'replay') { Click-Rail $id; Click-Rail $id } }
        Send-Hook 6; [void](Wait-Seen $false)
        $log = Get-Log
        Check 'ten times more each' ([regex]::Matches($log, 'panel \S+ starts').Count -eq 30 -and [regex]::Matches($log, 'panel \S+ stops').Count -eq 30)
        Start-Sleep -Seconds 25
        Measure-Mixbar "closed, half a minute later"
    }
    [void](Stop-Mixbar)
    Stop-Process -Id $tone.Id
}

if (Test-Path "$Work\saved") { Remove-Item "$Work\saved" -Recurse }
New-Item -ItemType Directory -Force $data, "$Work\saved" | Out-Null
$folder = "$Work\saved".Replace('\', '\\')
$key = "$tones\one.exe".ToLower().Replace('\', '\\')
[IO.File]::WriteAllText("$data\settings.json", "{`"language`":`"$Language`",`"wheel`":{`"sectors`":[`"who`",`"replay.save`",`"overlay`",`"nothing`"]},`"replay`":{`"seconds`":30,`"folder`":`"$folder`"}}")
[IO.File]::WriteAllText("$data\state.json", "{`"overlay`":{`"open`":[]},`"panels`":{`"replay`":{`"program`":{`"key`":`"$key`",`"name`":`"one`"}}}}")

try {
    if ($Cost) { Measure-Panels } else { Test-Panels }
} catch {
    $script:wrong++
    Say "WRONG $_ at line $($_.InvocationInfo.ScriptLineNumber)"
} finally {
    Get-Process -Name ding, hum, one, mixbar -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$tones\*" -or $_.Id -eq $script:mixbar.Id } | Stop-Process
    Say "`n$script:wrong wrong"
}
