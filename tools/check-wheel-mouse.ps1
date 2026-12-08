<#
Checks the wheel's mouse model on the real screen: that the lit sector is the one in the direction
the mouse points, both with a free cursor and with the cursor pinned the way games pin it.

It MOVES THE MOUSE for about eight seconds (relative moves through SendInput; no clicks, no keys)
and pins the cursor to one pixel for part of that, so run it only when the machine is yours to
drive. The pin is released in a finally block; Ctrl+Alt+Del also releases it.

  powershell -ExecutionPolicy Bypass -File tools\check-wheel-mouse.ps1 [-Exe path\to\mixbar.exe]

Exits 0 when every stop matches. A stop within the wheel's 3-degree hysteresis of a boundary may
light either neighbour.
#>
param([string]$Exe = "$PSScriptRoot\..\build\x64\bin\Release\mixbar.exe")
$ErrorActionPreference = 'Stop'
. "$PSScriptRoot\sound-watch.ps1"
$heard = Get-Sound
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class WheelCheck {
    [StructLayout(LayoutKind.Sequential)] public struct POINT { public int X, Y; }
    [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
    [StructLayout(LayoutKind.Sequential)] public struct MOUSEINPUT { public int dx, dy; public uint data, flags, time; public IntPtr extra; }
    [StructLayout(LayoutKind.Sequential)] public struct INPUT { public uint type; public MOUSEINPUT mi; }
    [DllImport("user32.dll")] public static extern bool SetProcessDpiAwarenessContext(IntPtr v);
    [DllImport("user32.dll")] public static extern int GetSystemMetrics(int i);
    [DllImport("user32.dll")] public static extern bool GetCursorPos(out POINT p);
    [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
    [DllImport("user32.dll")] public static extern bool ClipCursor(ref RECT r);
    [DllImport("user32.dll", EntryPoint = "ClipCursor")] public static extern bool Unclip(IntPtr none);
    [DllImport("user32.dll")] public static extern bool SystemParametersInfoW(uint a, uint b, out int v, uint c);
    [DllImport("user32.dll")] public static extern IntPtr MonitorFromPoint(POINT p, uint flags);
    [DllImport("shcore.dll")] public static extern int GetDpiForMonitor(IntPtr m, int type, out uint x, out uint y);
    [DllImport("user32.dll")] public static extern uint SendInput(uint n, INPUT[] i, int size);
    public static void Move(int dx, int dy) {
        var i = new INPUT[1]; i[0].type = 0; i[0].mi.dx = dx; i[0].mi.dy = dy; i[0].mi.flags = 1;  // MOUSEEVENTF_MOVE
        if (SendInput(1, i, Marshal.SizeOf(typeof(INPUT))) != 1) throw new Exception("SendInput failed");
    }
}
"@
[WheelCheck]::SetProcessDpiAwarenessContext([IntPtr](-4)) | Out-Null  # per-monitor v2, to see real pixels
$cx = [int]([WheelCheck]::GetSystemMetrics(0) / 2); $cy = [int]([WheelCheck]::GetSystemMetrics(1) / 2)
$centre = New-Object WheelCheck+POINT; $centre.X = $cx; $centre.Y = $cy
$dpiX = 96; $dpiY = 96
[WheelCheck]::GetDpiForMonitor([WheelCheck]::MonitorFromPoint($centre, 1), 0, [ref]$dpiX, [ref]$dpiY) | Out-Null
$k = $dpiX / 96.0
$speed = 10; [WheelCheck]::SystemParametersInfoW(0x70, 0, [ref]$speed, 0) | Out-Null  # SPI_GETMOUSESPEED
$speedTable = @(0.03125, 0.0625, 0.125, 0.25, 0.375, 0.5, 0.625, 0.75, 0.875, 1.0, 1.25, 1.5, 1.75, 2.0, 2.25, 2.5, 2.75, 3.0, 3.25, 3.5)
$scale = $speedTable[$speed - 1]
# Must match libs/wheel/src/wheel.cpp and paint.h.
$dead = 20 * $k; $rim = 110 * $k; $outer = 150 * $k; $hysteresis = 3.0

# Which sectors may be lit for a pointer at (x, y): none in the dead zone, either neighbour near a boundary.
function Allowed([double]$x, [double]$y) {
    if ([math]::Sqrt($x * $x + $y * $y) -le $dead) { return @(-1) }
    $a = [math]::Atan2($x, -$y) * 180 / [math]::PI; if ($a -lt 0) { $a += 360 }
    $shifted = ($a + 22.5) % 360
    $s = [int][math]::Floor($shifted / 45)
    $into = $shifted - 45 * $s
    if ($into -lt $hysteresis) { return @($s, (($s + 7) % 8)) }
    if ((45 - $into) -lt $hysteresis) { return @($s, (($s + 1) % 8)) }
    return @($s)
}
function Lit {
    $half = [int]($outer * 1.2)
    $bmp = New-Object System.Drawing.Bitmap (2 * $half), (2 * $half)
    $g = [System.Drawing.Graphics]::FromImage($bmp); $g.CopyFromScreen($cx - $half, $cy - $half, 0, 0, $bmp.Size); $g.Dispose()
    $found = -1
    for ($i = 0; $i -lt 8; $i++) {
        # Near the outer edge on the sector's centre line, clear of its glyph and label.
        $a = $i * 45 * [math]::PI / 180
        $c = $bmp.GetPixel([int]($half + 0.88 * $outer * [math]::Sin($a)), [int]($half - 0.88 * $outer * [math]::Cos($a)))
        $max = [math]::Max($c.R, [math]::Max($c.G, $c.B)); $min = [math]::Min($c.R, [math]::Min($c.G, $c.B))
        if ($max - $min -gt 50) { $found = $i }  # the accent fill is the only saturated colour on the ring
    }
    $bmp.Dispose()
    return $found
}
function Glide([int]$dx, [int]$dy, [scriptblock]$track) {
    $steps = 12; $sx = [int]($dx / $steps); $sy = [int]($dy / $steps)
    for ($i = 0; $i -lt $steps; $i++) { [WheelCheck]::Move($sx, $sy); & $track $sx $sy; Start-Sleep -Milliseconds 8 }
}

# Far right, then back up over the top after the overshoot, across to the lower left, swing right.
$plan = @(@(300, 0), @(-200, -350), @(-500, 400), @(380, -40))
$failures = 0
$data = Join-Path $env:TEMP 'mixbar-wheel-check'
$saved = New-Object WheelCheck+POINT; [WheelCheck]::GetCursorPos([ref]$saved) | Out-Null
$wheel = $null
try {
    foreach ($mode in 'cursor', 'pinned') {
        Assert-Sound $heard
        [WheelCheck]::SetCursorPos($cx, $cy) | Out-Null
        if ($mode -eq 'pinned') {
            $pin = New-Object WheelCheck+RECT; $pin.L = $cx; $pin.T = $cy; $pin.R = $cx + 1; $pin.B = $cy + 1
            [WheelCheck]::ClipCursor([ref]$pin) | Out-Null
        }
        $wheel = Start-Guarded $Exe "--data `"$data`" --show-wheel 3500" "$data\mixbar.log"
        Start-Sleep -Milliseconds 700
        $script:px = 0.0; $script:py = 0.0
        "$mode mode (pointer speed $speed, dpi $dpiX)"
        foreach ($step in $plan) {
            if ($mode -eq 'cursor') {
                Glide $step[0] $step[1] {}
                $cur = New-Object WheelCheck+POINT; [WheelCheck]::GetCursorPos([ref]$cur) | Out-Null
                $x = $cur.X - $cx; $y = $cur.Y - $cy
            } else {
                Glide $step[0] $step[1] {
                    param($sx, $sy)
                    $script:px += $sx * $scale; $script:py += $sy * $scale
                    $len = [math]::Sqrt($script:px * $script:px + $script:py * $script:py)
                    if ($len -gt $rim) { $script:px *= $rim / $len; $script:py *= $rim / $len }
                }
                $x = $script:px; $y = $script:py
            }
            Start-Sleep -Milliseconds 120
            $lit = Lit
            $allowed = Allowed $x $y
            $ok = $allowed -contains $lit
            if (-not $ok) { $failures++ }
            "  pointer ({0,7:N1},{1,7:N1})  allowed {2,-6}  lit {3,2}  {4}" -f $x, $y, ($allowed -join '/'), $lit, $(if ($ok) { 'ok' } else { 'MISMATCH' })
        }
        if ($mode -eq 'pinned') { [WheelCheck]::Unclip([IntPtr]::Zero) | Out-Null }
        $wheel.WaitForExit(5000) | Out-Null
        $wheel = $null
    }
} finally {
    [WheelCheck]::Unclip([IntPtr]::Zero) | Out-Null
    [WheelCheck]::SetCursorPos($saved.X, $saved.Y) | Out-Null
    if ($wheel) { $wheel.WaitForExit(5000) | Out-Null }
}
Show-Sound $heard
if ((Get-Sound) -cne $heard) { $failures++ }
if ($failures) { "$failures mismatches"; exit 1 }
"all stops match"
