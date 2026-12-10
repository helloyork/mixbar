# A real player under Mixbar's control: title, cover, pause, play, next. For a virtual machine (see desk.ps1). What the
# player does is read from Windows' list of players by PowerShell.
#
#   check-players.ps1 -Bin <programs> -Out <folder> -Files a.mp3,b.mp3 [-Page player.html]
#
# The files are two songs with tags, quiet ones: the machine can be heard. They go to the Media Player of Windows, which is
# Groove on Windows 10. If that does not play them within 40 seconds, Edge opens the page instead, which plays them too.
param([Parameter(Mandatory)][string]$Bin, [Parameter(Mandatory)][string]$Out, [Parameter(Mandatory)][string]$Files, [string]$Page = '')
. "$PSScriptRoot\desk.ps1" -Bin $Bin -Out $Out
try {
    $songs = @($Files -split ',')
    $null = Stop-Mixbar
    Set-Panels @('volume', 'media') @{ volume = 100, 60, 575, 400; media = 700, 60, 380, 199 }
    Remove-Item "$MixbarData\mixbar.log" -ErrorAction SilentlyContinue
    Start-Mixbar
    Note "players before: $(Get-Media)"

    $app = 'the Media Player of Windows'
    try { Note "opened by process $([Apps]::Open('Microsoft.ZuneMusic_8wekyb3d8bbwe!Microsoft.ZuneMusic', $songs))" } catch { Note "it cannot be opened: $_" }
    $null = Wait-For { (Get-Media) -match 'Playing' } 40000
    Look 'players-app' 'the player itself'
    if ((Get-Media) -notmatch 'Playing' -and $Page) {
        $app = 'Edge'
        $edge = @("${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe", "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
        Note "the player of Windows does not play ($(Get-Media)); on to $edge"
        $line = "--no-first-run --no-default-browser-check --autoplay-policy=no-user-gesture-required --user-data-dir=`"$Out\edge`" `"file:///$($Page -replace '\\', '/')`""
        if ($Elevated) { $null = Start-AsUser $edge $line } else { Start-Process $edge $line }
        $null = Wait-For { (Get-Media) -match 'Playing' } 40000
        Look 'players-edge' 'Edge with the page'
    }
    $playing = Get-Media
    Check "$app plays" ($playing -match '^Playing \| [^|]+\|') $playing
    $first = ($playing -split ' \| ')[1]
    Start-Sleep -Milliseconds 800

    # ---- the panel at 700,60. Its buttons are beside the cover: 44, 56 and 44 wide.
    $panel = @(700, 60, 380, 199)
    function Click-Button([int]$x) { Click-At (700 + $x) (60 + 124) }
    $null = Show-Overlay
    Look 'players-panel' "the panel shows $first, its artist and the cover, and the position moves"
    Start-Sleep -Milliseconds 1500
    Look 'players-panel-later' 'a second and a half later: the position has moved' $panel
    Click-Button 214
    $null = Wait-For { (Get-Media) -match '^Paused' } 4000
    Check 'the button in the middle pauses' ((Get-Media) -match '^Paused') (Get-Media)
    Start-Sleep -Milliseconds 500
    Look 'players-paused' 'the button shows play' $panel
    Click-Button 214
    $null = Wait-For { (Get-Media) -match '^Playing' } 4000
    Check 'and plays again' ((Get-Media) -match '^Playing') (Get-Media)
    Click-Button 272
    $null = Wait-For { $m = (Get-Media) -split ' \| '; $m[0] -eq 'Playing' -and $m[1] -and $m[1] -ne $first } 8000
    $second = ((Get-Media) -split ' \| ')[1]
    Check 'the button to the right goes to the next song' ($second -and $second -ne $first) (Get-Media)
    Start-Sleep -Milliseconds 1200
    Look 'players-next' "the panel shows $second with its own cover" $panel
    Click-Button 156
    Start-Sleep -Milliseconds 2500
    Note "after the button to the left: $(Get-Media)"
    $null = Hide-Overlay

    # ---- the sector
    $null = Wait-For { (Get-Media) -match '^Playing' } 4000
    Hold-Wheel; Steer 1; Start-Sleep -Milliseconds 500; Look 'players-wheel' 'the sector says pause and what is playing'; Release-Wheel
    $null = Wait-For { (Get-Media) -match '^Paused' } 4000
    Check 'the sector pauses' ((Get-Media) -match '^Paused') (Get-Media)
    Start-Sleep -Milliseconds 700
    Use-Sector 1
    $null = Wait-For { (Get-Media) -match '^Playing' } 4000
    Check 'and plays' ((Get-Media) -match '^Playing') (Get-Media)

    # ---- the player as the program in front: one that plays through another process has to be found
    Start-Sleep -Milliseconds 500
    $rows = @(& "$Bin\sessions.exe" | Where-Object { $_ -match 'playing' })
    $rows | ForEach-Object { Note "session $_" }
    Note "in front: $(Get-Front)"
    $muted = { @(& "$Bin\sessions.exe" | Where-Object { $_ -match 'playing' -and $_ -match 'MUTED' }).Count }
    Use-Sector 3
    $null = Wait-For { (& $muted) -gt 0 } 4000
    Check 'muting the program in front mutes the player' ((& $muted) -gt 0) "$(& $muted) sessions muted"
    Start-Sleep -Milliseconds 300
    Look 'players-muted' 'a notice with the name and the icon of the player'
    Use-Sector 3
    $null = Wait-For { (& $muted) -eq 0 } 4000
    Check 'and unmutes it' ((& $muted) -eq 0) "$(& $muted) sessions muted"

    # ---- Solo for a program of ours mutes the real player, and gives it back
    $game = Start-Program 'game' '--hz 700 --at 1100,200 --title Game'
    Start-Sleep -Milliseconds 800
    Use-Sector 2
    $null = Wait-For { (& $muted) -gt 0 } 4000
    Check 'Solo for another program mutes the player' ((& $muted) -gt 0 -and (Get-Session $game.Id) -eq '1.000') "$(& $muted) sessions muted, game $(Get-Session $game.Id)"
    Use-Sector 2
    $null = Wait-For { (& $muted) -eq 0 } 4000
    Check 'and gives it back' ((& $muted) -eq 0) "$(& $muted) sessions muted"
} catch {
    Check "the script came to its end: $_ at line $($_.InvocationInfo.ScriptLineNumber)" $false ''
} finally {
    Stop-Tones
    Get-Process Music.UI, Microsoft.Media.Player -ErrorAction SilentlyContinue | Stop-Process -Force
    Get-Process msedge -ErrorAction SilentlyContinue | Stop-Process -Force
    [IO.File]::WriteAllText("$Out\log.txt", (Read-Shared "$MixbarData\mixbar.log"))
    Say "$script:wrong wrong"
}
