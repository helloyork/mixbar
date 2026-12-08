# Checks recording and the replay buffer on the real sound stack, with programs of its own.
#
#   tools\check-record.ps1 -Work D:\tmp\mixbar-record
#
# Two copies of tone.exe play 60 dB below full scale: "one", a pulsed 1000 Hz, is recorded; "other", 3000 Hz,
# must not be in it. What was recorded is measured by record.exe, which reads the files without Mixbar's code.
# Then Mixbar saves a replay of "one" from its wheel, on a hidden desktop and with its own data folder. The
# wheel is driven with the messages its keyboard hook would send; no key is pressed.
#
# One step records everything the default device plays, for five seconds and with a tone of 17000 Hz in it.
# That is the sound of whoever uses the computer: the file is measured and deleted at once, and not played.
#
# Takes about a minute and changes nothing anybody hears. Prints each step and ends with the number of those
# that went wrong.
param(
    [Parameter(Mandatory)][string]$Work,
    [string]$Bin = '',  # build\x64\bin\Release of this checkout
    [switch]$Inner
)
$ErrorActionPreference = 'Stop'
if (-not $Bin) { $Bin = Join-Path $PSScriptRoot '..\build\x64\bin\Release' }
$Bin = (Resolve-Path -LiteralPath $Bin).Path
. "$PSScriptRoot\sound-watch.ps1"
$heard = Get-Sound  # both here and on the hidden desktop: what Mixbar must leave alone
$result = Join-Path $Work 'result.txt'

if (-not $Inner) {
    New-Item -ItemType Directory -Force $Work | Out-Null
    $Work = (Resolve-Path -LiteralPath $Work).Path
    foreach ($name in 'one', 'other') { Copy-Item "$Bin\tone.exe" "$Work\$name.exe" -Force }
    foreach ($old in 'result.txt', 'saves', 'all', 'replays', 'data') { if (Test-Path "$Work\$old") { Remove-Item "$Work\$old" -Recurse } }
    & "$PSScriptRoot\run-hidden.ps1" -Exe powershell.exe -Seconds 180 -WorkingDirectory $Work `
        -Arguments "-NoProfile -ExecutionPolicy Bypass -File `"$PSCommandPath`" -Work `"$Work`" -Bin `"$Bin`" -Inner"
    if (Test-Path "$Work\all") { Remove-Item "$Work\all" -Recurse }  # should it have been cut short
    Get-Content -LiteralPath $result -Encoding utf8
    Show-Sound $heard
    return
}

# ---------------------------------------------------------------- on the hidden desktop

Add-Type -Namespace Win -Name Api -MemberDefinition @'
[DllImport("user32", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowW(string cls, string title);
[DllImport("user32")] public static extern bool PostMessageW(IntPtr h, uint msg, IntPtr wp, IntPtr lp);
'@
[Console]::OutputEncoding = [Text.Encoding]::UTF8
$script:wrong = 0
function Say([string]$line) { Add-Content -LiteralPath $result -Value $line -Encoding utf8 }
function Check([string]$what, [bool]$good, [string]$detail = '') {
    Assert-Sound $heard
    if (-not $good) { $script:wrong++ }
    Say ("{0,-5} {1}{2}" -f $(if ($good) { 'ok' } else { 'WRONG' }), $what, $(if ($detail) { ": $detail" }))
}
# Runs record.exe and passes on what it says.
function Invoke-Record([string]$what, [string[]]$arguments, [switch]$Quiet) {
    $said = @(& "$Bin\record.exe" @arguments)
    $good = $LASTEXITCODE -eq 0
    Check $what $good
    if (-not $Quiet -or -not $good) { $said | ForEach-Object { Say "        $_" } }
}

function Start-Mixbar([string]$arguments = '') {
    Assert-Sound $heard
    $script:mixbar = Start-Guarded "$Bin\mixbar.exe" "--data `"$Work\data`" $arguments" "$Work\data\mixbar.log"
    [void]$script:mixbar.WaitForInputIdle(10000)
    for ($i = 0; $i -lt 400 -and -not $script:mixbar.HasExited; ++$i) {
        $script:hostWindow = [Win.Api]::FindWindowW('Mixbar.Host', 'Mixbar')
        if ($script:hostWindow -ne [IntPtr]::Zero) { Start-Sleep -Milliseconds 200; return }
        Start-Sleep -Milliseconds 25
    }
    throw 'Mixbar did not start'
}
# Opens the wheel, steers to the sector and lets go. There is nothing else on this wheel: the other sectors
# would switch the output device or the player of whoever is using the computer.
$settings = @{ wheel = @{ sectors = @('none', 'none', 'replay.save', 'none', 'none', 'none', 'none', 'none') }; replay = @{ seconds = 6; folder = "$Work\replays" } }
function Invoke-Sector {
    Assert-Sound $heard
    $message = 0x8000 + 10  # kMsgWheel in src\app\main.cpp; the events are wheel::Event
    [void][Win.Api]::PostMessageW($script:hostWindow, $message, [IntPtr]1, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 60
    [void][Win.Api]::PostMessageW($script:hostWindow, $message, [IntPtr]2, [IntPtr]2)  # to the right
    [void][Win.Api]::PostMessageW($script:hostWindow, $message, [IntPtr]3, [IntPtr]::Zero)
}
function Get-Replays { @(Get-ChildItem "$Work\replays" -Filter *.wav -ErrorAction SilentlyContinue | Sort-Object Name) }
function Wait-Replays([int]$count) {
    for ($i = 0; $i -lt 100 -and (Get-Replays).Count -lt $count; ++$i) { Start-Sleep -Milliseconds 30 }
    Start-Sleep -Milliseconds 300
    return , (Get-Replays)
}

$analyse = '--hz', '1000', '--on', '300', '--off', '200', '--not', '3000'
try {
    $one = Start-Process "$Work\one.exe" '--seconds 170 --hz 1000 --on 300 --off 200' -PassThru -WindowStyle Hidden
    $other = Start-Process "$Work\other.exe" '--seconds 170 --hz 3000' -PassThru -WindowStyle Hidden
    Start-Sleep -Milliseconds 500

    Invoke-Record 'one program is recorded, and saved ten times in a row' @('save', "pid:$($one.Id)", '8', "$Work\saves", '--saves', '10', '--every', '100', '--keep', '6') -Quiet
    $files = @(Get-ChildItem "$Work\saves" -Filter *.wav | Sort-Object LastWriteTime)
    Check 'ten files' ($files.Count -eq 10) "$($files.Count)"
    Invoke-Record 'the first of them' (@('analyse', $files[0].FullName) + $analyse)
    Invoke-Record 'the last of them' (@('analyse', $files[-1].FullName) + $analyse)
    Invoke-Record 'each goes on where the one before it was' (@('overlap') + $files.FullName)
    Invoke-Record 'several users share one thread' @('share', "pid:$($other.Id)")
    Invoke-Record 'starting and stopping leaves nothing behind' @('cycles', "pid:$($one.Id)", '50')

    $high = Start-Process "$Work\other.exe" '--seconds 9 --hz 17000' -PassThru -WindowStyle Hidden
    Start-Sleep -Milliseconds 500
    try {
        Invoke-Record 'everything is recorded' @('save', 'default', '6', "$Work\all", '--keep', '5') -Quiet
        Invoke-Record 'the tone in it' @('analyse', @(Get-ChildItem "$Work\all" -Filter *.wav)[0].FullName, '--hz', '17000', '--mixed')
    } finally { if (Test-Path "$Work\all") { Remove-Item "$Work\all" -Recurse } }
    $high.WaitForExit()

    New-Item -ItemType Directory -Force "$Work\data" | Out-Null
    [IO.File]::WriteAllText("$Work\data\settings.json", ($settings | ConvertTo-Json -Depth 4))  # UTF-8 without a mark
    Start-Mixbar "--replay $($one.Id)"
    Start-Sleep -Seconds 7
    Invoke-Sector
    $files = Wait-Replays 1
    Check 'Mixbar: the sector saves a replay' ($files.Count -eq 1) ($files.Name -join ', ')
    Invoke-Record 'what is in it' (@('analyse', $files[0].FullName) + $analyse)
    1..3 | ForEach-Object { Invoke-Sector; Start-Sleep -Milliseconds 150 }
    $files = Wait-Replays 4
    Check 'three more at once, and none overwritten' ($files.Count -eq 4) ($files.Name -join ', ')
    Invoke-Sector
    [void][Win.Api]::PostMessageW($script:hostWindow, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)  # WM_CLOSE, as --quit sends it, but at once
    $ended = $mixbar.WaitForExit(6000)
    $files = Wait-Replays 5
    $sizes = @($files | ForEach-Object { $_.Length } | Sort-Object -Unique)
    Check 'Mixbar exits while it saves: the file is whole' ($ended -and $files.Count -eq 5 -and $sizes.Count -eq 1) "$($files.Count) files of $($sizes -join ', ') bytes"

    Start-Mixbar
    Invoke-Sector
    $files = Wait-Replays 6
    Check 'the buffer is off: the sector saves nothing' ($files.Count -eq 5 -and -not $mixbar.HasExited) "$($files.Count) files"
    & "$Bin\mixbar.exe" --quit | Out-Null; [void]$mixbar.WaitForExit(6000)
    $log = Get-Content -LiteralPath "$Work\data\mixbar.log" -Encoding utf8
    Say "`nWhat Mixbar logged about it:"
    $log | Where-Object { $_ -match 'replay|capture|notice' } | ForEach-Object { Say "  $_" }
} catch {
    $script:wrong++
    Say "WRONG $_ at line $($_.InvocationInfo.ScriptLineNumber)"
}
Say "`n$script:wrong wrong"
