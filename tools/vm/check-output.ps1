# Output switching in the running Mixbar, with real keys and the real mouse: the sector, scrolling on it, the panel, the
# devices that are left out, the master volume. For a virtual machine with three outputs or more (see desk.ps1). What the
# default is afterwards is read from Core Audio by desk.cs.
#
#   check-output.ps1 -Bin <programs> -Out <folder>       results in <folder>\result.txt
param([Parameter(Mandatory)][string]$Bin, [Parameter(Mandatory)][string]$Out)
. "$PSScriptRoot\desk.ps1" -Bin $Bin -Out $Out
try {
    # Mixbar's order, which the sector follows and the panel shows.
    $devices = @(& "$Bin\probe.exe" outputs | Select-Object -Skip 1 | ForEach-Object { ($_ -split ' \| ')[-1].Trim() })
    Note "$([Environment]::OSVersion.Version), $env:USERNAME, administrator: $(([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole('Administrators'))"
    foreach ($o in [Sound]::Outputs()) { Note "output $o, $([Sound]::Format(($o -split '\|')[0]))" }
    if ($devices.Count -lt 3) { throw "$($devices.Count) outputs, and three are needed" }
    $n = $devices.Count
    function Get-Place { $d = [Sound]::Defaults(); if ($d[0] -eq $d[1] -and $d[1] -eq $d[2]) { [array]::IndexOf($devices, $d[0]) } else { "different: $d" } }
    function Wait-Place([int]$wanted) { $null = Wait-For { (Get-Place) -eq $wanted } 4000; Get-Place }

    $null = Stop-Mixbar
    [Sound]::SetDefault($devices[0])
    Set-Panels @('volume', 'output') @{ volume = 100, 60, 575, 400; output = 700, 60, 344, 246 }
    Remove-Item "$MixbarData\settings.json", "$MixbarData\mixbar.log" -ErrorAction SilentlyContinue
    Start-Mixbar
    $log = Get-NewLog
    Check 'Mixbar starts from a plain folder' ($log -match 'started (with|without) full rights; wheel on') $log
    Check 'nothing in the log is a failure' ($log -notmatch 'fail|could not|cannot|0x8') ''
    Check 'the tray has its icon' ([Desk]::TrayIcon($hostWindow, 1) -match '^at ') ([Desk]::TrayIcon($hostWindow, 1))

    # ---- the sector: one press, one device further
    for ($i = 1; $i -le $n; $i++) {
        Use-Sector 0
        $at = Wait-Place ($i % $n)
        Check "the sector goes to the next device, $($i % $n)" ($at -eq $i % $n) "$at"
        if ($i -eq 1) { Start-Sleep -Milliseconds 300; Look 'output-notice' 'a notice with the name of the new device' }
        Start-Sleep -Milliseconds 700
    }

    # ---- scrolling on it: the wheel down is the next, up the one before, and only letting go switches
    foreach ($turn in @(@(-2, 2), @(1, 1), @(2, ($n - 1)))) {
        Hold-Wheel
        Steer 0
        $from = Get-Place
        for ($k = 0; $k -lt [Math]::Abs($turn[0]); $k++) { [Desk]::Wheel([Math]::Sign($turn[0])); Start-Sleep -Milliseconds 200 }
        Start-Sleep -Milliseconds 300
        Check "scrolling by $($turn[0]) does not switch yet" ((Get-Place) -eq $from) "$(Get-Place)"
        Look "output-scroll$($turn[0])" "the wheel with device $($turn[1] + 1)/$n in the middle"
        Release-Wheel
        $at = Wait-Place ($turn[1])
        Check "letting go after it switches to device $($turn[1])" ($at -eq $turn[1]) "$at"
        Start-Sleep -Milliseconds 700
    }
    Hold-Wheel; Steer 0; [Desk]::Wheel(-1); Start-Sleep -Milliseconds 200; $from = Get-Place
    [Desk]::Tap($VK.Esc); Start-Sleep -Milliseconds 300; Release-Wheel; Start-Sleep -Milliseconds 500
    Check 'Esc instead of letting go switches nothing' ((Get-Place) -eq $from) "$(Get-Place)"

    # ---- the panel at 700,60: a tile for each device, 154 by 92, two in a line with 8 between them
    function Click-Tile([int]$i) { Click-At (700 + 14 + 162 * ($i % 2) + 60) (60 + 40 + 100 * [Math]::Floor($i / 2) + 72) }
    # The button in its corner, which is there when the pointer is.
    function Click-Corner([int]$i) { Click-At (700 + 14 + 162 * ($i % 2) + 132) (60 + 40 + 100 * [Math]::Floor($i / 2) + 22) }
    $null = Show-Overlay
    Look 'output-panel' 'the output panel with all devices, the current one filled; the volume panel beside it'
    foreach ($i in 0, 2, 1) {
        Click-Tile $i
        $at = Wait-Place $i
        Check "a click in the panel switches to device $i" ($at -eq $i) "$at"
        Start-Sleep -Milliseconds 400
    }

    # ---- device 2 is left out of what the sector goes through
    Click-Corner 2
    $off = Wait-For { (Read-Shared "$MixbarData\settings.json") -match [regex]::Escape($devices[2].Replace('\', '\\')) } 4000
    Check 'device 2 is left out in settings.json' $off (Read-Shared "$MixbarData\settings.json")
    Look 'output-skip' 'the third tile is faint and has an eye that is crossed out, the second is the current one' @(700, 60, 344, 246)
    $null = Hide-Overlay
    $rest = @(0..($n - 1) | Where-Object { $_ -ne 2 })
    $seen = @(for ($k = 0; $k -lt $rest.Count; $k++) { $from = Get-Place; Use-Sector 0; $null = Wait-For { (Get-Place) -ne $from } 3000; Start-Sleep -Milliseconds 600; Get-Place })
    Check 'the sector leaves it out' ($seen -notcontains 2 -and @($seen | Sort-Object -Unique).Count -eq $rest.Count) "$seen"
    $null = Show-Overlay
    Click-Tile 2
    $at = Wait-Place 2
    Check 'a click still switches to it' ($at -eq 2) "$at"
    Click-Corner 2
    Start-Sleep -Milliseconds 1200
    Check 'the same button again takes it out of settings.json' ((Read-Shared "$MixbarData\settings.json") -notmatch [regex]::Escape($devices[2].Replace('\', '\\'))) (Read-Shared "$MixbarData\settings.json")

    # ---- the master volume at 100,60: the first strip, with a fader of 199 and a cap of 12
    $id = [Sound]::Defaults()[0]
    [Sound]::SetVolume($id, 0.5)
    Start-Sleep -Milliseconds 500
    $x = 100 + 46
    $y = { param($v) [int](60 + 315 - 187 * $v) }
    [Desk]::MoveTo($x, (& $y 0.5)); Start-Sleep -Milliseconds 150
    [Desk]::Button($true); [Desk]::Glide($x, (& $y 0.5), $x, (& $y 0.3), 300); Start-Sleep -Milliseconds 100
    $during = [Sound]::Volume($id)
    [Desk]::Button($false); Start-Sleep -Milliseconds 300
    Check 'the fader sets the master volume while it is dragged' ([Math]::Abs($during - 0.3) -lt 0.02) "$during"
    Check 'and it stays there' ([Math]::Abs([Sound]::Volume($id) - 0.3) -lt 0.02) "$([Sound]::Volume($id))"
    [Sound]::SetVolume($id, 0.8)
    Start-Sleep -Milliseconds 500
    Look 'output-volume' 'the master fader is at 80' @(100, 60, 575, 400)
    $other = $devices[0]
    [Sound]::SetVolume($other, 0.25)
    Click-Tile 0
    $null = Wait-Place 0
    Start-Sleep -Milliseconds 600
    Look 'output-volume-other' 'the master fader is at 25: the new device has its own volume' @(100, 60, 575, 400)
    $null = Hide-Overlay
    Check 'Mixbar is still the same process' ((Get-Process mixbar).Id -eq $mixbar.Id) ''
} catch {
    Check "the script came to its end: $_ at line $($_.InvocationInfo.ScriptLineNumber)" $false ''
} finally {
    [IO.File]::WriteAllText("$Out\log.txt", (Read-Shared "$MixbarData\mixbar.log"))
    Say "$script:wrong wrong"
}
