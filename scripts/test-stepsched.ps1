# test-stepsched.ps1 - the cases of the scheduler behind build.ps1 -Jobs
# (scripts\stepsched.ps1; design record 0099), on stand-in steps of the system,
# with a standalone Open Watcom CD/DVD case for relative output paths.
# Through the scheduler alone: a step's lines come in the order of
# the steps whatever order the steps end in; the first failing step of the order
# ends the run, nothing after it is written and the steps still running are
# stopped; a serial step waits for every step before it and a parallel step for
# the last serial step before it; no more than N steps run at once; the step
# started first is still written in its place; arguments with spaces, percent
# signs, quotes and trailing backslashes, and variables of the step's
# environment, reach the program as given; the programs of the steps end when
# the scheduler's host is stopped with the host alive (Ctrl+C) and when the
# host's process is killed. Through the real build.ps1 and its -RunStep path,
# on a fixture of compiler-free steps (-StepsFile): the whole log of -Jobs 1
# and -Jobs $Workers (the most steps the case may have at once, -Workers) equals one literal log, steps overlap (each waits for a marker the
# other writes), serial steps wait, each step starts once, each step has its
# own TMP and TEMP, and an error a step does not catch ends the build as it ends
# one step after another. And the plan of the real build (-ShowPlan): each
# step the list names exists, no host suite or check not on the list is
# parallel, the image version checks, the collection and the staged DriverVer
# check are serial, and -Jobs 1 and the default give one -ListSuites listing.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File <folder>\test-stepsched.ps1
#       [-WorkDir <dir>] [-Workers N]
#
# Exit 0 when every case behaved as expected; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

param([string]$WorkDir = "", [int]$Workers = 2)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
. (Join-Path $PSScriptRoot "stepsched.ps1")
$ps = (Get-Process -Id $PID).Path
# The most processes of steps any case here has at once (the allowance of the build that runs this test).
$W = [Math]::Max(1, $Workers)
$build = Join-Path $PSScriptRoot "build.ps1"
if ($WorkDir -eq "") { $WorkDir = [System.IO.Path]::GetTempPath() }
$base = Join-Path $WorkDir ("rdcu-stepsched-" + [guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $base | Out-Null
$script:failed = 0
$script:cases = 0
# Collect kernel process lifetimes in one place across all fixture schedulers.
$env:RDCU_STEP_TEST_TRACE = Join-Path $base "workers.tsv"
$traceHook = Join-Path $base "trace.ps1"
$traceText = @'
$script:StepschedProcessFinished = {
    param([IntPtr]$Process)
    [long]$created = 0; [long]$exited = 0; [long]$kernel = 0; [long]$user = 0
    # The job is empty, so the process has ended; its exit time is read once the system shows it (a moment may pass).
    for ($try = 0; $try -lt 100; $try++) {
        if (-not [RdcuJob]::GetProcessTimes($Process, [ref]$created, [ref]$exited, [ref]$kernel, [ref]$user)) { throw "Cannot read fixture worker lifetime" }
        if ($exited -ne 0) { break }
        Start-Sleep -Milliseconds 50
    }
    if ($exited -eq 0) { throw "Cannot read fixture worker exit time" }
    [IO.File]::AppendAllText($env:RDCU_STEP_TEST_TRACE, "$created $exited" + [Environment]::NewLine)
}
'@
[IO.File]::WriteAllText($traceHook, $traceText)
$env:RDCU_STEP_TEST_HOOK = $traceHook
. $traceHook

function Add-SleeperLifetimes($Processes) {
    foreach ($process in $Processes) {
        try {
            $created = $process.StartTime.ToFileTimeUtc()
            $exited = $process.ExitTime.ToFileTimeUtc()
            [IO.File]::AppendAllText($env:RDCU_STEP_TEST_TRACE, "$created $exited" + [Environment]::NewLine)
        } finally { $process.Dispose() }
    }
}

function Get-SleeperHandles($Sleepers) {
    foreach ($sleeper in $Sleepers) {
        $process = Get-Process -Id $sleeper.Id
        $null = $process.Handle
        $process
    }
}

function Add-BuildFixtureTrace([string]$Fixture) {
    $prefix = 'if ($RunStep -eq 0 -and $Jobs -gt 1) { . $env:RDCU_STEP_TEST_HOOK; Set-Variable -Scope 1 -Name StepschedProcessFinished -Value $StepschedProcessFinished }' + [Environment]::NewLine
    $content = [IO.File]::ReadAllText($Fixture)
    if (-not $content.StartsWith($prefix)) { [IO.File]::WriteAllText($Fixture, $prefix + $content) }
}

function Report([string]$What, [bool]$Ok) {
    $script:cases++
    if ($Ok) { Write-Host "ok: $What" } else { Write-Host "FAILED: $What"; $script:failed++ }
}

function New-Case([string]$Name) {
    $dir = Join-Path $base $Name
    New-Item -ItemType Directory -Path $dir | Out-Null
    return $dir
}

function New-StubCommand {
    # Step n runs the stand-in of Specs[n-1]: it notes its start, waits Ms
    # milliseconds, writes its lines (Out to standard output, Err to standard
    # error), makes the file Marker when it has one, notes its end and exits
    # with Code.
    param([object[]]$Specs, [string]$Dir)
    return {
        param([int]$n, [string]$log)
        $s = $Specs[$n - 1]
        $ev = Join-Path $Dir "ev-$n.txt"
        $code = "`$ProgressPreference = 'SilentlyContinue'`r`n"
        $code += "Add-Content -LiteralPath '$ev' -Value ('start ' + [DateTime]::UtcNow.Ticks)`r`n"
        $code += "Start-Sleep -Milliseconds $($s.Ms)`r`n"
        foreach ($l in @($s.Out)) { if ($null -ne $l) { $code += "[Console]::Out.WriteLine('$l')`r`n" } }
        foreach ($l in @($s.Err)) { if ($null -ne $l) { $code += "[Console]::Error.WriteLine('$l')`r`n" } }
        if ($s.Marker) { $code += "Set-Content -LiteralPath '$($s.Marker)' -Value x`r`n" }
        $code += "Add-Content -LiteralPath '$ev' -Value ('end ' + [DateTime]::UtcNow.Ticks)`r`n"
        $code += "exit $($s.Code)`r`n"
        $enc = [Convert]::ToBase64String([System.Text.Encoding]::Unicode.GetBytes($code))
        return @{ Exe = $ps; Args = @("-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-EncodedCommand", $enc) }
    }.GetNewClosure()
}

function Get-Stamps {
    param([string]$Dir, [int]$N)
    $f = Join-Path $Dir "ev-$N.txt"
    if (-not (Test-Path -LiteralPath $f)) { return $null }
    $r = @{ Start = [int64]0; End = [int64]0 }
    foreach ($line in @(Get-Content -LiteralPath $f)) {
        $p = $line -split " "
        if ($p[0] -eq "start") { $r.Start = [int64]$p[1] } elseif ($p[0] -eq "end") { $r.End = [int64]$p[1] }
    }
    return $r
}

function Invoke-Run {
    # The scheduler on the stand-ins; the lines written and the result.
    param([string[]]$Names, [object[]]$Specs, [string[]]$Kinds, [int]$Jobs, [string]$Dir, [int[]]$Priority = @())
    $cmd = New-StubCommand $Specs $Dir
    $deps = Get-StepDeps $Kinds
    $out = @(Invoke-StepsParallel -Names $Names -Deps $deps -Jobs $Jobs -Command $cmd -Priority $Priority -WorkDir (Join-Path $Dir "work") 6>&1)
    $result = [int]$out[$out.Count - 1]
    $lines = @()
    if ($out.Count -gt 1) { $lines = @($out[0..($out.Count - 2)] | ForEach-Object { "$_" }) }
    return @{ Result = $result; Lines = $lines }
}

function New-Spec([int]$Ms, [int]$Code, [string[]]$Out = @(), [string[]]$Err = @(), [string]$Marker = "") {
    return @{ Ms = $Ms; Code = $Code; Out = $Out; Err = $Err; Marker = $Marker }
}

function Invoke-Build {
    # build.ps1 on a fixture, in a process of its own; its lines and exit code.
    param([string]$Fixture, [int]$Jobs)
    Add-BuildFixtureTrace $Fixture
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $lines = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $build -StepsFile $Fixture -Jobs $Jobs 2>&1 | ForEach-Object { "$_" })
        $code = $LASTEXITCODE
    } finally { $ErrorActionPreference = $old }
    return @{ Lines = $lines; Code = $code }
}

function Get-StopScript {
    param([string]$Work, [string]$PidFile, [int]$Allowance)
    $names = (1..$Allowance | ForEach-Object { "'step $_'" }) -join ","
    $kinds = (@("'P'") * $Allowance) -join ","
    $code = @'
$script:StepschedProcessStarted = [Action[IntPtr, int]]{
    param($process, $id)
    [IO.File]::AppendAllText('__PID_FILE__', "$id" + [Environment]::NewLine)
}
$cmd = { @{ Exe = (Join-Path $env:SystemRoot 'System32\PING.EXE'); Args = @('-n', '700', '127.0.0.1') } }
'@
    return $code.Replace('__PID_FILE__', $PidFile) + "`r`n" +
        '$null = Invoke-StepsParallel' + " -Names @($names) -Deps (Get-StepDeps @($kinds)) -Jobs $Allowance -Command `$cmd -WorkDir '$Work'`r`n"
}

function Get-Sleepers {
    param([string]$PidFile)
    if ([IO.File]::Exists($PidFile)) {
        foreach ($line in @(Get-Content -LiteralPath $PidFile)) {
            $process = Get-Process -Id ([int]$line) -ErrorAction SilentlyContinue
            if ($null -ne $process -and -not $process.HasExited) { $process }
        }
    }
}

try {
    # The prerequisites of each kind, and which steps are parallel.
    $d = Get-StepDeps @("S", "P", "P", "S", "P", "S")
    Report "an S step waits for every step before it" ((@($d[3]) -join ",") -eq "1,2,3" -and (@($d[5]) -join ",") -eq "1,2,3,4,5" -and @($d[0]).Count -eq 0)
    Report "a P step waits for the last S step before it" ((@($d[1]) -join ",") -eq "1" -and (@($d[2]) -join ",") -eq "1" -and (@($d[4]) -join ",") -eq "4")
    $d = Get-StepDeps @("P", "P")
    Report "P steps with no S step before them wait for nothing" (@($d[0]).Count -eq 0 -and @($d[1]).Count -eq 0)
    Report "only a name on the list is parallel; a new step with a familiar prefix is serial" ((Get-StepKind "host suite: HID") -eq "P" -and (Get-StepKind "host suite: a suite added tomorrow") -eq "S" -and (Get-StepKind "check: a check added tomorrow") -eq "S" -and (Get-StepKind "driver image: rdcunew.sys") -eq "S" -and (Get-StepKind "collect the images and write the manifest") -eq "S" -and (Get-StepKind "HOST SUITE: HID") -eq "S")

    # The log is one log for one process and for four, in the order of the steps.
    $names = @("one", "two", "three", "four", "five", "six", "seven")
    $kinds = @("P", "P", "P", "P", "P", "P", "P")
    $specs = @(
        (New-Spec 900 0 @("one a", "one b")), (New-Spec 100 0 @("two a")), (New-Spec 300 0 @()),
        (New-Spec 50 0 @("four a")), (New-Spec 700 0 @("five a", "five b", "five c")), (New-Spec 10 0 @("six a")),
        (New-Spec 400 0 @("seven a"))
    )
    $dir1 = New-Case "log1"
    $dir4 = New-Case "log4"
    $r1 = Invoke-Run $names $specs $kinds 1 $dir1
    $r4 = Invoke-Run $names $specs $kinds $W $dir4
    $expected = @()
    for ($i = 0; $i -lt 7; $i++) {
        $expected += ""
        $expected += ("=== step {0} of 7: {1}" -f ($i + 1), $names[$i])
        foreach ($l in @($specs[$i].Out)) { $expected += $l }
    }
    Report "the results are 0 with one process and with the allowed workers" ($r1.Result -eq 0 -and $r4.Result -eq 0)
    Report "one process gives the literal log" (($r1.Lines -join "`n") -eq ($expected -join "`n"))
    Report "the allowed workers give the literal log, though step 2 ends before step 1 (when two workers are allowed)" (($r4.Lines -join "`n") -eq ($expected -join "`n") -and ($W -lt 2 -or (Get-Stamps $dir4 2).End -lt (Get-Stamps $dir4 1).End))

    # The first failing step in the order of the steps ends the run.
    $dir = New-Case "fail"
    $m4 = Join-Path $dir "m4"; $m5 = Join-Path $dir "m5"; $m6 = Join-Path $dir "m6"
    $specs = @(
        (New-Spec 50 0 @("a")), (New-Spec 1200 0 @("b")), (New-Spec 100 7 @("c bad")),
        (New-Spec 4000 0 @("d") @() $m4), (New-Spec 4000 0 @("e") @() $m5), (New-Spec 4000 0 @("f") @() $m6)
    )
    $r = Invoke-Run @("a", "b", "c", "d", "e", "f") $specs @("P", "P", "P", "P", "P", "P") $W $dir
    $want = @("", "=== step 1 of 6: a", "a", "", "=== step 2 of 6: b", "b", "", "=== step 3 of 6: c", "c bad", "=== step 3 FAILED: c (exit 7); the build stops here")
    Report "a failing step gives its number and the log ends at its failure line" ($r.Result -eq 3 -and ($r.Lines -join "`n") -eq ($want -join "`n"))
    Start-Sleep -Milliseconds 4500
    Report "the steps still running at the failure are stopped" (-not (Test-Path -LiteralPath $m4) -and -not (Test-Path -LiteralPath $m5) -and -not (Test-Path -LiteralPath $m6))

    # A slower earlier failure wins over a faster later one.
    $dir = New-Case "twofail"
    $specs = @((New-Spec 50 0 @("a")), (New-Spec 1200 5 @("b bad")), (New-Spec 10 9 @("c bad")), (New-Spec 10 0 @("d")))
    $r = Invoke-Run @("a", "b", "c", "d") $specs @("P", "P", "P", "P") $W $dir
    Report "the first failure of the order is the one reported" ($r.Result -eq 2 -and ($r.Lines -join "`n") -notmatch "step 3 of" -and $r.Lines[$r.Lines.Count - 1] -match "step 2 FAILED: b \(exit 5\)")

    # Serial steps wait, parallel steps overlap (by the times the programs noted).
    $dir = New-Case "barrier"
    $specs = @(
        (New-Spec 300 0), (New-Spec 900 0), (New-Spec 600 0), (New-Spec 300 0), (New-Spec 200 0), (New-Spec 200 0), (New-Spec 100 0)
    )
    $r = Invoke-Run @("s1", "p2", "p3", "s4", "p5", "p6", "s7") $specs @("S", "P", "P", "S", "P", "P", "S") $W $dir
    $t = 1..7 | ForEach-Object { Get-Stamps $dir $_ }
    Report "a parallel step starts after the serial step before it ended; a serial step after every step before it" ($r.Result -eq 0 -and $t[1].Start -ge $t[0].End -and $t[2].Start -ge $t[0].End -and $t[3].Start -ge $t[1].End -and $t[3].Start -ge $t[2].End -and $t[4].Start -ge $t[3].End -and $t[5].Start -ge $t[3].End -and $t[6].Start -ge $t[4].End -and $t[6].Start -ge $t[5].End)

    # At most N at once.
    $dir = New-Case "cap"
    $specs = 1..8 | ForEach-Object { New-Spec 700 0 }
    $r = Invoke-Run (1..8 | ForEach-Object { "s$_" }) $specs (1..8 | ForEach-Object { "P" }) $W $dir
    $t = 1..8 | ForEach-Object { Get-Stamps $dir $_ }
    $most = 0
    foreach ($x in $t) { $n = @($t | Where-Object { $_.Start -le $x.Start -and $_.End -gt $x.Start }).Count; if ($n -gt $most) { $most = $n } }
    Report "no more than the allowed $W steps ran at once (peak measured from the programs' own start and end times: $most)" ($r.Result -eq 0 -and $most -le $W -and $most -ge [Math]::Min(2, $W))

    # The step started first is written in its place.
    $dir = New-Case "weight"
    $specs = @((New-Spec 100 0 @("a")), (New-Spec 100 0 @("b")), (New-Spec 100 0 @("c")))
    $r = Invoke-Run @("a", "b", "c") $specs @("P", "P", "P") 1 $dir @(0, 0, 9)
    $t = 1..3 | ForEach-Object { Get-Stamps $dir $_ }
    $order = (@($r.Lines | Where-Object { $_ -like "=== step*" }) -join "|")
    Report "the heavier step starts first and the log keeps the order" ($t[2].Start -lt $t[0].Start -and $t[0].Start -lt $t[1].Start -and $order -eq "=== step 1 of 3: a|=== step 2 of 3: b|=== step 3 of 3: c")

    # Arguments and environment reach the program as given.
    $dir = New-Case "args"
    $echo = Join-Path $dir "echo args.ps1"
    [System.IO.File]::WriteAllText($echo, "foreach (`$a in `$args) { [Console]::Out.WriteLine('[' + `$a + ']') }`r`n[Console]::Out.WriteLine('env=' + `$env:RDCU_STEP_TEST + ';tmp=' + `$env:TMP)`r`n", (New-Object System.Text.ASCIIEncoding))
    $odd = @("a b", "%TEMP%", "c\", "d e\", 'say "hi"', "", "x%PATH%y")
    $argsCmd = {
        param([int]$n, [string]$log)
        return @{ Exe = $ps; Args = @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $echo) + $odd; Env = @{ RDCU_STEP_TEST = "v%TEMP%1"; TMP = (Join-Path $dir "tmp %x") } }
    }.GetNewClosure()
    $out = @(Invoke-StepsParallel -Names @("echo") -Deps (Get-StepDeps @("P")) -Jobs 1 -Command $argsCmd -WorkDir (Join-Path $dir "work") 6>&1 | ForEach-Object { "$_" })
    $wantArgs = @("", "=== step 1 of 1: echo") + @($odd | ForEach-Object { "[$_]" }) + @(("env=v%TEMP%1;tmp=" + (Join-Path $dir "tmp %x")), "0")
    Report "spaces, percent signs, quotes, an empty argument and trailing backslashes reach the program as given, with its own environment" (($out -join "`n") -eq ($wantArgs -join "`n"))

    # The registry gives the host build number independently of the launch result.
    $hostBuild = (Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion').CurrentBuildNumber
    $supportsJobList = [int]$hostBuild -ge 10240
    $jobListFaults = [ordered]@{
        UpdateInvalid = @{ Seam = "JobListError"; Code = 87; Call = "UpdateProcThreadAttribute (job list)" }
        UpdateDenied = @{ Seam = "JobListError"; Code = 5; Call = "UpdateProcThreadAttribute (job list)" }
        InitInvalid = @{ Seam = "JobListInitError"; Code = 87; Call = "InitializeProcThreadAttributeList" }
        CreateInvalid = @{ Seam = "JobListCreateError"; Code = 87; Call = "CreateProcess * (job list)" }
        CreateUnsupported = @{ Seam = "JobListCreateError"; Code = 50; Call = "CreateProcess * (job list)" }
    }
    $faults = @("Assign", "Resume", "ResumeAndSuspendedTerminate", "Terminate", "Accounting", "Launch", "LaunchAndAccounting")
    if ($supportsJobList) { $faults += @($jobListFaults.Keys) }

    # Exercise errors before and after a process is allowed to run. The native
    # handles are checked after the scheduler returns or throws.
    foreach ($fault in $faults) {
        $faultDir = New-Case "fault-$fault"
        $faultWork = Join-Path $faultDir "work"
        $started = Join-Path $faultDir "started"
        $script:faultHandles = @{ Job = [IntPtr]::Zero; Process = [IntPtr]::Zero; Id = 0; Worker = $null; Closed = @{} }
        [RdcuJob]::HandleClosed = [Action[IntPtr, bool]]{
            param($handle, $closed)
            $script:faultHandles.Closed[$handle] = $closed
        }
        $script:StepschedJobCreated = { param($job) $script:faultHandles.Job = $job }
        $script:StepschedProcessStarted = [Action[IntPtr, int]]{
            param($process, $id)
            $script:faultHandles.Process = $process
            $script:faultHandles.Id = $id
            # Hold this process object so a reused PID cannot look like a surviving worker.
            $worker = [Diagnostics.Process]::GetProcessById($id)
            $null = $worker.Handle
            $script:faultHandles.Worker = $worker
        }
        $jobListFault = $jobListFaults[$fault]
        $script:StepschedFault = switch ($fault) {
            "LaunchAndAccounting" { @{ Accounting = $true } }
            "ResumeAndSuspendedTerminate" { @{ Resume = $true; SuspendedTerminate = $true } }
            default {
                if ($null -ne $jobListFault) {
                    @{ $jobListFault.Seam = $jobListFault.Code }
                } else {
                    @{ $fault = $true }
                }
            }
        }
        $command = New-StubCommand @((New-Spec 0 0 @("ran") @() $started)) $faultDir
        if ($fault -like "Launch*") { $command = { @{ Exe = (Join-Path $faultDir "missing.exe"); Args = @() } } }
        $caught = $null
        try {
            $null = Invoke-StepsParallel -Names @("fault") -Deps (Get-StepDeps @("P")) -Jobs 1 -Command $command -WorkDir $faultWork 6>&1
        } catch { $caught = $_.Exception }
        finally {
            $script:StepschedFault = @{}
            $script:StepschedJobCreated = $null
            $script:StepschedProcessStarted = $null
            [RdcuJob]::HandleClosed = $null
        }
        $message = if ($null -ne $caught) { $caught.Message } else { "" }
        $jobClosed = $script:faultHandles.Closed[$script:faultHandles.Job]
        if ($null -ne $jobListFault) {
            $native = if ($null -ne $caught) { $caught.GetBaseException() }
            Report "$fault preserves the native error, creates no worker, and closes the job" (
                $native -is [ComponentModel.Win32Exception] -and $native.NativeErrorCode -eq $jobListFault.Code -and
                $native.Message -like $jobListFault.Call -and $jobClosed -and $script:faultHandles.Id -eq 0 -and
                -not (Test-Path -LiteralPath $faultWork) -and -not (Test-Path -LiteralPath $started))
            continue
        }
        $processClosed = $false
        $worker = $script:faultHandles.Worker
        if ($null -ne $worker) {
            try {
                $processClosed = $worker.WaitForExit(5000) -and $script:faultHandles.Closed[$script:faultHandles.Process]
            } finally { $worker.Dispose() }
        }
        $keep = $fault -in @("ResumeAndSuspendedTerminate", "Terminate", "Accounting", "LaunchAndAccounting")
        if ($fault -eq "ResumeAndSuspendedTerminate") {
            $cause = $caught
            while ($null -ne $cause -and $cause -isnot [RdcuJob+SuspendedProcessException]) { $cause = $cause.InnerException }
            Report "unconfirmed suspended-process termination preserves the original ResumeThread exception and closes all handles" (
                $message -like "*Could not confirm termination of suspended process*" -and $message -like "*ResumeThread*" -and
                $null -ne $cause -and $cause.InnerException -is [ComponentModel.Win32Exception] -and
                $cause.InnerException.NativeErrorCode -eq 5 -and $cause.InnerException.Message -eq "ResumeThread" -and
                $jobClosed -and $processClosed -and $script:faultHandles.Closed.Count -eq 5 -and
                ($script:faultHandles.Closed.Values -notcontains $false))
        }
        $runs = $fault -in @("Terminate", "Accounting")
        $expectedError = switch ($fault) {
            "Assign" { "AssignProcessToJobObject" }
            "Resume" { "ResumeThread" }
            "Launch" { "CreateProcess" }
            default { "Step teardown could not be confirmed" }
        }
        if (-not ($message -like "*$expectedError*" -and $jobClosed -and ($processClosed -or $fault -like "Launch*"))) {
            Write-Host "  error: $message; job closed: $jobClosed; process closed and gone: $processClosed"
        }
        Report "$fault failure is reported, scratch retention follows the drain result, and no process or job handle leaks" (
            $message -like "*$expectedError*" -and $jobClosed -and
            ($fault -ne "LaunchAndAccounting" -or $message -like "*CreateProcess*") -and
            $(if ($fault -like "Launch*") { $script:faultHandles.Process -eq [IntPtr]::Zero } else { $processClosed }) -and
            (Test-Path -LiteralPath $faultWork) -eq $keep -and (Test-Path -LiteralPath $started) -eq $runs)
    }

    # Each fixture has one parallel step, so it fits even the one-worker allowance.
    $faultFixtureDir = New-Case "build-fault"
    $faultFixture = Join-Path $faultFixtureDir "fault.ps1"
    $fixtureBody = @'
if ($RunStep -eq 0) {
    __INJECT__
    Set-Variable -Scope 1 -Name StepschedJobCreated -Value {
        [IO.File]::WriteAllText('__SCRATCH_FILE__', (Join-Path $env:TMP "sched"))
    }
}
@{ Name = "fx teardown"; Kind = "P"; Run = { Write-Host "step passed"; return 0 } }
'@
    $buildFaults = @("Assign", "ResumeAndSuspendedTerminate", "Terminate", "Accounting", "Launch", "LaunchAndAccounting")
    if ($supportsJobList) { $buildFaults += "UpdateInvalid" }
    foreach ($fault in $buildFaults) {
        $scratchFile = Join-Path $faultFixtureDir "$fault.txt"
        $injection = if ($fault -like "Launch*") {
            $setExe = 'Set-Variable -Scope 1 -Name PS -Value (Join-Path $PSScriptRoot "missing.exe")'
            if ($fault -eq "LaunchAndAccounting") { $setExe + '; $StepschedFault["Accounting"] = $true' } else { $setExe }
        } elseif ($fault -eq "ResumeAndSuspendedTerminate") {
            '$StepschedFault["Resume"] = $true; $StepschedFault["SuspendedTerminate"] = $true'
        } elseif ($fault -eq "UpdateInvalid") {
            '$StepschedFault["JobListError"] = 87'
        } else {
            '$StepschedFault["{0}"] = $true' -f $fault
        }
        [IO.File]::WriteAllText($faultFixture, $fixtureBody.Replace('__INJECT__', $injection).Replace('__SCRATCH_FILE__', $scratchFile))
        $faultBuild = Invoke-Build $faultFixture 2
        $faultText = $faultBuild.Lines -join "\n"
        $faultScratch = if ([IO.File]::Exists($scratchFile)) { [IO.File]::ReadAllText($scratchFile) } else { "" }
        $keep = $fault -in @("ResumeAndSuspendedTerminate", "Terminate", "Accounting", "LaunchAndAccounting")
        $expectedError = switch ($fault) {
            "Assign" { "AssignProcessToJobObject" }
            "Launch" { "CreateProcess" }
            "UpdateInvalid" { "UpdateProcThreadAttribute (job list)" }
            default { "Step teardown could not be confirmed" }
        }
        Report "build.ps1 exits 1 after $fault failure and keeps scratch only when teardown is unconfirmed" (
            $faultBuild.Code -eq 1 -and $faultText -like "*$expectedError*" -and $faultText -notlike "*BUILD OK*" -and
            ($fault -ne "LaunchAndAccounting" -or $faultText -like "*CreateProcess*") -and
            ($fault -ne "ResumeAndSuspendedTerminate" -or
                ($faultText -like "*Could not confirm termination of suspended process*" -and $faultText -like "*ResumeThread*")) -and
            ($faultText -like "*step passed*") -eq ($fault -in @("Terminate", "Accounting")) -and $faultScratch -and [IO.Directory]::Exists($faultScratch) -eq $keep)
        if ($keep -and [IO.Directory]::Exists($faultScratch)) {
            [IO.File]::Delete((Join-Path $faultScratch "step-1.log"))
            [IO.Directory]::Delete($faultScratch)
        }
    }

    # Ctrl+C: the scheduler's host is stopped and stays alive; the programs end.
    $dir = New-Case "stop"
    $pidFile = Join-Path $dir "workers.txt"
    $stopAllowance = [Math]::Min(2, $W)
    $stopScript = Get-StopScript (Join-Path $dir "work") $pidFile $stopAllowance
    $rs = [powershell]::Create()
    [void]$rs.AddScript(". '$(Join-Path $PSScriptRoot "stepsched.ps1")'`r`n" + $stopScript)
    $handle = $rs.BeginInvoke()
    $pings = @()
    for ($k = 0; $k -lt 100; $k++) {
        Start-Sleep -Milliseconds 200
        $pings = @(Get-Sleepers $pidFile)
        if ($pings.Count -ge $stopAllowance) { break }
    }
    if ($pings.Count -ne $stopAllowance) { $rs.Streams.Error | ForEach-Object { Write-Host "  stop fixture: $_" } }
    Report "the stop fixture starts its granted $stopAllowance workers" ($pings.Count -eq $stopAllowance)
    $sleepers = @(Get-SleeperHandles $pings)
    $rs.Stop()
    # Stop returns before the scheduler's cleanup has run; wait for it, as long as a loaded machine needs.
    $left = @()
    for ($k = 0; $k -lt 600; $k++) {
        $left = @(Get-Sleepers $pidFile)
        if ($left.Count -eq 0 -and -not (Test-Path -LiteralPath (Join-Path $dir "work"))) { break }
        Start-Sleep -Milliseconds 100
    }
    foreach ($p in $left) { try { Stop-Process -Id $p.Id -Force } catch { } }
    Write-Host ("  (programs left: {0}; scheduler folder left: {1}; host state: {2})" -f $left.Count, (Test-Path -LiteralPath (Join-Path $dir "work")), $rs.InvocationStateInfo.State)
    Report "the programs of the steps are ended and waited for when the scheduler is stopped, and the host lives" ($left.Count -eq 0 -and -not (Test-Path -LiteralPath (Join-Path $dir "work")))
    $rs.Dispose()
    Add-SleeperLifetimes $sleepers

    # The host's process killed: the job ends the programs.
    $dir = New-Case "orphan"
    $pidFile = Join-Path $dir "workers.txt"
    $driver = Join-Path $dir "drive r.ps1"
    $driverText = "`$ErrorActionPreference = 'Stop'`r`n. '$(Join-Path $PSScriptRoot "stepsched.ps1")'`r`n" + (Get-StopScript (Join-Path $dir "work2") $pidFile $stopAllowance)
    [System.IO.File]::WriteAllText($driver, $driverText, (New-Object System.Text.ASCIIEncoding))
    $sched = Start-Process -FilePath $ps -ArgumentList @("-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", ('"' + $driver + '"')) -PassThru -WindowStyle Hidden
    $null = $sched.Handle
    $pings = @()
    for ($k = 0; $k -lt 100; $k++) {
        Start-Sleep -Milliseconds 200
        $pings = @(Get-Sleepers $pidFile)
        if ($pings.Count -ge $stopAllowance) { break }
    }
    $sleepers = @(Get-SleeperHandles $pings)
    try { $sched.Kill() } catch { }
    if (-not $sched.WaitForExit(5000)) { throw "Scheduler fixture did not end within 5 s of termination" }
    $sched.Dispose()
    $left = @()
    for ($k = 0; $k -lt 300; $k++) { Start-Sleep -Milliseconds 200; $left = @(Get-Sleepers $pidFile); if ($left.Count -eq 0) { break } }
    foreach ($p in $left) { try { Stop-Process -Id $p.Id -Force } catch { } }
    Report "the programs of the steps end when the scheduler's process is killed" ($pings.Count -eq $stopAllowance -and $left.Count -eq 0)
    Add-SleeperLifetimes $sleepers

    # The fallback also has to assign successfully and let a worker run.
    $dir = New-Case "forced-assign"
    $script:StepschedFault["ForceAssign"] = $true
    try {
        $assigned = Invoke-Run @("fallback") @((New-Spec 0 0 @("assigned"))) @("P") 1 $dir
        Report "a forced fallback assigns and resumes a worker" (
            [RdcuJob]::LastLaunchMode -ceq "assign" -and $assigned.Result -eq 0 -and $assigned.Lines -ccontains "assigned")
    } finally { $script:StepschedFault.Remove("ForceAssign") }

    if ($supportsJobList) {
        foreach ($seam in @("JobListError", "JobListInitError")) {
            $dir = New-Case "unsupported-$seam"
            $script:StepschedFault[$seam] = 50
            try {
                $assigned = Invoke-Run @("fallback") @((New-Spec 0 0 @("assigned"))) @("P") 1 $dir
                Report "$seam error 50 falls back to separate assignment and runs the worker" (
                    [RdcuJob]::LastLaunchMode -ceq "assign" -and $assigned.Result -eq 0 -and $assigned.Lines -ccontains "assigned")
            } finally { $script:StepschedFault.Remove($seam) }
        }
    }

    # Stop a real fixture build while its worker is still suspended.
    $launchModes = @("assign")
    if ($supportsJobList) { $launchModes = @("joblist", "assign") }
    foreach ($mode in $launchModes) {
        $dir = New-Case "before-resume-$mode"
        $marker = Join-Path $dir "ready.txt"
        $reportPath = Join-Path $dir "build.txt"
        $fixture = Join-Path $dir "suspend.ps1"
        $fixtureText = @'
if ($RunStep -eq 0) {
    $StepschedFault["ForceAssign"] = __FORCE__
    Set-Variable -Scope 1 -Name StepschedAfterCreate -Value {
        param($workerId)
        $mode = [RdcuJob]::LastLaunchMode
        Write-Host "launch mode: $mode"
        [IO.File]::WriteAllText('__MARKER__.tmp', "$workerId $mode")
        [IO.File]::Move('__MARKER__.tmp', '__MARKER__')
        Start-Sleep -Seconds 600
    }
}
@{ Name = "fx suspended"; Kind = "P"; Run = { return 0 } }
'@
        $force = if ($mode -eq "assign") { '$true' } else { '$false' }
        [IO.File]::WriteAllText($fixture, $fixtureText.Replace('__MARKER__', $marker.Replace("'", "''")).Replace('__FORCE__', $force))
        $sched = Start-Process -FilePath $ps -ArgumentList @("-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass",
            "-File", ('"' + $build + '"'), "-StepsFile", ('"' + $fixture + '"'), "-Jobs", "2") -PassThru -WindowStyle Hidden -RedirectStandardOutput $reportPath
        $worker = $null
        try {
            $clock = [Diagnostics.Stopwatch]::StartNew()
            while (-not [IO.File]::Exists($marker) -and -not $sched.HasExited -and $clock.Elapsed.TotalSeconds -lt 20) {
                Start-Sleep -Milliseconds 50
            }
            $actualMode = ""
            if ([IO.File]::Exists($marker)) {
                $workerId, $actualMode = [IO.File]::ReadAllText($marker) -split ' '
                $worker = Get-Process -Id ([int]$workerId) -ErrorAction SilentlyContinue
                if ($null -ne $worker) { $null = $worker.Handle; $null = $worker.StartTime }
            }
            $wasSuspended = $null -ne $worker -and -not $worker.HasExited -and -not $sched.HasExited
            if (-not $sched.HasExited) { Stop-Process -InputObject $sched -Force }
            $schedulerExited = $sched.WaitForExit(5000)
            # The pre-assignment worker can still hold the inherited report handle.
            $reportStream = [IO.File]::Open($reportPath, [IO.FileMode]::Open, [IO.FileAccess]::Read, [IO.FileShare]::ReadWrite)
            $reader = New-Object IO.StreamReader($reportStream)
            try { $reportedMode = $actualMode -ceq $mode -and $reader.ReadToEnd() -like "*launch mode: $mode*" }
            finally { $reader.Dispose() }
            if ($mode -eq "joblist") {
                Report "job-list launch is reported and the suspended worker exits when the scheduler is killed before resume" (
                    $reportedMode -and $wasSuspended -and $schedulerExited -and $worker.WaitForExit(5000))
            } else {
                # Killing the scheduler between create and assign is the known
                # limit of the fallback. Check its report and clean up ourselves.
                Report "the forced fallback reports assign before assignment" ($reportedMode -and $wasSuspended -and $schedulerExited)
            }
        } finally {
            if (-not $sched.HasExited) { Stop-Process -InputObject $sched -Force }
            $sched.Dispose()
            if ($null -ne $worker) {
                if (-not $worker.HasExited) { Stop-Process -InputObject $worker -Force }
                if ($worker.WaitForExit(5000)) { Add-SleeperLifetimes @($worker) } else { $worker.Dispose() }
            }
        }
    }

    # The real build.ps1, -RunStep path, on a fixture of compiler-free steps.
    $dir = New-Case "fixture"
    $env:RDCU_FIXTURE_DIR = $dir
    $accent = [string][char]0xE9
    $fixA = Join-Path $dir "fix-a.ps1"
    $fixText = @'
@(
    @{ Name = "fx one"; Kind = "P"; Run = { Write-Host "one a"; Write-Host ("caf" + [char]0xE9); return 0 } },
    @{ Name = "fx two"; Kind = "P"; Run = { return (Invoke-Native $PS @("-NoProfile", "-Command", "[Console]::Error.WriteLine('on stderr'); exit 0")) } },
    @{ Name = "fx three"; Kind = "P"; Run = { Write-Host "three bad"; return 3 } },
    @{ Name = "fx four"; Kind = "P"; Run = { Write-Host "four must not be written"; return 0 } }
)
'@
    [System.IO.File]::WriteAllText($fixA, $fixText, (New-Object System.Text.ASCIIEncoding))
    $j1 = Invoke-Build $fixA 1
    $j4 = Invoke-Build $fixA $W
    $wantA = @("", "=== step 1 of 4: fx one", "one a", ("caf" + $accent), "", "=== step 2 of 4: fx two", "on stderr", "", "=== step 3 of 4: fx three", "three bad", "=== step 3 FAILED: fx three (exit 3); the build stops here", "", "BUILD FAILED at step 3 of 4")
    if (-not ($j1.Code -eq 1 -and ($j1.Lines -join "`n") -eq ($wantA -join "`n"))) { Write-Host ("  (exit {0}; got: {1}; want: {2})" -f $j1.Code, ($j1.Lines -join " | "), ($wantA -join " | ")) }
    Report "-Jobs 1 gives the literal log (the non-ASCII line as it is) and exit 1" ($j1.Code -eq 1 -and ($j1.Lines -join "`n") -eq ($wantA -join "`n"))
    Report "-Jobs $W gives the literal log and exit 1, the same as -Jobs 1" ($j4.Code -eq 1 -and ($j4.Lines -join "`n") -eq ($wantA -join "`n"))

    $fixB = Join-Path $dir "fix-b.ps1"
    $stepText = @'
function New-FxStep($name, $kind, $waitFor, $needDone) {
    return @{ Name = "fx $name"; Kind = $kind; Run = {
        $d = $env:RDCU_FIXTURE_DIR
        Add-Content -LiteralPath "$d\$name.starts" -Value $name
        Set-Content -LiteralPath "$d\$name.env" -Value "$($env:TMP)|$($env:TEMP)"
        Set-Content -LiteralPath "$d\$name.start" -Value x
        Set-Content -LiteralPath "$d\$name.t0" -Value ([DateTime]::UtcNow.Ticks)
        foreach ($m in $needDone) { if (-not (Test-Path -LiteralPath "$d\$m.done")) { Write-Host "$name ran before $m ended"; return 8 } }
        foreach ($m in $waitFor) {
            for ($i = 0; $i -lt 900 -and -not (Test-Path -LiteralPath "$d\$m.start"); $i++) { Start-Sleep -Milliseconds 100 }
            if (-not (Test-Path -LiteralPath "$d\$m.start")) { Write-Host "${name}: $m never started"; return 9 }
        }
        Set-Content -LiteralPath "$d\$name.done" -Value x
        Set-Content -LiteralPath "$d\$name.t1" -Value ([DateTime]::UtcNow.Ticks)
        Write-Host "$name ok"
        return 0
    }.GetNewClosure() }
}
'@
    $fixBText = $stepText + "`r`n@(`r`n    (New-FxStep 'a' 'P' @('b') @()),`r`n    (New-FxStep 'b' 'P' @('a') @()),`r`n    (New-FxStep 'c' 'S' @() @('a', 'b')),`r`n    (New-FxStep 'd' 'P' @('e') @('c')),`r`n    (New-FxStep 'e' 'P' @('d') @('c'))`r`n)`r`n"
    [System.IO.File]::WriteAllText($fixB, $fixBText, (New-Object System.Text.ASCIIEncoding))
    if ($W -ge 2) {
        $jb = Invoke-Build $fixB $W
        $wantB = @("", "=== step 1 of 5: fx a", "a ok", "", "=== step 2 of 5: fx b", "b ok", "", "=== step 3 of 5: fx c", "c ok", "", "=== step 4 of 5: fx d", "d ok", "", "=== step 5 of 5: fx e", "e ok", "", "BUILD OK: 5 steps")
        Report "steps overlap (each waits for the other's marker), serial steps wait, and the log is the literal one" ($jb.Code -eq 0 -and ($jb.Lines -join "`n") -eq ($wantB -join "`n"))
        $starts = @("a", "b", "c", "d", "e" | ForEach-Object { @(Get-Content -LiteralPath (Join-Path $dir "$_.starts")).Count })
        Report "each step started once" (($starts -join ",") -eq "1,1,1,1,1")
        $tmps = @("a", "b", "d", "e" | ForEach-Object { (Get-Content -LiteralPath (Join-Path $dir "$_.env")) })
        $mine = $env:TMP
        $okEnv = $true
        foreach ($e in $tmps) {
            $p = $e -split "\|"
            if ($p[0] -ne $p[1] -or
                -not $p[0].StartsWith((Join-Path $dir "build-tmp\"), [StringComparison]::OrdinalIgnoreCase) -or
                $p[0] -notmatch '[\\/]build-tmp[\\/][0-9a-f]{32}[\\/]s\d+$' -or $p[0] -eq $mine) { $okEnv = $false }
        }
        Report "each step that runs as a process has its own TMP and TEMP, equal, in the build's scratch folder" ($okEnv -and @($tmps | Sort-Object -Unique).Count -eq 4)
        $iv = @("a", "b", "c", "d", "e" | ForEach-Object { @{ T0 = [int64](Get-Content -LiteralPath (Join-Path $dir "$_.t0")); T1 = [int64](Get-Content -LiteralPath (Join-Path $dir "$_.t1")) } })
        $peak = 0
        foreach ($x in $iv) { $n = @($iv | Where-Object { $_.T0 -le $x.T0 -and $_.T1 -ge $x.T0 }).Count; if ($n -gt $peak) { $peak = $n } }
        Report "the fixture's steps never ran more than the allowed $W at once (peak measured from their own start and end times: $peak)" ($peak -le $W -and $peak -ge 2)
    } else {
        Report "overlap cases skipped: one worker allowed" $true
    }

    # An error a step does not catch ends the build as it ends one step after another.
    $fixC = Join-Path $dir "fix-c.ps1"
    $fixCText = @'
@(
    @{ Name = "fx fine"; Kind = "P"; Run = { Write-Host "fine"; return 0 } },
    @{ Name = "fx throws"; Kind = "P"; Run = { Write-Host "partial"; throw "planted terminating error"; return 0 } },
    @{ Name = "fx later"; Kind = "P"; Run = { Write-Host "later must not be written"; return 0 } }
)
'@
    [System.IO.File]::WriteAllText($fixC, $fixCText, (New-Object System.Text.ASCIIEncoding))
    $c1 = Invoke-Build $fixC 1
    $c4 = Invoke-Build $fixC $W
    foreach ($pair in @(@("-Jobs 1", $c1), @("-Jobs $W", $c4))) {
        $r = $pair[1]; $text = $r.Lines -join "`n"
        Report "$($pair[0]): an uncaught error ends the build with exit 1, after the step's lines, with its text and no failure line" ($r.Code -eq 1 -and $text -match "(?s)=== step 2 of 3: fx throws\npartial" -and $text -match "planted terminating error" -and $text -notmatch "FAILED" -and $text -notmatch "BUILD OK" -and $text -notmatch "later must not")
    }
    # A serial step that throws runs in the build's own process, as it does one step after another.
    $fixC2 = Join-Path $dir "fix-c2.ps1"
    [System.IO.File]::WriteAllText($fixC2, $fixCText.Replace('Name = "fx throws"; Kind = "P"', 'Name = "fx throws"; Kind = "S"'), (New-Object System.Text.ASCIIEncoding))
    foreach ($jobs in @(1, $W)) {
        $r = Invoke-Build $fixC2 $jobs
        $text = $r.Lines -join "`n"
        Report "-Jobs ${jobs}: an error a serial step throws ends the build with exit 1, after the step's lines, with its text and no failure line" ($r.Code -eq 1 -and $text -match "(?s)=== step 2 of 3: fx throws\npartial" -and $text -match "planted terminating error" -and $text -notmatch "FAILED" -and $text -notmatch "later must not")
    }

    # An exited step program with a live descendant: the step has not ended until the descendant has, and is ended after ten seconds.
    $fixD = Join-Path $dir "fix-d.ps1"
    $pidFileD = Join-Path $dir "descendant.txt"
    $fixDText = @'
@(
    @{ Name = "fx leaves"; Kind = "P"; Run = { $p = Start-Process -FilePath (Join-Path $env:SystemRoot "System32\PING.EXE") -ArgumentList "-n", "700", "127.0.0.1" -PassThru -WindowStyle Hidden; Set-Content -LiteralPath (Join-Path $env:RDCU_FIXTURE_DIR "descendant.txt") -Value $p.Id; Write-Host "wrapper done"; return 0 } },
    @{ Name = "fx other"; Kind = "P"; Run = { Write-Host "other"; return 0 } }
)
'@
    [System.IO.File]::WriteAllText($fixD, $fixDText, (New-Object System.Text.ASCIIEncoding))
    if ($W -ge 2) {
        $jd = Invoke-Build $fixD $W
        $wantD = @("", "=== step 1 of 2: fx leaves", "wrapper done", "", "=== step 2 of 2: fx other", "other", "", "BUILD OK: 2 steps")
        $stillD = @(Get-Sleepers $pidFileD)
        foreach ($x in $stillD) { try { Stop-Process -Id $x.Id -Force } catch { } }
        if (-not ($jd.Code -eq 0 -and ($jd.Lines -join "`n") -eq ($wantD -join "`n") -and $stillD.Count -eq 0)) { Write-Host ("  (exit {0}; still running {1}; log: {2})" -f $jd.Code, $stillD.Count, ($jd.Lines -join " | ")) }
        Report "a program a step left running is ended with the step, and the log is the literal one" ($jd.Code -eq 0 -and ($jd.Lines -join "`n") -eq ($wantD -join "`n") -and $stillD.Count -eq 0)
    } else {
        Report "leftover-program case skipped: a build one step after another does not end what a step left" $true
    }

    # Merge the outer build's stdout and stderr at the handle as well, so
    # the test observes the serial log before any PowerShell stream conversion.
    $fixE = Join-Path $dir "fix-e.ps1"
    [IO.File]::WriteAllText($fixE, @'
@{ Name = "fx streams"; Kind = "P"; Run = {
    $e = [char]0xE9
    Write-Warning ("out 1 " + $e)
    [Console]::Out.WriteLine("out 2 " + $e)
    Write-Host ("out 3 " + $e)
    [Console]::Error.WriteLine("out 4 " + $e)
    Write-Host ("out 5`rinside`nout 6`r`n`r`nout 8 " + $e)
    # Give serial Python the same encoding that workers must set themselves.
    if ($RunStep -eq 0) {
        $env:PYTHONIOENCODING = "utf-8"
        $env:PYTHONUTF8 = "1"
    }
    $pythonChild = Join-Path $env:RDCU_FIXTURE_DIR "native-output.py"
    $python = if ($env:RDCU_PYTHON) { $env:RDCU_PYTHON } else { "python" }
    if ((Invoke-Native $python @("-B", $pythonChild)) -ne 0) { return 1 }

    $psChild = Join-Path $env:RDCU_FIXTURE_DIR "native-output.ps1"
    if ((Invoke-Native $PS @("-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $psChild)) -ne 0) { return 1 }

    # TYPE copies the OEM bytes regardless of cmd's active page. Restore the
    # serial console to UTF-8 before writing these lines to the outer log.
    $savedEncoding = [Console]::OutputEncoding
    try {
        if ($RunStep -eq 0) { [Console]::OutputEncoding = [Text.Encoding]::GetEncoding(437) }
        $oemLines = @(Invoke-Native $env:ComSpec @("/d", "/a", "/c", "type oem-out.txt & type oem-err.txt 1>&2") 6>&1)
    } finally { [Console]::OutputEncoding = $savedEncoding }
    $oemLines | Where-Object { $_ -isnot [int] } | ForEach-Object { Write-Host "$_" }
    return [int]$oemLines[-1]
} }
'@)
    [IO.File]::WriteAllText((Join-Path $dir "native-output.py"), @'
import sys
assert sys.flags.utf8_mode == 1
print("python stdout \u00e9", flush=True)
print("python stderr \u00e9", file=sys.stderr, flush=True)
'@)
    [IO.File]::WriteAllText((Join-Path $dir "native-output.ps1"), @'
[Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
[Console]::Out.WriteLine("powershell stdout " + [char]0xE9)
[Console]::Error.WriteLine("powershell stderr " + [char]0xE9)
'@)
    $oem = [Text.Encoding]::GetEncoding(437)
    [IO.File]::WriteAllBytes((Join-Path $dir "oem-out.txt"), $oem.GetBytes("cmd stdout $accent`r`n"))
    [IO.File]::WriteAllBytes((Join-Path $dir "oem-err.txt"), $oem.GetBytes("cmd stderr $accent`r`n"))
    Add-BuildFixtureTrace $fixE
    $streamsDriver = Join-Path $dir "capture.ps1"
    [IO.File]::WriteAllText($streamsDriver, @'
param($Build, $Fixture, [int]$Jobs)
[Console]::OutputEncoding = New-Object System.Text.UTF8Encoding($false)
$env:PYTHONIOENCODING = "ascii"
$env:PYTHONUTF8 = "0"
& $Build -StepsFile $Fixture -Jobs $Jobs
exit $LASTEXITCODE
'@)
    $wantStreams = @("WARNING: out 1 $accent", "out 2 $accent", "out 3 $accent", "out 4 $accent",
        "out 5`rinside", "out 6", "", "out 8 $accent") -join "`n"
    $streamJobs = @(1, $W | Select-Object -Unique)
    if ($W -eq 1) { $streamJobs += 2 }  # The fixture has just one worker even on the replay path.
    foreach ($jobs in $streamJobs) {
        $combined = Join-Path $dir "streams-$jobs.txt"
        $job = [RdcuJob]::Create()
        $process = [IntPtr]::Zero
        try {
            $arguments = @($ps, "-NoProfile", "-ExecutionPolicy", "Bypass", "-File", $streamsDriver, $build, $fixE, "$jobs")
            $line = ($arguments | ForEach-Object { ConvertTo-WinArgument $_ }) -join " "
            $process = [RdcuJob]::Start($job, $ps, $line, $dir, $null, $combined, $false, $false, $null, $false, $null)
            $clock = [Diagnostics.Stopwatch]::StartNew()
            while (-not [RdcuJob]::Exited($process) -and $clock.Elapsed.TotalSeconds -lt 30) { Start-Sleep -Milliseconds 50 }
            $code = [RdcuJob]::ExitCode($process)
        } finally {
            if ($process -ne [IntPtr]::Zero) { [void][RdcuJob]::CloseHandle($process) }
            [void][RdcuJob]::CloseHandle($job)
        }
        $streamLog = [IO.File]::ReadAllText($combined).Replace("`r`n", "`n")
        $wantStreamsLog = "`n=== step 1 of 1: fx streams`n$wantStreams`n`nBUILD OK: 1 steps`n"
        $nativeLines = @($streamLog -split "`n" | Where-Object { $_ -match '^(python|powershell|cmd) (stdout|stderr) ' })
        $mixedLog = $streamLog -creplace '(?m)^(python|powershell|cmd) (stdout|stderr) [^\n]*\n', ''
        if ($code -ne 0 -or $mixedLog -cne $wantStreamsLog) {
            Write-Host ("  captured: " + $streamLog.Replace("`n", "|").Replace("`r", "<CR>"))
        }
        Report "-Jobs $jobs preserves the exact mixed-stream order, non-ASCII text, LF, CR LF, blank lines and bare CR" (
            $code -eq 0 -and $mixedLog -ceq $wantStreamsLog)
        foreach ($tool in @("python", "powershell", "cmd")) {
            $char = if ($tool -eq "cmd" -and $jobs -gt 1) { [char]0xFFFD } else { $accent }
            $toolLines = @($nativeLines | Where-Object { $_ -clike "$tool *" })
            Report "-Jobs $jobs decodes $tool stdout and stderr as documented" (
                $toolLines.Count -eq 2 -and $toolLines -ccontains "$tool stdout $char" -and $toolLines -ccontains "$tool stderr $char")
        }
    }

    # Watcom changes folders for the compile. Give the suite a relative output
    # from a PowerShell location that differs from the process's own directory.
    $watcomCaller = New-Case "watcom-caller"
    $watcomProcessDir = New-Case "watcom-process"
    $savedProcessDir = [Environment]::CurrentDirectory
    Push-Location -LiteralPath $watcomCaller
    try {
        [Environment]::CurrentDirectory = $watcomProcessDir
        & (Join-Path $PSScriptRoot "test-cdrom.ps1") -Compiler ow -Out "relative-out"
        $watcomCode = $LASTEXITCODE
    } finally {
        Pop-Location
        [Environment]::CurrentDirectory = $savedProcessDir
    }
    $watcomOut = Join-Path $watcomCaller "relative-out\ow"
    Report "the Watcom CD/DVD suite builds and logs both images under the caller's relative output path" (
        $watcomCode -eq 0 -and
        [IO.File]::Exists((Join-Path $watcomOut "rdcucdtm.exe")) -and
        [IO.File]::Exists((Join-Path $watcomOut "rdcucdtm.build.log")) -and
        [IO.File]::Exists((Join-Path $watcomOut "rdcuomct.exe")) -and
        [IO.File]::Exists((Join-Path $watcomOut "rdcuomct.build.log")) -and
        -not [IO.Directory]::Exists((Join-Path $watcomProcessDir "relative-out")))

    # Paths given relative are made whole against where the caller is in PowerShell, which the process's own folder need not be.
    $pct = Join-Path $dir "pct%PATH%x"
    $sub = Join-Path $pct "sub"
    New-Item -ItemType Directory -Path $sub -Force | Out-Null
    $fixP = Join-Path $pct "fix-p.ps1"
    $fixPText = @'
@(
    @{ Name = "fx where"; Kind = "P"; Run = { Write-Host ("cwd=" + [Environment]::CurrentDirectory); Write-Host ("loc=" + (Get-Location).ProviderPath); Write-Host ("wdm=" + $WdmFreeDir); return 0 } }
)
'@
    [System.IO.File]::WriteAllText($fixP, $fixPText, (New-Object System.Text.ASCIIEncoding))
    Add-BuildFixtureTrace $fixP
    $drv = $sub.Substring(0, 2)
    $rootRel = $fixP.Substring(2)
    $driverP = Join-Path $pct "drive.ps1"
    [IO.File]::WriteAllText($driverP, @'
param([string]$Fix, [string]$Dir, [string]$Build, [string]$Remember)
if ($Remember) { Set-Location -LiteralPath $Remember }
Set-Location -LiteralPath $Dir
& $Build -StepsFile $Fix -StepTimes 'times.txt' -Jobs 2
exit $LASTEXITCODE
'@)
    foreach ($form in @(@("relative", "..\fix-p.ps1"), @("root-relative", $rootRel), @("drive-relative", ($drv + "..\fix-p.ps1")))) {
        Remove-Item -LiteralPath (Join-Path $sub "times.txt") -ErrorAction SilentlyContinue
        $old = $ErrorActionPreference; $ErrorActionPreference = "Continue"
        $lp = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $driverP -Fix $form[1] -Dir $sub -Build $build 2>&1 | ForEach-Object { "$_" })
        $lpCode = $LASTEXITCODE
        $ErrorActionPreference = $old
        Report "a $($form[0]) path, a percent sign in the folder's name and the caller's own location: the step runs where the caller is" ($lpCode -eq 0 -and $lp -contains "cwd=$sub" -and $lp -contains "loc=$sub" -and (Test-Path -LiteralPath (Join-Path $sub "times.txt")))
    }

    $otherDir = @($env:SystemRoot, $PSScriptRoot | Where-Object { $_.Substring(0, 2) -ine $drv }) | Select-Object -First 1
    if (-not $otherDir) {
        $otherDir = Get-PSDrive -PSProvider FileSystem | Where-Object { $_.Root -match '^[A-Za-z]:\\$' -and $_.Root.Substring(0, 2) -ine $drv } |
            Select-Object -First 1 -ExpandProperty Root
    }
    if ($otherDir) {
        # The step runs from the first drive; the fixture and the output file live on the remembered drive.
        $crossDriver = Join-Path $pct "cross.ps1"
        [IO.File]::WriteAllText($crossDriver, @'
param($Build, $Here, $Remember, $Drive)
Set-Location -LiteralPath $Remember
Set-Location -LiteralPath $Here
& $Build -StepsFile ($Drive + '..\fix-p.ps1') -StepTimes ($Drive + 'cross-times.txt') -WdmFreeDir $Drive -Jobs 2
exit $LASTEXITCODE
'@)
        $cross = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $crossDriver $build $otherDir $sub $drv)
        $crossCode = $LASTEXITCODE
        Report "drive-relative paths and a bare drive use the remembered location on the other drive" (
            $crossCode -eq 0 -and $cross -contains "cwd=$otherDir" -and $cross -contains "loc=$otherDir" -and $cross -contains "wdm=$sub" -and
            [IO.File]::Exists((Join-Path $sub "cross-times.txt")))
    } else {
        Write-Host "skipped: cross-drive fixture needs a second filesystem drive"
    }

    $repoRoot = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).ProviderPath
    $repoDrive = [IO.Path]::GetPathRoot($repoRoot)
    $crossHere = if ($drv -ine $repoDrive.Substring(0, 2)) { $sub } else { $otherDir }
    if ($crossHere) {
        $crossPaths = Join-Path $pct "cross-paths.ps1"
        [IO.File]::WriteAllText($crossPaths, @'
@(
    @{ Name = "fx setup git"; Kind = "S"; Run = {
        # Keep the Git probe in this worktree even if normalization fails.
        if ($WdmFreeDir -cne $env:RDCU_FIXTURE_WDM) {
            Write-Host "setup received $WdmFreeDir"
            return 1
        }
        $top = & git -C $WdmFreeDir rev-parse --show-toplevel
        $code = $LASTEXITCODE
        Write-Host ("git=" + $top.Replace('/', '\'))
        return $code
    } },
    @{ Name = "fx paths"; Kind = "P"; Run = {
        Write-Host "wdm=$WdmFreeDir"
        Write-Host "winwdm=$WinWdmDir"
        Write-Host "text=$TextRoot"
        Write-Host "env-wdm=$env:RDCU_WDMFREE"
        Write-Host "env-winwdm=$env:RDCU_WINWDM"
        return 0
    } }
)
'@)
        Add-BuildFixtureTrace $crossPaths
        $pathsDriver = Join-Path $pct "cross-paths-driver.ps1"
        [IO.File]::WriteAllText($pathsDriver, @'
param($Build, $Fixture, $Repo, $Here, [int]$Jobs)
$drive = [IO.Path]::GetPathRoot($Repo)
[Environment]::CurrentDirectory = $drive
Set-Location -LiteralPath $Repo
Set-Location -LiteralPath $Here
$prefix = $drive.Substring(0, 2)
$env:RDCU_FIXTURE_WDM = Join-Path $Repo "scripts"
Write-Host ("native path=" + [IO.Path]::GetFullPath($prefix + "scripts"))
& $Build -StepsFile $Fixture -WdmFreeDir ($prefix + "scripts") -WinWdmDir ($prefix + "tests") -TextRoot ($prefix + "docs") -Jobs $Jobs
exit $LASTEXITCODE
'@)
        $wantWdm = Join-Path $repoRoot "scripts"
        $wantWinWdm = Join-Path $repoRoot "tests"
        $wantText = Join-Path $repoRoot "docs"
        foreach ($jobs in @(1, [Math]::Max(2, $W))) {
            $cross = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $pathsDriver $build $crossPaths $repoRoot $crossHere $jobs)
            $crossCode = $LASTEXITCODE
            $ok = $crossCode -eq 0 -and $cross -contains ("native path=" + (Join-Path $repoDrive "scripts")) -and
                $cross -contains "git=$repoRoot" -and $cross -contains "wdm=$wantWdm" -and $cross -contains "text=$wantText" -and
                $cross -contains "winwdm=$wantWinWdm" -and $cross -contains "env-wdm=$wantWdm" -and $cross -contains "env-winwdm=$wantWinWdm"
            if (-not $ok) { Write-Host ("  (exit $crossCode; log: " + ($cross -join " | ") + ")") }
            Report "-Jobs $jobs passes the same absolute cross-drive paths to setup Git, the step and the environment" $ok
        }
    }

    $quoteParent = Join-Path $repoRoot "out"
    $quotation = Join-Path $quoteParent ("stepsched-git-" + [guid]::NewGuid().ToString("N") + " space")
    New-Item -ItemType Directory -Path $quotation | Out-Null
    try {
        $audio = Join-Path $PSScriptRoot "test-audio.ps1"
        $tokens = $null; $parseErrors = $null
        $ast = [Management.Automation.Language.Parser]::ParseFile($audio, [ref]$tokens, [ref]$parseErrors)
        $copyBlob = $ast.Find({ param($node)
            $node -is [Management.Automation.Language.FunctionDefinitionAst] -and $node.Name -eq "Copy-GitBlob"
        }, $false)
        . ([scriptblock]::Create($copyBlob.Extent.Text))
        $repo = Join-Path $quotation "repo+"
        $null = & git -C $repoRoot init --quiet -- $repo
        if ($LASTEXITCODE -ne 0) { throw "Cannot create the quoting fixture repo" }
        $blobFile = Join-Path $repo "original"
        [IO.File]::WriteAllText($blobFile, "blob contents")
        $blob = & git -C $repo hash-object -w -- $blobFile
        if ($LASTEXITCODE -ne 0) { throw "Cannot create the quoting fixture blob" }
        foreach ($repoArgument in @($repo, ($repo + "\"))) {
            $dest = Join-Path $quotation "copied"
            $gitCode = Copy-GitBlob $repoArgument $blob $dest
            Report "Git reads the fixture blob through the literal repo path ending in $($repoArgument[-1])" (
                $gitCode -eq 0 -and [IO.File]::ReadAllText($dest) -ceq "blob contents")
        }
    } finally {
        $resolvedQuote = (Resolve-Path -LiteralPath $quotation).ProviderPath
        if ($resolvedQuote.StartsWith($quoteParent + "\", [StringComparison]::OrdinalIgnoreCase)) {
            Remove-Item -LiteralPath $resolvedQuote -Recurse -Force
        }
    }

    # Exercise the actual rig step in a minimal percent-bearing checkout.
    # The kit is unnecessary: the fixture batch records what cmd delivered.
    $rigRoot = Join-Path $pct "rig checkout %PATH%"
    $rigScripts = Join-Path $rigRoot "scripts"
    $rigFiles = Join-Path $rigRoot "tests\guests\winwdm"
    New-Item -ItemType Directory -Path $rigScripts, $rigFiles -Force | Out-Null
    foreach ($scriptFile in @("build.ps1", "driverver.ps1", "suitelegs.ps1")) {
        Copy-Item -LiteralPath (Join-Path $PSScriptRoot $scriptFile) -Destination $rigScripts
    }
    $rigFixture = Join-Path $rigRoot "rig.ps1"
    [IO.File]::WriteAllText($rigFixture, @'
$steps | Where-Object { $_.Name -eq "rig program: rdcusrss.exe" }
'@)
    $rigBatch = Join-Path $rigFiles "build-rdcusrss.cmd"
    [IO.File]::WriteAllLines($rigBatch, @(
        '@echo off',
        'setlocal DisableDelayedExpansion',
        'echo script="%~f0"',
        'echo vc="%RDCU_RIG_VC%"',
        'echo out="%RDCU_RIG_OUT%"',
        'exit /b 0'
    ))
    $savedVc = [Environment]::GetEnvironmentVariable("RDCU_MSVC6")
    $rigVc = Join-Path $rigRoot "vc %PATH%"
    $rigOut = Join-Path $rigRoot "out\images-work\rdcusrss\x86"
    try {
        [Environment]::SetEnvironmentVariable("RDCU_MSVC6", $rigVc)
        $rigBuild = Join-Path $rigScripts "build.ps1"
        $rigLog = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $rigBuild -StepsFile $rigFixture -Jobs 1)
        $rigCode = $LASTEXITCODE
        Report "the real serial rig step passes a percent-bearing checkout, kit and output path through cmd unchanged" (
            $rigCode -eq 0 -and $rigLog -contains ('script="' + $rigBatch + '"') -and
            $rigLog -contains ('vc="' + $rigVc + '"') -and $rigLog -contains ('out="' + $rigOut + '"'))

        Copy-Item -LiteralPath (Join-Path $PSScriptRoot "..\tests\guests\winwdm\build-rdcusrss.cmd") -Destination $rigBatch
        $rigLog = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $rigBuild -StepsFile $rigFixture -Jobs 1)
        $rigCode = $LASTEXITCODE
        Report "the real rig batch reads the literal kit path from the environment and reaches the expected missing-kit check" (
            $rigCode -eq 1 -and $rigLog -contains ('no VC98\BIN\CL.EXE under "' + $rigVc + '"'))
    } finally { [Environment]::SetEnvironmentVariable("RDCU_MSVC6", $savedVc) }

    # The audio builder's work folder: a folder an ended build left is removed by the next one, the junctions
    # unlinked and the folders they name left as they were; a folder of a build that is running is left alone.
    . (Join-Path $PSScriptRoot "linkwork.ps1")
    $lwParent = New-Case "linkwork"
    $targets = @{}
    foreach ($n in "checkout", "ddk", "msvc") {
        $t = New-Case "target-$n"
        [System.IO.File]::WriteAllText((Join-Path $t "keep.txt"), "kept", (New-Object System.Text.ASCIIEncoding))
        $targets[$n] = $t
    }
    $alive = New-LinkWork $lwParent "uacwdm-" $targets
    $lwDriver = Join-Path $lwParent "make work.ps1"
    [System.IO.File]::WriteAllText($lwDriver, ". '$(Join-Path $PSScriptRoot "linkwork.ps1")'`r`n`$w = New-LinkWork '$lwParent' 'uacwdm-' @{ checkout = '$($targets.checkout)'; ddk = '$($targets.ddk)'; msvc = '$($targets.msvc)' }`r`nSet-Content -LiteralPath '$(Join-Path $lwParent "ready.txt")' -Value `$w`r`nStart-Sleep -Seconds 600`r`n", (New-Object System.Text.ASCIIEncoding))
    $maker = Start-Process -FilePath $ps -ArgumentList @("-NoProfile", "-NonInteractive", "-ExecutionPolicy", "Bypass", "-File", ('"' + $lwDriver + '"')) -PassThru -WindowStyle Hidden
    $null = $maker.Handle
    for ($k = 0; $k -lt 300 -and -not (Test-Path -LiteralPath (Join-Path $lwParent "ready.txt")); $k++) { Start-Sleep -Milliseconds 100 }
    $dead = (Get-Content -LiteralPath (Join-Path $lwParent "ready.txt")).Trim()
    try { $maker.Kill() } catch { }
    if (-not $maker.WaitForExit(5000)) { throw "Work-folder fixture did not end within 5 s of termination" }
    $deadOwner = [IO.File]::ReadAllText((Join-Path $dead "owner.txt"))
    $had = @(Get-ChildItem -LiteralPath $dead -Force | Where-Object { $_.Attributes -band [System.IO.FileAttributes]::ReparsePoint }).Count
    Clear-StaleLinkWork $lwParent "uacwdm-"
    $kept = @($targets.Values | Where-Object { Test-Path -LiteralPath (Join-Path $_ "keep.txt") }).Count
    Report "a work folder left by a killed build is removed, its junctions unlinked and their targets untouched; the running build's folder stays" ($had -eq 3 -and -not (Test-Path -LiteralPath $dead) -and (Test-Path -LiteralPath $alive) -and $kept -eq 3)
    $left = @(Remove-LinkWork $alive)
    $kept = @($targets.Values | Where-Object { Test-Path -LiteralPath (Join-Path $_ "keep.txt") }).Count
    Report "the build's own removal of its work folder unlinks the junctions and leaves their targets" ($left.Count -eq 0 -and -not (Test-Path -LiteralPath $alive) -and $kept -eq 3)
    $linkedTarget = New-Case "linked-root-target"
    [IO.File]::WriteAllText((Join-Path $linkedTarget "owner.txt"), $deadOwner)
    [IO.File]::WriteAllText((Join-Path $linkedTarget "uacwdm.obj"), "keep")
    $linkedRoot = Join-Path $lwParent ("uacwdm-" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Junction -Path $linkedRoot -Target $linkedTarget | Out-Null
    try {
        Clear-StaleLinkWork $lwParent "uacwdm-"
        Report "the stale sweep and direct cleanup reject a junction root and leave its target files intact" (
            @(Remove-LinkWork $linkedRoot).Count -gt 0 -and [IO.Directory]::Exists($linkedRoot) -and
            [IO.File]::ReadAllText((Join-Path $linkedTarget "owner.txt")) -eq $deadOwner -and
            [IO.File]::ReadAllText((Join-Path $linkedTarget "uacwdm.obj")) -eq "keep")
    } finally { [IO.Directory]::Delete($linkedRoot) }

    $unknown = New-LinkWork $lwParent "uacwdm-" @{}
    [IO.File]::WriteAllText((Join-Path $unknown "owner.txt"), $deadOwner)
    $unexpected = Join-Path $unknown "extra"
    New-Item -ItemType Directory -Path $unexpected | Out-Null
    [IO.File]::WriteAllText((Join-Path $unexpected "keep.txt"), "keep")
    $warnings = @(Clear-StaleLinkWork $lwParent "uacwdm-" 3>&1)
    Report "an unknown work entry is reported and its contents and owner marker survive" (
        ($warnings -join " ") -like "*Unexpected work entry*" -and
        [IO.File]::Exists((Join-Path $unknown "owner.txt")) -and [IO.File]::Exists((Join-Path $unexpected "keep.txt")))

    $partial = New-LinkWork $lwParent "uacwdm-" @{}
    [IO.File]::WriteAllText((Join-Path $partial "owner.txt"), $deadOwner.Substring(0, $deadOwner.Length - 1))
    $unmarked = Join-Path $lwParent ("uacwdm-" + [guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $unmarked | Out-Null
    $unreadable = New-LinkWork $lwParent "uacwdm-" @{}
    [IO.File]::WriteAllText((Join-Path $unreadable "owner.txt"), $deadOwner)
    $locked = [IO.File]::Open((Join-Path $unreadable "owner.txt"), "Open", "Read", "None")
    try {
        Clear-StaleLinkWork $lwParent "uacwdm-" 3>$null
        Report "missing, partial and unreadable owner markers fail closed" (
            [IO.Directory]::Exists($unmarked) -and [IO.Directory]::Exists($partial) -and [IO.Directory]::Exists($unreadable))
    } finally { $locked.Dispose() }

    $rollback = New-Case "link-rollback"
    $creationFailed = $false
    try {
        $null = New-LinkWork $rollback "uacwdm-" @{ checkout = $targets.checkout; ddk = (Join-Path $rollback "missing") }
    } catch { $creationFailed = $true }
    Report "failed junction creation removes the partial folder and leaves the first target intact" (
        $creationFailed -and @(Get-ChildItem -LiteralPath $rollback -Force).Count -eq 0 -and
        [IO.File]::Exists((Join-Path $targets.checkout "keep.txt")))

    $markerFailed = & {
        function Get-LinkWorkOwner { throw "planted owner marker failure" }
        try { $null = New-LinkWork $rollback "uacwdm-" $targets; $false }
        catch { $_.Exception.Message -eq "planted owner marker failure" }
    }
    Report "failure to create the owner marker rolls back the new folder" (
        $markerFailed -and @(Get-ChildItem -LiteralPath $rollback -Force).Count -eq 0)

    Report "the audio builder clears stale work folders and maps no drive" ((Select-String -LiteralPath (Join-Path $PSScriptRoot "build-test.ps1") -Pattern "Clear-StaleLinkWork" -Quiet) -and -not (Select-String -LiteralPath (Join-Path $PSScriptRoot "build-test.ps1") -Pattern 'subst' -Quiet))

    Remove-Item Env:\RDCU_FIXTURE_DIR -ErrorAction SilentlyContinue

    # The real build's plan.
    $plan = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $build -ShowPlan)
    $rows = @($plan | ForEach-Object { if ($_ -match '^(\d+) ([SP]) \[([0-9,]*)\] (\d+) (.+)$') { [pscustomobject]@{ N = [int]$Matches[1]; Kind = $Matches[2]; Deps = $Matches[3]; Weight = [int]$Matches[4]; Name = $Matches[5] } } })
    Report "every step of the plan has a number, a kind and a name" ($rows.Count -eq $plan.Count -and $rows.Count -gt 50 -and (@($rows | ForEach-Object { $_.N }) -join ",") -eq ((1..$rows.Count) -join ","))
    Report "the setup check is serial and first" ($rows[0].Kind -eq "S" -and $rows[0].Name -like "setup check*")
    $planNames = @($rows | ForEach-Object { $_.Name })
    Report "each name on the parallel list is a step of the build (none is stale)" (@($script:ParallelStepNames | Where-Object { $planNames -cnotcontains $_ }).Count -eq 0 -and @($script:HeavyStepNames | Where-Object { $script:ParallelStepNames -cnotcontains $_ }).Count -eq 0)
    $serial = @($rows | Where-Object { $_.Kind -eq "S" } | ForEach-Object { $_.Name })
    $selfTest = $rows | Where-Object { $_.Name -ceq "self-test of the step scheduler" }
    Report "parallel steps on either side wait at the scheduler self-test barrier" (
        $selfTest.Kind -eq "S" -and $selfTest.Deps -eq ((1..($selfTest.N - 1)) -join ",") -and
        $rows[$selfTest.N].Deps -eq "$($selfTest.N)")
    Report "the scheduler self-test is a serial barrier alongside setup, the CDC serial and RNDIS INF checks (not yet audited for the parallel list), image version checks, collection and staged INF checks" ($serial.Count -eq 8 -and $serial -contains "self-test of the step scheduler" -and $serial -contains "CDC serial INF check, its self-test" -and $serial -contains "check: the RNDIS INF" -and @($serial | Where-Object { $_ -like "image version check:*" }).Count -eq 2 -and @($serial | Where-Object { $_ -like "collect the images*" }).Count -eq 1 -and @($serial | Where-Object { $_ -like "DriverVer check: the staged*" }).Count -eq 1)
    $builders = @($rows | Where-Object { $_.Name -like "driver image:*" -or $_.Name -like "viewer image:*" -or $_.Name -like "rig program*" })
    Report "every image build and rig program is parallel, and the steps after them wait for all" ($builders.Count -ge 7 -and @($builders | Where-Object { $_.Kind -ne "P" }).Count -eq 0 -and @($rows | Where-Object { $_.Kind -eq "S" -and $_.N -gt $builders[-1].N } | Where-Object { $s = $_; @($builders | Where-Object { (@($s.Deps -split ",") -notcontains "$($_.N)") }).Count -ne 0 }).Count -eq 0)
    Report "every host suite is parallel" (@($rows | Where-Object { $_.Name -like "host suite:*" -and $_.Kind -ne "P" }).Count -eq 0 -and @($rows | Where-Object { $_.Name -like "host suite:*" }).Count -gt 30)

    # No script of the build maps a drive letter: a mapping lasts for the logon session and outlives a step that is stopped.
    $mapping = @(Get-ChildItem -LiteralPath $PSScriptRoot -Filter *.ps1 | Where-Object { $_.Name -ne "test-stepsched.ps1" -and (Select-String -LiteralPath $_.FullName -Pattern '\bsubst(\.exe)?\b|DefineDosDevice|New-PSDrive\s+-Persist' -Quiet) })
    Report "no script of the build maps a drive letter" ($mapping.Count -eq 0)

    # -Jobs 1 and the default list the same suites.
    $list1 = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $build -ListSuites -Jobs 1)
    $list6 = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $build -ListSuites)
    Report "-Jobs 1 and the default give one listing of the suites" ($list1.Count -gt 40 -and ($list1 -join "`n") -eq ($list6 -join "`n"))
    $bad = @(& $ps -NoProfile -ExecutionPolicy Bypass -File $build -Jobs 0 -ListSuites)
    Report "-Jobs 0 is refused" ($LASTEXITCODE -eq 2)
    $workerIntervals = @(Get-Content -LiteralPath $env:RDCU_STEP_TEST_TRACE | ForEach-Object {
        $start, $end = $_ -split ' '
        @{ Start = [long]$start; End = [long]$end }
    })
    $combinedPeak = 0
    foreach ($worker in $workerIntervals) {
        $running = @($workerIntervals | Where-Object { $_.Start -le $worker.Start -and $_.End -gt $worker.Start }).Count
        $combinedPeak = [Math]::Max($combinedPeak, $running)
    }
    Report "the combined peak across $($workerIntervals.Count) fixture workers is $combinedPeak of $W allowed" ($combinedPeak -le $W -and $combinedPeak -ge [Math]::Min(2, $W))
} finally {
    Remove-Item Env:\RDCU_STEP_TEST_TRACE, Env:\RDCU_STEP_TEST_HOOK -ErrorAction SilentlyContinue
    Remove-Item Env:\RDCU_FIXTURE_DIR -ErrorAction SilentlyContinue
    $resolvedBase = (Resolve-Path -LiteralPath $base).ProviderPath
    $resolvedParent = (Resolve-Path -LiteralPath $WorkDir).ProviderPath.TrimEnd("\")
    if ($resolvedBase.StartsWith($resolvedParent + "\", [StringComparison]::OrdinalIgnoreCase)) {
        Remove-Item -LiteralPath $resolvedBase -Recurse -Force -ErrorAction SilentlyContinue
    }
}
Write-Host ("test-stepsched: {0} cases, {1} failed" -f $script:cases, $script:failed)
if ($script:failed -ne 0) { exit 1 }
exit 0
