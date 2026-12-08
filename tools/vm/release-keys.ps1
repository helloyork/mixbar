# Lets go of the keys of Mixbar's hotkeys on the desktop it runs on. For the secure desktop of a UAC prompt or the lock
# screen, as SYSTEM in the console session: somebody who holds the wheel when one of those comes lets go of the keys there,
# where Mixbar cannot see it. For a virtual machine (see desk.ps1). Presses nothing.
param([string]$Out = 'C:\Users\Public\released.txt')
if ((Get-CimInstance Win32_ComputerSystem).Model -notmatch 'Virtual|VMware|KVM|QEMU') { throw 'this is not a virtual machine' }
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition ([IO.File]::ReadAllText("$PSScriptRoot\desk.cs"))
$keys = 0x5A, 0x58, 0xA0, 0x5B
$before = @($keys | Where-Object { [Desk]::Held($_) } | ForEach-Object { '0x{0:X2}' -f $_ }) -join ' '
$said = try { foreach ($k in $keys) { [Desk]::Up($k) }; 'let go' } catch { "$_" }
[IO.File]::AppendAllText($Out, "$(Get-Date -Format HH:mm:ss.fff) $said; held here before: $before`r`n")
