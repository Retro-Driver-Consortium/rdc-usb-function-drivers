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

function Start-AltParProgram {
    # A test program started as Start-Process -NoNewWindow -PassThru would
    # start it, its standard output and error to two files, but through the
    # handle its start gives, held, so that its exit code is never lost:
    # Start-Process opens the process again by its id, and a program that has
    # ended by then has no exit code to give (seen on the build host on a
    # loaded run of test-serial.ps1, a copy taken as caught by an empty exit
    # code). The program runs in this runspace's current folder. Its two
    # streams are copied, as bytes, into the two files while it runs;
    # Complete-AltParProgram waits for the copies and closes the files.
    param([string]$FilePath, [string]$Out, [string]$Err)
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    $psi.FileName = $FilePath
    if (Test-Path -LiteralPath $FilePath -PathType Leaf) { $psi.FileName = (Resolve-Path -LiteralPath $FilePath).ProviderPath }
    $psi.WorkingDirectory = (Get-Location).ProviderPath
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $files = @()
    try {
        foreach ($f in @($Out, $Err)) {
            $files += New-Object System.IO.FileStream($ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($f),
                [System.IO.FileMode]::Create, [System.IO.FileAccess]::Write, [System.IO.FileShare]::Read)
        }
        $p = [System.Diagnostics.Process]::Start($psi)
    } catch {
        foreach ($s in $files) { $s.Dispose() }
        throw
    }
    $copies = @($p.StandardOutput.BaseStream.CopyToAsync($files[0]), $p.StandardError.BaseStream.CopyToAsync($files[1]))
    $p | Add-Member -NotePropertyName AltParCopies -NotePropertyValue $copies
    $p | Add-Member -NotePropertyName AltParFiles -NotePropertyValue $files
    return $p
}

function Complete-AltParProgram {
    # After a program of Start-AltParProgram's has ended or been stopped: its
    # two files complete and closed. A stream still held open 30 s after
    # that (by a program it started) is an error of the run: the files keep
    # what came, are closed, and the error is thrown.
    param($P)
    $late = $false
    try {
        $late = -not [System.Threading.Tasks.Task]::WaitAll([System.Threading.Tasks.Task[]]$P.AltParCopies, 30000)
    } finally {
        foreach ($s in $P.AltParFiles) { try { $s.Flush() } catch { }; $s.Dispose() }
    }
    if ($late) { throw "altpar: the output of $($P.StartInfo.FileName) was still held open 30 s after it ended" }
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
        $errors = $process.StandardError.ReadToEndAsync()
        while ($null -ne ($line = $process.StandardOutput.ReadLine())) { Write-Output $line }
        foreach ($line in ($errors.GetAwaiter().GetResult() -split '\r?\n' | Where-Object { $_ -ne "" })) {
            Write-Output $line
        }
        $process.WaitForExit()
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
    if (-not ("RdcuProcTree" -as [type])) {
        . (Join-Path $PSScriptRoot "host-test-manifest.ps1")
    }
    $known = @{}
    $left = @{}
    $until = (Get-Date).AddSeconds(10)
    for ($sweep = 0; $sweep -lt 3; $sweep++) {
        # a process list that cannot be read is an error, which the caller
        # turns into a warning
        $parents = [RdcuProcTree]::Parents()
        $all = @(foreach ($pair in $parents.GetEnumerator()) {
            try {
                $process = Get-Process -Id ([int]$pair.Key) -ErrorAction Stop
                try { $startTime = $process.StartTime } finally { $process.Dispose() }
            } catch { continue }
            if ($null -eq $startTime) { continue }
            [pscustomobject]@{
                ProcessId = $pair.Key
                ParentProcessId = $pair.Value
                CreationDate = $startTime
            }
        })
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
