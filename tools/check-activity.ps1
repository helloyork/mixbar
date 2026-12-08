# Checks on the real sound stack that Mixbar knows who was heard when.
#
#   tools\check-activity.ps1 -Work D:\tmp\mixbar-activity [-Rounds 10] [-Busy 400]
#
# The programs are copies of tone.exe under different names, at -55 dBFS and below. Each says afterwards when it
# came out of the device (--say-when); activity.exe, limited to these programs, says what Mixbar saw. Begin
# and end of every sound must agree within 50 ms, and nothing else may be reported. Only the test programs
# are muted or turned down. About 25 seconds, and 2 more for each round.
#
#   -Rounds  how many times the programs play that make one short sound and exit
#   -Busy    Mixbar's UI thread is busy for this many ms at a time meanwhile, which must not matter
#
# Ends with the number of things that went wrong.
param(
    [Parameter(Mandatory)][string]$Work,
    [string]$Bin = '',  # build\x64\bin\Release of this checkout
    [int]$Rounds = 5,
    [int]$Busy = 0
)
$ErrorActionPreference = 'Stop'
if (-not $Bin) { $Bin = Join-Path $PSScriptRoot '..\build\x64\bin\Release' }
$Bin = (Resolve-Path -LiteralPath $Bin).Path
$tones = Join-Path $Work 'tones'
New-Item -ItemType Directory -Force $tones | Out-Null
$Work = (Resolve-Path -LiteralPath $Work).Path
$tones = Join-Path $Work 'tones'
$names = 'steady', 'pulses', 'joined', 'twice', 'ding80', 'ding50', 'silent', 'muted', 'down'
foreach ($name in $names) { Copy-Item "$Bin\tone.exe" "$tones\$name.exe" -Force }
$within = 50
$wrong = 0
$played = @{}   # by name: a list of from, to
$slipped = @{}  # programs that were interrupted themselves, so that nobody knows when they were heard
$running = @()

function Start-Tone([string]$name, [string]$arguments) {
    $out = Join-Path $Work ("{0}-{1}.out" -f $name, [guid]::NewGuid().ToString('N').Substring(0, 8))
    $p = Start-Process "$tones\$name.exe" "--say-when $arguments" -PassThru -WindowStyle Hidden -RedirectStandardOutput $out
    $null = $p.Handle  # or its exit code is lost
    @{ name = $name; process = $p; out = $out; arguments = $arguments }
}
# Waits for a tone to end and notes what it played.
function Add-Played($tone) {
    $tone.process.WaitForExit()
    $text = Get-Content -LiteralPath $tone.out -Raw
    Remove-Item -LiteralPath $tone.out
    if ($text -match 'slipped (\S+)') { $slipped[$tone.name] = $Matches[1] }
    if ($text -notmatch 'heard (\S+) (\S+)') { throw "$($tone.name) did not play: $text" }
    $from = [double]$Matches[1]; $to = [double]$Matches[2]
    if (-not $played[$tone.name]) { $played[$tone.name] = @() }
    if ($tone.arguments -match '--on (\d+) --off (\d+)' -and $tone.name -ne 'joined') {
        $on = [double]$Matches[1]; $off = [double]$Matches[2]
        for ($t = $from; $t -lt $to - 10; $t += $on + $off) { $played[$tone.name] += , @($t, [Math]::Min($t + $on, $to)) }
    } elseif ($tone.name -eq 'joined') {
        $null = $tone.arguments -match '--on (\d+) --off (\d+)'
        $on = [double]$Matches[1]; $off = [double]$Matches[2]
        $last = $from + [Math]::Floor(($to - $from - 10) / ($on + $off)) * ($on + $off)
        $played[$tone.name] += , @($from, [Math]::Min($last + $on, $to))
    } else { $played[$tone.name] += , @($from, $to) }
}

# Windows remembers mute and volume for the next program at the same path.
function Set-Sound([string]$name, [string]$what) {
    $t = Start-Tone $name '--seconds 10 --db -100'
    for ($i = 0; $i -lt 40; ++$i) {  # until its session is there
        Start-Sleep -Milliseconds 100
        & "$Bin\sessions.exe" --under $tones --set $t.process.Id $what | Out-Null
        if (-not $LASTEXITCODE) { break }
    }
    $failed = $LASTEXITCODE
    Stop-Process -Id $t.process.Id
    $t.process.WaitForExit()
    Remove-Item -LiteralPath $t.out
    if ($failed) { throw "could not set $name to $what" }
}

try {
    Set-Sound muted mute
    Set-Sound down 0.01
    $seconds = 20 + 2 * $Rounds
    $report = Join-Path $Work 'report.txt'
    $busyArguments = if ($Busy) { "--busy $Busy " } else { '' }
    $watch = Start-Process "$Bin\activity.exe" "--under `"$tones`" $($busyArguments)watch $seconds" -PassThru -WindowStyle Hidden -RedirectStandardOutput $report
    $null = $watch.Handle
    Start-Sleep -Milliseconds 800

    $long = @(
        (Start-Tone steady "--seconds $($seconds - 1) --db -60")  # goes on when the others are done
        (Start-Tone pulses '--seconds 12 --on 200 --off 1300 --db -55')
        (Start-Tone joined '--seconds 6 --on 100 --off 300 --db -55')
        (Start-Tone twice '--seconds 3 --streams 2 --db -62')
        (Start-Tone silent '--seconds 12 --db -84')
        (Start-Tone muted '--seconds 12 --db -55')
        (Start-Tone down '--seconds 12 --db -55')
    )
    $running += $long
    for ($i = 0; $i -lt $Rounds; ++$i) {
        Start-Sleep -Milliseconds (Get-Random -Minimum 700 -Maximum 900)
        Add-Played (Start-Tone ding80 '--seconds 0.08 --db -55')
        Start-Sleep -Milliseconds (Get-Random -Minimum 700 -Maximum 900)
        Add-Played (Start-Tone ding50 '--seconds 0.05 --db -55')
    }
    foreach ($t in $long[1..3]) { Add-Played $t }
    $watch.WaitForExit()
    $lines = Get-Content -LiteralPath $report -Encoding utf8

    $worst = 0
    foreach ($name in 'pulses', 'joined', 'twice', 'ding80', 'ding50') {
        $seen = @($lines | Where-Object { $_ -match "^sound (\S+) (\S+) (\S+) $name$" } | ForEach-Object { $null = $_ -match '^sound (\S+) (\S+) (\S+)'; , @([double]$Matches[1], [double]$Matches[2], [double]$Matches[3]) })
        $expected = @($played[$name])
        $from = 0; $to = 0; $bad = $seen.Count -ne $expected.Count
        if (-not $bad) {
            for ($i = 0; $i -lt $seen.Count; ++$i) {
                $a = $seen[$i][0] - $expected[$i][0]; $b = $seen[$i][1] - $expected[$i][1]
                if ([Math]::Abs($a) -gt [Math]::Abs($from)) { $from = $a }
                if ([Math]::Abs($b) -gt [Math]::Abs($to)) { $to = $b }
            }
            $bad = [Math]::Max([Math]::Abs($from), [Math]::Abs($to)) -gt $within
        }
        if ($slipped[$name]) { "?     $name was interrupted for $($slipped[$name]) ms itself and cannot be compared: run this again"; $wrong++; continue }
        $wrong += [int]$bad
        $level = if ($seen) { '{0:0.0} dBFS' -f ($seen | ForEach-Object { $_[2] } | Measure-Object -Maximum).Maximum } else { '-' }
        '{0,-5} {1,-8} played {2,2}, seen {3,2}; furthest off: begin {4,6:0.0} ms, end {5,6:0.0} ms; {6}' -f $(if ($bad) { 'WRONG' } else { 'ok' }), $name, $expected.Count, $seen.Count, $from, $to, $level
    }
    foreach ($name in 'silent', 'muted', 'down') {
        $seen = @($lines | Where-Object { $_ -match "^sound .* $name$" }).Count
        $wrong += [int]($seen -ne 0)
        '{0,-5} {1,-8} not to be heard; seen {2}' -f $(if ($seen) { 'WRONG' } else { 'ok' }), $name, $seen
    }
    $loudest = @($lines | Where-Object { $_ -match '^loudest ' })
    $ok = $loudest.Count -eq 1 -and $loudest[0] -match ' steady steady$'
    $wrong += [int](-not $ok)
    '{0,-5} steady   is the one that sounds at the end, and for long: {1}' -f $(if ($ok) { 'ok' } else { 'WRONG' }), ($loudest -join '; ')
} catch {
    $wrong++
    "WRONG $_ at line $($_.InvocationInfo.ScriptLineNumber)"
} finally {
    foreach ($t in $running) {
        if (-not $t.process.HasExited) { Stop-Process -Id $t.process.Id }
        $t.process.WaitForExit()
        if (Test-Path -LiteralPath $t.out) { Remove-Item -LiteralPath $t.out }
    }
    Set-Sound muted unmute
    Set-Sound down 1
}
"$wrong wrong"
