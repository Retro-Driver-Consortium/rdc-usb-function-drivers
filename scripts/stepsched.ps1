# stepsched.ps1 - the scheduler behind build.ps1 -Jobs N: runs the steps of the
# build that do not depend on one another as processes of their own, at most N
# at once, and writes each step's output to the build's log whole, in the order
# of the steps, under the same "=== step i of n: name" headers as a run one
# step after another (docs\build-and-test.md, "Steps on several processes";
# design record 0099). Dot-sourced by build.ps1 (when -Jobs is above 1 and the
# build runs, or for -ShowPlan) and by scripts\test-stepsched.ps1.
#
# Each step is one of two kinds:
#   S  serial: it starts when every step before it has ended, and every step
#      after it starts when it has ended.
#   P  parallel: it starts when the last S step before it has ended, whatever
#      the other P steps do.
# A step is P only when its exact name is in $script:ParallelStepNames below,
# a list each name of which was read against record 0099's audit of what the
# step writes and reads. Every other name, whatever its prefix, is S, so a step
# added to the build runs as before until it is audited and listed here.
#
# Invoke-StepsParallel takes the steps' names, their prerequisites
# (Get-StepDeps) and a script block that gives, for step n and the file its
# capture and error file are to go beside, the program, arguments and environment to start.
# A serial step may instead be given as a script block to run in the build's own
# process, as the first thing after the steps before it have been written: it
# runs where a run one step after another runs it, so what it writes and any
# error it throws are the build's own. Each other program is created suspended
# with a job object of its own (the job ends its processes when its last handle
# closes), and then resumed. Older hosts assign the job separately before resume.
# If containment fails the build stops. A step has ended when its program has
# and nothing it started is left (what is left after ten seconds is ended, and
# a step whose tree cannot be shown empty has failed). Standard output and error go to one
# UTF-8 capture and its standard input is NUL. A file "<log>.err" next to
# the capture holds the text of an uncaught step error, thrown after the step's
# lines. The function returns the first failed step number, or 0. On every
# way out the jobs are terminated and checked. An unconfirmed teardown keeps
# the scratch folder and throws, including after an otherwise successful run.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

Set-StrictMode -Version 2.0

# Optional self-test hooks. The build does not set them.
$script:StepschedFault = @{}
$script:StepschedProcessStarted = $null
$script:StepschedAfterCreate = $null
$script:StepschedProcessFinished = $null
$script:StepschedJobCreated = $null

# The exact names of the steps that are P.
$script:ParallelStepNames = @'
self-tests of the checks
text check
import check
reuse of test programs
time limit of test programs
manifest check of test programs
review mode
lists check
DriverVer check: the tracked INFs hold the token
release version check
release version check, its self-test
packaged image version check, its self-test
kit fallback check
serial INF check
serial INF check, its self-test
suites check
suites check, its self-test
lists lint (strict)
host suite: HID
host suite: UAS
host suite: contract
host suite: the URB adapter's pure part
host suite: CD and DVD
host suite: MIDI
host suite: video
host suite: port driver version converter
host suite: worker join platforms
host suite: VxD link checks
host suite: camera viewer rig
host suite: camera viewer snapshots, JPEG handling and rendering, and BMP saves
host suite: the webcam front end's request policy
host suite: the webcam's WDM file
host suite: the webcam's formats and conversion
host suite: the webcam's controls map
host suite: uac1 (test set)
host suite: audio
host suite: the audio stream engine
host suite: the audio core's class table
host suite: the audio function table
host suite: the audio front end's pure part
host suite: the audio front end's glue
host suite: serial
host suite: the platform answer
host suite: the card readers' first step
host suite: the Realtek USB card readers
host suite: the SCSI command helpers
host suite: the storage front ends' SRB part
host suite: the NT keyboard and pointer ports
host suite: the Windows 95 keyboard and pointer ports
host suite: the storage WDM front end
host suite: the HID class stand-in's WDM file
host suite: the storage upper side on NT 3.1 to 4.0
host suite: the storage upper side to the I/O Supervisor
host suite: the boot disk VxD's pure part (probe)
host suite: the storage boot route and receipt
host suite: the boot disk VxD's match of BIOS disks to units
host suite: the boot disk VxD's INT 13h answers
host suite: the boot disk VxD serving one INT 13h call
host suite: the HID minidriver
host suite: the UAS WDM front end
host suite: the UAS units on Windows 98 and ME
host suite: game pads
host suite: the serial front end and NT side
host suite: printers
host suite: the printer port monitor's part
host suite: the CDC-ECM test miniport
check: the settings are documented
check: the settings check, its self-test
check: the settings check, its synthetic trees and altered copies
check: keyboard input stays out of logs
check: the keyboard logging check, its self-test
check: the Windows ME PTP camera INF
check: the MIDI and audio INFs
check: the UAS INF
check: the INFs' catalogs
check: the storage INFs, front end and readers
arrival check: snapshot evidence
arrival check: UAS
arrival check: uac1 (test set)
arrival check: MIDI
arrival check: video core
arrival check: usb-wdm-free's uvc98 base
arrival check: uvc98's request policy
arrival check: audio core
arrival check: serial
arrival check: game pads
arrival check: printers
arrival check: the Realtek card readers
driver image: hidclass.sys
driver image: rdcuhdu.sys
driver image: rdcuser.sys
driver image: rdcumsc.sys, rdcumsio.pdr and their INFs
driver image: rdcupad.sys
viewer image: rdcucam.exe
driver image: rdcuas.sys and rdcuas.inf
rig program: rdcusrss.exe
rig programs: rdcuhit.exe and rdcuh16.com
'@ -split "\r?\n" | Where-Object { $_ -ne "" }

# Steps to start first when several are ready: the longer ones (the image
# builds and the rig programs), so the run does not end on one of them started
# late. The order of the log does not change.
$script:HeavyStepNames = @'
driver image: hidclass.sys
driver image: rdcuhdu.sys
driver image: rdcuser.sys
driver image: rdcumsc.sys, rdcumsio.pdr and their INFs
driver image: rdcupad.sys
viewer image: rdcucam.exe
driver image: rdcuas.sys and rdcuas.inf
rig program: rdcusrss.exe
rig programs: rdcuhit.exe and rdcuh16.com
'@ -split "\r?\n" | Where-Object { $_ -ne "" }

function Get-StepKind {
    param([string]$Name)
    if ($script:ParallelStepNames -ccontains $Name) { return "P" }
    return "S"
}

function Get-StepWeight {
    param([string]$Name)
    if ($script:HeavyStepNames -ccontains $Name) { return 50 }
    return 0
}

function Get-StepDeps {
    # For each step (kinds "S" or "P", in order) the numbers of the steps that
    # must have ended before it starts: an S step waits for every step before
    # it; a P step for the last S step before it.
    param([string[]]$Kinds)
    $deps = New-Object System.Collections.Generic.List[object]
    $lastS = 0
    for ($i = 1; $i -le $Kinds.Count; $i++) {
        if ($Kinds[$i - 1] -eq "S") {
            if ($i -gt 1) { $deps.Add([int[]]@(1..($i - 1))) } else { $deps.Add([int[]]@()) }
            $lastS = $i
        } else {
            if ($lastS -gt 0) { $deps.Add([int[]]@($lastS)) } else { $deps.Add([int[]]@()) }
        }
    }
    return , $deps.ToArray()
}

function Initialize-RdcuJob {
    if ("RdcuJob" -as [type]) { return }
    Add-Type -TypeDefinition @"
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;
public static class RdcuJob {
    [StructLayout(LayoutKind.Sequential)]
    struct BASIC {
        public long PerProcessUserTimeLimit; public long PerJobUserTimeLimit; public uint LimitFlags;
        public UIntPtr MinimumWorkingSetSize; public UIntPtr MaximumWorkingSetSize; public uint ActiveProcessLimit;
        public UIntPtr Affinity; public uint PriorityClass; public uint SchedulingClass;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct IOC { public ulong a, b, c, d, e, f; }
    [StructLayout(LayoutKind.Sequential)]
    struct EXT {
        public BASIC Basic; public IOC Io; public UIntPtr ProcessMemoryLimit; public UIntPtr JobMemoryLimit;
        public UIntPtr PeakProcessMemoryUsed; public UIntPtr PeakJobMemoryUsed;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct ACCT {
        public long TotalUserTime, TotalKernelTime, ThisPeriodUser, ThisPeriodKernel;
        public uint PageFaults, TotalProcesses, ActiveProcesses, TerminatedProcesses;
    }
    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct STARTUPINFO {
        public int cb; public string lpReserved; public string lpDesktop; public string lpTitle;
        public int dwX, dwY, dwXSize, dwYSize, dwXCountChars, dwYCountChars, dwFillAttribute, dwFlags;
        public short wShowWindow, cbReserved2; public IntPtr lpReserved2, hStdInput, hStdOutput, hStdError;
    }
    [StructLayout(LayoutKind.Sequential)]
    struct STARTUPINFOEX { public STARTUPINFO StartupInfo; public IntPtr AttributeList; }
    [StructLayout(LayoutKind.Sequential)]
    struct PROCESS_INFORMATION { public IntPtr hProcess, hThread; public int dwProcessId, dwThreadId; }
    [StructLayout(LayoutKind.Sequential)]
    struct SECURITY_ATTRIBUTES { public int nLength; public IntPtr lpSecurityDescriptor; public int bInheritHandle; }

    [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)]
    struct OSVERSIONINFO {
        public int Size, MajorVersion, MinorVersion, BuildNumber, PlatformId;
        [MarshalAs(UnmanagedType.ByValTStr, SizeConst = 128)]
        public string ServicePack;
    }

    [DllImport("ntdll.dll", ExactSpelling = true)]
    static extern int RtlGetVersion(ref OSVERSIONINFO version);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr CreateJobObject(IntPtr attributes, string name);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool SetInformationJobObject(IntPtr job, int infoClass, IntPtr info, uint length);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool QueryInformationJobObject(IntPtr job, int infoClass, out ACCT info, uint length, IntPtr returned);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool TerminateJobObject(IntPtr job, uint code);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool TerminateProcess(IntPtr process, uint code);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint ResumeThread(IntPtr thread);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern uint WaitForSingleObject(IntPtr handle, uint ms);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool GetExitCodeProcess(IntPtr process, out uint code);
    [DllImport("kernel32.dll", EntryPoint = "CloseHandle", SetLastError = true)]
    static extern bool CloseNativeHandle(IntPtr handle);
    public static Action<IntPtr, bool> HandleClosed;
    public static bool CloseHandle(IntPtr handle) {
        bool closed = CloseNativeHandle(handle);
        if (HandleClosed != null) HandleClosed(handle, closed);
        return closed;
    }
    [DllImport("kernel32.dll", SetLastError = true)]
    public static extern bool GetProcessTimes(IntPtr process, out long created, out long exited,
                                               out long kernel, out long user);

    public sealed class SuspendedProcessException : Exception {
        public SuspendedProcessException(string message, Exception cause) : base(message, cause) { }
    }
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr CreateFileW(string name, uint access, uint share, ref SECURITY_ATTRIBUTES sa, uint disposition, uint flags, IntPtr template);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateProcessW(string app, System.Text.StringBuilder cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, byte[] env, string cwd, ref STARTUPINFO si, out PROCESS_INFORMATION pi);

    [DllImport("kernel32.dll", EntryPoint = "CreateProcessW", ExactSpelling = true, CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateProcessExtended(string app, System.Text.StringBuilder cmd, IntPtr pa, IntPtr ta, bool inherit, uint flags, byte[] env, string cwd, ref STARTUPINFOEX si, out PROCESS_INFORMATION pi);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool InitializeProcThreadAttributeList(IntPtr list, int count, uint flags, ref IntPtr size);
    [DllImport("kernel32.dll", SetLastError = true)]
    static extern bool UpdateProcThreadAttribute(IntPtr list, uint flags, IntPtr attribute, IntPtr value, IntPtr size, IntPtr previous, IntPtr returned);
    [DllImport("kernel32.dll")]
    static extern void DeleteProcThreadAttributeList(IntPtr list);

    const uint WorkerFlags = 0x4 | 0x400 | 0x08000000; // CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT | CREATE_NO_WINDOW
    const int ErrorNotSupported = 50;
    public static string LastLaunchMode { get; private set; }

    static bool HostSupportsJobList() {
        // Environment.OSVersion can report an older version for a host without a compatibility manifest.
        OSVERSIONINFO version = new OSVERSIONINFO();
        version.Size = Marshal.SizeOf(typeof(OSVERSIONINFO));
        int status = RtlGetVersion(ref version);
        if (status != 0)
            throw new InvalidOperationException(String.Format("RtlGetVersion failed (NTSTATUS 0x{0:X8})", status));
        return version.MajorVersion >= 10;
    }

    static bool JobListAvailable(int error, string operation) {
        if (error == ErrorNotSupported) return false;
        throw new Win32Exception(error, operation);
    }

    static bool CreateInJob(IntPtr job, string exe, System.Text.StringBuilder command, string cwd,
                            byte[] env, STARTUPINFO si, int initError, int updateError,
                            int createError, out PROCESS_INFORMATION pi) {
        pi = new PROCESS_INFORMATION();
        IntPtr size = IntPtr.Zero;
        const int errorInsufficientBuffer = 122;
        if (!InitializeProcThreadAttributeList(IntPtr.Zero, 1, 0, ref size)) {
            int sizingError = Marshal.GetLastWin32Error();
            // The sizing call normally fails while reporting the required allocation.
            if (sizingError != errorInsufficientBuffer || size == IntPtr.Zero)
                return JobListAvailable(sizingError, "InitializeProcThreadAttributeList (size)");
        }
        if (size == IntPtr.Zero)
            throw new InvalidOperationException("InitializeProcThreadAttributeList did not return a size");

        IntPtr list = Marshal.AllocHGlobal(size);
        IntPtr jobs = IntPtr.Zero;
        bool initialized = false;
        try {
            initialized = initError == 0 && InitializeProcThreadAttributeList(list, 1, 0, ref size);
            if (!initialized)
                return JobListAvailable(initError != 0 ? initError : Marshal.GetLastWin32Error(),
                                        "InitializeProcThreadAttributeList");
            jobs = Marshal.AllocHGlobal(IntPtr.Size);
            Marshal.WriteIntPtr(jobs, job);
            IntPtr jobList = new IntPtr(0x0002000D); // PROC_THREAD_ATTRIBUTE_JOB_LIST
            if (updateError != 0 ||
                !UpdateProcThreadAttribute(list, 0, jobList, jobs, new IntPtr(IntPtr.Size), IntPtr.Zero, IntPtr.Zero))
                return JobListAvailable(updateError != 0 ? updateError : Marshal.GetLastWin32Error(),
                                        "UpdateProcThreadAttribute (job list)");

            STARTUPINFOEX extended = new STARTUPINFOEX();
            extended.StartupInfo = si;
            extended.StartupInfo.cb = Marshal.SizeOf(typeof(STARTUPINFOEX));
            extended.AttributeList = list;
            const uint extendedStartupInfoPresent = 0x80000;
            if (createError != 0 ||
                !CreateProcessExtended(exe, command, IntPtr.Zero, IntPtr.Zero, true,
                                       WorkerFlags | extendedStartupInfoPresent, env, cwd, ref extended, out pi))
                throw new Win32Exception(createError != 0 ? createError : Marshal.GetLastWin32Error(),
                                         "CreateProcess " + exe + " (job list)");
            return true;
        } finally {
            if (initialized) DeleteProcThreadAttributeList(list);
            if (jobs != IntPtr.Zero) Marshal.FreeHGlobal(jobs);
            Marshal.FreeHGlobal(list);
        }
    }

    // A job that ends every process in it when its last handle closes.
    public static IntPtr Create() {
        IntPtr job = CreateJobObject(IntPtr.Zero, null);
        if (job == IntPtr.Zero) throw new Win32Exception(Marshal.GetLastWin32Error(), "CreateJobObject");
        EXT info = new EXT();
        info.Basic.LimitFlags = 0x2000;
        int size = Marshal.SizeOf(typeof(EXT));
        IntPtr mem = IntPtr.Zero;
        try {
            mem = Marshal.AllocHGlobal(size);
            Marshal.StructureToPtr(info, mem, false);
            if (!SetInformationJobObject(job, 9, mem, (uint)size))
                throw new Win32Exception(Marshal.GetLastWin32Error(), "SetInformationJobObject");
            return job;
        } catch {
            CloseHandle(job);
            throw;
        } finally { if (mem != IntPtr.Zero) Marshal.FreeHGlobal(mem); }
    }
    // The program gets a console of its own (CREATE_NO_WINDOW), so what it does to a console's code page
    // (the build's steps write UTF-8) is not done to the caller's.
    // Creates the program suspended with its job, then lets it run. Older
    // hosts need a separate assignment before it can run. Standard input is
    // NUL; standard output and error are the file logFile. env is the whole
    // environment as NAME=value strings. Returns the process handle.
    public static IntPtr Start(IntPtr job, string exe, string commandLine, string cwd,
                               string[] env, string logFile, bool failAssign, bool failResume,
                               Action<IntPtr, int> processStarted, bool forceAssign,
                               Action<int> afterCreate, int jobListInitError = 0, int jobListError = 0,
                               int jobListCreateError = 0, bool failSuspendedTerminate = false) {
        LastLaunchMode = null;
        SECURITY_ATTRIBUTES sa = new SECURITY_ATTRIBUTES();
        sa.nLength = Marshal.SizeOf(typeof(SECURITY_ATTRIBUTES)); sa.bInheritHandle = 1;
        IntPtr nul = CreateFileW("NUL", 0x80000000, 3, ref sa, 3, 0x80, IntPtr.Zero);
        if (nul == new IntPtr(-1)) throw new Win32Exception(Marshal.GetLastWin32Error(), "open NUL");
        IntPtr outH = CreateFileW(logFile, 0x40000000, 3, ref sa, 2, 0x80, IntPtr.Zero);
        if (outH == new IntPtr(-1)) { int e = Marshal.GetLastWin32Error(); CloseHandle(nul); throw new Win32Exception(e, "create " + logFile); }
        PROCESS_INFORMATION pi = new PROCESS_INFORMATION();
        try {
            STARTUPINFO si = new STARTUPINFO();
            si.cb = Marshal.SizeOf(typeof(STARTUPINFO));
            si.dwFlags = 0x100;
            si.hStdInput = nul; si.hStdOutput = outH; si.hStdError = outH;
            byte[] block = null;
            if (env != null) {
                string joined = String.Join("\0", env) + "\0\0";
                block = System.Text.Encoding.Unicode.GetBytes(joined);
            }
            System.Text.StringBuilder mutable = new System.Text.StringBuilder(commandLine, Math.Max(commandLine.Length + 1, 32768));
            bool inJob = !forceAssign && !failAssign && HostSupportsJobList() &&
                         CreateInJob(job, exe, mutable, cwd, block, si, jobListInitError, jobListError,
                                     jobListCreateError, out pi);
            if (!inJob) {
                if (!CreateProcessW(exe, mutable, IntPtr.Zero, IntPtr.Zero, true, WorkerFlags, block, cwd, ref si, out pi))
                    throw new Win32Exception(Marshal.GetLastWin32Error(), "CreateProcess " + exe);
            }
            bool started = false;
            try {
                LastLaunchMode = inJob ? "joblist" : "assign";
                if (processStarted != null) processStarted(pi.hProcess, pi.dwProcessId);
                // On the fallback this exposes the create-to-assign window to the test.
                if (afterCreate != null) afterCreate(pi.dwProcessId);
                if (!inJob && (failAssign || !AssignProcessToJobObject(job, pi.hProcess)))
                    throw new Win32Exception(failAssign ? 5 : Marshal.GetLastWin32Error(),
                                             "AssignProcessToJobObject (the build cannot contain its steps)");
                if (failResume || ResumeThread(pi.hThread) == 0xFFFFFFFF)
                    throw new Win32Exception(failResume ? 5 : Marshal.GetLastWin32Error(), "ResumeThread");
                started = true;
                return pi.hProcess;
            } catch (Exception launchError) {
                bool terminated = !failSuspendedTerminate && TerminateProcess(pi.hProcess, 1);
                int error = terminated ? 0 : (failSuspendedTerminate ? 5 : Marshal.GetLastWin32Error());
                uint wait = WaitForSingleObject(pi.hProcess, 5000);
                if (!terminated || wait != 0)
                    throw new SuspendedProcessException(String.Format(
                        "Could not confirm termination of suspended process {0} (terminate error {1}, wait {2}). {3}",
                        pi.dwProcessId, error, wait, launchError.Message), launchError);
                throw;
            } finally {
                CloseHandle(pi.hThread);
                if (!started) CloseHandle(pi.hProcess);
            }
        } finally { CloseHandle(nul); CloseHandle(outH); }
    }
    public static bool Exited(IntPtr process) { return WaitForSingleObject(process, 0) == 0; }
    public static int ExitCode(IntPtr process) { uint c; if (!GetExitCodeProcess(process, out c)) return -1; return unchecked((int)c); }
    public static bool Terminate(IntPtr job) { return TerminateJobObject(job, 1); }
    public static int Active(IntPtr job) {
        ACCT a; if (!QueryInformationJobObject(job, 1, out a, (uint)Marshal.SizeOf(typeof(ACCT)), IntPtr.Zero)) return -1;
        return (int)a.ActiveProcesses;
    }
}
"@
}

function ConvertTo-WinArgument {
    # One argument of a command line, quoted as the C runtime reads it back.
    param([string]$Text)
    if ($Text -ne "" -and $Text -notmatch '[\s"]') { return $Text }
    $q = New-Object System.Text.StringBuilder
    [void]$q.Append('"')
    $slashes = 0
    foreach ($c in $Text.ToCharArray()) {
        if ($c -eq '\') { $slashes++; continue }
        if ($c -eq '"') { [void]$q.Append('\', 2 * $slashes + 1); [void]$q.Append('"') }
        else { [void]$q.Append('\', $slashes); [void]$q.Append($c) }
        $slashes = 0
    }
    [void]$q.Append('\', 2 * $slashes)
    [void]$q.Append('"')
    return $q.ToString()
}

function Get-StepEnvironment {
    # The caller's environment with the given names set or (a null value) removed,
    # as NAME=value strings in the order Windows asks for.
    param([hashtable]$Set)
    $vars = @{}
    foreach ($e in [System.Environment]::GetEnvironmentVariables().GetEnumerator()) { $vars["$($e.Key)"] = "$($e.Value)" }
    if ($Set) {
        foreach ($k in @($Set.Keys)) {
            foreach ($existing in @($vars.Keys)) { if ($existing -ieq $k) { $vars.Remove($existing) } }
            if ($null -ne $Set[$k]) { $vars[$k] = "$($Set[$k])" }
        }
    }
    $keys = @($vars.Keys | Sort-Object { $_.ToUpperInvariant() })
    return [string[]]@($keys | ForEach-Object { "$_=$($vars[$_])" })
}

function Stop-StepJob([IntPtr]$Job) {
    if ($script:StepschedFault["Terminate"]) { return $false }
    return [RdcuJob]::Terminate($Job)
}

function Get-StepJobActive([IntPtr]$Job) {
    if ($script:StepschedFault["Accounting"]) { return -1 }
    return [RdcuJob]::Active($Job)
}

function Wait-StepJobEmpty([IntPtr]$Job, [System.Diagnostics.Stopwatch]$Clock, [int]$Limit) {
    $left = Get-StepJobActive $Job
    while ($left -gt 0 -and $Clock.Elapsed.TotalSeconds -lt $Limit) {
        [System.Threading.Thread]::Sleep(50)
        $left = Get-StepJobActive $Job
    }
    return ($left -eq 0)
}

function Invoke-StepsParallel {
    # Inline: for each step a script block to run in this process (the serial steps: they run
    # where a run one step after another runs them, so what they write and any error they throw
    # are the build's own), or $null for a step that runs as a process of its own.
    param(
        [string[]]$Names,
        [object[]]$Deps,
        [int]$Jobs,
        [scriptblock]$Command,
        [int[]]$Priority = @(),
        [object[]]$Inline = @(),
        [string]$WorkDir,
        [string]$TimesFile = ""
    )
    $count = $Names.Count
    if ($Jobs -lt 1) { $Jobs = 1 }
    if ($Priority.Count -ne $count) { $Priority = [int[]]@(0) * $count }
    if ($Inline.Count -ne $count) { $Inline = @($null) * $count }
    Initialize-RdcuJob
    New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
    $script:StepsLeftover = $false
    $launchError = $null
    $stepJobs = New-Object IntPtr[] ($count + 1)       # one job for each step: its whole tree is the step
    $exitSeen = New-Object 'System.Diagnostics.Stopwatch[]' ($count + 1)
    $state = New-Object string[] ($count + 1)          # "", "run" or "done"
    $procs = New-Object IntPtr[] ($count + 1)
    $codes = New-Object int[] ($count + 1)
    $clocks = New-Object 'System.Diagnostics.Stopwatch[]' ($count + 1)
    $seconds = New-Object double[] ($count + 1)
    $stepLogs = New-Object string[] ($count + 1)
    for ($i = 1; $i -le $count; $i++) {
        $state[$i] = ""
        $stepLogs[$i] = Join-Path $WorkDir ("step-{0}.log" -f $i)
    }
    # Where the caller is, in PowerShell's own terms: the step's folder, and what a relative path means.
    $cwd = (Get-Location -PSProvider FileSystem).ProviderPath
    $utf8 = New-Object System.Text.UTF8Encoding($false)
    $printed = 0
    $firstBad = 0      # the lowest step seen to have failed (not yet written)
    try {
        while ($true) {
            # Steps that have ended: the program has, and nothing it started is left.
            for ($i = 1; $i -le $count; $i++) {
                if ($state[$i] -ne "run" -or -not [RdcuJob]::Exited($procs[$i])) { continue }
                $forceFail = $false
                $left = Get-StepJobActive $stepJobs[$i]
                if ($left -ne 0) {
                    # Give known descendants ten seconds to finish on their own.
                    if ($null -eq $exitSeen[$i]) { $exitSeen[$i] = [System.Diagnostics.Stopwatch]::StartNew() }
                    if ($left -gt 0 -and $exitSeen[$i].Elapsed.TotalSeconds -lt 10) { continue }
                    $ended = Stop-StepJob $stepJobs[$i]
                    $empty = Wait-StepJobEmpty $stepJobs[$i] ([System.Diagnostics.Stopwatch]::StartNew()) 5
                    if (-not $ended -or -not $empty) {
                        $script:StepsLeftover = $true
                        Write-Host ("warning: programs of step {0} could not be ended" -f $i)
                        $forceFail = $true
                    }
                }
                $codes[$i] = [RdcuJob]::ExitCode($procs[$i])
                if ($forceFail -and $codes[$i] -eq 0) { $codes[$i] = 1 }
                $clocks[$i].Stop()
                $seconds[$i] = $clocks[$i].Elapsed.TotalSeconds
                $state[$i] = "done"
                if ($codes[$i] -ne 0 -and ($firstBad -eq 0 -or $i -lt $firstBad)) { $firstBad = $i }
            }
            # The log, in the order of the steps.
            while ($printed -lt $count -and $state[$printed + 1] -eq "done") {
                $n = $printed + 1
                Write-Host ""
                Write-Host ("=== step {0} of {1}: {2}" -f $n, $count, $Names[$n - 1])
                if ([System.IO.File]::Exists($stepLogs[$n])) {
                    $text = $utf8.GetString([System.IO.File]::ReadAllBytes($stepLogs[$n]))
                    # LF and CR LF end lines; a bare CR is part of the line.
                    $lines = $text -split "\r?\n"
                    $last = $lines.Count
                    if ($lines[$last - 1] -eq "") { $last-- }
                    for ($k = 0; $k -lt $last; $k++) { Write-Host $lines[$k] }
                }
                $printed = $n
                $errFile = $stepLogs[$n] + ".err"
                if (Test-Path -LiteralPath $errFile) {
                    # An error the step did not catch ends the build as it ends one run step after another: no failure line.
                    throw ([System.IO.File]::ReadAllText($errFile, $utf8).TrimEnd())
                }
                if ($codes[$n] -ne 0) {
                    Write-Host ("=== step {0} FAILED: {1} (exit {2}); the build stops here" -f $n, $Names[$n - 1], $codes[$n])
                    return $n
                }
            }
            if ($printed -eq $count) { return 0 }
            # A serial step that runs here: when every step before it has been written, as the first thing after them.
            $next = $printed + 1
            if ($null -ne $Inline[$next - 1] -and $state[$next] -eq "") {
                $ok = $true
                foreach ($d in $Deps[$next - 1]) { if ($state[$d] -ne "done" -or $codes[$d] -ne 0) { $ok = $false; break } }
                $running = @(1..$count | Where-Object { $state[$_] -eq "run" }).Count
                if ($ok -and $running -eq 0) {
                    Write-Host ""
                    Write-Host ("=== step {0} of {1}: {2}" -f $next, $count, $Names[$next - 1])
                    $clock = [System.Diagnostics.Stopwatch]::StartNew()
                    $code = & $Inline[$next - 1]
                    $clock.Stop()
                    $seconds[$next] = $clock.Elapsed.TotalSeconds
                    $codes[$next] = [int]$code
                    $state[$next] = "done"
                    $printed = $next
                    if ($codes[$next] -ne 0) {
                        Write-Host ("=== step {0} FAILED: {1} (exit {2}); the build stops here" -f $next, $Names[$next - 1], $codes[$next])
                        return $next
                    }
                    continue
                }
            }
            # Steps to start.
            $running = @(1..$count | Where-Object { $state[$_] -eq "run" }).Count
            $ready = @()
            if ($running -lt $Jobs) {
                for ($i = 1; $i -le $count; $i++) {
                    if ($state[$i] -ne "" -or $null -ne $Inline[$i - 1]) { continue }
                    if ($firstBad -ne 0 -and $i -gt $firstBad) { continue }
                    $ok = $true
                    foreach ($d in $Deps[$i - 1]) { if ($state[$d] -ne "done" -or $codes[$d] -ne 0) { $ok = $false; break } }
                    if ($ok) { $ready += $i }
                }
                $ready = @($ready | Sort-Object -Property @{ Expression = { -$Priority[$_ - 1] } }, @{ Expression = { $_ } })
                foreach ($i in $ready) {
                    if ($running -ge $Jobs) { break }
                    $c = & $Command $i $stepLogs[$i]
                    $line = (@($c.Exe) + @($c.Args) | ForEach-Object { ConvertTo-WinArgument "$_" }) -join " "
                    $envSet = $null
                    if ($c.ContainsKey("Env")) { $envSet = $c.Env }
                    $envBlock = Get-StepEnvironment $envSet
                    $clocks[$i] = [System.Diagnostics.Stopwatch]::StartNew()
                    $stepJobs[$i] = [RdcuJob]::Create()
                    if ($null -ne $script:StepschedJobCreated) { & $script:StepschedJobCreated $stepJobs[$i] }
                    $procs[$i] = [RdcuJob]::Start($stepJobs[$i], $c.Exe, $line, $cwd, $envBlock, $stepLogs[$i],
                        [bool]$script:StepschedFault["Assign"], [bool]$script:StepschedFault["Resume"], $script:StepschedProcessStarted,
                        [bool]$script:StepschedFault["ForceAssign"], $script:StepschedAfterCreate,
                        [int]$script:StepschedFault["JobListInitError"], [int]$script:StepschedFault["JobListError"],
                        [int]$script:StepschedFault["JobListCreateError"], [bool]$script:StepschedFault["SuspendedTerminate"])
                    $state[$i] = "run"
                    $running++
                }
            }
            if ($running -eq 0 -and $ready.Count -eq 0) {
                throw "the step scheduler is stalled: no step can start and none is running (step $($printed + 1) of $count)"
            }
            Start-Sleep -Milliseconds 100
        }
    } catch {
        $launchError = $_.Exception
        for ($cause = $launchError; $null -ne $cause; $cause = $cause.InnerException) {
            if ($cause -is [RdcuJob+SuspendedProcessException]) {
                $script:StepsLeftover = $true
                break
            }
        }
        throw
    } finally {
        # Every program of every step ends, and is waited for, before the scratch is removed; when a step's job cannot
        # be ended or shown empty, the scratch stays and the build is told.
        try {
            $clock = [System.Diagnostics.Stopwatch]::StartNew()
            for ($i = 1; $i -le $count; $i++) {
                if ($stepJobs[$i] -ne [IntPtr]::Zero -and -not (Stop-StepJob $stepJobs[$i])) {
                    $script:StepsLeftover = $true
                }
            }
            for ($i = 1; $i -le $count; $i++) {
                if ($stepJobs[$i] -ne [IntPtr]::Zero -and -not (Wait-StepJobEmpty $stepJobs[$i] $clock 30)) {
                    $script:StepsLeftover = $true
                }
            }
            if ($null -ne $script:StepschedProcessFinished) {
                for ($i = 1; $i -le $count; $i++) {
                    if ($procs[$i] -ne [IntPtr]::Zero) { & $script:StepschedProcessFinished $procs[$i] }
                }
            }
        } finally {
            for ($i = 1; $i -le $count; $i++) {
                try {
                    if ($procs[$i] -ne [IntPtr]::Zero) { [void][RdcuJob]::CloseHandle($procs[$i]) }
                } finally {
                    if ($stepJobs[$i] -ne [IntPtr]::Zero) { [void][RdcuJob]::CloseHandle($stepJobs[$i]) }
                }
            }
        }
        if ($script:StepsLeftover) {
            $message = "Step teardown could not be confirmed. Scheduler files were kept at $WorkDir."
            if ($null -ne $launchError) {
                throw [InvalidOperationException]::new("$message $($launchError.Message)", $launchError)
            }
            throw $message
        }
        $timeRows = @(1..$count | Where-Object { $state[$_] -eq "done" } | ForEach-Object { "{0}`t{1:N1}`t{2}`t{3}" -f $_, $seconds[$_], $codes[$_], $Names[$_ - 1] })
        # A handle of an ended program may be closed a moment after its job is empty.
        if (-not $script:StepsLeftover) {
            for ($try = 0; $try -lt 50 -and (Test-Path -LiteralPath $WorkDir); $try++) {
                Remove-Item -LiteralPath $WorkDir -Recurse -Force -ErrorAction SilentlyContinue
                if (Test-Path -LiteralPath $WorkDir) { Start-Sleep -Milliseconds 100 }
            }
        }
        if ($TimesFile -ne "" -and $timeRows.Count -gt 0) {
            $head = "# step`tseconds`texit`tname"
            [System.IO.File]::WriteAllText($TimesFile, ($head + "`r`n" + ($timeRows -join "`r`n") + "`r`n"), (New-Object System.Text.ASCIIEncoding))
        }
    }
}
