# Checks that Mixbar can make another playback device the default, and what it does when it cannot. The
# interface behind that is not documented, so this is to be run once on each version of Windows.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\check-output-switch.ps1
#       Safe anywhere: makes the devices that are the default the default again, and reads them back.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File tools\check-output-switch.ps1 -ChangeDefault
#       For a virtual machine. CHANGES the default device over and over and the volume once, runs Mixbar
#       on the desktop in use, and puts everything back at the end. Needs two active outputs or more.
#
# Copy mixbar.exe, probe.exe and this script to the machine, all in one folder, or give -Bin. Nothing
# needs installing. Every reading is made twice, by probe.exe and by the code in this script.
#
# What it should print on a machine with two outputs, A (the default) and B, in the order of the list:
#
#   Windows 10.0.19045, 2 outputs
#   ok    the default devices, set again, are still the default
#   ok    switch to A: console, multimedia and communications
#   ok    switch to B: console, multimedia and communications
#   ok    one role alone: communications to A, the others stay
#   ok    an id that does not exist is a failure, and nothing changes
#   ok    a watcher was told of the changes
#   ok    the master volume is followed when somebody else changes it
#   ok    Mixbar's sector goes to the next device: A
#   ok    Mixbar's sector goes to the next device: B
#   ok    everything is as it was
#   all ok
#
# A line that begins with FAIL is followed by what was seen. It exits 0 when all are ok, 1 when not, and 3
# when there are not enough outputs to check with.
param(
    [string]$Bin = $(if (Test-Path "$PSScriptRoot\probe.exe") { $PSScriptRoot } else { "$PSScriptRoot\..\build\x64\bin\Release" }),
    [switch]$ChangeDefault
)
$ErrorActionPreference = 'Stop'
if ($ChangeDefault -and (Get-CimInstance Win32_ComputerSystem).Model -notmatch 'Virtual|VMware|KVM|QEMU') { throw 'this is not a virtual machine' }
[Console]::OutputEncoding = [Text.Encoding]::UTF8
$Bin = (Resolve-Path -LiteralPath $Bin).Path

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;

public static class Audio {
    [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class Enumerator { }
    [ComImport, Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IEnumerator {
        [PreserveSig] int EnumAudioEndpoints(int flow, int states, out IntPtr devices);
        [PreserveSig] int GetDefaultAudioEndpoint(int flow, int role, out IDevice device);
    }
    [ComImport, Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IDevice {
        void Activate(ref Guid iid, int context, IntPtr parameters, [MarshalAs(UnmanagedType.IUnknown)] out object o);
        void OpenPropertyStore(int access, out IntPtr store);
        void GetId([MarshalAs(UnmanagedType.LPWStr)] out string id);
    }
    [ComImport, Guid("5CDF2C82-841E-4546-9722-0CF74078229A"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IVolume {
        void Register(IntPtr callback);
        void Unregister(IntPtr callback);
        void GetChannelCount(out uint count);
        void SetLevel(float level, IntPtr context);
        void SetScalar(float level, IntPtr context);
        void GetLevel(out float level);
        void GetScalar(out float level);
    }
    static IDevice Default(int role) {
        IDevice device;
        return ((IEnumerator)new Enumerator()).GetDefaultAudioEndpoint(0, role, out device) == 0 ? device : null;
    }
    // The ids of the default outputs for console, multimedia and communications.
    public static string[] Defaults() {
        var ids = new string[3];
        for (int role = 0; role < 3; role++) {
            IDevice device = Default(role);
            ids[role] = "";
            if (device != null) device.GetId(out ids[role]);
        }
        return ids;
    }
    static IVolume Volume() {
        Guid iid = typeof(IVolume).GUID;
        object o;
        Default(0).Activate(ref iid, 1, IntPtr.Zero, out o);
        return (IVolume)o;
    }
    public static float GetVolume() { float level; Volume().GetScalar(out level); return level; }
    public static void SetVolume(float level) { Volume().SetScalar(level, IntPtr.Zero); }

    [DllImport("user32", CharSet = CharSet.Unicode)] static extern IntPtr FindWindowExW(IntPtr parent, IntPtr after, string cls, string title);
    [DllImport("user32")] static extern uint GetWindowThreadProcessId(IntPtr window, out uint pid);
    [DllImport("user32")] static extern bool PostMessageW(IntPtr window, uint message, IntPtr wp, IntPtr lp);
    // Mixbar's host window, and what its keyboard hook would post to it.
    public static IntPtr Host(int pid) {
        for (IntPtr w = IntPtr.Zero; (w = FindWindowExW(IntPtr.Zero, w, "Mixbar.Host", null)) != IntPtr.Zero;) {
            uint owner;
            GetWindowThreadProcessId(w, out owner);
            if (owner == pid) return w;
        }
        return IntPtr.Zero;
    }
    public static void Post(IntPtr window, uint message, int wp, int lp) { PostMessageW(window, message, (IntPtr)wp, (IntPtr)lp); }
}
'@

$script:failed = 0
function Test-Step([string]$what, [bool]$ok, [string]$saw) {
    if ($ok) { Write-Host "ok    $what"; return }
    $script:failed++
    Write-Host "FAIL  $what`n      saw: $saw"
}
function Invoke-Probe([string[]]$arguments) {
    $script:out = (& "$Bin\probe.exe" @arguments) -join "`n"
    $LASTEXITCODE
}
function Get-Defaults { [Audio]::Defaults() -join ' ' }
function Wait-Defaults([string]$wanted) {
    for ($i = 0; $i -lt 60 -and (Get-Defaults) -ne $wanted; $i++) { Start-Sleep -Milliseconds 50 }
    (Get-Defaults) -eq $wanted
}

$null = Invoke-Probe @('outputs')
$outputs = @($script:out -split "`n" | Select-Object -Skip 1 | ForEach-Object {
    $f = $_ -split ' \| '
    [pscustomobject]@{ Name = $f[0]; Id = $f[-1] }
})
Write-Host "Windows $([Environment]::OSVersion.Version), $($outputs.Count) outputs"
$before = [Audio]::Defaults()

$code = Invoke-Probe @('outputs', 'reapply')
Test-Step 'the default devices, set again, are still the default' ($code -eq 0 -and $outputs.Count -gt 0 -and (Get-Defaults) -eq ($before -join ' ')) $script:out
if (-not $ChangeDefault) {
    Write-Host $script:out
    Write-Host 'Nothing else is checked without -ChangeDefault.'
    exit $(if ($script:failed) { 1 } else { 0 })
}
if ($outputs.Count -lt 2) {
    Write-Host 'Switching needs at least two active outputs. Add a virtual sound card, or enable one in the sound settings.'
    exit 3
}

$data = Join-Path $env:TEMP 'mixbar-output-check'
New-Item -ItemType Directory -Force $data | Out-Null
Remove-Item "$data\*" -ErrorAction SilentlyContinue
$volume = [Audio]::GetVolume()
$mixbar = $null
try {
    $watch = Start-Process "$Bin\probe.exe" 'outputs watch 600' -RedirectStandardOutput "$data\watch.txt" -NoNewWindow -PassThru
    Start-Sleep -Milliseconds 500
    foreach ($o in $outputs) {
        $code = Invoke-Probe @('outputs', 'switch', $o.Id)
        Test-Step "switch to $($o.Name): console, multimedia and communications" ($code -eq 0 -and (Get-Defaults) -eq "$($o.Id) $($o.Id) $($o.Id)") "$script:out / $(Get-Defaults)"
    }
    $first = $outputs[0]; $last = $outputs[-1]  # the last is the default now
    $code = Invoke-Probe @('outputs', 'switch', $first.Id, 'communications')
    Test-Step "one role alone: communications to $($first.Name), the others stay" ($code -eq 0 -and (Get-Defaults) -eq "$($last.Id) $($last.Id) $($first.Id)") "$script:out / $(Get-Defaults)"
    $here = Get-Defaults
    $code = Invoke-Probe @('outputs', 'switch', '{0.0.0.00000000}.{00000000-0000-0000-0000-000000000000}')
    Test-Step 'an id that does not exist is a failure, and nothing changes' ($code -eq 1 -and $script:out -match 'FAILED' -and (Get-Defaults) -eq $here) "exit $code, $script:out"
    $null = Invoke-Probe @('outputs', 'switch', $last.Id)
    Start-Sleep -Milliseconds 500
    Stop-Process -Id $watch.Id -Force
    $lists = @(Get-Content "$data\watch.txt" -Encoding utf8 | Where-Object { $_ -match '^\d+ outputs' }).Count
    Test-Step 'a watcher was told of the changes' ($lists -gt $outputs.Count) "$lists lists"

    $volumeWatch = Start-Process "$Bin\probe.exe" 'volume watch 3' -RedirectStandardOutput "$data\volume.txt" -NoNewWindow -PassThru
    Start-Sleep -Milliseconds 1000
    $here = [Audio]::GetVolume()
    $other = $(if ($here -lt 0.5) { $here + 0.07 } else { $here - 0.07 })
    [Audio]::SetVolume($other)
    $volumeWatch.WaitForExit()
    [Audio]::SetVolume($here)
    $text = (Get-Content "$data\volume.txt" -Encoding utf8) -join "`n"
    Test-Step 'the master volume is followed when somebody else changes it' ($text -match " $([int][Math]::Round($other * 100))%") $text

    # Mixbar itself, told what its hook would tell it: open, up (where the sector is), release.
    # With --data alone it would refuse to switch (src\core\reach.h).
    $mixbar = Start-Process "$Bin\mixbar.exe" "--data `"$data`" --change-sound" -PassThru
    $window = [IntPtr]::Zero
    for ($i = 0; $i -lt 100 -and $window -eq [IntPtr]::Zero; $i++) { Start-Sleep -Milliseconds 50; $window = [Audio]::Host($mixbar.Id) }
    Start-Sleep -Milliseconds 500
    foreach ($o in $outputs) {  # from the last, the next is the first
        [Audio]::Post($window, 0x800A, 1, 0)
        Start-Sleep -Milliseconds 300
        [Audio]::Post($window, 0x800A, 2, 0)
        Start-Sleep -Milliseconds 100
        [Audio]::Post($window, 0x800A, 3, 0)
        $ok = Wait-Defaults "$($o.Id) $($o.Id) $($o.Id)"
        Test-Step "Mixbar's sector goes to the next device: $($o.Name)" $ok "$(Get-Defaults) / $((Get-Content "$data\mixbar.log" -Encoding utf8 | Select-Object -Last 3) -join ' / ')"
        Start-Sleep -Milliseconds 300
    }
} finally {
    if ($mixbar -and -not $mixbar.HasExited) { [Audio]::Post([Audio]::Host($mixbar.Id), 0x10, 0, 0); if (-not $mixbar.WaitForExit(5000)) { $mixbar.Kill() } }
    if ($watch -and -not $watch.HasExited) { $watch.Kill() }
    $roles = 'console', 'multimedia', 'communications'
    for ($i = 0; $i -lt 3; $i++) { if ($before[$i]) { $null = Invoke-Probe @('outputs', 'switch', $before[$i], $roles[$i]) } }
    [Audio]::SetVolume($volume)
}
Test-Step 'everything is as it was' ((Get-Defaults) -eq ($before -join ' ')) (Get-Defaults)
Write-Host $(if ($script:failed) { "$script:failed failed" } else { 'all ok' })
exit $(if ($script:failed) { 1 } else { 0 })
