# Checks that Mixbar starts and that nothing is lost, whatever became of its files: nonsense in settings.json and
# state.json, files that were cut off, a folder that cannot be written, and Mixbar killed while it saves and while it
# mutes others for Solo.
#
#   tools\check-files.ps1 -Work D:\tmp\mixbar-files
#
# Mixbar runs on a hidden desktop with data folders of its own and with --sessions-under, so that it sees the sound of
# copies of tone.exe only, 60 dB below full scale. Its host window gets the messages that the keyboard hook would
# send; no key is pressed. Mutes are read back from Core Audio by sessions.exe. The sessions of everybody else, the
# output devices and the master volume are read before and after, and at every step.
#
# --sessions-under does not cover the output device and the players, and the default wheel has a sector for each. When
# Mixbar cannot read settings.json it uses that wheel, and some steps here bring that about. Mixbar itself refuses to
# change those two when it runs for a check (src\core\reach.h). Besides, this script only chooses a sector when the
# log says that the wheel is its own, and its two sectors are where the default wheel has them too.
#
# A full disk is not made here: it takes a disk. For Mixbar it is the same as the folder that cannot be written, with
# another error; the unit tests of the store have both.
#
# Prints a line for each step and ends with the number of steps that went wrong. Pictures of the notices are in
# <Work>\*.png.
param(
    [Parameter(Mandatory)][string]$Work,
    [string]$Bin = '',  # build\x64\bin\Release of this checkout
    [int]$Kills = 40,
    [switch]$Inner
)
$ErrorActionPreference = 'Stop'
if (-not $Bin) { $Bin = Join-Path $PSScriptRoot '..\build\x64\bin\Release' }
$Bin = (Resolve-Path -LiteralPath $Bin).Path
. "$PSScriptRoot\sound-watch.ps1"
$heard = Get-Sound  # both here and on the hidden desktop: what Mixbar must leave alone

if (-not $Inner) {
    New-Item -ItemType Directory -Force "$Work\tones" | Out-Null
    $Work = (Resolve-Path -LiteralPath $Work).Path
    $tones = "$Work\tones"
    foreach ($name in 'game', 'music', 'chat') { Copy-Item "$Bin\tone.exe" "$tones\$name.exe" -Force }
    if (Test-Path "$Work\result.txt") { Remove-Item "$Work\result.txt" }
    if (Test-Path "$Work\data") { Remove-Item "$Work\data" -Recurse -Force }
    # Who else has sound: device, process, mute, volume. Not the peak, which is their business.
    function Others {
        & "$Bin\sessions.exe" | Where-Object { $_ -notlike "*$tones*" } | ForEach-Object { $_ -replace '  (playing|-      )  peak \S+', '' }
    }
    $before = @(Others)
    & "$PSScriptRoot\run-hidden.ps1" -Exe powershell.exe -Seconds 580 -WorkingDirectory $Work `
        -Arguments "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Work `"$Work`" -Bin `"$Bin`" -Kills $Kills -Inner"
    $changed = @(Compare-Object $before @(Others))
    if ($changed) { "`nEverybody else, differences (programs that came or went, or were changed by somebody):"; $changed | ForEach-Object { "$($_.SideIndicator) $($_.InputObject)" } }
    else { "`nEverybody else: $($before.Count) lines, identical.`n" }
    Get-Content -LiteralPath "$Work\result.txt" -Encoding utf8
    Show-Sound $heard
    return
}

# ---------------------------------------------------------------- on the hidden desktop

Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @'
using System;
using System.Diagnostics;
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
    [DllImport("user32")] static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c);
    // A window of this process and class; of those of the interface (Mixbar.Ui), one that is shown and not higher than a notice.
    public static IntPtr Find(int pid, string cls) {
        SetThreadDpiAwarenessContext((IntPtr)(-4));
        IntPtr found = IntPtr.Zero;
        EnumDesktopWindows(IntPtr.Zero, (h, p) => {
            int owner; GetWindowThreadProcessId(h, out owner);
            var s = new StringBuilder(256); GetClassNameW(h, s, 256);
            RECT r; GetWindowRect(h, out r);
            if (owner != pid || s.ToString() != cls || (cls == "Mixbar.Ui" && (!IsWindowVisible(h) || r.b - r.t > 400))) return true;
            found = h;
            return false;
        }, IntPtr.Zero);
        return found;
    }
    public static void Shot(IntPtr h, string path) {
        SetThreadDpiAwarenessContext((IntPtr)(-4));
        RECT r; GetWindowRect(h, out r);
        using (var bmp = new Bitmap(r.r - r.l, r.b - r.t, PixelFormat.Format32bppRgb)) {
            using (var g = Graphics.FromImage(bmp)) { IntPtr dc = g.GetHdc(); PrintWindow(h, dc, 2); g.ReleaseHdc(dc); }
            bmp.Save(path, ImageFormat.Png);
        }
    }
    // Lets the wheel's key go and kills the process so many milliseconds later, more exactly than a script could.
    public static void LetGoAndKill(IntPtr h, uint m, Process p, double ms) {
        var clock = Stopwatch.StartNew();
        PostMessageW(h, m, (IntPtr)3, IntPtr.Zero);
        while (clock.Elapsed.TotalMilliseconds < ms) { }
        p.Kill();
        p.WaitForExit();
    }
}
'@

$tones = "$Work\tones"
$script:wrong = 0
$utf8 = New-Object Text.UTF8Encoding $false
function Say([string]$line) { Add-Content -LiteralPath "$Work\result.txt" -Value $line -Encoding utf8 }
function Check([string]$what, $ok, [string]$saw = '') {
    Assert-Sound $heard
    if (-not $ok) { $script:wrong++ }
    Say ("{0,-5} {1}{2}" -f $(if ($ok) { 'ok' } else { 'WRONG' }), $what, $(if ($saw) { "   [$saw]" }))
}

# ---- Mixbar

$hook = 0x8000 + 10  # kMsgHook in src\app\main.cpp; the numbers are wheel::Event
# A new data folder with these files.
function New-Data([string]$name, [string]$settings, [string]$state) {
    $script:data = "$Work\data\$name"
    New-Item -ItemType Directory -Force $script:data | Out-Null
    if ($settings) { [IO.File]::WriteAllText("$data\settings.json", $settings, $utf8) }
    if ($state) { [IO.File]::WriteAllText("$data\state.json", $state, $utf8) }
}
function Start-Mixbar {
    Assert-Sound $heard
    $script:own = $false
    $script:mixbar = Start-Guarded "$Bin\mixbar.exe" "--data `"$data`" --sessions-under `"$tones`" --screen 1920x1080@96" "$data\mixbar.log"
    for ($i = 0; $i -lt 400 -and -not $mixbar.HasExited; ++$i) {
        $script:hostWindow = [Win]::Find($mixbar.Id, 'Mixbar.Host')
        if ($hostWindow -ne [IntPtr]::Zero) {
            Start-Sleep -Milliseconds 500
            $script:own = (Get-StartLog) -match '  sectors: none, none, solo, none, widgets, none, none, none\r?\n'
            return -not $mixbar.HasExited
        }
        Start-Sleep -Milliseconds 10
    }
    return $false
}
function Hook([int]$event, [IntPtr]$param = [IntPtr]::Zero, [int]$wait = 150) {
    Assert-Sound $heard
    [void][Win]::PostMessageW($hostWindow, $hook, [IntPtr]$event, $param)
    Start-Sleep -Milliseconds $wait
}
# The wheel over the game, with this sector chosen and not let go.
$solo = 2; $widgets = 4  # as in kDefaults in src\app\actions.cpp
function Aim([int]$sector) {
    if (-not $own) { throw 'the log does not say that the wheel is this script''s, so no sector is chosen' }
    if ($sector -ne $solo -and $sector -ne $widgets) { throw "sector $sector is not for this script" }
    Hook 1 $gameWindow 60
    Hook 2 ([IntPtr]$sector) 20
}
function Choose([int]$sector) { Aim $sector; Hook 3 }
# Opens the overlay and the wheel and closes them, and ends Mixbar. Says whether all went well.
function Use-AndStop {
    Hook 5 $gameWindow 300
    Hook 5 $gameWindow 200
    Hook 1 $gameWindow
    Hook 4
    return Stop-Mixbar
}
function Stop-Mixbar {
    [void][Win]::PostMessageW($hostWindow, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    return $mixbar.WaitForExit(8000) -and $mixbar.ExitCode -eq 0
}
function Notice([string]$name) {
    Start-Sleep -Milliseconds 300
    $h = [Win]::Find($mixbar.Id, 'Mixbar.Ui')
    if ($h -eq [IntPtr]::Zero) { return $false }
    [Win]::Shot($h, "$Work\$name.png")
    return $true
}
function Read-Json([string]$path) { try { [IO.File]::ReadAllText($path) | ConvertFrom-Json } catch { $null } }

# ---- sound

$script:pids = @{}
function Start-Tone([string]$name, [string]$arguments) {
    $out = "$Work\$name.out"
    Start-Process "$tones\$name.exe" "--seconds 580 $arguments" -WindowStyle Hidden -RedirectStandardOutput $out
    $want = 1 + [int]($arguments -match 'window')
    for ($i = 0; $i -lt 200 -and @(Get-Content $out).Count -lt $want; ++$i) { Start-Sleep -Milliseconds 20 }
    foreach ($line in Get-Content $out) { $k, $v = $line -split ' '; if ($k -eq 'pid') { $script:pids[$name] = $v } else { $script:gameWindow = [IntPtr][Convert]::ToInt64($v, 16) } }
}
function Get-Muted { @(& "$Bin\sessions.exe" | Where-Object { $_ -like "*$tones*" -and $_ -match 'MUTED' }).Count }
function Wait-Muted([int]$count) {
    for ($i = 0; $i -lt 60 -and (Get-Muted) -ne $count; ++$i) { Start-Sleep -Milliseconds 30 }
    return Get-Muted
}

$ownWheel = '{ "wheel": { "sectors": ["none", "none", "solo", "none", "widgets", "none", "none", "none"] } }'
$good = @'
{
  "overlay": {
    "open": ["volume", "who", "replay", "widgets"],
    "places": [
      {"width": 1920, "height": 1080, "dpi": 96, "panels": [
        {"id": "volume", "x": 100, "y": 12, "w": 560, "h": 400, "collapsed": false},
        {"id": "who", "x": 672, "y": 12, "w": 420, "h": 380, "collapsed": false},
        {"id": "replay", "x": 1104, "y": 12, "w": 380, "h": 420, "collapsed": false},
        {"id": "widgets", "x": 1496, "y": 12, "w": 340, "h": 231, "collapsed": false}]},
      {"width": 2560, "height": 1440, "dpi": 144, "panels": [
        {"id": "volume", "x": 150, "y": 18, "w": 840, "h": 600, "collapsed": true}]}
    ]
  },
  "panels": {
    "replay": {
      "program": {"key": "TONES\\music.exe", "name": "music", "path": "TONES\\music.exe"},
      "files": [{"path": "TONES\\no.wav", "what": "music", "seconds": 30, "at": 1733600000}]
    }
  },
  "solo": {"muted": [{"session": "a", "instance": "b", "path": "c", "name": "d"}]},
  "widgets": {
    "hidden": false,
    "all": [
      {"id": 1, "type": "waveform", "look": {"opacity": 0.8, "background": true, "hideOverFullScreen": false, "hideFromCapture": false},
       "settings": {"program": "TONES\\music.exe", "programName": "music", "style": "bars", "colour": "white", "mirrored": true}},
      {"id": 2, "type": "later", "look": {}, "settings": {"kept": [1, 2, 3]}}
    ],
    "arrangements": [
      {"monitors": [{"x": 0, "y": 0, "width": 1920, "height": 1080, "dpi": 96}],
       "places": [{"id": 1, "monitor": 0, "x": 700, "y": 900, "w": 360, "h": 96}]}
    ]
  },
  "later": {"kept": true}
}
'@.Replace('TONES', $tones.Replace('\', '\\'))

try {
    Start-Tone game '--window --hz 300'
    Start-Tone music '--hz 400'
    Start-Tone chat '--hz 500'
    Start-Sleep -Milliseconds 500
    foreach ($id in $pids.Values) { & "$Bin\sessions.exe" --under $tones --set $id unmute | Out-Null }  # Windows remembers the last run

    Say '-- settings.json'
    $nonsense = '{"wheel": {"sectors": [1, null, "nosuch", {"a": []}, "", "widgets", "solo", true, "none"]}, "overlay": {"hotkey": "q"},' +
        ' "output": {"skip": "all"}, "media": {"player": 7}, "replay": {"seconds": 1e300, "folder": ["x"]}, "later": {"kept": 1}}'
    New-Data 'nonsense' $nonsense $good
    Check 'values of the wrong kind: it starts' (Start-Mixbar)
    Check 'and says that the hotkey cannot be one' (Notice '1-hotkey')
    Check 'works and ends' (Use-AndStop)
    Check 'the file is as it was' ([IO.File]::ReadAllText("$data\settings.json") -ceq $nonsense)

    $mistake = "{`n  `"overlay`": { `"hotkey`": `"ctrl+f9`" },`n  `"replay`": { `"seconds`": 60 }`n  `"wheel`": { `"sectors`": [`"solo`"] }`n}`n"
    New-Data 'mistake' $mistake
    Check 'a comma is missing after line 3: it starts' (Start-Mixbar)
    Check 'and says so' ((Notice '2-mistake') -and (Get-StartLog) -match 'settings\.json makes no sense from line 4')
    Check 'what comes before it counts' ((Get-StartLog) -match 'overlay on Ctrl\+F9')
    Check 'works and ends' (Use-AndStop)
    Check 'the file is as it was' ([IO.File]::ReadAllText("$data\settings.json") -ceq $mistake)

    New-Data 'locked' $ownWheel $good
    $lock = [IO.File]::Open("$data\settings.json", 'Open', 'ReadWrite', 'None')
    Check 'somebody else has it to himself: it starts' (Start-Mixbar)
    Check 'and says so' (Notice '3-locked')
    $lock.Close()
    Check 'works and ends' (Use-AndStop)
    Check 'the file is as it was' ([IO.File]::ReadAllText("$data\settings.json") -ceq $ownWheel)

    Say '-- state.json'
    New-Data 'good' $ownWheel $good
    Check 'as it should be: it starts' (Start-Mixbar)
    Check 'and has nothing to say' (-not (Notice 'none'))
    Choose $widgets; Start-Sleep -Milliseconds 400
    Check 'works and ends' (Use-AndStop)
    $now = Read-Json "$data\state.json"
    Check 'the widgets were hidden; what it does not know is kept' ($now.widgets.hidden -and $now.later.kept -and ($now.widgets.all | Where-Object { $_.type -eq 'later' }).settings.kept.Count -eq 3)
    Check 'nothing was put aside' (-not (Test-Path "$data\state.json.bak"))

    $bad = @()
    $cuts = 1..16 | ForEach-Object { [int]($good.Length * $_ / 17) }
    foreach ($at in $cuts) {
        $half = $good.Substring(0, $at)
        New-Data "cut-$at" $ownWheel $half
        $ok = Start-Mixbar
        if ($at -eq $cuts[8]) { $ok = (Notice '4-cut') -and $ok }
        Choose $widgets  # without widgets this opens their panel: something to save in any case
        $ok = (Use-AndStop) -and $ok
        $kept = (Test-Path "$data\state.json.bak") -and [IO.File]::ReadAllText("$data\state.json.bak") -ceq $half
        if (-not $ok -or -not $kept -or -not (Read-Json "$data\state.json")) { $bad += "$at (ran $ok, kept $kept)" }
    }
    Check "cut off at $($cuts.Count) places: starts, works, saves, keeps the old one as .bak" (-not $bad) ($bad -join ', ')

    # Every value in turn becomes something else.
    $values = @([regex]::Matches($good, '(?<=: |\[|, )("[^"]*"(?!:)|-?[\d.]+|true|false)'))
    $others = '-1', '1e300', '0', 'null', '"x"', '[]', '{"a": 1}', '2147483647', '""', '[[], null, -5]'
    $bad = @(); $runs = 0
    for ($i = 0; $i -lt 30; ++$i) {
        # A third of them at once, from the end on, so that the places stay right.
        $text = $good
        for ($v = $values.Count - 1; $v -ge 0; --$v) {
            if (($v * 7 + $i) % 3) { continue }
            $text = $text.Remove($values[$v].Index, $values[$v].Length).Insert($values[$v].Index, $others[($v * 3 + $i) % $others.Count])
        }
        New-Data "values-$i" $ownWheel $text
        $ok = Start-Mixbar
        Choose $widgets
        $ok = (Use-AndStop) -and $ok
        ++$runs
        if (-not $ok -or (Get-StartLog) -notmatch 'Mixbar exited' -or -not (Read-Json "$data\state.json")) { $bad += $i }
    }
    Check "$runs files with other values in a third of the $($values.Count) places: starts, works, saves" (-not $bad) ($bad -join ', ')

    Say '-- a folder that cannot be written'
    New-Data 'denied' $ownWheel $good
    [IO.File]::WriteAllText("$data\mixbar.log", '')
    # No file can be made or replaced in it. Everything in it can be read, and the log, which is there, be added to.
    # Not the short form (W): it takes SYNCHRONIZE along, and without that nothing can be read either.
    icacls $data /deny '*S-1-1-0:(WD,DC)' | Out-Null
    if ([IO.File]::ReadAllText("$data\settings.json") -cne $ownWheel) { throw 'settings.json cannot be read' }
    try {
        Check 'it starts' (Start-Mixbar)
        Choose $widgets
        Check 'the widgets are hidden: it says that this is not kept' (Notice '5-denied')
        Choose $solo
        Check 'Solo says that it does not begin, because it could not give the sound back after a crash' (Notice '6-solo')
        Check 'and mutes nobody' ((Wait-Muted 0) -eq 0)  # second: on a busy computer this takes longer than the notice stays
        Check 'the file is as it was' ([IO.File]::ReadAllText("$data\state.json") -ceq $good)
    } finally { icacls $data /remove:d '*S-1-1-0' | Out-Null }
    Check 'works and ends; the folder could be written again by then' (Use-AndStop)
    Check 'so the widgets are hidden after all' ((Read-Json "$data\state.json").widgets.hidden -eq $true)

    Say '-- killed'
    $random = New-Object Random 7
    New-Data 'killed' $ownWheel $good
    $bad = @(); $cutShort = 0; $left = 0
    for ($i = 0; $i -lt $Kills; ++$i) {
        if (-not (Start-Mixbar)) { $bad += "$i did not start"; break }
        if ((Wait-Muted 0) -ne 0) { $bad += "$i left somebody muted" }
        Aim $solo
        $ending = $i % 3 -eq 2
        if ($ending) {  # it is on, and is killed as it ends
            Hook 3
            if ((Wait-Muted 2) -ne 2) { $bad += "$i Solo did not begin" }
            Aim $solo
        }
        [Win]::LetGoAndKill($hostWindow, $hook, $mixbar, $random.NextDouble() * 45)
        $muted = Get-Muted
        if ($muted) { ++$left }
        if (-not (Read-Json "$data\state.json")) { $bad += "$i broke state.json" }
        if ($muted -and -not (Read-Json "$data\state.json").solo.muted) { $bad += "$i muted without a record" }
        if (Test-Path "$data\state.json.tmp") { ++$cutShort }
    }
    Check "$Kills times, 0 to 45 ms after Solo was chosen: it starts, and nobody stays muted" (-not $bad) `
        "$left times somebody was muted when it died, $cutShort times it was writing$(if ($bad) { '; ' + ($bad -join ', ') })"

    $bad = @(); $cutShort = 0; $saved = 0
    for ($i = 0; $i -lt $Kills; ++$i) {
        if (-not (Start-Mixbar)) { $bad += "$i did not start"; break }
        $before = (Read-Json "$data\state.json").widgets.hidden
        Aim $widgets
        [Win]::LetGoAndKill($hostWindow, $hook, $mixbar, 140 + $random.NextDouble() * 40)
        $after = Read-Json "$data\state.json"
        if (-not $after -or $after.widgets.all.Count -ne 2 -or -not $after.later.kept) { $bad += "$i lost something" }
        if ($after.widgets.hidden -ne $before) { ++$saved }
        if (Test-Path "$data\state.json.tmp") { ++$cutShort }
    }
    Check "$Kills times, 140 to 180 ms after the widgets were switched: the file is the old one or the new one" (-not $bad) `
        "$saved times the new one, $cutShort times it was writing$(if ($bad) { '; ' + ($bad -join ', ') })"
    Check 'after all that it starts' (Start-Mixbar)
    Check 'works and ends' (Use-AndStop)
    Check 'nobody is muted' ((Wait-Muted 0) -eq 0)
    Check 'nothing was put aside' (-not (Test-Path "$data\state.json.bak"))
} catch {
    $script:wrong++
    Say "stopped: $_ $($_.ScriptStackTrace)"
} finally {
    if ($script:mixbar -and -not $mixbar.HasExited) { $mixbar.Kill() }
    foreach ($id in $pids.Values) {
        & "$Bin\sessions.exe" --under $tones --set $id unmute | Out-Null
        Stop-Process -Id $id -Force -ErrorAction SilentlyContinue
    }
    Say "`n$($script:wrong) wrong"
}
