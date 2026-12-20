# altpar.ps1 - dot-sourced by the host-test scripts: runs the altered copies
# of a test over a bounded number of workers, with each copy's lines written
# and its result handed back in the order of the copies, so that the output
# and the exit code are those of a run one copy after another (but for what a
# copy prints that depends on time, such as a time bound measured at each run,
# and the test cache's reuse lines, see below).
#
#   Get-AlterJobs N         the number of workers: N when it is 1 or more,
#                           else the default, half the processors, at least 1
#                           and at most 4
#   Invoke-AlteredCopies -Items <copies> -Jobs N -WorkDir <folder> -Body { param($mu) ... }
#                           runs the body once for each copy and returns what
#                           each run returned, in the order of the copies
#
# The body is the loop body of the copies: it writes its lines with Write-Host
# and returns its result (the copy's verdict) instead of
# changing the caller's counters; it reads the caller's variables and calls
# its functions. Each copy builds and runs in a folder of its own, given by
# the caller's code as before (its objects, its image and its build log there).
#
# -Jobs 1, or a single copy, runs the body in this script, one copy after the
# other, as the loop did: its lines are written as they come.
#
# Otherwise the copies run on N workers, each a runspace of this process:
#   - each worker is given the functions the caller can see that are defined
#     in a script of this folder or of the body's (the test script's own and
#     testcache.ps1's), the caller's variables (the same objects, read, never
#     shared for writing;
#     testcache.ps1's table of the locks it holds is a new one in each worker),
#     the preference variables and Set-StrictMode -Version 2.0, as every test
#     script sets;
#   - the environment is the process's, shared: the caller sets the compiler's
#     variables before the copies and leaves them while they run. Each
#     copy's cl.exe and its children get private compiler scratch space;
#   - each copy runs with its own working folder, <WorkDir>\cwd-<n> (n its
#     place in the list, from 1), so that what a compiler writes in its working
#     folder (Open Watcom's wcl386 writes its linker directives to
#     __wcl__.lnk there) or a test program writes there is its own; a path
#     the caller gives relative is relative to the caller's folder, not the
#     worker's, so a caller gives its output folder as a full path, and a
#     relative WorkDir is made full here; the test cache's stamp holds the
#     working folder, so a copy stamped on several workers is built again
#     one copy after another, and the other way round;
#   - at most N copies run at once: one is started as another ends, in the
#     order of the list;
#   - what a copy writes (Write-Host, warnings, errors) is held, and written
#     when every copy before it has been written; then its result is handed
#     back;
#   - a copy that throws stops the run: no copy is started after it is seen;
#     the lines of the copies before it and its own are written; the programs
#     the copies started (this process's children since the run began, with
#     their own children; Stop-AltParPrograms, with its limits) are stopped,
#     then the copies' pipelines (one not stopped within 30 s is left, with
#     the pool, to the end of the process, and a warning says so); and the
#     error is thrown here, as the loop would have thrown it. A Ctrl+C is
#     meant to stop the run the same way.
# A copy's test image named by its own folder keeps the test cache's lock and
# stamp apart from every other copy's (testcache.ps1).
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

# The suite runner retains both streams in the image's build folder. Giving
# the child files directly also lets us return when a descendant keeps a
# standard handle open. Start suspended so every descendant belongs to the job.
if (-not ("RdcuHostTestJob" -as [type])) {
    Add-Type -TypeDefinition @"
using System;
using System.ComponentModel;
using System.Runtime.InteropServices;

public sealed class RdcuHostTestJob : IDisposable
{
    [StructLayout(LayoutKind.Sequential)]
    struct Startup {
        public int Size;
        public IntPtr Reserved, Desktop, Title;
        public int X, Y, Width, Height, Columns, Rows, Fill, Flags;
        public short Show, ReservedSize;
        public IntPtr ReservedBytes, Input, Output, Error, Attributes;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct ProcessInfo {
        public IntPtr Process, Thread;
        public int ProcessId, ThreadId;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct Security {
        public int Size;
        public IntPtr Descriptor;
        public int Inherit;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct BasicLimits {
        public long ProcessTime, JobTime;
        public uint Flags;
        public UIntPtr MinimumWorkingSet, MaximumWorkingSet;
        public uint ActiveProcessLimit;
        public UIntPtr Affinity;
        public uint Priority, Scheduling;
    }

    [StructLayout(LayoutKind.Sequential)]
    struct ExtendedLimits {
        public BasicLimits Basic;
        public ulong ReadOps, WriteOps, OtherOps, ReadBytes, WriteBytes, OtherBytes;
        public UIntPtr ProcessMemory, JobMemory, PeakProcessMemory, PeakJobMemory;
    }

    [DllImport("kernel32", SetLastError = true)]
    static extern bool SetInformationJobObject(IntPtr job, int kind, ref ExtendedLimits limits, int size);
    [DllImport("kernel32", SetLastError = true)]
    static extern IntPtr CreateJobObject(IntPtr attributes, IntPtr name);
    [DllImport("kernel32", SetLastError = true)]
    static extern bool AssignProcessToJobObject(IntPtr job, IntPtr process);
    [StructLayout(LayoutKind.Sequential)]
    struct Accounting {
        public long UserTime, KernelTime, PeriodUserTime, PeriodKernelTime;
        public int PageFaults, TotalProcesses, ActiveProcesses, TerminatedProcesses;
    }

    [DllImport("kernel32", SetLastError = true)]
    static extern bool QueryInformationJobObject(IntPtr job, int kind, out Accounting accounting,
        int size, IntPtr returned);

    [DllImport("kernel32", SetLastError = true)]
    static extern bool TerminateJobObject(IntPtr job, int code);
    [DllImport("kernel32", SetLastError = true)]
    static extern bool TerminateProcess(IntPtr process, int code);
    [DllImport("kernel32", SetLastError = true)]
    static extern int ResumeThread(IntPtr thread);
    [DllImport("kernel32", SetLastError = true)]
    static extern int WaitForSingleObject(IntPtr handle, int milliseconds);
    [DllImport("kernel32", SetLastError = true)]
    static extern bool GetExitCodeProcess(IntPtr process, out int code);
    [DllImport("kernel32")]
    static extern bool CloseHandle(IntPtr handle);
    [DllImport("kernel32", SetLastError = true)]
    static extern bool InitializeProcThreadAttributeList(IntPtr list, int count, int flags, ref IntPtr size);
    [DllImport("kernel32", SetLastError = true)]
    static extern bool UpdateProcThreadAttribute(IntPtr list, int flags, IntPtr attribute, IntPtr value,
        IntPtr size, IntPtr previous, IntPtr returned);
    [DllImport("kernel32")]
    static extern void DeleteProcThreadAttributeList(IntPtr list);
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern IntPtr CreateFile(string path, uint access, int share, ref Security security,
        int mode, int flags, IntPtr template);
    [DllImport("kernel32", CharSet = CharSet.Unicode, SetLastError = true)]
    static extern bool CreateProcess(string image, System.Text.StringBuilder command, IntPtr processSecurity,
        IntPtr threadSecurity, bool inherit, int flags, IntPtr environment, string directory,
        ref Startup startup, out ProcessInfo info);

    IntPtr job, process;

    static IntPtr Open(string path, uint access, int mode)
    {
        Security security = new Security();
        security.Size = Marshal.SizeOf(typeof(Security));
        security.Inherit = 1;
        IntPtr handle = CreateFile(path, access, 3, ref security, mode, 0x80, IntPtr.Zero);
        if (handle == new IntPtr(-1)) throw new Win32Exception();
        return handle;
    }

    public RdcuHostTestJob(string image, string arguments, string directory, string output, string error)
    {
        Startup startup = new Startup();
        startup.Size = Marshal.SizeOf(typeof(Startup));
        startup.Flags = 0x100; // STARTF_USESTDHANDLES
        IntPtr list = IntPtr.Zero, handles = IntPtr.Zero;
        bool initialized = false;
        ProcessInfo info = new ProcessInfo();
        try {
            job = CreateJobObject(IntPtr.Zero, IntPtr.Zero);
            if (job == IntPtr.Zero) throw new Win32Exception();
            ExtendedLimits limits = new ExtendedLimits();
            limits.Basic.Flags = 0x2000; // JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE
            if (!SetInformationJobObject(job, 9, ref limits, Marshal.SizeOf(typeof(ExtendedLimits))))
                throw new Win32Exception();
            startup.Input = Open("NUL", 0x80000000, 3);
            startup.Output = Open(output, 0x40000000, 2);
            startup.Error = Open(error, 0x40000000, 2);
            IntPtr size = IntPtr.Zero;
            InitializeProcThreadAttributeList(IntPtr.Zero, 1, 0, ref size);
            list = Marshal.AllocHGlobal(size);
            if (!InitializeProcThreadAttributeList(list, 1, 0, ref size)) throw new Win32Exception();
            initialized = true;
            // Inherit only these handles, even when other copies launch concurrently.
            handles = Marshal.AllocHGlobal(3 * IntPtr.Size);
            Marshal.Copy(new IntPtr[] { startup.Input, startup.Output, startup.Error }, 0, handles, 3);
            if (!UpdateProcThreadAttribute(list, 0, new IntPtr(0x20002), handles,
                new IntPtr(3 * IntPtr.Size), IntPtr.Zero, IntPtr.Zero)) throw new Win32Exception();
            startup.Attributes = list;
            var command = new System.Text.StringBuilder("\"" + image + "\" " + arguments);
            // EXTENDED_STARTUPINFO_PRESENT | CREATE_NO_WINDOW | CREATE_SUSPENDED
            if (!CreateProcess(image, command, IntPtr.Zero, IntPtr.Zero, true, 0x08080004,
                IntPtr.Zero, directory, ref startup, out info)) throw new Win32Exception();
            process = info.Process;
            if (!AssignProcessToJobObject(job, process) || ResumeThread(info.Thread) == -1)
                throw new Win32Exception();
        } catch {
            if (process != IntPtr.Zero) {
                TerminateProcess(process, -2);
                WaitForSingleObject(process, 5000);
            }
            Dispose();
            throw;
        } finally {
            if (info.Thread != IntPtr.Zero) CloseHandle(info.Thread);
            if (initialized) DeleteProcThreadAttributeList(list);
            Marshal.FreeHGlobal(list);
            Marshal.FreeHGlobal(handles);
            if (startup.Input != IntPtr.Zero) CloseHandle(startup.Input);
            if (startup.Output != IntPtr.Zero) CloseHandle(startup.Output);
            if (startup.Error != IntPtr.Zero) CloseHandle(startup.Error);
        }
    }

    public bool Wait(int milliseconds)
    {
        // A job becomes signaled for an end-of-job time limit only. Wait
        // for the root here and always terminate any descendants on return.
        int result = WaitForSingleObject(process, milliseconds);
        if (result != 0 && result != 258) throw new Win32Exception();
        return result == 0;
    }

    public int ExitCode {
        get {
            int code;
            if (!GetExitCodeProcess(process, out code)) throw new Win32Exception();
            return code;
        }
    }

    public bool Stop()
    {
        // The last process may have exited before termination was requested.
        // The accounting query confirms whether the job is empty in either case.
        TerminateJobObject(job, -2);
        var clock = System.Diagnostics.Stopwatch.StartNew();
        do {
            Accounting accounting;
            if (!QueryInformationJobObject(job, 1, out accounting, Marshal.SizeOf(typeof(Accounting)),
                IntPtr.Zero)) return false;
            if (accounting.ActiveProcesses == 0) return true;
            System.Threading.Thread.Sleep(20);
        } while (clock.ElapsedMilliseconds < 5000);
        return false;
    }

    public void Dispose()
    {
        if (job != IntPtr.Zero) {
            TerminateJobObject(job, -2);
            CloseHandle(job);
            job = IntPtr.Zero;
        }
        if (process != IntPtr.Zero) {
            CloseHandle(process);
            process = IntPtr.Zero;
        }
    }
}
"@
}

function Invoke-BoundedHostProgram {
    param([string]$Image, [string[]]$Arguments, [int]$Seconds, [string]$BinaryOutput, [string]$OutputBase)
    $imagePath = (Resolve-Path -LiteralPath $Image -ErrorAction Stop).ProviderPath
    if (-not $OutputBase) { $OutputBase = $imagePath }
    $outFile = if ($BinaryOutput) { $BinaryOutput } else { "$OutputBase.run.out" }
    $errFile = if ($BinaryOutput) { "$BinaryOutput.err" } else { "$OutputBase.run.err" }
    $argv = (@($Arguments | ForEach-Object { ConvertTo-HostTestArgument $_ }) -join ' ')
    $job = [RdcuHostTestJob]::new($imagePath, $argv, (Get-Location).ProviderPath, $outFile, $errFile)
    try {
        $timedOut = -not $job.Wait(1000 * $Seconds)
        $code = if ($timedOut) { -2 } else { $job.ExitCode }
        $stopped = $job.Stop()
    } finally { $job.Dispose() }
    $logsToRead = if ($BinaryOutput) { @($errFile) } else { @($errFile, $outFile) }
    $lines = @(Get-Content -LiteralPath $logsToRead -ErrorAction Stop)
    return @{ Code = $code; TimedOut = $timedOut; Stopped = $stopped; Text = $lines; Out = $outFile; Err = $errFile }
}

function Invoke-SuiteTestImage {
    # Keep the manifest check and native command's output and exit-code interface.
    param([string]$Image)
    $rest = @($args)
    $seconds = $TimeoutSec
    $key = Split-Path -Leaf $Image
    if ($null -ne $HostSuiteCopy) {
        $elapsed = $HostSuiteTimes[$key]
        $seconds = [int][Math]::Min(2000000, [Math]::Max(60, [Math]::Ceiling(10 * $elapsed)))
    }
    if ($rest.Count -ge 2 -and "$($rest[0])" -ceq "-RdcuTimeoutSec") {
        $seconds = [int]$rest[1]
        $rest = @($rest | Select-Object -Skip 2)
    }
    # A short investigation bound does not change which copies count as caught.
    if ($null -ne $HostSuiteCopy -and $MutantTimeoutSec -gt 0) { $seconds = $MutantTimeoutSec }
    Assert-HostTestManifest $Image
    $clock = [Diagnostics.Stopwatch]::StartNew()
    $run = Invoke-BoundedHostProgram $Image $rest $seconds
    if ($null -eq $HostSuiteCopy -and -not $run.TimedOut) {
        $HostSuiteTimes[$key] = [Math]::Max([double]$HostSuiteTimes[$key], $clock.Elapsed.TotalSeconds)
    }
    if ($run.TimedOut -or -not $run.Stopped) {
        $logs = @(Get-ChildItem -LiteralPath (Split-Path -Parent $run.Out) -Filter '*.log' -File |
            ForEach-Object { $_.FullName })
        $report = "$Image after $seconds s; output: $($run.Out), $($run.Err); build logs: $($logs -join ', ')"
        if (-not $run.Stopped) {
            $run.Text | ForEach-Object { Write-Host "   $_" }
            throw "Could not stop the test process tree within 5 s: $report"
        }
        if ($null -eq $HostSuiteCopy -or -not $HostSuiteCopy['Hang']) {
            $run.Text | ForEach-Object { Write-Host "   $_" }
            if ($null -ne $HostSuiteCopy) {
                Write-Host "altered copy $($HostSuiteCopy.Name): TIMED OUT, not expected to hang: $report"
                throw "altered copy $($HostSuiteCopy.Name): TIMED OUT, not expected to hang"
            }
            Write-Host "TIMED OUT: $report"
            throw "Test program timed out: $Image"
        }
        Write-Host "altered copy $($HostSuiteCopy.Name): caught (timed out): $report"
    }
    $run.Text
    $global:LASTEXITCODE = $run.Code
}


function Get-AlterJobs {
    param([int]$Requested = 0)
    if ($Requested -ge 1) { return $Requested }
    $n = [int][Math]::Floor([Environment]::ProcessorCount / 2)
    return [Math]::Max(1, [Math]::Min(4, $n))
}

# The names of the variables a new runspace has of its own (automatic
# variables, $true, $Host and the like), which a worker keeps as its own.
$script:AltParOwnNames = $null

function Get-AltParOwnNames {
    if ($null -eq $script:AltParOwnNames) {
        $p = [powershell]::Create()
        try {
            $names = @($p.AddScript('Get-Variable | ForEach-Object { $_.Name }').Invoke())
        } finally { $p.Dispose() }
        $t = @{}
        foreach ($n in $names) { $t[[string]$n] = $true }
        foreach ($n in @("_", "args", "input", "this", "PSItem", "PSBoundParameters", "MyInvocation", "PSCmdlet",
                "PSScriptRoot", "PSCommandPath", "foreach", "switch", "Matches", "LASTEXITCODE", "StackTrace",
                "TestCacheLocks", "AltParOwnNames")) { $t[$n] = $true }
        $script:AltParOwnNames = $t
    }
    return $script:AltParOwnNames
}

function Write-AltParRecords {
    # Writes what a copy wrote, in its order; returns the objects it returned.
    param([object[]]$AltParRecords)
    $rets = New-Object System.Collections.Generic.List[object]
    foreach ($r in $AltParRecords) {
        if ($r -is [System.Management.Automation.InformationRecord]) {
            $m = $r.MessageData
            if ($m -is [System.Management.Automation.HostInformationMessage]) {
                Write-Host $m.Message -NoNewline:([bool]$m.NoNewLine)
            } else { Write-Host "$m" }
        } elseif ($r -is [System.Management.Automation.WarningRecord]) {
            Write-Warning $r.Message
        } elseif ($r -is [System.Management.Automation.ErrorRecord]) {
            # A program's standard error, or an error the body let pass.
            Write-Host "$r"
        } elseif ($r -is [System.Management.Automation.VerboseRecord] -or $r -is [System.Management.Automation.DebugRecord]) {
        } else { $rets.Add($r) }
    }
    return ,$rets
}

function ConvertFrom-AltParReturn {
    # What a body returned, as the loop would have had it: nothing, one
    # object, or an array of them.
    param($AltParList)
    if ($AltParList.Count -eq 0) { return $null }
    if ($AltParList.Count -eq 1) { return $AltParList[0] }
    return ,$AltParList.ToArray()
}

# The worker's part: the body made again in this runspace (a script block
# belongs to the runspace that made it), run in the copy's own folder, with
# every stream it writes kept in order.
$script:AltParWorker = @'
param($AltParBody, $AltParItem, $AltParDir)
Set-StrictMode -Version 2.0
$TestCacheLocks = @{}
$HostSuiteCopy = $AltParItem
if (-not (Test-Path -LiteralPath $AltParDir)) { New-Item -ItemType Directory -Force -Path $AltParDir | Out-Null }
Set-Location -LiteralPath $AltParDir
$AltParTemp = Join-Path $AltParDir "tmp"
function cl.exe {
    # MSVC 6 can collide on temporary files even with distinct /Fo and /Fe
    # paths. Set the environment on the child, since runspaces share $env:.
    $compiler = Get-Command cl.exe -CommandType Application | Select-Object -First 1
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $compiler.Source
    $psi.WorkingDirectory = (Get-Location).ProviderPath
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $psi.CreateNoWindow = $true
    $psi.EnvironmentVariables["TMP"] = $AltParTemp
    $psi.EnvironmentVariables["TEMP"] = $AltParTemp
    # Quote as Windows argv, including any trailing backslash in /Fo paths.
    $psi.Arguments = (@(foreach ($argument in $args) {
        # A native call expands inline argument arrays as well as splats.
        foreach ($value in $argument) {
            $text = [string]$value
            if ($text -eq "" -or $text -match '[\s"]') {
                '"' + ($text -replace '(\\*)"', '$1$1\"' -replace '(\\+)$', '$1$1') + '"'
            } else { $text }
        }
    }) -join " ")
    New-Item -ItemType Directory -Force -Path $AltParTemp | Out-Null
    $process = $null
    try {
        $process = [System.Diagnostics.Process]::Start($psi)
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $stderr = $process.StandardError.ReadToEndAsync()
        if (-not $process.WaitForExit(600000)) {
            $killer = Start-Process -FilePath (Join-Path $env:SystemRoot 'System32\taskkill.exe') -ArgumentList '/T', '/F', '/PID', $process.Id -WindowStyle Hidden -PassThru
            try {
                if (-not $killer.WaitForExit(5000)) { $killer.Kill() }
            } finally { $killer.Dispose() }
            if (-not $process.HasExited) { $process.Kill() }
            [void]$process.WaitForExit(5000)
            throw "altpar: the compiler timed out"
        }
        if (-not [System.Threading.Tasks.Task]::WaitAll([System.Threading.Tasks.Task[]]@($stdout, $stderr), 5000)) {
            throw "altpar: the compiler's output was still held open after it ended"
        }
        foreach ($stream in @($stdout, $stderr)) {
            $stream.Result -split '\r?\n' | Where-Object { $_ -ne "" }
        }
        $global:LASTEXITCODE = $process.ExitCode
    } finally {
        if ($null -ne $process) { $process.Dispose() }
        # Only scratch files are here. The copy's build log and outputs
        # stay in their own folders for failure diagnosis.
        try { [IO.Directory]::Delete($AltParTemp, $true) }
        catch { Write-Warning "altpar: could not remove compiler temporary folder ${AltParTemp}: $_" }
    }
}
$AltParRecs = New-Object System.Collections.Generic.List[object]
$AltParFail = $null
try {
    & ([scriptblock]::Create($AltParBody)) $AltParItem *>&1 | ForEach-Object { $AltParRecs.Add($_) }
} catch {
    $AltParFail = $_
} finally {
    # A lock the copy did not let go is let go here, as its end would.
    foreach ($AltParLock in @($TestCacheLocks.Values)) { try { $AltParLock.Dispose() } catch { } }
}
,@($AltParRecs.ToArray(), $AltParFail)
'@

function Invoke-AlteredCopies {
    param([object[]]$Items, [int]$Jobs, [string]$WorkDir, [scriptblock]$Body)
    # Every name of this function's own begins with AltPar, so that none hides
    # a variable of the caller's that the body reads; the parameters' own
    # names are let go before the body runs.
    $AltParItems = @($Items)
    $AltParBody = $Body
    $AltParJobs = $Jobs
    $AltParWorkDir = $WorkDir
    Remove-Variable -Name Items, Jobs, WorkDir, Body -Scope Local
    $AltParOut = New-Object System.Collections.Generic.List[object]
    if ($AltParJobs -le 1 -or $AltParItems.Count -le 1) {
        foreach ($AltParItem in $AltParItems) {
            $HostSuiteCopy = $AltParItem
            $AltParOut.Add((& $AltParBody $AltParItem))
        }
        return ,$AltParOut.ToArray()
    }
    # What the workers are given: the functions of this folder's scripts and
    # the caller's variables.
    $AltParIss = [System.Management.Automation.Runspaces.InitialSessionState]::CreateDefault()
    $AltParVars = @(Get-Variable)
    $AltParOwn = Get-AltParOwnNames
    $AltParFolders = @($PSScriptRoot)
    if ($AltParBody.File) { $AltParFolders += (Split-Path -Parent $AltParBody.File) }
    foreach ($AltParF in @(Get-ChildItem function:)) {
        $AltParSb = $AltParF.ScriptBlock
        if ($null -eq $AltParSb -or -not $AltParSb.File) { continue }
        $AltParAt = Split-Path -Parent $AltParSb.File
        if (-not @($AltParFolders | Where-Object { $_ -ieq $AltParAt })) { continue }
        $AltParIss.Commands.Add((New-Object System.Management.Automation.Runspaces.SessionStateFunctionEntry($AltParF.Name, $AltParF.Definition)))
    }
    $AltParFixed = [System.Management.Automation.ScopedItemOptions]::Constant -bor [System.Management.Automation.ScopedItemOptions]::ReadOnly
    foreach ($AltParV in $AltParVars) {
        $AltParName = $AltParV.Name
        if ($AltParName -like "AltPar*") { continue }
        $AltParPref = $AltParName -like "*Preference"
        if (-not $AltParPref -and ($AltParOwn.ContainsKey($AltParName) -or ($AltParV.Options -band $AltParFixed))) { continue }
        $AltParIss.Variables.Add((New-Object System.Management.Automation.Runspaces.SessionStateVariableEntry($AltParName, $AltParV.Value, "")))
    }
    # At most 63 at once: the wait below takes at most 63 handles in a
    # single-threaded apartment, as Windows PowerShell's is.
    $AltParN = [Math]::Min([Math]::Min($AltParJobs, $AltParItems.Count), 63)
    $AltParPool = $null
    $AltParRuns = New-Object System.Collections.Generic.List[object]
    $AltParOk = $false
    $AltParStuck = 0
    $AltParSince = Get-Date
    try {
        # A relative folder is the caller's, not the worker's (each worker runs
        # in a folder of its own).
        $AltParWorkDir = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($AltParWorkDir)
        if (-not (Test-Path -LiteralPath $AltParWorkDir)) { New-Item -ItemType Directory -Force -Path $AltParWorkDir | Out-Null }
        $AltParPool = [System.Management.Automation.Runspaces.RunspaceFactory]::CreateRunspacePool($AltParIss)
        [void]$AltParPool.SetMaxRunspaces($AltParN)
        [void]$AltParPool.SetMinRunspaces(1)
        $AltParPool.ThreadOptions = [System.Management.Automation.Runspaces.PSThreadOptions]::UseNewThread
        $AltParPool.Open()
        $AltParText = $AltParBody.ToString()
        $AltParNext = 0
        $AltParEmit = 0
        $AltParLive = 0
        $AltParFailed = $false
        while ($AltParEmit -lt $AltParItems.Count) {
            # The copies that have ended are taken in first; one that failed
            # stops the starts below.
            foreach ($AltParRun in @($AltParRuns | Where-Object { -not $_.Done -and $_.Handle.IsCompleted })) {
                $AltParRun.Done = $true
                $AltParLive--
                try {
                    $AltParGot = @($AltParRun.PS.EndInvoke($AltParRun.Handle))
                    if ($AltParGot.Count -ne 1 -or @($AltParGot[0]).Count -ne 2) {
                        $AltParRun.Fatal = "altpar: a worker ended without a result (it may have run exit)"
                    } else {
                        $AltParRun.Pair = @($AltParGot[0])
                        if ($null -ne $AltParRun.Pair[1]) { $AltParFailed = $true }
                    }
                } catch { $AltParRun.Fatal = $_ }
                if ($null -ne $AltParRun.Fatal) { $AltParFailed = $true }
            }
            # What the copies wrote, in their order, as far as they have ended.
            while ($AltParEmit -lt $AltParRuns.Count -and $AltParRuns[$AltParEmit].Done) {
                $AltParRun = $AltParRuns[$AltParEmit]
                if ($null -ne $AltParRun.Fatal) { throw $AltParRun.Fatal }
                $AltParRets = Write-AltParRecords @($AltParRun.Pair[0])
                if ($null -ne $AltParRun.Pair[1]) { throw $AltParRun.Pair[1] }
                $AltParOut.Add((ConvertFrom-AltParReturn $AltParRets))
                $AltParRun.PS.Dispose()
                $AltParRun.PS = $null
                $AltParEmit++
            }
            if ($AltParEmit -ge $AltParItems.Count) { break }
            # Copies are started only while fewer than N run and none that has
            # ended has failed: a copy is not started after a failure is seen.
            while (-not $AltParFailed -and $AltParNext -lt $AltParItems.Count -and $AltParLive -lt $AltParN) {
                $AltParPs = [powershell]::Create()
                $AltParRun = @{ PS = $AltParPs; Handle = $null; Done = $false; Pair = $null; Fatal = $null }
                $AltParRuns.Add($AltParRun)
                $AltParPs.RunspacePool = $AltParPool
                [void]$AltParPs.AddScript($script:AltParWorker).AddArgument($AltParText).AddArgument($AltParItems[$AltParNext]).AddArgument((Join-Path $AltParWorkDir "cwd-$($AltParNext + 1)"))
                $AltParRun.Handle = $AltParPs.BeginInvoke()
                $AltParNext++
                $AltParLive++
            }
            # Waited for in short steps, so that a Ctrl+C is taken.
            $AltParWait = @($AltParRuns | Where-Object { -not $_.Done } | ForEach-Object { $_.Handle.AsyncWaitHandle })
            if ($AltParWait.Count -gt 0) { [void][System.Threading.WaitHandle]::WaitAny([System.Threading.WaitHandle[]]$AltParWait, 250) }
        }
        $AltParOk = $true
        return ,$AltParOut.ToArray()
    } finally {
        if (-not $AltParOk) {
            # A copy failed, or the run was stopped: no copy is started, the
            # programs the copies started (this process's children since the
            # run began, each with its own children) are stopped, so that no
            # wait of a worker's outlives the run, and the copies' pipelines
            # are stopped.
            $AltParLeft = @()
            try { $AltParLeft = @(Stop-AltParPrograms $AltParSince) } catch { Write-Warning "altpar: the copies' programs were not all stopped: $_" }
            foreach ($AltParRun in $AltParRuns) {
                if ($null -ne $AltParRun.PS -and -not $AltParRun.Done) {
                    try { $AltParRun.Stop = $AltParRun.PS.BeginStop($null, $null) } catch { $AltParRun.Stop = $null }
                }
            }
            # 30 s for the pipelines to stop, then the programs again (one
            # started just before the first sweep). A pipeline that has not
            # stopped by then is left as it is, with the pool, to the end of
            # the process (its disposal would wait for it), and said.
            $AltParUntil = (Get-Date).AddSeconds(30)
            foreach ($AltParRun in $AltParRuns) {
                if (-not $AltParRun.ContainsKey("Stop")) { continue }
                $AltParMs = [int][Math]::Max(0, ($AltParUntil - (Get-Date)).TotalMilliseconds)
                $AltParEnded = $false
                if ($null -ne $AltParRun.Stop) {
                    try { $AltParEnded = $AltParRun.Stop.AsyncWaitHandle.WaitOne($AltParMs) } catch { }
                    if ($AltParEnded) { try { $AltParRun.PS.EndStop($AltParRun.Stop) } catch { } }
                }
                if (-not $AltParEnded) { $AltParRun.Stuck = $true; $AltParStuck++ }
            }
            try { $AltParLeft = @(Stop-AltParPrograms $AltParSince) } catch { Write-Warning "altpar: the copies' programs were not all stopped: $_" }
            if ($AltParLeft.Count -gt 0) { Write-Warning ("altpar: programs still running after their stop: process {0}" -f ($AltParLeft -join ", ")) }
            if ($AltParStuck -gt 0) { Write-Warning "altpar: $AltParStuck copies did not stop within 30 s; left to the end of this process" }
        }
        foreach ($AltParRun in $AltParRuns) {
            if ($null -ne $AltParRun.PS -and -not $AltParRun.ContainsKey("Stuck")) { try { $AltParRun.PS.Dispose() } catch { } }
        }
        if ($null -ne $AltParPool -and $AltParStuck -eq 0) {
            try { $AltParPool.Close() } catch { } finally { $AltParPool.Dispose() }
        }
    }
}

function Test-AltParSame {
    # True when the live process $Live is the process $Found of a snapshot:
    # the same start time to the millisecond (a process that reuses a number
    # starts after the one it replaces has ended).
    param($Live, $Found)
    try { return ([Math]::Abs(($Live.StartTime - $Found.CreationDate).TotalMilliseconds) -lt 1) } catch { return $false }
}

function Stop-AltParPrograms {
    # Stops the programs the copies started: this process's child processes
    # created at or after $Since (while the copies ran, this process's own
    # thread waited in Invoke-AlteredCopies and started none), and the
    # processes each of them started, the deepest first. Three sweeps at most,
    # each also taking the processes whose parent an earlier sweep found (by
    # its number and start time: a found parent whose number now belongs to
    # another process is passed over), so that one whose parent was stopped is
    # found as well. A process is stopped only while it is still the one
    # found (Test-AltParSame), and waited for, 10 s at most in all; the
    # numbers of those still running after the last sweep are returned. The
    # limits: a program whose parent had ended before the first sweep is not
    # found, and a found parent that has ended cannot be told from another
    # process that took its number and ended too.
    param([DateTime]$Since)
    $known = @{}
    $left = @{}
    $until = (Get-Date).AddSeconds(10)
    for ($sweep = 0; $sweep -lt 3; $sweep++) {
        # a process list that cannot be read is an error, which the caller
        # turns into a warning
        $all = @(Get-CimInstance Win32_Process -OperationTimeoutSec 5 -ErrorAction Stop)
        $byId = @{}
        $kids = @{}
        foreach ($p in $all) {
            $byId[[int]$p.ProcessId] = $p
            $k = [int]$p.ParentProcessId
            if (-not $kids.ContainsKey($k)) { $kids[$k] = New-Object System.Collections.Generic.List[object] }
            $kids[$k].Add($p)
        }
        $roots = @([int]$PID)
        foreach ($id in @($known.Keys)) {
            # a found parent still running under its number, or gone
            if ($byId.ContainsKey($id) -and [Math]::Abs(($byId[$id].CreationDate - $known[$id]).TotalMilliseconds) -ge 1) { continue }
            $roots += $id
        }
        $order = New-Object System.Collections.Generic.List[object]
        $seen = @{}
        $walk = New-Object System.Collections.Stack
        foreach ($root in $roots) {
            if (-not $kids.ContainsKey($root)) { continue }
            foreach ($p in $kids[$root]) { if ($p.CreationDate -ge $Since) { $walk.Push($p) } }
        }
        while ($walk.Count -gt 0) {
            $p = $walk.Pop()
            $id = [int]$p.ProcessId
            if ($seen.ContainsKey($id) -or $id -eq $PID) { continue }
            $seen[$id] = $true
            $order.Add($p)
            if ($kids.ContainsKey($id)) { foreach ($c in $kids[$id]) { if ($c.CreationDate -ge $p.CreationDate) { $walk.Push($c) } } }
        }
        $left = @{}
        if ($order.Count -eq 0) { break }
        $stopped = New-Object System.Collections.Generic.List[object]
        for ($i = $order.Count - 1; $i -ge 0; $i--) {
            $p = $order[$i]
            $known[[int]$p.ProcessId] = $p.CreationDate
            $live = Get-Process -Id ([int]$p.ProcessId) -ErrorAction SilentlyContinue
            if ($null -eq $live -or -not (Test-AltParSame $live $p)) { continue }
            try { $live.Kill() } catch { Write-Warning ("altpar: process {0} could not be stopped: {1}" -f $live.Id, $_) }
            $stopped.Add($live)
        }
        foreach ($live in $stopped) {
            $ms = [int][Math]::Max(0, ($until - (Get-Date)).TotalMilliseconds)
            $ended = $false
            try { $ended = $live.WaitForExit($ms) } catch {
                try { $ended = $live.HasExited } catch { $ended = $false }
                if (-not $ended) { Write-Warning ("altpar: the end of process {0} could not be waited for: {1}" -f $live.Id, $_) }
            }
            if (-not $ended) { $left[$live.Id] = $true }
        }
    }
    return @($left.Keys)
}

# A source error is not a compiler fault. Only these fatal diagnostics
# warrant one repeat of the same compile (record 0060).
function Get-CompilerFault([string]$Log) {
    if (Test-Path -LiteralPath $Log -PathType Leaf) {
        $text = [System.IO.File]::ReadAllText($Log)
        if ($text -match 'fatal error (C1900|C1001)\b') { return $Matches[1] }
    }
    return ""
}

function Test-CompilerFault([string]$Log) {
    return (Get-CompilerFault $Log) -ne ""
}
