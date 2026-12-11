# Checks the panels that listen and record on the real sound stack, with programs of its own.
#
#   tools\check-listeners.ps1 -Work D:\tmp\mixbar-listeners [-Cost]
#
# The panels run in listeners.exe on a hidden desktop and see no programs but copies of tone.exe, at -55 dBFS and
# below. These say themselves when they were heard, and what the panels show is held against that: who it was,
# how long ago, for how long something has been humming. What Replay buffer saves is measured by record.exe.
#
# One step records everything the default device plays, for five seconds and with a tone of 17000 Hz in it. That
# is the sound of whoever uses the computer: the file is measured and deleted at once, and not played.
#
# Takes about two minutes and changes nothing anybody hears. -Cost measures what the panels cost instead
# (nine minutes, with tones playing). Prints each step and ends with the number of those that went wrong.
param(
    [Parameter(Mandatory)][string]$Work,
    [string]$Bin = '',  # build\x64\bin\Release of this checkout
    [switch]$Cost,
    [switch]$Inner
)
$ErrorActionPreference = 'Stop'
if (-not $Bin) { $Bin = Join-Path $PSScriptRoot '..\build\x64\bin\Release' }
$Bin = (Resolve-Path -LiteralPath $Bin).Path
$result = Join-Path $Work 'result.txt'
$tones = Join-Path $Work 'tones'

if (-not $Inner) {
    New-Item -ItemType Directory -Force $tones | Out-Null
    $Work = (Resolve-Path -LiteralPath $Work).Path
    foreach ($name in 'ding', 'hum', 'one', 'high') { Copy-Item "$Bin\tone.exe" "$Work\tones\$name.exe" -Force }
    foreach ($old in 'result.txt', 'data') { if (Test-Path "$Work\$old") { Remove-Item "$Work\$old" -Recurse } }
    $more = if ($Cost) { '-Cost' } else { '' }
    & "$PSScriptRoot\run-hidden.ps1" -Exe powershell.exe -Seconds 700 -WorkingDirectory $Work `
        -Arguments "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Work `"$Work`" -Bin `"$Bin`" $more -Inner"
    if (Test-Path "$Work\data\saved") { Remove-Item "$Work\data\saved" -Recurse }
    Get-Content -LiteralPath $result -Encoding utf8
    return
}

# ---------------------------------------------------------------- on the hidden desktop

[Console]::OutputEncoding = [Text.Encoding]::UTF8
$script:wrong = 0
function Say([string]$line) { Add-Content -LiteralPath $result -Value $line -Encoding utf8 }
function Check([string]$what, [bool]$good, [string]$detail = '') {
    if (-not $good) { $script:wrong++ }
    Say ("{0,-5} {1}{2}" -f $(if ($good) { 'ok' } else { 'WRONG' }), $what, $(if ($detail) { ": $detail" }))
}
# In Chinese: the texts this script looks for are the Chinese ones.
function Start-Panel([string]$arguments) {
    $script:out = Join-Path $Work 'panel.out'
    $p = Start-Process "$Bin\listeners.exe" "$arguments --lang zh-CN --data `"$Work\data`" --in `"$tones`"" -PassThru -WindowStyle Hidden -RedirectStandardOutput $script:out
    $null = $p.Handle
    $p
}
# What the panel wrote: a list of when (ms) and what.
function Get-Said($panel) {
    [void]$panel.WaitForExit(60000)
    Get-Content -LiteralPath $script:out -Encoding utf8 | ForEach-Object {
        if ($_ -match '^(\d+) (.*)$') { [pscustomobject]@{ at = [double]$Matches[1]; text = $Matches[2] } }
    }
}
function First-Said($said, [string]$part) { $said | Where-Object { $_.text.Contains($part) } | Select-Object -First 1 }
function Start-Tone([string]$name, [string]$arguments) {
    $p = Start-Process "$tones\$name.exe" "--say-when $arguments" -PassThru -WindowStyle Hidden -RedirectStandardOutput "$Work\$name.out"
    $null = $p.Handle
    $p
}
# When a tone was heard, in ms, after it has ended.
function Get-Heard($tone, [string]$name) {
    $tone.WaitForExit()
    if ((Get-Content -LiteralPath "$Work\$name.out" -Raw) -notmatch 'heard (\S+) (\S+)') { throw "$name did not play" }
    @([double]$Matches[1], [double]$Matches[2])
}
# That `part` was said so many ms after `from`, give or take `within`.
function Check-When([string]$what, $said, [string]$part, [double]$from, [double]$after, [double]$within) {
    $line = First-Said $said $part
    if (-not $line) { Check $what $false "never said '$part'"; return }
    $late = $line.at - $from - $after
    Check $what ([Math]::Abs($late) -le $within) ("'{0}' {1:+0;-0} ms from when it should be" -f $part, $late)
}
function Invoke-Analyse([string]$what, [string[]]$arguments) {
    $said = @(& "$Bin\record.exe" analyse @arguments)
    Check $what ($LASTEXITCODE -eq 0)
    $said | ForEach-Object { Say "        $_" }
}
function Get-Saved { @(Get-ChildItem "$Work\data\saved" -Filter *.wav -ErrorAction SilentlyContinue | Sort-Object LastWriteTime) }

try {
    if ($Cost) {
        foreach ($quiet in $true, $false) {
            foreach ($what in 'who', 'noise', 'replay', "replay --program `"$tones\hum.exe`"") {
                $panel, $more = $what -split ' ', 2
                if ($quiet -and $more) { continue }
                $tone = if (-not $quiet) { Start-Tone 'hum' '--seconds 200 --db -60' }
                Say ("`n{0} {1}, {2}" -f $panel, $more, $(if ($quiet) { 'none of the programs it sees is playing' } else { 'a tone is playing' }))
                $p = Start-Panel "cost $panel 10 $more"
                [void]$p.WaitForExit(120000)
                Get-Content -LiteralPath $script:out -Encoding utf8 | ForEach-Object { Say "  $_" }
                if ($tone) { Stop-Process -Id $tone.Id; $tone.WaitForExit() }
            }
        }
        return
    }

    Say "`n发声记录"
    $panel = Start-Panel 'live who 13 --do 8 "about ding"'
    Start-Sleep -Seconds 3
    $heard = Get-Heard (Start-Tone 'ding' '--seconds 0.08 --db -55') 'ding'
    $said = Get-Said $panel
    Check 'just opened, there is nothing' ($said[0].text -eq '| 暂无记录') $said[0].text
    $line = First-Said $said '| ding |'
    Check 'a program that played 80 ms and exited is there, by name' ([bool]$line) $line.text
    Check-When 'at once' $said '| ding |' $heard[0] 100 200
    # The words change when the tracks move, which is every 0.2 s.
    Check-When 'with how long ago, after 2 s' $said '| ding | 2 秒前' $heard[1] 2000 250
    Check-When 'and after 7 s' $said '| ding | 7 秒前' $heard[1] 7000 250
    # Both ends are known to within 50 ms.
    $tip = First-Said $said '* tip: '
    Check 'the tip of its mark says how long it was' ($tip.text -match '\d+:\d\d:\d\d，持续 0\.[12] 秒$') $tip.text

    Say "`n实时声源"
    $panel = Start-Panel 'live noise 29 --do 14.5 "mute hum" --do 17 "mute hum"'
    Start-Sleep -Seconds 1
    $tone = Start-Tone 'hum' '--seconds 19 --db -55'
    $heard = Get-Heard $tone 'hum'
    $said = Get-Said $panel
    Check-When 'a program that hums is there at once' $said '%) | hum' $heard[0] 100 250
    # -55 dBFS on a scale that begins at -70.
    $bar = $said | Where-Object { $_.at -gt $heard[0] + 5000 -and $_.text.Contains('hum') } | Select-Object -First 1
    Check 'with a bar as long as it is loud' ($bar.text -match 'bar (20|21|22|23)%') $bar.text
    Check-When 'and is marked after ten seconds' $said '%) | hum | 10 秒' $heard[0] 10000 250
    Check 'with the accent' ((First-Said $said '| hum | 10 秒').text.Contains('(accent bar'))
    $pressed = $said | Where-Object { $_.text.StartsWith('* mute') }
    $muted = First-Said $said '(no bar) | hum'
    Check 'muted on its row' ($muted -and $muted.at -ge $pressed[0].at -and $muted.at - $pressed[0].at -lt 50) "$($muted.at - $pressed[0].at) ms after the press"
    Say ('        after the second press: ' + (($said | Where-Object { $_.at -ge $pressed[1].at -and $_.at -lt $pressed[1].at + 1500 } | ForEach-Object { "$($_.at - $pressed[1].at) ms $($_.text)" }) -join ' / '))
    $again = $said | Where-Object { $_.at -gt $pressed[1].at + 100 -and $_.text.Contains('%) | hum') } | Select-Object -First 1
    Check 'and on again, from the same row' ([bool]$again) $again.text
    $after = $said | Where-Object { $_.at -gt $heard[1] }
    $stopped = First-Said $after '(no bar)'
    $gone = First-Said $after '无应用发声'
    Check 'when it has ended, its row stays for a while and goes' ($stopped -and $gone -and [Math]::Abs($gone.at - $stopped.at - 6000) -lt 400) "without a bar $([Math]::Round($stopped.at - $heard[1])) ms after the end, gone $($gone.at - $stopped.at) ms later"

    Say "`n回放缓冲, one program"
    $analyse = '--hz', '1000', '--on', '300', '--off', '200', '--not', '3000'
    $panel = Start-Panel "live replay 25 --keep 30 --program `"$tones\one.exe`" --do 9 save --do 11 `"length 1`" --do 12 save --do 22 save --do 23 file --do 24 close"
    Start-Sleep -Seconds 2
    $other = Start-Tone 'hum' '--seconds 24 --hz 3000'
    $tone = Start-Tone 'one' '--seconds 12 --hz 1000 --on 300 --off 200'
    Start-Sleep -Milliseconds 15000
    $heard = Get-Heard $tone 'one'
    $tone = Start-Tone 'one' '--seconds 9 --hz 1000 --on 300 --off 200'
    $said = Get-Said $panel
    $files = Get-Saved
    Check 'before the program plays, it waits' ([bool](First-Said $said '等待 one 播放'))
    $records = First-Said $said '(recording)'
    Check 'then it records' ([bool]$records)
    # If pulses are missing below, this tells a tone that began late from a recording that lost its beginning.
    if ($records) { Say ("        the tone was heard {0:0} ms after that" -f ($heard[0] - $records.at)) }
    Check 'three files' ($files.Count -eq 3) ($files.Name -join ', ')
    Invoke-Analyse 'the first holds the tone, and not that of the other program' (@($files[0].FullName) + $analyse)
    $most = ($said | Where-Object { $_.text -match '保存最近 (\d+) 秒' } | ForEach-Object { [int]($_.text -replace '.*保存最近 (\d+) 秒.*', '$1') } | Measure-Object -Maximum).Maximum
    Check 'a shorter length keeps what is held' ($most -eq 15 -and $files[1].Length -gt 48000 * 6 * 8) "$([Math]::Round($files[1].Length / 288000, 2)) s, and never more than $most s"
    Invoke-Analyse 'without a gap' (@($files[1].FullName) + $analyse)
    Check 'the program exits, and that is said' ([bool](First-Said $said 'one 已退出'))
    $exited = First-Said $said 'one 已退出'
    Check 'it runs again and is recorded on' ([bool]($said | Where-Object { $exited -and $_.at -gt $exited.at -and $_.text.Contains('(recording)') }))
    Check 'the file saved last is on the line under the button' ([bool]($said | Where-Object { $_.text -match '\| 已保存 \| \d+:\d\d:\d\d \| \d+ 秒' }))
    # Pressed, the line asks for Explorer with that file selected; listeners prints the path instead.
    $reveal = First-Said $said '* reveal '
    Check 'and pressed, it asks for that file' ($reveal -and $files.Count -eq 3 -and $reveal.text -eq "* reveal $($files[2].FullName)") $reveal.text

    Say "`n回放缓冲, another source"
    if (Test-Path "$Work\data\saved") { Remove-Item "$Work\data\saved" -Recurse }
    foreach ($t in $tone, $other) { $t.WaitForExit() }
    # The second of everything, hum and one.
    $panel = Start-Panel "live replay 9 --keep 30 --program `"$tones\one.exe`" --do 6 `"source 2`" --do 7 leftover --do 8.5 close"
    Start-Sleep -Milliseconds 1000
    $other = Start-Tone 'hum' '--seconds 9 --hz 3000'
    $tone = Start-Tone 'one' '--seconds 9 --hz 1000 --on 300 --off 200'
    $said = Get-Said $panel
    $files = Get-Saved
    $left = First-Said $said '切换前的'
    Check 'and can be saved' ($files.Count -eq 1) ($files.Name -join ', ')
    # In whole seconds, and the file ends up to 0.1 s earlier: before what had not arrived.
    $length = $files[0].Length / 288000
    $says = if ($left.text -match '切换前的 (\d+) 秒 \| one') { [int]$Matches[1] } else { -1 }
    Check 'what was held is left over, as long as the file' ($says -ge 4 -and $length -gt $says - 0.1 -and $length -lt $says + 1) ("{0}; {1:0.00} s" -f $left.text, $length)
    Invoke-Analyse 'with what it was' (@($files[0].FullName) + $analyse)

    Say "`n回放缓冲, everything"
    $tone = Start-Tone 'high' '--seconds 9 --hz 17000'
    Start-Sleep -Milliseconds 500
    if (Test-Path "$Work\data\saved") { Remove-Item "$Work\data\saved" -Recurse }
    try {
        $panel = Start-Panel 'live replay 7.5 --keep 5 --do 6.5 save'
        $said = Get-Said $panel
        Check 'it shows that it records' ([bool](First-Said $said '(recording)'))
        Check 'the file is on the line under the button' ([bool]($said | Where-Object { $_.text -match '\| 已保存 \| \d+:\d\d:\d\d \| 5 秒' }))
        Invoke-Analyse 'the tone in it' @((Get-Saved)[0].FullName, '--hz', '17000', '--mixed')
    } finally { if (Test-Path "$Work\data\saved") { Remove-Item "$Work\data\saved" -Recurse } }
} catch {
    $script:wrong++
    Say "WRONG $_ at line $($_.InvocationInfo.ScriptLineNumber)"
} finally {
    Get-Process -Name ding, hum, one, high -ErrorAction SilentlyContinue | Where-Object { $_.Path -like "$tones\*" } | Stop-Process
    Say "`n$script:wrong wrong"
}
