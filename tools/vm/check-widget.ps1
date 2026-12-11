# A waveform on the real desktop, where check-widgets.ps1 cannot go: the mouse, the keyboard and the focus belong to what is
# under it, also while it fades and comes back; it hides behind a program that fills the screen; screenshots are without it
# when that is wanted. For a virtual machine with a screen of 1920x1080 (see desk.ps1) and Edge.
#
#   check-widget.ps1 -Bin <programs> -Out <folder> [-Two]
#
# -Two checks instead what happens to it with a second monitor of 1280x720 to the right of the first, which then goes away
# and comes back. For that, and for a picture taken outside the machine, it asks whoever started it: the words are in
# <Out>\outside.txt ("look <name>", "one monitor", "two monitors"), and it goes on when that file has been deleted.
param([Parameter(Mandatory)][string]$Bin, [Parameter(Mandatory)][string]$Out, [switch]$Two)
. "$PSScriptRoot\desk.ps1" -Bin $Bin -Out $Out
Add-Type -AssemblyName System.Windows.Forms
# The title of a widget's window: Mixbar speaks English or Chinese, as Windows is displayed or as settings.json says.
$titles = @('Mixbar widget', ('Mixbar ' + [char]0x6302 + [char]0x4EF6))
$sector = 4  # at the bottom of the wheel
# Its tiles are 152x84, from 14, 40 on. The one after the last widget adds another; the one of a widget on another monitor
# has a button in its lower right corner that brings it.
$panel = 100, 12, 340, 231
$tile = ($panel[0] + 90), ($panel[1] + 82)
$bring = ($panel[0] + 148), ($panel[1] + 109)
$playing = '--seconds 600 --hz 300 --on 700 --off 300 --db -50'
function Get-Widgets { @([Desk]::Windows($mixbar.Id, 'Mixbar.Ui') | Where-Object { $titles -contains [Desk]::TitleOf($_) }) }
function Get-Shown { @(Get-Widgets | Where-Object { [Desk]::IsWindowVisible($_) }) }
function Get-Where { (Get-Shown | ForEach-Object { [Desk]::RectOf($_) -join ' ' }) -join ' ; ' }
# When the changes of the last action are in the file.
function Get-Kept { Start-Sleep -Milliseconds 900; (Read-Shared "$MixbarData\state.json" | ConvertFrom-Json).widgets }
function Drag([int[]]$from, [int[]]$to) {
    [Desk]::MoveTo($from[0], $from[1]); Start-Sleep -Milliseconds 200
    [Desk]::Button($true); [Desk]::Glide($from[0], $from[1], $to[0], $to[1], 500); Start-Sleep -Milliseconds 150; [Desk]::Button($false)
    Start-Sleep -Milliseconds 500
}
# Esc closes the settings card first, and then the overlay.
function Close-All { for ($i = 0; $i -lt 3 -and (Test-Overlay); $i++) { [Desk]::Tap($VK.Esc); $null = Wait-For { -not (Test-Overlay) } 900 }; Start-Sleep -Milliseconds 500 }
function Show-Sector([string]$name, [string]$shows) { [Desk]::MoveTo(1500, 800); Hold-Wheel; Steer $sector; Look $name $shows @(1100, 420, 800, 640); Release-Wheel; Start-Sleep -Milliseconds 900 }
function Ask-Outside([string]$what, [int]$seconds = 120) {
    [IO.File]::WriteAllText("$Out\outside.txt", $what)
    $done = Wait-For { -not (Test-Path "$Out\outside.txt") } ($seconds * 1000)
    if (-not $done) { Remove-Item "$Out\outside.txt"; Note "nobody outside did this: $what" }
    $done
}
# Types one letter after the other, the alphabet again and again, until something is so, and a few more.
$script:letters = ''
function Type-Until([scriptblock]$what, [int]$ms) {
    $clock = [Diagnostics.Stopwatch]::StartNew()
    for ($after = 0; $after -lt 8 -and $clock.ElapsedMilliseconds -lt $ms;) {
        $c = [char]([int][char]'a' + $script:letters.Length % 26)
        [Desk]::Tap([int][char]"$c".ToUpper())
        $script:letters += $c
        if ($after -or (& $what)) { $after++ }
    }
    $after -gt 0
}

function Test-One {
    $music = Start-Tone 'music' $playing
    $editor = Start-Program 'editor' '--at 700,420 --title Editor'
    $null = Stop-Mixbar
    Set-Panels @() @{ widgets = $panel }
    Remove-Item "$MixbarData\mixbar.log" -ErrorAction SilentlyContinue
    Start-Mixbar
    Set-Front $editor.MainWindowHandle

    Show-Sector 'widget-wheel-none' 'the sector at the bottom adds a widget: a plus'
    Check 'without a widget the sector opens the overlay' (Test-Overlay)
    Look 'widget-panel-empty' 'the panel is open and has one tile with a plus; the pin on the rail'
    Click-At $tile[0] $tile[1]
    Start-Sleep -Milliseconds 2500
    $kept = Get-Kept
    Check 'it is added' (@($kept.all).Count -eq 1) "$(@($kept.all)[0].type)"
    Look 'widget-card' 'a waveform above the taskbar, its settings beside it, a tile that looks like it in the panel'
    $p = @($kept.arrangements[0].places)[0]
    Drag @(($p.x + 180), ($p.y + 48)) @(960, 540)
    Close-All
    Check 'the overlay is gone' (-not (Test-Overlay))
    $null = Wait-For { (Get-Shown).Count -eq 1 } 3000
    Check 'the waveform stays where it was dropped, over the text box' ((Get-Where) -eq '780 492 360 96') (Get-Where)

    # ---- the mouse, the focus and the keys
    Check 'the editor has the front again' ([Desk]::GetForegroundWindow() -eq $editor.MainWindowHandle) (Get-Front)
    Check 'what is under the mouse there is the editor' ([Desk]::PidOf([Desk]::At(960, 540)) -eq $editor.Id)
    Click-At 900 540
    Check 'a click on it goes to the editor' ([Desk]::GetForegroundWindow() -eq $editor.MainWindowHandle) (Get-Front)
    $null = Type-Until { $script:letters.Length -ge 5 } 5000
    Check 'and so do the keys' ((Get-Typed 'editor') -ceq $script:letters) (Get-Typed 'editor')
    Look 'widget-desktop' 'the waveform over the white text box, not cut off, the text above it'
    $music | Stop-Process -Force
    Check 'the sound ends: it fades away' (Type-Until { (Get-Shown).Count -eq 0 } 15000)
    Start-Sleep -Milliseconds 500
    $music = Start-Tone 'music' $playing
    Check 'the sound is back, and so is it' (Type-Until { (Get-Shown).Count -eq 1 } 15000)
    Start-Sleep -Milliseconds 300
    Check 'meanwhile no key was lost' ((Get-Typed 'editor') -ceq $script:letters) "$($script:letters.Length) typed, $((Get-Typed 'editor').Length) arrived"
    Check 'and the editor kept the front' ([Desk]::GetForegroundWindow() -eq $editor.MainWindowHandle) (Get-Front)

    # ---- screenshots. Its card is 12 to its right, and half of the difference in height further up.
    Start-Sleep -Milliseconds 3000
    $inside = 790, 500, 340, 80
    $seen = [Desk]::NotWhite($inside[0], $inside[1], $inside[2], $inside[3])
    Check 'a screenshot has it' ($seen -gt 300) "$seen pixels of the white box are not white"
    $card = 1152, 279; $fullScreen = 412; $capture = 444  # 320x522, and how far down these two switches are
    function Switch-It([int]$y, [string]$picture = '') { $null = Show-Overlay; Click-At 960 540; Start-Sleep -Milliseconds 600; Click-At ($card[0] + 284) ($card[1] + $y); Start-Sleep -Milliseconds 400; if ($picture) { Look $picture 'the settings, with the last switch on' }; Close-All; Start-Sleep -Milliseconds 3000 }
    Switch-It $capture 'widget-capture-on'
    Check 'it is to be kept out of screenshots' (@((Get-Kept).all)[0].look.hideFromCapture)
    $seen = [Desk]::NotWhite($inside[0], $inside[1], $inside[2], $inside[3])
    Check 'its window is there' ((Get-Shown).Count -eq 1) (Get-Where)
    Check 'and a screenshot does not have it' ($seen -eq 0) "$seen pixels are not white"
    Look 'widget-not-captured' 'the text box without the waveform'
    $null = Ask-Outside 'look widget-outside'
    Switch-It $capture
    $seen = [Desk]::NotWhite($inside[0], $inside[1], $inside[2], $inside[3])
    Check 'switched off, a screenshot has it again' ($seen -gt 300) "$seen pixels"

    # ---- a program that fills the screen
    $edge = @("${env:ProgramFiles(x86)}\Microsoft\Edge\Application\msedge.exe", "$env:ProgramFiles\Microsoft\Edge\Application\msedge.exe") | Where-Object { Test-Path $_ } | Select-Object -First 1
    [IO.File]::WriteAllText("$Out\page.html", '<title>Film</title><body style="background:#204060;color:white;font:40px sans-serif">Film')
    $line = "--no-first-run --no-default-browser-check --user-data-dir=`"$Out\edge`" --window-position=300,200 --window-size=1300,700 --app=`"file:///$("$Out\page.html" -replace '\\', '/')`""
    if ($Elevated) { $null = Start-AsUser $edge $line } else { Start-Process $edge $line }
    $film = { @(Get-Process msedge -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowTitle -match 'Film' })[0] }
    $null = Wait-For { & $film } 30000
    Start-Sleep -Milliseconds 2500
    $w = (& $film).MainWindowHandle
    Set-Front $w
    [Desk]::Tap(0x7A); Start-Sleep -Milliseconds 2500  # F11
    Check 'a browser fills the screen; without the setting the waveform stays' ((([Desk]::RectOf($w) -join ' ') -eq '0 0 1920 1080') -and (Get-Shown).Count -eq 1) "$([Desk]::RectOf($w) -join ' '); $(Get-Where)"
    Look 'widget-over-film' 'the waveform over the page that fills the screen'
    [Desk]::Tap(0x7A); Start-Sleep -Milliseconds 2000
    Switch-It $fullScreen
    Check 'it is to hide behind such programs' (@((Get-Kept).all)[0].look.hideOverFullScreen)
    Set-Front $w
    Check 'the browser in a window does not hide it' ((Get-Shown).Count -eq 1) (Get-Front)
    [Desk]::Down($VK.Win); [Desk]::Tap(0x26); [Desk]::Up($VK.Win); Start-Sleep -Milliseconds 1500
    Check 'nor maximised' ((Get-Shown).Count -eq 1) "$([Desk]::RectOf($w) -join ' ')"
    $clock = [Diagnostics.Stopwatch]::StartNew()
    [Desk]::Tap(0x7A)
    $gone = Wait-For { (Get-Shown).Count -eq 0 } 5000
    Check 'full screen hides it' $gone "after $($clock.ElapsedMilliseconds) ms; $([Desk]::RectOf($w) -join ' ')"
    Start-Sleep -Milliseconds 1500
    Look 'widget-behind-film' 'the page alone'
    Check 'and it stays away' ((Get-Shown).Count -eq 0)
    $null = Show-Overlay; Start-Sleep -Milliseconds 800
    Look 'widget-film-overlay' 'the overlay over the film: the waveform is there to be set up, or the panel says where it is'
    Close-All; Start-Sleep -Milliseconds 800
    Check 'after the overlay was open it is away again' ((Get-Shown).Count -eq 0) "$(Get-Front); $(Get-Where)"
    $clock.Restart()
    [Desk]::Tap(0x7A)
    Check 'leaving full screen brings it back' (Wait-For { (Get-Shown).Count -eq 1 } 5000) "after $($clock.ElapsedMilliseconds) ms; $(Get-Where)"
    Start-Sleep -Milliseconds 800
    [Desk]::Tap(0x7A)
    $null = Wait-For { (Get-Shown).Count -eq 0 } 5000
    Start-Sleep -Milliseconds 800
    Get-Process msedge -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    Check 'the program ends while it fills the screen: it is back too' (Wait-For { (Get-Shown).Count -eq 1 } 5000) (Get-Where)

    # ---- the wheel
    Show-Sector 'widget-wheel-shown' 'the sector at the bottom hides the widgets: an eye that is crossed out'
    Check 'the sector hides it' ((Get-Widgets).Count -eq 0)
    Show-Sector 'widget-wheel-hidden' 'the sector shows them again: an eye, marked as switched on'
    Check 'and shows it where it was' ((Get-Where) -eq '780 492 360 96') (Get-Where)
}

function Test-Two {
    $null = Start-Tone 'music' $playing
    $count = { [Windows.Forms.SystemInformation]::MonitorCount }
    if ((& $count) -ne 2) { throw "there are $(& $count) monitors" }
    $null = Stop-Mixbar
    $screens = @(foreach ($s in @(1920, 1080), @(1280, 720)) { @{ width = $s[0]; height = $s[1]; dpi = 96; panels = @(@{ id = 'widgets'; x = $panel[0]; y = $panel[1]; w = $panel[2]; h = $panel[3]; collapsed = $false }) } })
    $null = New-Item -ItemType Directory -Force $MixbarData
    [IO.File]::WriteAllText("$MixbarData\state.json", (@{ overlay = @{ open = @('widgets'); places = $screens } } | ConvertTo-Json -Depth 8))
    Remove-Item "$MixbarData\mixbar.log" -ErrorAction SilentlyContinue
    Start-Mixbar
    $first = { [Desk]::MoveTo(1500, 900); $null = Show-Overlay }
    $second = { [Desk]::MoveTo(1920 + 900, 600); $null = Show-Overlay }

    & $second
    Click-At (1920 + $tile[0]) $tile[1]
    Start-Sleep -Milliseconds 2500
    Look 'widgets-two-added' 'the overlay on the second monitor, with a new waveform and its settings there'
    Close-All
    $there = Get-Where
    Check 'added on the second monitor, it is there' ([int]($there -split ' ')[0] -ge 1920) $there
    & $first
    Check 'the overlay opens on the first, and it stays on the second' ((Get-Where) -eq $there) (Get-Where)
    Look 'widgets-two-elsewhere' 'the overlay on the first monitor: the tile of the waveform is faint, with a button that brings it here'
    Click-At $bring[0] $bring[1]
    Start-Sleep -Milliseconds 1200
    Look 'widgets-two-brought' 'the waveform is on the first monitor now'
    Close-All
    $here = Get-Where
    Check 'the button brings it over' ($here -and [int]($here -split ' ')[0] -lt 1920) $here
    & $second
    Click-At (1920 + $bring[0]) $bring[1]
    Start-Sleep -Milliseconds 1200
    Close-All
    $there = Get-Where
    Check 'and back' ($there -and [int]($there -split ' ')[0] -ge 1920) $there

    if (Ask-Outside 'one monitor') {
        $null = Wait-For { (& $count) -eq 1 } 10000
        Start-Sleep -Milliseconds 2500
        $now = Get-Where
        $r = @($now -split ' ' | ForEach-Object { [int]$_ })
        Check 'the second monitor is gone: it is on the first' ((& $count) -eq 1 -and $r.Count -eq 4 -and $r[0] -ge 0 -and $r[0] + $r[2] -le 1920 -and $r[1] -ge 0 -and $r[1] + $r[3] -le 1080) "$(& $count) monitor; $now"
        Look 'widgets-two-one-left' 'the waveform on the only monitor'
    }
    if (Ask-Outside 'two monitors') {
        $null = Wait-For { (& $count) -eq 2 } 10000
        Start-Sleep -Milliseconds 2500
        Check 'it is back, and so is the waveform on it' ((& $count) -eq 2 -and (Get-Where) -eq $there) "$(& $count) monitors; $(Get-Where)"
        Look 'widgets-two-again' 'the waveform on the second monitor'
    }
}

try {
    if ($Two) { Test-Two } else { Test-One }
    Check 'there is no complaint in the log' (-not ((Read-Shared "$MixbarData\mixbar.log") -match 'could not|failed'))
} catch {
    Check "the script came to its end: $_ at line $($_.InvocationInfo.ScriptLineNumber)" $false ''
} finally {
    Stop-Tones
    Get-Process msedge -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
    [IO.File]::WriteAllText("$Out\log.txt", (Read-Shared "$MixbarData\mixbar.log"))
    Say "$script:wrong wrong"
}
