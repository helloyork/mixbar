# Windows' sound scheme to "No sounds" for the signed-in user, before anything else: a virtual machine is heard in the room
# of its host.
Set-ItemProperty 'HKCU:\AppEvents\Schemes' '(default)' '.None'
$events = @(Get-ChildItem 'HKCU:\AppEvents\Schemes\Apps' -Recurse | Where-Object { $_.PSChildName -eq '.Current' })
foreach ($e in $events) { Set-ItemProperty $e.PSPath '(default)' '' }
"$($events.Count) sounds are none"
