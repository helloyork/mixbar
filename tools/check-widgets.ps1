# Checks the widgets as they are used, in a real Mixbar: added, moved, set up, hidden, shown, and there again after a
# restart.
#
#   tools\check-widgets.ps1 -Work D:\tmp\mixbar-widgets [-Cost] [-Language en|zh-CN]
#
# Mixbar runs on a hidden desktop with data of its own, sees no programs but copies of tone.exe (--sessions-under), and
# its windows get the messages that the keyboard hook and the mouse would send. Nothing is pressed or moved on the user's
# desktop, and no panel is open but Widgets, so nothing can reach the real volume or the real devices.
#
# A new waveform listens to everything the computer plays, so for a few seconds this one does too. It keeps nothing, and
# there are no pictures before it has been given one of the tones to listen to.
#
# Prints a line for each step and ends with the number of steps that went wrong. Pictures are in <Work>\*.png. What a
# window of a hidden desktop cannot show: Windows gives none of them the focus, so "takes no focus" is only known from
# the styles, and no program is ever in front, so hiding behind a full-screen program is left to the unit tests.
#
# About a minute. -Cost measures instead what Mixbar uses with one waveform while there is sound, in silence and hidden,
# and with three, and what it holds after a waveform has come and gone many times (three minutes). The waveform draws with
# DWM's frames, so this starts with how often there is one: when the monitors are off it is about four times a second, and
# the numbers say nothing about a screen that is on.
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
New-Item -ItemType Directory -Force "$Work\tones", "$Work\data" | Out-Null
$Work = (Resolve-Path -LiteralPath $Work).Path
$tones = "$Work\tones"
$data = "$Work\data"

. "$PSScriptRoot\sound-watch.ps1"
$heard = Get-Sound  # both here and on the hidden desktop: what Mixbar must leave alone

if (-not $Inner) {
    foreach ($name in 'music', 'game') { Copy-Item "$Bin\tone.exe" "$tones\$name.exe" -Force }
    foreach ($old in 'result.txt', 'data\state.json', 'data\mixbar.log') { if (Test-Path "$Work\$old") { Remove-Item "$Work\$old" } }
    Get-ChildItem $Work -Filter *.png | Remove-Item
    $more = if ($Cost) { '-Cost' } else { '' }
    & "$PSScriptRoot\run-hidden.ps1" -Exe powershell.exe -Seconds 300 -WorkingDirectory $Work `
        -Arguments "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Work `"$Work`" -Bin `"$Bin`" -Language $Language $more -Inner"
    Get-Content -LiteralPath "$Work\result.txt" -Encoding utf8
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
    [StructLayout(LayoutKind.Sequential)] struct POINT { public int x, y; }
    delegate bool EnumProc(IntPtr h, IntPtr p);
    [DllImport("user32")] static extern bool EnumDesktopWindows(IntPtr d, EnumProc f, IntPtr p);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetClassNameW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32", CharSet = CharSet.Unicode)] static extern int GetWindowTextW(IntPtr h, StringBuilder s, int n);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr h, out int pid);
    [DllImport("user32")] static extern bool GetWindowRect(IntPtr h, out RECT r);
    [DllImport("user32")] public static extern bool IsWindowVisible(IntPtr h);
    [DllImport("user32")] public static extern bool PostMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] static extern IntPtr SendMessageW(IntPtr h, uint m, IntPtr w, IntPtr l);
    [DllImport("user32")] static extern bool PrintWindow(IntPtr h, IntPtr dc, uint flags);
    [DllImport("user32")] static extern IntPtr SetThreadDpiAwarenessContext(IntPtr c);
    [DllImport("user32")] static extern IntPtr WindowFromPoint(POINT p);
    [DllImport("user32")] public static extern int GetWindowLongW(IntPtr h, int index);
    [DllImport("user32")] public static extern IntPtr GetForegroundWindow();
    [DllImport("user32")] static extern bool GetWindowDisplayAffinity(IntPtr h, out uint affinity);
    [DllImport("user32")] public static extern bool SetWindowPos(IntPtr h, IntPtr after, int x, int y, int w, int t, uint flags);
    [DllImport("kernel32")] static extern IntPtr OpenThread(uint access, bool inherit, int id);
    [DllImport("kernel32")] static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32")] static extern int GetThreadDescription(IntPtr thread, out IntPtr name);
    [DllImport("kernel32")] static extern IntPtr LocalFree(IntPtr p);
    [DllImport("kernel32")] static extern bool QueryProcessCycleTime(IntPtr process, out ulong cycles);
    [DllImport("kernel32")] static extern bool QueryThreadCycleTime(IntPtr thread, out ulong cycles);
    [DllImport("kernel32")] static extern IntPtr GetCurrentThread();
    [DllImport("dwmapi")] static extern int DwmFlush();
    public static void Aware() { SetThreadDpiAwarenessContext((IntPtr)(-4)); }
    public static double Now() { return System.Diagnostics.Stopwatch.GetTimestamp() * 1000.0 / System.Diagnostics.Stopwatch.Frequency; }
    // The windows of a process with this class and this title, or any title.
    public static IntPtr[] All(int pid, string cls, string title) {
        var found = new List<IntPtr>();
        EnumDesktopWindows(IntPtr.Zero, (h, p) => {
            int owner; GetWindowThreadProcessId(h, out owner);
            if (owner != pid) return true;
            var s = new StringBuilder(256); GetClassNameW(h, s, 256);
            var t = new StringBuilder(256); GetWindowTextW(h, t, 256);
            if (s.ToString() == cls && (title == "" || t.ToString() == title)) found.Add(h);
            return true;
        }, IntPtr.Zero);
        return found.ToArray();
    }
    public static int[] Bounds(IntPtr h) { Aware(); RECT r; GetWindowRect(h, out r); return new[] { r.l, r.t, r.r - r.l, r.b - r.t }; }
    public static IntPtr At(int x, int y) { Aware(); return WindowFromPoint(new POINT { x = x, y = y }); }
    public static uint Affinity(IntPtr h) { uint a; return GetWindowDisplayAffinity(h, out a) ? a : 99; }
    public static string ThreadName(int id) {
        IntPtr thread = OpenThread(0x0800, false, id), name;
        if (thread == IntPtr.Zero) return "";
        string s = GetThreadDescription(thread, out name) >= 0 ? Marshal.PtrToStringUni(name) : "";
        LocalFree(name);
        CloseHandle(thread);
        return s;
    }
    // All of a window, or a part of it.
    public static void Shot(IntPtr h, string path, int x, int y, int w, int t) {
        Aware();
        RECT r; GetWindowRect(h, out r);
        using (var all = new Bitmap(r.r - r.l, r.b - r.t, PixelFormat.Format32bppRgb)) {
            using (var g = Graphics.FromImage(all)) {
                IntPtr dc = g.GetHdc();
                PrintWindow(h, dc, 2);
                g.ReleaseHdc(dc);
            }
            if (w <= 0) all.Save(path, ImageFormat.Png);
            else using (var part = all.Clone(new Rectangle(x, y, w, t), all.PixelFormat)) part.Save(path, ImageFormat.Png);
        }
    }
    static IntPtr Pack(int x, int y) { return (IntPtr)((y << 16) | (x & 0xFFFF)); }
    // Client pixels. The answer comes back when the window has dealt with it.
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

function Start-Mixbar {
    Assert-Sound $heard
    $script:mixbar = Start-Guarded "$Bin\mixbar.exe" "--data `"$data`" --sessions-under `"$tones`" --screen 1920x1080@96" "$data\mixbar.log"
    for ($i = 0; $i -lt 400 -and -not $script:mixbar.HasExited; ++$i) {
        $script:main = @([Win]::All($script:mixbar.Id, 'Mixbar.Host', ''))[0]
        if ($script:main) { Start-Sleep -Milliseconds 1200; return }
        Start-Sleep -Milliseconds 25
    }
    throw 'Mixbar did not start'
}
function Stop-Mixbar {
    [void][Win]::PostMessageW($script:main, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    $script:mixbar.WaitForExit(8000)
}
# What the keyboard hook sends (kMsgHook in src\app\main.cpp, wheel::Event): 1 the wheel opens, 2 a sector is chosen,
# 3 let go, 5 the overlay's hotkey, 6 Esc.
function Hook([int]$event, [int]$param = 0) { Assert-Sound $heard; [void][Win]::PostMessageW($script:main, 0x8000 + 10, [IntPtr]$event, [IntPtr]$param); Start-Sleep -Milliseconds 400 }
# The sector of the widgets is the first one, at the top. With a name, there is a picture of the wheel before it is let go.
function Flick([string]$name = '') {
    Hook 1; Hook 2 0
    if ($name) { [Win]::Shot(@([Win]::All($script:mixbar.Id, 'Wheel.Window', ''))[0], "$Work\$name.png", 0, 0, 0, 0) }
    Hook 3
}
function Overlay {
    foreach ($h in [Win]::All($script:mixbar.Id, 'Mixbar.Ui', '')) { if ([Win]::Bounds($h)[3] -ge 1080) { return $h } }
    [IntPtr]::Zero
}
function Seen { $h = Overlay; $h -ne [IntPtr]::Zero -and [Win]::IsWindowVisible($h) }
# The title of a widget's window, in the language Mixbar speaks here.
$title = if ($Language -eq 'en') { 'Mixbar widget' } else { 'Mixbar ' + [char]0x6302 + [char]0x4EF6 }
function Windows { , @([Win]::All($script:mixbar.Id, 'Mixbar.Ui', $title)) }
function ShownWindows { , @((Windows) | Where-Object { [Win]::IsWindowVisible($_) }) }
function Captures {
    $script:mixbar.Refresh()
    @($script:mixbar.Threads | Where-Object { [Win]::ThreadName($_.Id) -eq 'Mixbar capture' }).Count
}
# Until the changes of the last action are in the file.
function State { Start-Sleep -Milliseconds 800; (Read-Shared "$data\state.json") | ConvertFrom-Json }
# Where a widget is, in pixels.
function Place([int]$id) { @((State).widgets.arrangements[0].places | Where-Object { $_.id -eq $id })[0] }
function Text($p) { "$($p.x),$($p.y) $($p.w)x$($p.h)" }

# ---- the mouse. The screen is at 96 dpi, so these are pixels and DIPs.

function Click([int]$x, [int]$y) { Assert-Sound $heard; $h = Overlay; [Win]::Move($h, $x, $y, $false); [Win]::Down($h, $x, $y); [Win]::Up($h, $x, $y); Start-Sleep -Milliseconds 500 }
function Leave { [Win]::Move((Overlay), 1500, 60, $false); Start-Sleep -Milliseconds 400 }
function Carry([int[]]$from, [int[]]$to) {
    $h = Overlay
    [Win]::Move($h, $from[0], $from[1], $false); [Win]::Down($h, $from[0], $from[1])
    for ($i = 1; $i -le 50; ++$i) { [Win]::Move($h, [int]($from[0] + ($to[0] - $from[0]) * $i / 50), [int]($from[1] + ($to[1] - $from[1]) * $i / 50), $true); Start-Sleep -Milliseconds 15 }
    Start-Sleep -Milliseconds 150
}
function Drop([int[]]$at) { [Win]::Up((Overlay), $at[0], $at[1]); Start-Sleep -Milliseconds 500 }
function Picture([string]$name) { [Win]::Shot((Overlay), "$Work\$name.png", 0, 0, 0, 0) }

# The panel is where state.json puts it. Below its title bar of 40, which has the switch for all of them, are two tiles of
# 152x84 in a row, with 8 between; the one after the last widget adds another.
$panel = @{ x = 100; y = 12; w = 340; h = 231 }
function Click-Tile([int]$tile) { Click ($panel.x + 90 + 160 * (($tile - 1) % 2)) ($panel.y + 82 + 92 * [Math]::Floor(($tile - 1) / 2)) }
function Add-Widget([int]$after) { Click-Tile ($after + 1) }
function Click-Switch { Click ($panel.x + 250) ($panel.y + 20) }
# The settings card is 320x522, 12 to the right of its widget, and as far up as half of the difference in height, unless
# the screen ends before that.
function Card($widget) { @(($widget.x + $widget.w + 12), [int][Math]::Min($widget.y + $widget.h / 2 - 261, 1068 - 522)) }
$on = @{ filled = 160, 70; source = 200, 124; third = 200, 235; white = 140, 162; background = 284, 348; capture = 284, 444; remove = 160, 488 }
function Click-Card($widget, [string]$what) { $c = Card $widget; Click ($c[0] + $on[$what][0]) ($c[1] + $on[$what][1]) }

function Start-Tone([string]$name, [string]$arguments) {
    $p = Start-Process "$tones\$name.exe" $arguments -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Work\$name.out"
    $null = $p.Handle
    $p
}
$playing = '--seconds 290 --db -50 --hz 300 --on 700 --off 300'
function Wait-Until([scriptblock]$what, [int]$ms) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    while (-not (& $what)) { if ($clock.ElapsedMilliseconds -gt $ms) { return $false }; Start-Sleep -Milliseconds 50 }
    $true
}

function Test-Widgets {
    $music = Start-Tone 'music' $playing
    $game = Start-Tone 'game' '--seconds 230 --db -70 --visible-window'
    [void](Wait-Until { (Get-Content "$Work\game.out" -Raw) -match 'window 0x' } 4000)
    $below = [IntPtr][Convert]::ToInt64([regex]::Match((Get-Content "$Work\game.out" -Raw), 'window (0x\S+)').Groups[1].Value, 16)
    [void][Win]::SetWindowPos($below, [IntPtr]::Zero, 100, 360, 1200, 600, 0x10)

    Say '-- with no widget'
    Start-Mixbar
    Check 'there is no window, and nobody listens' ((Windows).Count -eq 0 -and (Captures) -eq 0)
    Flick 'wheel-1-none'
    Check 'the sector opens the panel to add one' ((Seen) -and (LogSince) -match 'panel widgets starts')
    Leave; Picture '1-empty'

    Say '-- added'
    Add-Widget 0
    $log = LogSince
    Check 'it runs, on the overlay' ($log -match 'widget 1, waveform, starts' -and $log -match 'widget 1 on the overlay')
    Check 'its window is not shown' ((Windows).Count -eq 1 -and (ShownWindows).Count -eq 0)
    Check 'one thread listens' ((Captures) -eq 1) "$(Captures)"
    $w = Place 1
    Check 'it is at the bottom in the middle, above the taskbar' ((Text $w) -eq '780,924 360x96') (Text $w)
    Click-Card $w 'source'; Click-Card $w 'third'  # everything, game, music
    $settings = @((State).widgets.all)[0].settings
    Check 'on its card it is given one program to listen to' ($settings.programName -eq 'music') $settings.program
    Check 'still one thread' ((Captures) -eq 1) "$(Captures)"
    Start-Sleep -Milliseconds 5000
    Leave; Picture '2-card'

    Say '-- moved, resized, set up'
    Carry @(960, 972) @(640, 500); Drop @(640, 500)
    $w = Place 1
    Check 'moved freely' ((Text $w) -eq '460,452 360x96') (Text $w)
    Carry @(640, 500) @(963, 543)
    Picture '3-dragged'
    Drop @(963, 543)
    $w = Place 1
    Check 'the middle of the screen holds it' ((Text $w) -eq '780,492 360x96') (Text $w)
    Carry @(960, 540) @(640, 500); Drop @(640, 500)
    Carry @(822, 500) @(922, 500); Drop @(922, 500)
    $w = Place 1
    Check 'wider by its right edge' ((Text $w) -eq '460,452 460x96') (Text $w)
    Carry @(690, 500) @(900, 700); Hook 6; Drop @(900, 700)
    Check 'Esc in the middle of a drag: it is where it was, and the overlay is there' ((Seen) -and (Text (Place 1)) -eq '460,452 460x96')
    Click-Card $w 'filled'; Click-Card $w 'white'
    $kept = @((State).widgets.all)[0]
    Check 'another style and colour' ($kept.settings.style -eq 'filled' -and $kept.settings.colour -eq 'white') "$($kept.settings.style), $($kept.settings.colour)"
    Leave; Picture '4-set-up'
    Hook 6
    Check 'Esc closes the card first' (Seen)
    Leave; Picture '5-card-closed'
    Hook 6
    Check 'and then the overlay' (-not (Seen))

    Say '-- in its window'
    $front = [Win]::GetForegroundWindow()
    $all = ShownWindows
    Check 'there is one' ($all.Count -eq 1)
    $h = $all[0]
    Check 'where it was put' (([Win]::Bounds($h) -join ' ') -eq '460 452 460 96') ([Win]::Bounds($h) -join ' ')
    $style = [Win]::GetWindowLongW($h, -20)
    Check 'on top, never active, not on the taskbar, and the mouse goes through' (($style -band 0x080800A8) -eq 0x080800A8) ('0x{0:X8}' -f $style)
    Check 'what is under the mouse there is the window below it' ([Win]::At(690, 500) -eq $below)
    Check 'the window in front is the same' ([Win]::GetForegroundWindow() -eq $front)
    Check 'it can be in screenshots' ([Win]::Affinity($h) -eq 0) "$([Win]::Affinity($h))"
    [Win]::Shot($h, "$Work\6-alone.png", 0, 0, 0, 0)
    Hook 5
    Click 690 500
    Click-Card $w 'capture'; Click-Card $w 'background'
    $look = @((State).widgets.all)[0].look
    Check 'its card keeps it out of them, and gives it a background' ($look.hideFromCapture -and $look.background)
    Leave; Picture '7-background'
    Hook 6; Hook 6
    $h = (ShownWindows)[0]
    Check 'and so it is' ([Win]::Affinity($h) -eq 0x11) "$([Win]::Affinity($h))"

    Say '-- silence'
    Stop-Process -Id $music.Id
    $gone = Wait-Until { (ShownWindows).Count -eq 0 } 8000
    Check 'the program ends: the widget fades away' $gone
    Start-Sleep -Milliseconds 800
    $cycles = [Win]::Cycles($script:mixbar.Handle); Start-Sleep -Seconds 3
    $used = ([Win]::Cycles($script:mixbar.Handle) - $cycles) / $perMs / 30
    Check 'and costs next to nothing' ($used -lt 0.5) ('{0:0.00} % of a core' -f $used)
    $music = Start-Tone 'music' $playing
    Check 'it plays again, as another process: the widget is back' (Wait-Until { (ShownWindows).Count -eq 1 } 5000)

    Say '-- hidden and shown'
    [void](LogSince)
    Flick 'wheel-2-shown'
    Check 'the sector hides it: no window, and nobody listens' ((Windows).Count -eq 0 -and (Captures) -eq 0) "$((Windows).Count) windows, $(Captures) threads"
    Check 'and that is written down' ((State).widgets.hidden)
    $cycles = [Win]::Cycles($script:mixbar.Handle); Start-Sleep -Seconds 5
    $used = ([Win]::Cycles($script:mixbar.Handle) - $cycles) / $perMs
    Check 'nothing is worked out any more' ($used -lt 3) ('{0:0.00} ms of CPU in 5 s' -f $used)
    Check 'Mixbar ends' (Stop-Mixbar)
    Start-Mixbar
    Check 'it starts, and the widget is still hidden' ((Windows).Count -eq 0 -and (Captures) -eq 0 -and (LogSince) -match '1 widgets, hidden')
    Hook 5; Leave; Picture '8-hidden'; Hook 6
    Flick 'wheel-3-hidden'
    $all = ShownWindows
    Check 'the sector shows it where it was' ($all.Count -eq 1 -and ([Win]::Bounds($all[0]) -join ' ') -eq '460 452 460 96' -and (Captures) -eq 1)
    Check 'Mixbar ends' (Stop-Mixbar)
    Start-Mixbar
    $all = ShownWindows
    Check 'it starts, and the widget is there' ($all.Count -eq 1 -and ([Win]::Bounds($all[0]) -join ' ') -eq '460 452 460 96' -and (Captures) -eq 1)
    Check 'the overlay is not' (-not (Seen))
    Check 'set up as it was' ([Win]::Affinity($all[0]) -eq 0x11)

    Say '-- several'
    Hook 5
    Add-Widget 1; Add-Widget 2
    Check 'three run, two of them on everything that plays: two threads' (((State).widgets.all).Count -eq 3 -and (Captures) -eq 2) "$(Captures)"
    Hook 6; Hook 6
    Start-Sleep -Milliseconds 300
    Check 'three windows' ((Windows).Count -eq 3)
    Hook 5
    Click-Switch
    Check 'the switch on the panel hides them all' ((State).widgets.hidden -and (Captures) -eq 0) "$(Captures)"
    Leave; Picture '9-all-hidden'
    Click-Switch
    Check 'and shows them' (-not (State).widgets.hidden -and (Captures) -eq 2) "$(Captures)"
    Click-Tile 3; Click-Card (Place 3) 'remove'
    Check 'a tile opens the card, and there it is deleted' (((State).widgets.all).Count -eq 2 -and (LogSince) -match 'widget 3 removed')
    Click-Tile 2; Click-Card (Place 2) 'remove'
    Check 'the next one' (@((State).widgets.all).Count -eq 1 -and (LogSince) -match 'widget 2 removed')
    Check 'and who listened for them has stopped' ((Captures) -eq 1) "$(Captures)"
    Click-Tile 1; Click-Card (Place 1) 'remove'
    Check 'the last one' (@((State).widgets.all).Count -eq 0 -and (Windows).Count -eq 0 -and (Captures) -eq 0)
    Check 'Mixbar ends with the overlay up' (Stop-Mixbar)
    Check 'without a complaint' (-not ((Read-Shared "$data\mixbar.log") -match 'could not|failed'))
}

# ---- what it costs

function Set-Widgets([int]$count, [bool]$hidden) {
    $key = "$tones\music.exe".ToLower().Replace('\', '\\')
    $all = 1..$count | ForEach-Object { "{ `"id`": $_, `"type`": `"waveform`", `"settings`": { `"program`": `"$key`", `"programName`": `"music`" } }" }
    $places = 1..$count | ForEach-Object { "{ `"id`": $_, `"monitor`": 0, `"x`": 780, `"y`": $(100 + 120 * $_), `"w`": 360, `"h`": 96 }" }
    $arrangement = "{ `"monitors`": [ { `"x`": 0, `"y`": 0, `"width`": 1920, `"height`": 1080, `"dpi`": 96 } ], `"places`": [ $($places -join ', ') ] }"
    [IO.File]::WriteAllText("$data\state.json", "{ `"overlay`": { `"open`": [] }, `"widgets`": { `"hidden`": $("$hidden".ToLower()), `"all`": [ $($all -join ', ') ], `"arrangements`": [ $arrangement ] } }")
}
function Measure-Mixbar([string]$what) {
    $cycles = [Win]::Cycles($script:mixbar.Handle)
    $from = [Win]::Now()
    Start-Sleep -Seconds 10
    $ms = ([Win]::Cycles($script:mixbar.Handle) - $cycles) / $perMs
    $took = [Win]::Now() - $from
    $listening = Captures
    Say ("  {0,-26} {1,7:0.0} ms of CPU in {2:0.0} s = {3:0.00} % of a core | {4} of {5} windows shown | {6} threads, {7} of them listen | {8:0.0} MB" -f `
        $what, $ms, ($took / 1000), ($ms / $took * 100), (ShownWindows).Count, (Windows).Count, $script:mixbar.Threads.Count, $listening, ($script:mixbar.PrivateMemorySize64 / 1MB))
}
function Say-Held([string]$what) {
    Start-Sleep -Seconds 3
    $script:mixbar.Refresh()
    Say ("  {0,-40} {1} handles | {2} threads | {3:0.0} MB" -f $what, $script:mixbar.HandleCount, $script:mixbar.Threads.Count, ($script:mixbar.PrivateMemorySize64 / 1MB))
}
function Measure-Widgets {
    $flush = [Win]::FlushMs()
    Say ("DWM has a frame every {0:0.0} ms, {1:0} a second{2}" -f $flush, (1000 / $flush), $(if ($flush -gt 40) { ': the monitors are off, and the numbers with sound are too low' }))
    foreach ($count in 1, 3) {
        Say "$count of them"
        $music = Start-Tone 'music' $playing
        Set-Widgets $count $false
        Start-Mixbar
        Start-Sleep -Seconds 3
        Measure-Mixbar 'with sound'
        Stop-Process -Id $music.Id
        Start-Sleep -Seconds 10
        Measure-Mixbar 'in silence'
        Flick
        Start-Sleep -Seconds 5
        Measure-Mixbar 'hidden'
        [void](Stop-Mixbar)
    }
    # The numbers are for reading, not checked. Handles rise by some 30, together with a few threads, and stay level
    # after about 120 times hidden and shown, which is more than there are here: to see that, let the first loop run 9 times
    # and give the tones and run-hidden.ps1 the minutes it takes.
    Say 'one of them, again and again'
    $music = Start-Tone 'music' $playing
    Set-Widgets 1 $false
    Start-Mixbar
    foreach ($round in 1..3) {
        foreach ($i in 1..40) { foreach ($event in 1, 2, 3) { [void][Win]::PostMessageW($script:main, 0x8000 + 10, [IntPtr]$event, [IntPtr]::Zero); Start-Sleep -Milliseconds 70 } }
        Say-Held 'hidden and shown 20 times'
    }
    foreach ($round in 1..3) {
        foreach ($i in 1..40) { [void][Win]::PostMessageW($script:main, 0x8000 + 10, [IntPtr]5, [IntPtr]::Zero); Start-Sleep -Milliseconds 220 }
        Say-Held 'the overlay shown and put away 20 times'
    }
    Check 'it is still there' ((ShownWindows).Count -eq 1 -and (Captures) -eq 1 -and -not (Seen))
    [void](Stop-Mixbar)
}

$perMs = [Win]::CyclesPerMs()
try {
    Set-Content -LiteralPath "$data\settings.json" -Encoding ascii -Value "{ `"language`": `"$Language`", `"wheel`": { `"sectors`": [`"widgets`", `"none`", `"none`", `"none`", `"none`", `"none`", `"none`", `"none`"] } }"
    Set-Content -LiteralPath "$data\state.json" -Encoding ascii -Value ('{ "overlay": { "open": [], "places": [ { "width": 1920, "height": 1080, "dpi": 96, "panels": [' +
        ' { "id": "widgets", "x": 100, "y": 12, "w": 340, "h": 231, "collapsed": false } ] } ] } }')
    if ($Cost) { Measure-Widgets } else { Test-Widgets }
} catch {
    $script:wrong++
    Say "WRONG $_ at line $($_.InvocationInfo.ScriptLineNumber)"
} finally {
    Get-Process -Name music, game, mixbar -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$tones\*" -or $_.Id -eq $script:mixbar.Id } | Stop-Process
    Say "$script:wrong wrong"
}
