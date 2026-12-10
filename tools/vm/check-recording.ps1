# The three panels that listen, open and running while devices change, go away and come back. For a virtual machine with
# three outputs (see desk.ps1), and with admin.ps1 running there.
#
#   check-recording.ps1 -Bin <programs> -Out <folder> [-Only <parts>]
#
# A device goes away by being disabled, as in the sound settings: Windows lets nobody disable a card that is being used, and
# for the programs that use it the two are the same. After each change a tone of its own frequency plays on what
# is the default then, the replay is saved from the wheel, and the file is measured here: the tone must be in it. What the
# panels say meanwhile is in the pictures.
param([Parameter(Mandatory)][string]$Bin, [Parameter(Mandatory)][string]$Out, [string]$Only = '')
. "$PSScriptRoot\desk.ps1" -Bin $Bin -Out $Out
$music = "$([Environment]::GetFolderPath('MyMusic'))\Mixbar"
$places = @{ who = 100, 40, 560, 317; noise = 100, 380, 380, 285; replay = 680, 40, 380, 329; output = 1080, 40, 360, 344; volume = 1460, 40, 380, 400 }
$script:hz = 600
function Get-Saved { Get-ChildItem "$music\*.wav" -ErrorAction SilentlyContinue | Sort-Object LastWriteTime | Select-Object -Last 1 }
# Plays for three seconds, saves, measures. $ms is how long Mixbar may take until it records again.
function Check-Recorded([string]$after, [int]$ms = 2500) {
    Start-Sleep -Milliseconds $ms
    $script:hz += 100
    $name = "t$script:hz"
    $t = Start-Tone $name "--seconds 3 --hz $script:hz --db -55"
    $null = $t.WaitForExit(9000)
    $old = (Get-Saved).FullName
    Use-Sector 5
    $null = Wait-For { (Get-Saved).FullName -ne $old } 5000
    Start-Sleep -Milliseconds 300
    $file = Get-Saved
    if (-not $file -or $file.FullName -eq $old) { Check "$after, it records on" $false "no new file; tone: $(Read-Shared "$Out\$name.err")"; return }
    $level = [Wav]::Level($file.FullName, $script:hz, 8)
    $other = [Wav]::Level($file.FullName, $script:hz + 50, 8)
    Check "$after, it records on" ($level -gt -62 -and $other -lt $level - 10) ("{0} Hz at {1:0.0} dBFS, beside it {2:0.0}, {3:0.0} s; {4}" -f $script:hz, $level, $other, [Wav]::Seconds($file.FullName), (Read-Shared "$Out\$name.err").Trim())
    Remove-Item $file.FullName
}
function Show-It([string]$name, [string]$shows) { $null = Show-Overlay; Start-Sleep -Milliseconds 900; Look $name $shows; $null = Hide-Overlay }
function Get-Now { "$(@([Sound]::Outputs()).Count) outputs, default $(([Sound]::Defaults()[0] -split '\.')[-1])" }
function Wait-Outputs([int]$n) { $null = Wait-For { @([Sound]::Outputs()).Count -eq $n } 20000; Start-Sleep -Milliseconds 500 }
function Say-Log { $l = Get-NewLog; ($l -split "`n") | Where-Object { $_ -match 'capture|replay|device|panel|fail|cannot|could' } | ForEach-Object { Say "             log  $_" } }
function Do-Part([string]$name, [scriptblock]$what) {
    if ($Only -and $Only -notmatch $name) { return }
    Say "---- $name, $(Get-Now)"
    try { . $what } catch { Check "$name came to its end: $_ at line $($_.InvocationInfo.ScriptLineNumber)" $false '' }
    Say-Log
    if (-not (Get-Process -Id $mixbar.Id -ErrorAction SilentlyContinue)) { Check 'Mixbar is still running' $false ''; Start-Mixbar }
}
try {
    $null = Stop-Mixbar
    $all = @([Sound]::Outputs() | ForEach-Object { ($_ -split '\|')[0] })
    Note "$($all.Count) outputs"
    [Sound]::SetDefault($all[0])
    foreach ($id in $all) { [Sound]::SetVolume($id, 1) }
    Set-Panels @('who', 'noise', 'replay', 'output', 'volume') $places
    Remove-Item "$MixbarData\mixbar.log" -ErrorAction SilentlyContinue
    Start-Mixbar
    Start-Sleep -Milliseconds 1500

    Do-Part 'start' {
        Check-Recorded 'after the start'
        Show-It 'rec-start' 'who: t700 has played; noise: nothing; replay: records everything, with the red dot'
        Note "powercfg /requests while it records: $((Ask-Admin 'requests') -replace '\s+', ' ')"
    }
    Do-Part 'default' {
        [Sound]::SetDefault($all[1])
        Check-Recorded 'after another device became the default'
        Show-It 'rec-default' 'the new tone is in all three panels'
    }
    Do-Part 'away' {
        $was = [Sound]::Defaults()[0]
        $said = Ask-Admin "off $was"
        Start-Sleep -Milliseconds 1500
        Check 'the device in use went away' ([Sound]::Defaults()[0] -ne $was) "$said; $(Get-Now)"
        Check-Recorded 'after the device in use went away' 1000
        Show-It 'rec-away' 'recording goes on, on the device that is the default now'
        $null = Ask-Admin "on $was"
        Wait-Outputs $all.Count
        Note "it is back: $(Get-Now)"
        Check-Recorded 'after it came back'
    }
    Do-Part 'none' {
        foreach ($id in $all) { $null = Ask-Admin "off $id" }
        Wait-Outputs 0
        Check 'there is no output at all' (@([Sound]::Outputs()).Count -eq 0) (Get-Now)
        Show-It 'rec-none' 'who and noise: no output device; replay: the same, and its button is grey; output: none'
        Use-Sector 0
        Start-Sleep -Milliseconds 400
        Look 'rec-none-sector' 'a notice that there is no output device'
        Start-Sleep -Milliseconds 5000
        $cpu = $mixbar.TotalProcessorTime.TotalMilliseconds; $mixbar.Refresh(); $cpu = $mixbar.TotalProcessorTime.TotalMilliseconds
        Start-Sleep -Milliseconds 5000
        $mixbar.Refresh()
        Note ("without any output it uses {0:0} ms of processor time in 5 s" -f ($mixbar.TotalProcessorTime.TotalMilliseconds - $cpu))
        foreach ($id in $all) { $null = Ask-Admin "on $id" }
        Wait-Outputs $all.Count
        Note "they are back: $(Get-Now)"
        Check-Recorded 'after all outputs were gone and came back'
        Show-It 'rec-back' 'all three go on'
    }
    Do-Part 'service' {
        Note "audiosrv: $(Ask-Admin 'stop-audio')"
        Start-Sleep -Milliseconds 1500
        Show-It 'rec-service-stopped' 'what the panels say while the audio service is stopped'
        Note "audiosrv: $(Ask-Admin 'start-audio')"
        Wait-Outputs $all.Count
        Check-Recorded 'after the audio service was stopped and started' 4000
        Show-It 'rec-service' 'all go on'
        $hum = Start-Tone 'hum' '--seconds 25 --hz 420 --db -55'
        Start-Sleep -Milliseconds 13000
        Show-It 'rec-service-hum' 'noise: hum has been going for more than 10 s'
        $hum | Stop-Process -Force
        Note "audiosrv restarted in one go: $(Ask-Admin 'restart-audio')"
        Wait-Outputs $all.Count
        Check-Recorded 'after the audio service restarted' 4000
        Show-It 'rec-service-again' "who: t$script:hz, a moment ago, although nothing was playing when the service restarted"
        # With everything on the screen, and then the master volume by hand.
        $null = Show-Overlay
        Note "audiosrv restarted under the open overlay: $(Ask-Admin 'restart-audio')"
        Wait-Outputs $all.Count
        Start-Sleep -Milliseconds 3000
        Look 'rec-service-open' 'three seconds after the restart: outputs, volume and the rest are all there'
        $id = [Sound]::Defaults()[0]
        # The fader of the master volume is the first: 199 high with a cap of 12, its lower end 321 below the panel's upper edge.
        Click-At ($places.volume[0] + 46) ([int]($places.volume[1] + 321 - 6 - 187 * 0.6))
        Start-Sleep -Milliseconds 400
        Check 'the fader of the master volume works after the restart' ([Math]::Abs([Sound]::Volume($id) - 0.6) -lt 0.03) "$([Sound]::Volume($id))"
        [Sound]::SetVolume($id, 1)
        Start-Sleep -Milliseconds 600
        Look 'rec-service-slider' 'the fader of the master volume is at 100: it follows what others set' $places.volume
        $null = Hide-Overlay
    }
    Do-Part 'format' {
        $id = [Sound]::Defaults()[0]
        $was = [Sound]::Format($id)
        Note "format was $was, now $([Sound]::SetFormat($id, 44100, 16))"
        Check 'the format of the device is another' ([Sound]::Format($id) -ne $was -and [Sound]::Format($id) -match '^\d') ([Sound]::Format($id))
        Check-Recorded 'after the format of the device changed'
        $rate = [int]($was -replace '\D.*')
        foreach ($bits in 24, 16) { if ([Sound]::Format($id) -notmatch "^$rate") { Note "back, with $bits bit: $([Sound]::SetFormat($id, $rate, $bits)), $([Sound]::Format($id))" } }
        Check-Recorded 'after it changed back'
    }
    Do-Part 'mute' {
        # What a recording is like while the device is muted or turned down is up to its driver: this only says it.
        $id = [Sound]::Defaults()[0]
        foreach ($way in 'muted', 'at 10 percent') {
            if ($way -eq 'muted') { [Sound]::SetMuted($id, $true) } else { [Sound]::SetVolume($id, 0.1) }
            Start-Sleep -Milliseconds 800
            $script:hz += 100
            $t = Start-Tone "t$script:hz" "--seconds 3 --hz $script:hz --db -55"
            $null = $t.WaitForExit(9000)
            $old = (Get-Saved).FullName
            Use-Sector 5
            $null = Wait-For { (Get-Saved).FullName -ne $old } 5000
            Start-Sleep -Milliseconds 300
            Note ("with the device $way, a tone of -55 dBFS is recorded at {0:0.0}" -f [Wav]::Level((Get-Saved).FullName, $script:hz, 8))
            Remove-Item (Get-Saved).FullName
            Show-It "rec-device-$(($way -split ' ')[0])" "the device is ${way}: is t$script:hz in the panel who, and what does the replay panel say"
            [Sound]::SetMuted($id, $false)
            [Sound]::SetVolume($id, 1)
        }
        Check-Recorded 'after the device was muted and turned down'
    }
    Do-Part 'folder' {
        Use-Sector 5
        Start-Sleep -Milliseconds 1000
        $file = Get-Saved
        $null = Show-Overlay
        Look 'rec-folder-before' 'the file that was saved is the first in the list of the replay panel' $places.replay
        # The list ends 9 above the lower edge of the panel and has room for three rows of 36 at most. How many of them
        # there are depends on what was saved before: the lowest place is tried first. An empty one does nothing, nor does
        # a file that has been deleted.
        foreach ($row in 1, 2, 3) {
            if ([Desk]::ClassOf([Desk]::GetForegroundWindow()) -eq 'CabinetWClass') { break }
            $x, $y, $w, $h = $places.replay
            Click-At ($x + 200) ($y + $h - 9 - 36 * $row + 18)
            $null = Wait-For { [Desk]::ClassOf([Desk]::GetForegroundWindow()) -eq 'CabinetWClass' } 6000
        }
        $shell = New-Object -ComObject Shell.Application
        Start-Sleep -Milliseconds 1000
        $front = [Desk]::GetForegroundWindow()
        $window = @($shell.Windows() | Where-Object { $_.HWND -eq [int64]$front })[0]
        $selected = if ($window) { @($window.Document.SelectedItems() | ForEach-Object { $_.Path }) -join ', ' }
        if (-not $window -and $Elevated) {
            # An elevated check does not reach the shell's windows of a user who is not: the selection as UI Automation
            # sees it, by name (Explorer may hide the extension).
            Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes
            $view = [Windows.Automation.AutomationElement]::FromHandle($front).FindFirst([Windows.Automation.TreeScope]::Descendants, (New-Object Windows.Automation.PropertyCondition([Windows.Automation.AutomationElement]::ControlTypeProperty, [Windows.Automation.ControlType]::List)))
            $names = if ($view) { @($view.GetCurrentPattern([Windows.Automation.SelectionPattern]::Pattern).Current.GetSelection() | ForEach-Object { $_.Current.Name }) }
            if (@($names).Count -eq 1 -and ($names[0] -eq $file.Name -or $names[0] -eq $file.BaseName)) { $selected = $file.FullName } else { $selected = "by name: $($names -join ', ')" }
        }
        Check 'the folder is in front' ([Desk]::ClassOf($front) -eq 'CabinetWClass') (Get-Front)
        Check 'with the file selected' ($selected -eq $file.FullName) "selected: $selected; saved: $($file.FullName)"
        if ($Elevated) { Check 'Explorer is not elevated, Mixbar is' (([Desk]::Elevation([Desk]::PidOf($front)) -match '^not elevated') -and ([Desk]::Elevation($mixbar.Id) -match '^elevated')) "Explorer $([Desk]::Elevation([Desk]::PidOf($front))), Mixbar $([Desk]::Elevation($mixbar.Id))" }
        Look 'rec-folder' 'Explorer in front of everything, the file selected'
        if ($window) { $window.Quit() } elseif ([Desk]::ClassOf($front) -eq 'CabinetWClass') { $null = [Desk]::PostMessageW($front, 0x10, [IntPtr]::Zero, [IntPtr]::Zero) }
        Remove-Item $file.FullName
    }
    Do-Part 'program' {
        # One program alone: chosen in state.json, as the list of the panel stores it.
        $null = Stop-Mixbar
        $one = Start-Tone 'one' '--seconds 60 --hz 1000 --db -55'
        $two = Start-Tone 'two' '--seconds 60 --hz 3000 --db -55'
        $state = Read-Shared "$MixbarData\state.json" | ConvertFrom-Json
        $path = "$Tones\one.exe"
        $program = @{ program = @{ key = $path.ToLowerInvariant(); name = 'one'; path = $path } }
        $state | Add-Member -Force panels ([pscustomobject]@{ replay = $program })
        [IO.File]::WriteAllText("$MixbarData\state.json", ($state | ConvertTo-Json -Depth 8))
        Start-Mixbar
        Start-Sleep -Milliseconds 5000
        $old = (Get-Saved).FullName
        Use-Sector 5
        $null = Wait-For { (Get-Saved).FullName -ne $old } 5000
        Start-Sleep -Milliseconds 300
        $file = Get-Saved
        Show-It 'rec-program' 'the replay panel records one, or says that this Windows cannot'
        if ($file -and $file.FullName -ne $old) {
            $a = [Wav]::Level($file.FullName, 1000, 3); $b = [Wav]::Level($file.FullName, 3000, 3)
            Check 'recording one program: it is in the file, the other is not' ($a -gt -62 -and $b -lt -90) ("{0}: one {1:0.0} dBFS, two {2:0.0} dBFS" -f $file.Name, $a, $b)
            Remove-Item $file.FullName
        } else { Check 'recording one program gives a file' $false '' }
    }
} catch {
    Check "the script came to its end: $_ at line $($_.InvocationInfo.ScriptLineNumber)" $false ''
} finally {
    foreach ($id in $all) { try { $null = Ask-Admin "on $id" } catch { } }
    Stop-Tones
    [IO.File]::WriteAllText("$Out\log.txt", (Read-Shared "$MixbarData\mixbar.log"))
    Say "$script:wrong wrong"
}
