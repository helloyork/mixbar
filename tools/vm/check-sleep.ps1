# Whether the panels that listen go on after the machine slept. For a virtual machine (see desk.ps1).
#
#   check-sleep.ps1 -Bin <programs> -Out <folder> -Step before     Mixbar records; then let the machine sleep and wake it
#   check-sleep.ps1 -Bin <programs> -Out <folder> -Step after      the same Mixbar must record on, without a click
param([Parameter(Mandatory)][string]$Bin, [Parameter(Mandatory)][string]$Out, [Parameter(Mandatory)][ValidateSet('before', 'after')][string]$Step)
. "$PSScriptRoot\desk.ps1" -Bin $Bin -Out $Out
$music = "$([Environment]::GetFolderPath('MyMusic'))\Mixbar"
function Get-Saved { Get-ChildItem "$music\*.wav" -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1 }
function Check-Recorded([string]$when, [int]$hz) {
    $t = Start-Tone "s$hz" "--seconds 3 --hz $hz --db -55"
    $null = $t.WaitForExit(9000)
    $old = (Get-Saved).FullName
    Use-Sector 5
    $null = Wait-For { (Get-Saved).FullName -ne $old } 5000
    Start-Sleep -Milliseconds 300
    $file = Get-Saved
    $level = if ($file -and $file.FullName -ne $old) { [Wav]::Level($file.FullName, $hz, 8) } else { -200 }
    Check "$when it records" ($level -gt -62) ("{0} Hz at {1:0.0} dBFS; {2}" -f $hz, $level, (Read-Shared "$Out\s$hz.err").Trim())
}
try {
    if ($Step -eq 'before') {
        $null = Stop-Mixbar
        foreach ($o in [Sound]::Outputs()) { [Sound]::SetVolume(($o -split '\|')[0], 1) }
        Set-Panels @('who', 'noise', 'replay') @{ who = 100, 40, 560, 317; noise = 100, 380, 380, 285; replay = 680, 40, 380, 329 }
        Remove-Item "$MixbarData\mixbar.log" -ErrorAction SilentlyContinue
        Start-Mixbar
        Start-Sleep -Milliseconds 1500
        Check-Recorded 'before the sleep' 1250
        Note "Mixbar is process $($mixbar.Id)"
        [IO.File]::WriteAllText("$MixbarData\..\mixbar-before-sleep.txt", "$($mixbar.Id)")
    } else {
        $was = [IO.File]::ReadAllText("$MixbarData\..\mixbar-before-sleep.txt")
        Check 'Mixbar is the same process' ((Find-Mixbar) -and "$($mixbar.Id)" -eq $was) "$($mixbar.Id), was $was"
        $null = Show-Overlay
        Start-Sleep -Milliseconds 700
        Look 'sleep-woken' 'before any new sound: what the panels say of the time asleep'
        $null = Hide-Overlay
        Check-Recorded 'after the sleep' 1450
        $null = Show-Overlay
        Start-Sleep -Milliseconds 700
        Look 'sleep-after' 'who: s1450 a moment ago; replay: recording'
        $null = Hide-Overlay
        Check 'no key is held' (-not (Get-KeysDown)) (Get-KeysDown)
    }
} catch {
    Check "the script came to its end: $_ at line $($_.InvocationInfo.ScriptLineNumber)" $false ''
} finally {
    Stop-Tones
    [IO.File]::WriteAllText("$Out\log.txt", (Read-Shared "$MixbarData\mixbar.log"))
    Say "$script:wrong wrong"
}
