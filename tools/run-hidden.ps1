# Runs a program on a desktop of its own, where nobody sees its windows and it can neither take the
# focus nor receive the user's keys and mouse. Its low-level hooks see only that desktop.
#
#   tools\run-hidden.ps1 -Exe build\x64\bin\Release\mixbar.exe -Arguments '--data D:\tmp\run1' -Seconds 5
#   tools\run-hidden.ps1 -Exe powershell.exe -Arguments '-NoProfile -File driver.ps1' -Seconds 60
#
# Waits up to -Seconds for the program to end and then ends it, with everything it started. Prints
# "exit N" or "ended after N s". Window messages only travel within one desktop, so a script that
# drives Mixbar's windows has to run here too (the second form) and start Mixbar itself.
#
# DWM does not compose a desktop that is not on screen: look at drawing through the PNG modes.
param(
    [Parameter(Mandatory)][string]$Exe,
    [string]$Arguments = '',
    [int]$Seconds = 30,
    [string]$WorkingDirectory = (Get-Location).Path
)
$ErrorActionPreference = 'Stop'
Add-Type -TypeDefinition @'
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
using System.Text;

public static class HiddenDesktop {
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct STARTUPINFO {
        public int cb; public string reserved, desktop, title;
        public int x, y, cx, cy, xChars, yChars, fill, flags; public short show, cbReserved2;
        public IntPtr reserved2, stdIn, stdOut, stdErr;
    }
    [StructLayout(LayoutKind.Sequential)] struct PROCESS_INFORMATION { public IntPtr process, thread; public int pid, tid; }
    [StructLayout(LayoutKind.Sequential)] struct JOB_LIMITS {
        public long perProcessTime, perJobTime; public uint flags; public UIntPtr minWs, maxWs; public uint active;
        public UIntPtr affinity; public uint priority, scheduling;
        public ulong r, w, o, rb, wb, ob; public UIntPtr procMem, jobMem, peakProc, peakJob;
    }
    [DllImport("user32", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr CreateDesktopW(string name, IntPtr device, IntPtr mode, int flags, uint access, IntPtr security);
    [DllImport("user32")] static extern bool CloseDesktop(IntPtr desktop);
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateProcessW(string app, StringBuilder line, IntPtr pa, IntPtr ta, bool inherit, uint flags,
                                      IntPtr env, string dir, ref STARTUPINFO si, out PROCESS_INFORMATION pi);
    [DllImport("kernel32", CharSet = CharSet.Unicode)] static extern IntPtr CreateJobObjectW(IntPtr security, string name);
    [DllImport("kernel32")] static extern bool SetInformationJobObject(IntPtr job, int cls, ref JOB_LIMITS info, int size);
    [DllImport("kernel32")] static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
    [DllImport("kernel32")] static extern uint ResumeThread(IntPtr thread);
    [DllImport("kernel32")] static extern uint WaitForSingleObject(IntPtr h, uint ms);
    [DllImport("kernel32")] static extern bool GetExitCodeProcess(IntPtr process, out int code);
    [DllImport("kernel32")] static extern bool CloseHandle(IntPtr h);

    public static string Run(string commandLine, string dir, int seconds) {
        string name = "mixbar-hidden-" + Guid.NewGuid().ToString("N");
        IntPtr desktop = CreateDesktopW(name, IntPtr.Zero, IntPtr.Zero, 0, 0x10000000, IntPtr.Zero);
        if (desktop == IntPtr.Zero) throw new Win32Exception();
        // Everything the program starts is in the job, and closing the job ends all of it.
        IntPtr job = CreateJobObjectW(IntPtr.Zero, null);
        var limits = new JOB_LIMITS { flags = 0x2000 };
        SetInformationJobObject(job, 9, ref limits, Marshal.SizeOf(typeof(JOB_LIMITS)));
        var si = new STARTUPINFO { desktop = "WinSta0\\" + name };
        si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
        PROCESS_INFORMATION pi;
        try {
            if (!CreateProcessW(null, new StringBuilder(commandLine), IntPtr.Zero, IntPtr.Zero, false,
                                0x4 | 0x08000000, IntPtr.Zero, dir, ref si, out pi))  // suspended, no console window
                throw new Win32Exception();
            AssignProcessToJobObject(job, pi.process);
            ResumeThread(pi.thread);
            bool ended = WaitForSingleObject(pi.process, (uint)seconds * 1000) == 0;
            int code;
            GetExitCodeProcess(pi.process, out code);
            CloseHandle(pi.thread);
            CloseHandle(pi.process);
            return ended ? "exit " + code : "ended after " + seconds + " s";
        } finally {
            CloseHandle(job);
            CloseDesktop(desktop);
        }
    }
}
'@
$path = if (Test-Path -LiteralPath $Exe) { (Resolve-Path -LiteralPath $Exe).Path } else { $Exe }
[HiddenDesktop]::Run("`"$path`" $Arguments", $WorkingDirectory, $Seconds)
