# Windows logs off while Solo is on: nobody may stay muted, and what was open is open again. For a virtual machine (see
# desk.ps1). In two parts, because the first one ends with the session:
#
#   check-logoff.ps1 -Bin <programs> -Out <folder>          turns Solo on and logs off
#   check-logoff.ps1 -Bin <programs> -Out <other> -After    in the next session of the same user
#
# Windows remembers a mute for each program by the path of its file, so both parts use the same copies of tone.exe. The
# second one listens to them before Mixbar runs again: what is muted then was left so at the log-off. It mutes one itself
# first, to see that Windows does remember.
# ASCII only: Windows PowerShell reads a file without a byte order mark in the code page of the machine.
param([Parameter(Mandatory)][string]$Bin, [Parameter(Mandatory)][string]$Out, [switch]$After)
. "$PSScriptRoot\desk.ps1" -Bin $Bin -Out $Out
$Tones = 'C:\Users\Public\mixbar-logoff'
function Get-Tones { "music $(Get-Session $music.Id), chat $(Get-Session $chat.Id)" }
function Wait-Tones([string]$wanted, [string]$what) { $null = Wait-For { (Get-Tones) -eq $wanted } 5000; $now = Get-Tones; Check $what ($now -eq $wanted) $now }
function Start-Both {
    $script:music = Start-Tone 'music' '--seconds 600 --hz 500'
    $script:chat = Start-Tone 'chat' '--seconds 600 --hz 900'
}
try {
    if (-not $After) {
        $null = Stop-Mixbar
        Set-Panels @('volume', 'who') @{ volume = 100, 60, 380, 460; who = 500, 60, 440, 420 }
        Remove-Item "$MixbarData\mixbar.log" -ErrorAction SilentlyContinue

        # What Windows does without Mixbar: a program that was muted when it ended is muted when it runs again.
        $known = Start-Tone 'known' '--seconds 600 --hz 1100'
        $null = Wait-For { (Get-Session $known.Id) -ne 'gone' } 5000
        & "$Bin\sessions.exe" --under $Tones --set $known.Id mute | Out-Null
        Check 'one is muted by hand' ((Get-Session $known.Id) -match 'MUTED') (Get-Session $known.Id)

        Start-Mixbar
        Start-Both
        Start-Sleep -Milliseconds 700
        $game = Start-Program 'game' '--hz 700 --at 1100,200 --title Game'
        Wait-Tones 'music 1.000, chat 1.000' 'both can be heard'
        Use-Sector 2
        Wait-Tones 'music 1.000 MUTED, chat 1.000 MUTED' 'Solo mutes them'
        Say "$wrong wrong"
        shutdown /l
        Start-Sleep -Seconds 60
        Say 'WRONG the session did not end'
        return
    }
    Check 'Mixbar does not run yet' (-not (Get-Process mixbar -ErrorAction SilentlyContinue)) ''
    $known = Start-Tone 'known' '--seconds 600 --hz 1100'
    $null = Wait-For { (Get-Session $known.Id) -ne 'gone' } 5000
    Check 'the one that was muted by hand still is, so Windows remembers' ((Get-Session $known.Id) -match 'MUTED') (Get-Session $known.Id)
    Start-Both
    Wait-Tones 'music 1.000, chat 1.000' 'nobody that Solo had muted stayed muted'
    $log = Get-NewLog
    foreach ($line in @($log -split "`n" | Select-Object -Last 14)) { Note "log: $line" }
    $state = Read-Shared "$MixbarData\state.json" | ConvertFrom-Json
    Check 'state.json owes nobody a sound' (-not @($state.solo.muted | Where-Object { $_ }).Count) ($state.solo | ConvertTo-Json -Compress -Depth 5)
    Check 'and has the panels' ((@($state.overlay.open) | Sort-Object) -join ' ' -eq 'volume who') (@($state.overlay.open) -join ' ')
    Start-Mixbar
    $log = Get-NewLog
    Check 'Mixbar opens them again' ($log -match 'panel volume starts; it was open' -and $log -match 'panel who starts; it was open') ''
    Wait-Tones 'music 1.000, chat 1.000' 'and both can still be heard'
    Check 'the one muted by hand is left alone' ((Get-Session $known.Id) -match 'MUTED') (Get-Session $known.Id)
} catch {
    Check "the script came to its end: $_ at line $($_.InvocationInfo.ScriptLineNumber)" $false ''
}
if ($known) { & "$Bin\sessions.exe" --under $Tones --set $known.Id unmute | Out-Null }
Stop-Tones
$null = Stop-Mixbar
Say "$wrong wrong"
