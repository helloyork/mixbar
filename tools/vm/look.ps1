# Pictures of everything Mixbar draws, on the real screen: the wheel, a notice, the overlay with each panel, at 100 % and at
# 150 %, with programs that make a sound and a player. With -Two also what it does with a second monitor to the right of the
# first. For a virtual machine with a screen of 1920x1080 (see desk.ps1). To be looked at; little is checked here.
#
#   look.ps1 -Bin <programs> -Out <folder> [-Two]
param([Parameter(Mandatory)][string]$Bin, [Parameter(Mandatory)][string]$Out, [switch]$Two)
. "$PSScriptRoot\desk.ps1" -Bin $Bin -Out $Out
# Takes the panel of the outputs by its title, from where it was put on a monitor that begins at $x, $y.
function Drag-Output([int]$x, [int]$y, [int]$toX, [int]$toY) {
    [Desk]::MoveTo($x + 780, $y + 80); Start-Sleep -Milliseconds 150
    [Desk]::Button($true); [Desk]::Glide($x + 780, $y + 80, $x + $toX, $y + $toY, 400); Start-Sleep -Milliseconds 100; [Desk]::Button($false)
    Start-Sleep -Milliseconds 1200  # until it is on the disk
}
# Where that panel is on the monitor of this width, as it is written down.
function Get-Place([int]$width) {
    $at = (ConvertFrom-Json (Read-Shared "$MixbarData\state.json")).overlay.places | Where-Object { $_.width -eq $width } | ForEach-Object { $_.panels } | Where-Object { $_.id -eq 'output' }
    if ($at) { "$($at.x),$($at.y)" }
}
function Open-With([string[]]$open, [hashtable]$places, [int]$dpi, [int[]]$waveform = @()) {
    $null = Stop-Mixbar
    Set-Panels $open $places 1920 1080 $dpi $waveform
    Start-Mixbar
}
try {
    Note "scaling $([Desk]::SetScale(0, 0))"
    $ding = Start-Tone 'ding' '--seconds 600 --hz 880 --on 400 --off 3000 --db -55'
    $hum = Start-Tone 'hum' '--seconds 600 --hz 420 --db -55'
    $player = Start-Process "$Bin\player.exe" "--id Mixbar.Test.Look --log `"$Out\player.log`" --seconds 600" -PassThru -WindowStyle Hidden
    $game = Start-Program 'game' '--hz 700 --at 1350,700 --title Game'
    if (-not $Two) {
        foreach ($percent in 100, 150) {
            Note "scaling $([Desk]::SetScale(0, $percent))"
            Start-Sleep -Milliseconds 4000
            $k = $percent / 100
            $p = { param($x, $y, $w, $h) @($x, $y, [int]($w * $k), [int]($h * $k)) }
            $sets = @(if ($percent -eq 100) {
                , @('all', @{ volume = & $p 100 40 560 400; output = & $p 680 40 344 244; media = & $p 1044 40 360 290; who = & $p 1424 40 440 420; noise = & $p 100 460 380 340; replay = & $p 500 460 380 340; widgets = & $p 900 350 340 231 })
            } else {
                @('control', @{ volume = & $p 150 20 560 400; output = & $p 1010 20 344 244; media = & $p 150 640 360 250; widgets = & $p 1010 406 340 231 }),
                @('listen', @{ who = & $p 150 20 440 420; noise = & $p 830 20 340 420; replay = & $p 1360 20 360 420 })
            })
            foreach ($set in $sets) {
                Open-With @($set[1].Keys) $set[1] ([int](96 * $k)) (& $p 760 840 360 96)
                Start-Sleep -Milliseconds 14000  # so that the hum counts as steady
                Set-Front $game.MainWindowHandle
                $null = Show-Overlay
                Start-Sleep -Milliseconds 600
                Look "look-$percent-$($set[0])" "the overlay at $percent %: fonts, icons, corners, shadows; panels $(@($set[1].Keys) -join ', ')"
                Note "overlay: $([Desk]::RectOf((Get-Overlay)) -join ',')"
                $null = Hide-Overlay
            }
            [Desk]::MoveTo(960, 520)
            Hold-Wheel
            Steer 6
            Look "look-$percent-wheel" "the wheel at $percent %, the overlay's sector chosen" @(560, 140, 800, 760)
            [Desk]::Tap($VK.Esc); Release-Wheel; Start-Sleep -Milliseconds 400
            Use-Sector 3
            Start-Sleep -Milliseconds 400
            Look "look-$percent-notice" "a notice at $percent %"
            Use-Sector 3
            Start-Sleep -Milliseconds 2500
        }
        Note "scaling $([Desk]::SetScale(0, 100))"
    } else {
        Open-With @('volume', 'output') @{ volume = 100, 60, 560, 400; output = 680, 60, 344, 244 } 96
        Add-Type -AssemblyName System.Windows.Forms
        foreach ($s in [Windows.Forms.Screen]::AllScreens) { Note "monitor $($s.DeviceName) $($s.Bounds) primary $($s.Primary)" }
        $second = @([Windows.Forms.Screen]::AllScreens | Where-Object { -not $_.Primary })[0]
        if (-not $second) { throw 'there is one monitor' }
        $b = $second.Bounds
        [Desk]::MoveTo($b.X + 300, $b.Y + 300)
        $null = Show-Overlay
        $at = [Desk]::RectOf((Get-Overlay))
        Check 'with the pointer on the second monitor, the overlay opens there' ($at[0] -eq $b.X -and $at[1] -eq $b.Y) "$at; monitor $b"
        Look 'two-second' 'the overlay on the second monitor, both panels inside it'
        # The program in front is on the first monitor, and Windows may have left the focus there.
        Check 'Esc puts it away, although the program that was in front is on the other monitor' (Hide-Overlay) (Get-Front)
        $null = Show-Overlay
        Drag-Output $b.X $b.Y 700 300
        $had = Get-Front
        Set-Front $game.MainWindowHandle
        [Desk]::Tap($VK.Esc)
        Start-Sleep -Milliseconds 800
        Check 'after a click on that program Esc is for the program, and the overlay stays' (Test-Overlay) "in front: $had, then $(Get-Front)"
        Press-Overlay
        Check 'the hotkey puts it away' (Wait-For { -not (Test-Overlay) } 3000)
        [Desk]::MoveTo(500, 900)
        $null = Show-Overlay
        $at = [Desk]::RectOf((Get-Overlay))
        Check 'with the pointer on the first, it opens there' ($at[0] -eq 0 -and $at[1] -eq 0) "$at"
        Look 'two-first' 'the overlay on the first monitor, panels where they were put there'
        $before = Get-Place $b.Width
        Drag-Output 0 0 900 500
        $null = Hide-Overlay
        Start-Sleep -Milliseconds 1500
        [Desk]::MoveTo($b.X + 300, $b.Y + 300)
        $null = Show-Overlay
        Look 'two-second-again' 'the panels of the second monitor are where they were, not where they were dragged on the first'
        $null = Hide-Overlay
        $first = Get-Place 1920
        Check 'each monitor has its own place for the panel that was dragged on both' ($before -and $first -ne $before -and (Get-Place $b.Width) -eq $before) "first $first; second $before, then $(Get-Place $b.Width)"
    }
} catch {
    Check "the script came to its end: $_ at line $($_.InvocationInfo.ScriptLineNumber)" $false ''
} finally {
    Stop-Tones
    if ($player) { $player | Stop-Process -Force -ErrorAction SilentlyContinue }
    [IO.File]::WriteAllText("$Out\log.txt", (Read-Shared "$MixbarData\mixbar.log"))
    Say "$script:wrong wrong"
}
