# The volume of programs, muting the one in front, and Solo, with real keys and the real mouse and everything that can be
# heard on the machine. For a virtual machine (see desk.ps1). Volumes and mutes are read by sessions.exe.
#
#   check-programs.ps1 -Bin <programs> -Out <folder>       results in <folder>\result.txt
param([Parameter(Mandatory)][string]$Bin, [Parameter(Mandatory)][string]$Out)
. "$PSScriptRoot\desk.ps1" -Bin $Bin -Out $Out
try {
    $null = Stop-Mixbar
    Set-Panels @('volume') @{ volume = 100, 60, 575, 400 }
    Remove-Item "$MixbarData\mixbar.log" -ErrorAction SilentlyContinue
    Start-Mixbar
    $music = Start-Tone 'music' '--seconds 900 --hz 500'
    $chat = Start-Tone 'chat' '--seconds 900 --hz 900'
    $alarm = Start-Tone 'alarm' '--seconds 900 --hz 1300'
    Start-Sleep -Milliseconds 700
    $game = Start-Program 'game' '--hz 700 --at 1100,200 --title Game'
    $null = Wait-For { (Get-Session $game.Id) -ne 'gone' } 5000
    function Get-All { "game $(Get-Session $game.Id), music $(Get-Session $music.Id), chat $(Get-Session $chat.Id), alarm $(Get-Session $alarm.Id)" }
    function Wait-All([string]$wanted, [string]$what) { $null = Wait-For { (Get-All) -eq $wanted } 4000; $now = Get-All; Check $what ($now -eq $wanted) $now }
    Wait-All 'game 1.000, music 1.000, chat 1.000, alarm 1.000' 'four programs play'

    # ---- the panel: the program that was in front comes first
    $null = Show-Overlay
    Look 'programs-panel' 'four programs, Game first and marked, with meters that move'
    # The strips of the programs, from 1, are 78 apart, and the fader of each is 199 high with a cap of 12.
    function Click-Mute([int]$strip) { Click-At (100 + 101 + 78 * ($strip - 1) + 20) (60 + 368) }
    function Click-Solo([int]$strip) { Click-At (100 + 101 + 78 * ($strip - 1) + 56) (60 + 368) }
    Click-Mute 1
    Wait-All 'game 1.000 MUTED, music 1.000, chat 1.000, alarm 1.000' 'the mute button of the first strip is that of the program in front'
    Click-Mute 1
    Wait-All 'game 1.000, music 1.000, chat 1.000, alarm 1.000' 'and takes it back'
    $x = 100 + 101 + 38
    $at = { param($v) [int](60 + 315 - 187 * $v) }
    [Desk]::MoveTo($x, (& $at 1)); Start-Sleep -Milliseconds 150
    [Desk]::Button($true); [Desk]::Glide($x, (& $at 1), $x, (& $at 0.4), 300); [Desk]::Button($false); Start-Sleep -Milliseconds 400
    $v = [double](Get-Session $game.Id)
    Check 'its fader sets its volume' ([Math]::Abs($v - 0.4) -lt 0.02) "$v"
    [Desk]::Button($true); [Desk]::Glide($x, (& $at 0.4), $x, (& $at 1.05), 300); [Desk]::Button($false); Start-Sleep -Milliseconds 400
    Wait-All 'game 1.000, music 1.000, chat 1.000, alarm 1.000' 'and back to the end'
    Click-Solo 1
    Wait-All 'game 1.000, music 1.000 MUTED, chat 1.000 MUTED, alarm 1.000 MUTED' 'the headphones on it are Solo for it'
    Look 'programs-strip-solo' 'the headphones of Game are filled, and the others are dim' @(100, 60, 575, 400)
    Click-Solo 1
    Wait-All 'game 1.000, music 1.000, chat 1.000, alarm 1.000' 'and end it'
    Check 'Esc puts the overlay away' (Hide-Overlay) ''
    Check 'and the program is in front again' ([Desk]::GetForegroundWindow() -eq $game.MainWindowHandle) (Get-Front)

    # ---- the sector that mutes the program in front
    Use-Sector 3
    Wait-All 'game 1.000 MUTED, music 1.000, chat 1.000, alarm 1.000' 'the sector mutes the program in front'
    Start-Sleep -Milliseconds 300
    Look 'programs-muted' 'a notice that Game is muted'
    Use-Sector 3
    Wait-All 'game 1.000, music 1.000, chat 1.000, alarm 1.000' 'and unmutes it'

    # ---- Solo, with one program that somebody had muted before
    $null = Show-Overlay
    # The fourth strip is one of the three others. Whichever it is, it has to come out of Solo as it went in.
    Click-Mute 4
    Start-Sleep -Milliseconds 500
    $null = Hide-Overlay
    $before = Get-All
    Check 'one of the others is muted by hand' (([regex]::Matches($before, 'MUTED')).Count -eq 1 -and $before -match 'game 1.000,') $before
    Use-Sector 2
    Wait-All 'game 1.000, music 1.000 MUTED, chat 1.000 MUTED, alarm 1.000 MUTED' 'Solo mutes the others'
    Start-Sleep -Milliseconds 300
    Look 'programs-solo' 'a notice that Solo is on for Game'
    $late = Start-Tone 'late' '--seconds 600 --hz 1700'
    $null = Wait-For { (Get-Session $late.Id) -match 'MUTED' } 5000
    Check 'a program that begins to play during Solo is muted' ((Get-Session $late.Id) -match 'MUTED') (Get-Session $late.Id)
    Hold-Wheel; Look 'programs-solo-wheel' 'the sector Solo is marked and says Game'; [Desk]::Tap($VK.Esc); Release-Wheel; Start-Sleep -Milliseconds 300
    Use-Sector 2
    Wait-All $before 'Solo ends and everything is as it was before, also the one muted by hand'
    $null = Wait-For { (Get-Session $late.Id) -eq '1.000' } 4000
    Check 'the late one can be heard too' ((Get-Session $late.Id) -eq '1.000') (Get-Session $late.Id)

    # ---- Mixbar dies during Solo
    Use-Sector 2
    Wait-All 'game 1.000, music 1.000 MUTED, chat 1.000 MUTED, alarm 1.000 MUTED' 'Solo again'
    Start-Sleep -Milliseconds 500
    Stop-Process -Id $mixbar.Id -Force
    Start-Sleep -Milliseconds 1500
    Check 'Mixbar was killed, and the others are still muted' ((Get-All) -match 'music 1.000 MUTED') (Get-All)
    Start-Mixbar
    Wait-All $before 'started again, it gives the sound back'
    Check 'and says so in the log' ((Read-Shared "$MixbarData\mixbar.log") -match 'still to be unmuted from an earlier run') ''

    # ---- a program in front that has no sound
    $quiet = Start-Program 'quiet' '--at 1100,500 --title Quiet'
    Use-Sector 3
    Start-Sleep -Milliseconds 500
    Look 'programs-nothing' 'a notice that Quiet has no sound to mute'
    Wait-All $before 'nothing was muted for it'
    Stop-Process -Id $quiet.Id
    $null = Get-NewLog
} catch {
    Check "the script came to its end: $_ at line $($_.InvocationInfo.ScriptLineNumber)" $false ''
} finally {
    Stop-Tones
    [IO.File]::WriteAllText("$Out\log.txt", (Read-Shared "$MixbarData\mixbar.log"))
    Say "$script:wrong wrong"
}
