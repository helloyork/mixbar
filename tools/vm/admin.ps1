# The elevated half of the checks in a virtual machine. The checks run as a standard user, on their desktop; this does
# for them the few things that need an administrator. Start it elevated, and it answers until it is told to quit:
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File admin.ps1
#
# Requests are files in C:\Users\Public\mixbar-ask (see Ask-Admin in desk.ps1). It knows these and nothing else:
#   off <endpoint id>        disables an output, as the sound settings do; whoever plays or records there loses it
#   on <endpoint id>         enables it again
#   restart-audio            stops and starts the Windows Audio service
#   stop-audio, start-audio  the two halves
#   requests                 what keeps the machine awake (powercfg /requests)
#   quit
# For a virtual machine that is thrown away afterwards: everybody on it may ask.
$ErrorActionPreference = 'Continue'
if ((Get-CimInstance Win32_ComputerSystem).Model -notmatch 'Virtual|VMware|KVM|QEMU') { throw 'this is not a virtual machine' }
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition ([IO.File]::ReadAllText("$PSScriptRoot\desk.cs"))
$ask = 'C:\Users\Public\mixbar-ask'
$null = New-Item -ItemType Directory -Force $ask
$null = icacls $ask /grant '*S-1-5-32-545:(OI)(CI)M'
[IO.File]::WriteAllText("$ask\ready.txt", "$PID")
for ($go = $true; $go;) {
    foreach ($file in Get-ChildItem "$ask\*.ask" | Sort-Object LastWriteTime) {
        $verb, $rest = (Get-Content $file.FullName -Raw).Trim() -split ' ', 2
        $from = Get-Date
        $said = switch ($verb) {
            'off' { [Sound]::Show($rest, $false) }
            'on' { [Sound]::Show($rest, $true) }
            'restart-audio' { Restart-Service audiosrv -Force; (Get-Service audiosrv).Status }
            'stop-audio' { Stop-Service audiosrv -Force; (Get-Service audiosrv).Status }
            'start-audio' { Start-Service audiosrv; (Get-Service audiosrv).Status }
            'requests' { powercfg /requests }
            'quit' { $go = $false; 'bye' }
            default { "I do not know '$verb'" }
        }
        $answer = $file.FullName -replace '\.ask$', '.answer'
        [IO.File]::WriteAllText("$answer.tmp", ("{0:HH:mm:ss.fff}, {1:0} ms: " -f $from, ((Get-Date) - $from).TotalMilliseconds) + (@($said) -join "`r`n"))
        Move-Item "$answer.tmp" $answer
        Remove-Item $file.FullName
    }
    Start-Sleep -Milliseconds 50
}
