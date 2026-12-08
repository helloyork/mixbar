# For the check scripts that start Mixbar on a computer somebody is using. Dot-source it:
#
#   . "$PSScriptRoot\sound-watch.ps1"
#   $heard = Get-Sound          before Mixbar starts
#   Assert-Sound $heard         at every step: stops the script at the first difference
#   Show-Sound $heard           at the end: prints both, and WRONG when they differ
#
# It reads the default output devices for the three roles Windows has, and the volume and the mute of the first, with
# no code of Mixbar's. It only reads: should something have changed, the person who is listening decides what becomes
# of it. They may have changed it themselves, which looks the same from here.

if (-not ('SoundWatch' -as [type])) {
    Add-Type -TypeDefinition @'
using System;
using System.Globalization;
using System.Runtime.InteropServices;

public static class SoundWatch {
    [ComImport, Guid("BCDE0395-E52F-467C-8E3D-C4579291692E")] class Enumerator { }
    [ComImport, Guid("A95664D2-9614-4F35-A746-DE8DB63617E6"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IEnumerator {
        void EnumAudioEndpoints();
        [PreserveSig] int GetDefaultAudioEndpoint(int flow, int role, out IDevice device);
    }
    [ComImport, Guid("D666063F-1587-4E43-81F1-B948E807363F"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IDevice {
        void Activate(ref Guid iid, int context, IntPtr parameters, [MarshalAs(UnmanagedType.IUnknown)] out object o);
        void OpenPropertyStore(int access, out IntPtr store);
        void GetId([MarshalAs(UnmanagedType.LPWStr)] out string id);
    }
    // Those without parameters are only here to put the others in their places; nothing may call them.
    [ComImport, Guid("5CDF2C82-841E-4546-9722-0CF74078229A"), InterfaceType(ComInterfaceType.InterfaceIsIUnknown)]
    interface IVolume {
        void Register(); void Unregister(); void GetChannelCount();
        void SetLevel(); void SetScalar(); void GetLevel();
        void GetScalar(out float level);
        void SetChannelLevel(); void SetChannelScalar(); void GetChannelLevel(); void GetChannelScalar();
        void SetMute();
        void GetMute([MarshalAs(UnmanagedType.Bool)] out bool muted);
    }
    static IDevice Default(int role) {
        IDevice device;
        return ((IEnumerator)new Enumerator()).GetDefaultAudioEndpoint(0, role, out device) == 0 ? device : null;
    }
    public static string DefaultId(int role) {
        IDevice device = Default(role);
        string id = "";
        if (device != null) device.GetId(out id);
        return id;
    }
    public static string Volume() {
        IDevice device = Default(0);
        if (device == null) return "none";
        Guid iid = typeof(IVolume).GUID;
        object o;
        device.Activate(ref iid, 1, IntPtr.Zero, out o);
        float level; bool muted;
        ((IVolume)o).GetScalar(out level);
        ((IVolume)o).GetMute(out muted);
        return (level * 100).ToString("0.0", CultureInfo.InvariantCulture) + "%" + (muted ? " muted" : "");
    }
}
'@
}

$script:soundNames = @{ '' = 'none' }
function Get-SoundName([string]$id) {
    if (-not $script:soundNames.ContainsKey($id)) {
        $guid = $id -replace '^.*\.', ''
        $properties = Get-ItemProperty "HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\MMDevices\Audio\Render\$guid\Properties" -ErrorAction SilentlyContinue
        $name = if ($properties) { $properties.'{b3f8fa53-0004-438e-9003-51a46e139bfc},6' }
        $script:soundNames[$id] = "$name $($guid.Substring(0, [Math]::Min(9, $guid.Length)))}"
    }
    $script:soundNames[$id]
}
function Get-Sound {
    "console: $(Get-SoundName ([SoundWatch]::DefaultId(0))); multimedia: $(Get-SoundName ([SoundWatch]::DefaultId(1))); " +
        "communications: $(Get-SoundName ([SoundWatch]::DefaultId(2))); master volume: $([SoundWatch]::Volume())"
}
function Assert-Sound([string]$before) {
    $now = Get-Sound
    if ($now -cne $before) { throw "the output device or the master volume has changed, so this stops here. It was [$before] and is [$now]." }
}
function Show-Sound([string]$before) {
    $now = Get-Sound
    "`nOutput devices and master volume`n  before  $before`n  after   $now"
    if ($now -ceq $before) { 'ok    they are as they were' } else { "WRONG they differ. Nothing was switched back.`n`n1 more wrong" }
}
