# Checks the sectors "mute this program" and "Solo" on the real sound stack, with programs of its own.
#
#   tools\check-solo.ps1 -Work D:\tmp\mixbar-solo [-Language en|zh-CN]
#
# The programs are copies of tone.exe under different names, 60 dB below full scale. Mixbar runs on a
# hidden desktop with its own data folder and with --sessions-under, so that it neither sees nor changes
# the sound of anything else. After each step the mutes are read back from Core Audio by sessions.exe,
# which uses none of Mixbar's code for it. The sessions of everybody else are listed before and after.
#
# The wheel is driven with the messages its keyboard hook would send; no key is pressed. Prints the table
# and ends with the number of steps that went wrong.
param(
    [Parameter(Mandatory)][string]$Work,
    [string]$Bin = '',  # build\x64\bin\Release of this checkout
    [ValidateSet('en', 'zh-CN')][string]$Language = 'en',  # what Mixbar speaks: written into its settings.json
    [switch]$Inner
)
$ErrorActionPreference = 'Stop'
if (-not $Bin) { $Bin = Join-Path $PSScriptRoot '..\build\x64\bin\Release' }
$Bin = (Resolve-Path -LiteralPath $Bin).Path
. "$PSScriptRoot\sound-watch.ps1"
$heard = Get-Sound  # both here and on the hidden desktop: what Mixbar must leave alone
$tones = Join-Path $Work 'tones'
$result = Join-Path $Work 'result.txt'

if (-not $Inner) {
    New-Item -ItemType Directory -Force $tones | Out-Null
    $Work = (Resolve-Path -LiteralPath $Work).Path
    foreach ($name in 'game', 'music', 'chat', 'late', 'app', 'apphelper') { Copy-Item "$Bin\tone.exe" "$tones\$name.exe" -Force }
    foreach ($old in $result, "$Work\data\state.json", "$Work\data\mixbar.log") { if (Test-Path $old) { Remove-Item $old } }
    # Who else has sound: device, process, mute, volume. Not the peak, which is their business.
    function Others { & "$Bin\sessions.exe" | Where-Object { $_ -notlike "*$tones*" } | ForEach-Object { $_ -replace '  (playing|-      )  peak \S+', '' } }
    $before = @(Others)
    & "$PSScriptRoot\run-hidden.ps1" -Exe powershell.exe -Seconds 150 -WorkingDirectory $Work `
        -Arguments "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Work `"$Work`" -Bin `"$Bin`" -Language $Language -Inner"
    $after = @(Others)
    Get-Content -LiteralPath $result -Encoding utf8
    "`nEverybody else, before:"; $before
    "`nEverybody else, after:"; $after
    $changed = @(Compare-Object $before $after)
    if ($changed) { "`nDifferences (programs that came or went, or were changed by somebody):"; $changed | ForEach-Object { "$($_.SideIndicator) $($_.InputObject)" } }
    else { "`nIdentical." }
    Show-Sound $heard
    return
}

# ---------------------------------------------------------------- on the hidden desktop

Add-Type -Namespace Win -Name Api -MemberDefinition @'
[DllImport("user32", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string title);
[DllImport("user32")] public static extern bool PostMessageW(IntPtr h, uint msg, IntPtr wp, IntPtr lp);
'@
$script:wrong = 0
$script:processes = @{}
function Say([string]$line) { Add-Content -LiteralPath $result -Value $line -Encoding utf8 }

# Starts a tone and returns what it printed: pid, and window or helper if it has them.
function Start-Tone([string]$key, [string]$name, [string]$arguments = '') {
    $out = Join-Path $Work "$key.out"
    $p = Start-Process "$tones\$name.exe" "--seconds 140 $arguments" -PassThru -WindowStyle Hidden -RedirectStandardOutput $out
    $want = 1 + [int]($arguments -match 'window') + [int]($arguments -match 'helper')
    for ($i = 0; $i -lt 100 -and @(Get-Content $out).Count -lt $want; ++$i) { Start-Sleep -Milliseconds 20 }
    $info = @{ name = $name; process = $p }
    foreach ($line in Get-Content $out) { $k, $v = $line -split ' '; $info[$k] = $v }
    if ($info.helper) { $script:processes["$key"] = @{ pid = $info.helper; name = $name } } else { $script:processes[$key] = @{ pid = $info.pid; name = $name } }
    return $info
}

# "game - | music MUTED | ...", from Core Audio. Several sessions of one process must agree.
function Get-Mutes {
    $rows = & "$Bin\sessions.exe" | Where-Object { $_ -like "*$tones*" }
    $state = [ordered]@{}
    foreach ($key in $script:processes.Keys | Sort-Object) {
        $mine = @($rows | Where-Object { $_ -match "pid $($script:processes[$key].pid) " } | ForEach-Object { if ($_ -match 'MUTED') { 'MUTED' } else { 'heard' } } | Sort-Object -Unique)
        $state[$key] = if ($mine) { $mine -join '/' } else { 'gone' }
    }
    return $state
}

# Waits for what is expected, and says what is there in any case.
function Expect([string]$step, [hashtable]$want) {
    Assert-Sound $heard
    $clock = [Diagnostics.Stopwatch]::StartNew()
    do {
        $now = Get-Mutes
        $bad = @($want.Keys | Where-Object { $now[$_] -ne $want[$_] })
        if ($bad) { Start-Sleep -Milliseconds 20 }
    } while ($bad -and $clock.ElapsedMilliseconds -lt 3000)
    # It must also stay that way.
    if (-not $bad) { Start-Sleep -Milliseconds 400; $now = Get-Mutes; $bad = @($want.Keys | Where-Object { $now[$_] -ne $want[$_] }) }
    $script:wrong += [int][bool]$bad
    $cells = $now.Keys | ForEach-Object { "$_ $($now[$_])" }
    Say ("{0,-5} {1,-62} {2}{3}" -f $(if ($bad) { 'WRONG' } else { 'ok' }), $step, ($cells -join ' | '), $(if ($bad) { "   expected " + (($bad | ForEach-Object { "$_ $($want[$_])" }) -join ', ') }))
}

# Not by its log: a line that Mixbar writes while somebody reads the file is lost. Messages sent before it
# gets to its message loop wait there.
function Start-Mixbar {
    Assert-Sound $heard
    $script:mixbar = Start-Guarded "$Bin\mixbar.exe" "--data `"$Work\data`" --sessions-under `"$tones`"" "$Work\data\mixbar.log"
    [void]$script:mixbar.WaitForInputIdle(10000)
    for ($i = 0; $i -lt 400 -and -not $script:mixbar.HasExited; ++$i) {
        $script:hostWindow = [Win.Api]::FindWindowW('Mixbar.Host', 'Mixbar')
        if ($script:hostWindow -ne [IntPtr]::Zero) { Start-Sleep -Milliseconds 200; return }
        Start-Sleep -Milliseconds 25
    }
    throw 'Mixbar did not start'
}

# Opens the wheel over a window, steers to a sector and lets go. The wheel has nothing else on it: the other
# sectors would switch the output device or the player of whoever is using the computer.
$sectors = @{ solo = 2; mute = 3 }
$settings = "{ `"language`": `"$Language`", `"wheel`": { `"sectors`": [`"none`", `"none`", `"solo`", `"mute.foreground`", `"none`", `"none`", `"none`", `"none`"] } }"
function Invoke-Sector([string]$sector, $tone) {
    Assert-Sound $heard
    $message = 0x8000 + 10  # kMsgWheel in src\app\main.cpp; the events are wheel::Event
    $window = [IntPtr][Convert]::ToInt64($tone.window, 16)
    [void][Win.Api]::PostMessageW($script:hostWindow, $message, [IntPtr]1, $window)
    Start-Sleep -Milliseconds 60
    [void][Win.Api]::PostMessageW($script:hostWindow, $message, [IntPtr]2, [IntPtr]$sectors[$sector])
    [void][Win.Api]::PostMessageW($script:hostWindow, $message, [IntPtr]3, [IntPtr]::Zero)
}
# Windows remembers a mute for the next program at the same path, so a check that was cut short would be
# felt in the next one.
function Reset-Mutes {
    foreach ($p in $script:processes.Values) { & "$Bin\sessions.exe" --under $tones --set $p.pid unmute | Out-Null }
}
function Get-Owed {
    $solo = (Get-Content -LiteralPath "$Work\data\state.json" -Raw -Encoding utf8 | ConvertFrom-Json).solo
    $names = @($solo.muted | ForEach-Object { $_.name } | Sort-Object)
    if ($names) { $names -join ', ' } else { 'nothing' }
}
function Expect-Owed([string]$want) {
    for ($i = 0; $i -lt 100 -and (Get-Owed) -ne $want; ++$i) { Start-Sleep -Milliseconds 20 }
    $owed = Get-Owed
    if ($owed -ne $want) { $script:wrong++ }
    Say ("{0,-5} {1,-62} {2}" -f $(if ($owed -ne $want) { 'WRONG' } else { 'ok' }), '      state.json has to restore', $owed)
}

try {
    New-Item -ItemType Directory -Force "$Work\data" | Out-Null
    Set-Content -LiteralPath "$Work\data\settings.json" -Value $settings -Encoding ascii
    $game = Start-Tone game game '--window --hz 300'
    $music1 = Start-Tone music1 music '--streams 2 --db -66 --hz 400'
    $music2 = Start-Tone music2 music '--hz 450'
    $chat = Start-Tone chat chat '--hz 500 --window'
    $app = Start-Tone apphelper app "--visible-window --helper `"$tones\apphelper.exe`" --hz 350"
    Start-Sleep -Milliseconds 500
    Start-Mixbar
    Reset-Mutes
    & "$Bin\sessions.exe" --under $tones --set $chat.pid mute | Out-Null
    $start = @{ game = 'heard'; music1 = 'heard'; music2 = 'heard'; chat = 'MUTED'; apphelper = 'heard' }
    Expect 'chat was muted by its user' $start

    Invoke-Sector mute $game; Expect 'mute: game' ($start + @{} | ForEach-Object { $_.game = 'MUTED'; $_ })
    Invoke-Sector mute $game; $start.game = 'heard'; Expect 'mute again: game' $start
    Invoke-Sector mute $app; Expect 'mute: app, which plays through a helper without a window' @{ game = 'heard'; music1 = 'heard'; chat = 'MUTED'; apphelper = 'MUTED' }
    Invoke-Sector mute $app; Expect 'mute again: app' $start
    Invoke-Sector mute $chat; Expect 'mute: chat, which was muted' @{ chat = 'heard'; game = 'heard'; music1 = 'heard' }
    Invoke-Sector mute $chat; Expect 'mute again: chat' $start

    $solo = @{ game = 'heard'; music1 = 'MUTED'; music2 = 'MUTED'; chat = 'MUTED'; apphelper = 'MUTED' }
    Invoke-Sector solo $game; Expect 'Solo: game' $solo
    Expect-Owed 'app, music, music, music'  # the helper goes by the name of its program
    $late = Start-Tone late late '--hz 550'
    Expect 'late starts to play' ($solo + @{ late = 'MUTED' })
    & "$Bin\sessions.exe" --under $tones --set $music2.pid unmute | Out-Null
    Expect 'music2 is unmuted by hand' @{ game = 'heard'; music1 = 'MUTED'; music2 = 'heard'; chat = 'MUTED'; apphelper = 'MUTED'; late = 'MUTED' }
    Invoke-Sector solo $app
    $start.late = 'heard'
    Expect 'Solo again, from another program: everything back, chat as it was' $start
    Expect-Owed 'nothing'

    Invoke-Sector solo $game; $solo.late = 'MUTED'; Expect 'Solo: game' $solo
    Stop-Process -Id $game.pid
    $start.game = 'gone'; Expect 'game exits' $start
    Expect-Owed 'nothing'

    $game = Start-Tone game game '--window --hz 300'
    $start.game = 'heard'; Expect 'game starts again' $start
    Invoke-Sector solo $game; Expect 'Solo: game' $solo
    Stop-Process -Id $mixbar.Id -Force; $mixbar.WaitForExit()
    Expect 'Mixbar is killed' $solo
    Expect-Owed 'app, late, music, music, music'
    Start-Mixbar; Expect 'Mixbar starts again' $start
    Expect-Owed 'nothing'

    Invoke-Sector solo $game; Expect 'Solo: game' $solo
    Stop-Process -Id $late.pid; $solo.late = 'gone'; Expect 'late exits' $solo
    Invoke-Sector solo $game; $start.late = 'gone'; Expect 'Solo again: ends' $start
    Expect-Owed 'late'
    Stop-Process -Id $mixbar.Id -Force; $mixbar.WaitForExit()
    $late = Start-Tone late late '--hz 550'
    $start.late = 'MUTED'; Expect 'without Mixbar, late starts: Windows remembers the mute' $start
    Stop-Process -Id $late.pid; $start.late = 'gone'; Expect 'late exits' $start
    Start-Mixbar; Expect 'Mixbar starts again' $start
    Expect-Owed 'late'
    $late = Start-Tone late late '--hz 550'
    $start.late = 'heard'; Expect 'late starts: restored' $start
    Expect-Owed 'nothing'

    $solo.late = 'MUTED'
    Invoke-Sector solo $game; Expect 'Solo: game' $solo
    & "$Bin\mixbar.exe" --quit | Out-Null; [void]$mixbar.WaitForExit(6000)
    Expect 'Mixbar exits' $start
    Expect-Owed 'nothing'
} catch {
    $script:wrong++
    Say "WRONG $_ at line $($_.InvocationInfo.ScriptLineNumber)"
}
Reset-Mutes
Say "$script:wrong wrong"
