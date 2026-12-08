# Gives a virtual machine one more sound card, so that there is something to switch to and to unplug: adds a device that
# only exists in software and installs its driver, the way Microsoft's devcon does ("devcon install"). Run it elevated.
#
#   add-device.ps1 -Inf C:\drivers\SteamStreamingSpeakers.inf -HardwareId ROOT\SteamStreamingSpeakers
#
# The driver has to be signed by Microsoft, or Windows asks on a screen that nobody sees. Prints the instance id of the
# device. "pnputil /disable-device" takes it away only while nothing at all uses it; admin.ps1 has "off" for the other case.
param([Parameter(Mandatory)][string]$Inf, [Parameter(Mandatory)][string]$HardwareId)
$ErrorActionPreference = 'Stop'
if ((Get-CimInstance Win32_ComputerSystem).Model -notmatch 'Virtual|VMware|KVM|QEMU') { throw 'this is not a virtual machine' }
Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;
public static class RootDevice {
    [StructLayout(LayoutKind.Sequential)] struct INFO { public int cb; public Guid cls; public uint inst; public IntPtr reserved; }
    [DllImport("setupapi", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool SetupDiGetINFClassW(string inf, out Guid cls, StringBuilder name, int size, IntPtr needed);
    [DllImport("setupapi", SetLastError = true)] static extern IntPtr SetupDiCreateDeviceInfoList(ref Guid cls, IntPtr parent);
    [DllImport("setupapi", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool SetupDiCreateDeviceInfoW(IntPtr set, string name, ref Guid cls, string description, IntPtr parent, int flags, ref INFO info);
    [DllImport("setupapi", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool SetupDiSetDeviceRegistryPropertyW(IntPtr set, ref INFO info, int property, byte[] data, int size);
    [DllImport("setupapi", SetLastError = true)] static extern bool SetupDiCallClassInstaller(int function, IntPtr set, ref INFO info);
    [DllImport("setupapi", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool SetupDiGetDeviceInstanceIdW(IntPtr set, ref INFO info, StringBuilder id, int size, IntPtr needed);
    [DllImport("newdev", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool UpdateDriverForPlugAndPlayDevicesW(IntPtr parent, string hardwareId, string inf, int flags, out bool reboot);
    static void Must(bool ok) { if (!ok) throw new Win32Exception(); }
    public static string Add(string inf, string hardwareId) {
        Guid cls;
        var name = new StringBuilder(64);
        Must(SetupDiGetINFClassW(inf, out cls, name, 64, IntPtr.Zero));
        IntPtr set = SetupDiCreateDeviceInfoList(ref cls, IntPtr.Zero);
        Must(set != (IntPtr)(-1));
        var info = new INFO();
        info.cb = Marshal.SizeOf(info);
        Must(SetupDiCreateDeviceInfoW(set, name.ToString(), ref cls, null, IntPtr.Zero, 1, ref info));  // 1: make up an instance id
        byte[] ids = Encoding.Unicode.GetBytes(hardwareId + "\0\0");
        Must(SetupDiSetDeviceRegistryPropertyW(set, ref info, 1, ids, ids.Length));  // 1: the hardware ids
        Must(SetupDiCallClassInstaller(0x19, set, ref info));  // DIF_REGISTERDEVICE
        var id = new StringBuilder(512);
        Must(SetupDiGetDeviceInstanceIdW(set, ref info, id, 512, IntPtr.Zero));
        bool reboot;
        Must(UpdateDriverForPlugAndPlayDevicesW(IntPtr.Zero, hardwareId, inf, 1, out reboot));
        return id + (reboot ? " (wants a restart)" : "");
    }
}
'@
[RootDevice]::Add((Resolve-Path -LiteralPath $Inf).Path, $HardwareId)
