# Checks src/media against players of its own: every field, every command, two players of which one is
# chosen, one that exits in the middle and one that stops answering.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\player\check.ps1 [-Bin build\x64\bin\Release]
#
# Takes about half a minute and prints "ok" or "FAIL" for each step; exits 0 when all are ok. It runs on
# the desktop in use, because Windows does not list players on any other (run-hidden.ps1 is no help
# here), but there is nothing to see or hear: player.exe has no window and plays nothing, and probe.exe
# is told to see no players but these. While it runs, the media keys of the keyboard may go to a test
# player instead of the one they usually reach.
param(
    [string]$Bin = "$PSScriptRoot\..\..\build\x64\bin\Release",
    [string]$Work = "$env:TEMP\mixbar-media-check"
)
$ErrorActionPreference = 'Stop'
$OutputEncoding = [Console]::OutputEncoding = [Text.Encoding]::UTF8
$Bin = (Resolve-Path -LiteralPath $Bin).Path
New-Item -ItemType Directory -Force $Work | Out-Null

$script:failed = 0
$script:players = @()
function Write-Report([string]$line) { Write-Host $line }
function Test-Step([string]$what, [bool]$ok, [string]$saw) {
    if (-not $ok) { $script:failed++ }
    Write-Report ("{0}  {1}{2}" -f $(if ($ok) { 'ok  ' } else { 'FAIL' }), $what, $(if ($ok) { '' } else { "`n      saw: $saw" }))
}
function Start-Player([string]$name, [string]$options) {
    $log = Join-Path $Work "$name.log"
    Remove-Item -LiteralPath $log -ErrorAction SilentlyContinue
    # Windows 11 lists a player under the id it gives itself, Windows 10 under the name of its file. So both are the same.
    $exe = Join-Path $Work "Mixbar.Test.$name.exe"
    Copy-Item -LiteralPath "$Bin\player.exe" $exe -Force
    $p = Start-Process $exe "--id Mixbar.Test.$name.exe --log `"$log`" --seconds 90 $options" -PassThru -WindowStyle Hidden
    $script:players += $p
    Wait-Until { (Read-Log $name) -match 'ready' } | Out-Null
    $p
}
function Read-Log([string]$name) {
    $log = Join-Path $Work "$name.log"
    if (-not (Test-Path -LiteralPath $log)) { return '' }
    $stream = [IO.File]::Open($log, 'Open', 'Read', 'ReadWrite')
    $reader = New-Object IO.StreamReader $stream
    try { $reader.ReadToEnd() } finally { $reader.Dispose() }
}
function Wait-Until([scriptblock]$condition) {
    for ($i = 0; $i -lt 60; $i++) { if (& $condition) { return $true }; Start-Sleep -Milliseconds 50 }
    $false
}
function Get-Media([string[]]$options) { (& "$Bin\probe.exe" media --only Mixbar.Test. @options) -join "`n" }
function Send-Media([string[]]$options) { (& "$Bin\probe.exe" media send @options --only Mixbar.Test.) -join "`n" }
function Get-Line([string]$text, [string]$name) { ($text -split "`n" | Where-Object { $_ -match "Mixbar\.Test\.$name\.exe#" }) -join "`n" }
function Wait-Media([string]$name, [string]$pattern, [string[]]$options) {
    $script:saw = ''
    Wait-Until { $script:saw = Get-Line (Get-Media $options) $name; $script:saw -match $pattern }
}
function Get-Commands([string]$name) { @((Read-Log $name) -split "`r?`n" | Where-Object { $_ -match '^command' }) }

try {
    # One player: every field.
    $a = Start-Player 'A' '--title "夜曲 Nocturne" --artist "某人" --album "无声" --duration 200000 --position 30000'
    $null = Wait-Media 'A' 'title: 夜曲' @('--covers')
    $line = $script:saw
    Test-Step 'title, artist and album' ($line -match 'title: 夜曲 Nocturne \| artist: 某人 \| album: 无声') $line
    Test-Step 'name' ($line -match 'name: \S') $line
    # The picture is made by the player in code; this is its length and checksum, computed apart from both.
    Test-Step 'cover, byte for byte' ($line -match 'cover: 3126 bytes 9b80cfd6') $line
    Test-Step 'playing, position moving on from 0:30, duration' ($line -match 'playing \| 0:3\d of 3:20') $line
    Test-Step 'abilities' ($line -match 'can: .*pause.*next,previous,seek') $line
    Test-Step 'play/pause would pause' ($line -match 'would: pause') $line
    Test-Step 'no cover unless asked for' ((Get-Line (Get-Media @()) 'A') -match 'cover: 0 bytes') ''

    # Every command arrives, and the state follows.
    $steps = @(
        @('pause', 'paused', 'command pause'), @('play', 'playing', 'command play'),
        @('play_pause', 'paused', 'command pause'), @('play_pause', 'playing', 'command play'),
        @('next', 'Nocturne \(2\)', 'command next'), @('previous', 'Nocturne \|', 'command previous'))
    foreach ($s in $steps) {
        $before = @(Get-Commands 'A').Count
        $out = Send-Media @($s[0])
        $followed = Wait-Media 'A' $s[1] @()
        $got = @(Get-Commands 'A' | Select-Object -Skip $before)
        Test-Step "$($s[0]): done, the player got it once, the state follows" (
            $out -match ': done' -and $followed -and $got.Count -eq 1 -and $got[0] -eq $s[2]) "$out / $got / $script:saw"
    }
    $out = Send-Media @('seek', '61000')
    $followed = Wait-Media 'A' '1:0\d of 3:20' @()
    Test-Step 'seek to 1:01' ($out -match ': done' -and $followed -and @(Get-Commands 'A')[-1] -eq 'command seek 61000') "$out / $script:saw"

    # Two players, one chosen.
    $b = Start-Player 'B' '--title "Second" --paused --without next,seek,cover'
    $null = Wait-Media 'B' 'title: Second' @()
    $both = Get-Media @('--choose', 'Mixbar.Test.B.exe')
    Test-Step 'both are listed, and the chosen one is meant' ($both -match '2 players' -and $both -match '\* Mixbar\.Test\.B\.exe#0' -and $both -notmatch '\* Mixbar\.Test\.A') $both
    Test-Step 'B says what it cannot do' ((Get-Line $both 'B') -notmatch 'can: [^|]*(next|seek)') $both
    $before = @(Get-Commands 'A').Count
    $out = Send-Media @('play_pause', '--choose', 'Mixbar.Test.B.exe')
    $null = Wait-Media 'B' 'playing' @()
    Test-Step 'play/pause reaches the chosen one only' ($out -match ': done' -and @(Get-Commands 'B')[-1] -eq 'command play' -and @(Get-Commands 'A').Count -eq $before) $out
    $out = Send-Media @('next', '--choose', 'Mixbar.Test.B.exe')
    Test-Step 'next is not possible there' ($out -match 'not possible' -and @(Get-Commands 'A').Count -eq $before) $out
    $out = Send-Media @('pause', '--player', 'Mixbar.Test.A.exe')
    Test-Step 'a command to a named player' ($out -match ': done' -and @(Get-Commands 'A')[-1] -eq 'command pause') $out
    $out = Send-Media @('play_pause', '--choose', 'Mixbar.Test.Nobody.exe')
    Test-Step 'a chosen player that is not running: nobody else is told' ($out -match 'no player' -and @(Get-Commands 'A').Count -eq $before + 1) $out

    # One exits in the middle of a subscription.
    $watchLog = Join-Path $Work 'watch.txt'
    $watch = Start-Process "$Bin\probe.exe" 'media watch 5 --only Mixbar.Test.' -RedirectStandardOutput $watchLog -NoNewWindow -PassThru
    Start-Sleep -Milliseconds 1500
    Stop-Process -Id $b.Id -Force
    $watch.WaitForExit(15000) | Out-Null
    $text = Get-Content -LiteralPath $watchLog -Raw -Encoding utf8
    $blocks = $text -split '(?m)^\[' | Where-Object { $_.Trim() }
    Test-Step 'a player killed under a subscription disappears from it' ($blocks[0] -match 'Test\.B' -and $blocks[-1] -notmatch 'Test\.B' -and $blocks[-1] -match 'Test\.A') $text
    $out = Send-Media @('play', '--player', 'Mixbar.Test.B.exe')
    Test-Step 'a command to it finds no player' ($out -match 'no player') $out

    # One that stops answering.
    $c = Start-Player 'C' '--title "Deaf" --deaf'
    $null = Wait-Until { (Read-Log 'C') -match 'deaf' }
    $text = Get-Media @()
    Test-Step 'the others are still read' ((Get-Line $text 'A') -match 'title: 夜曲') $text
    Write-Report "      with a hung player in the list: $(($text -split "`n")[0])"
    $out = Send-Media @('pause', '--player', 'Mixbar.Test.C.exe')
    Write-Report "      a command to the hung player: $out"
    Test-Step 'a command to it comes to an end' ($out -match 'done|refused' -and $out -notmatch 'no answer in') $out

    Stop-Process -Id $a.Id, $c.Id -Force
    Start-Sleep -Milliseconds 500
    $out = Send-Media @('play_pause')
    Test-Step 'nobody left: no player' ($out -match 'no player') $out
} catch {
    $script:failed++
    Write-Report "FAIL  $($_.Exception.Message) at line $($_.InvocationInfo.ScriptLineNumber)"
} finally {
    $script:players | Where-Object { -not $_.HasExited } | Stop-Process -Force
}
Write-Report $(if ($script:failed) { "$script:failed failed" } else { 'all ok' })
exit $(if ($script:failed) { 1 } else { 0 })
