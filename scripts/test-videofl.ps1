# test-videofl.ps1 - the host test of the webcam front end's request policy
# and ownership (src\class\video\rdcuvdfl.c; design record 0044, section 14;
# roadmap task 8.2) built and run with the project's compilers on the build
# host (Windows), as a console program with each compiler's own C library (a
# host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-videofl.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild] [-NoMutants] [-AlterJobs <n>]
#
# First the policy alone: rdcuvdfl.c compiled with the compiler told to take
# no header from its kit (MSVC -X, Open Watcom -x, INCLUDE empty), so that a
# system header in it fails the build; with MSVC its object is then read with
# DUMPBIN and must name no external symbol, so that it calls nothing. Then
# the test, tests\host\rdcuvdtl.c with uvc98's own cases carried with the
# policy (tests\host\rdcuvdto.c, rdcuvdtr.c): the interval of the reads, the
# Fill of a work, who owns a request at each point, and a long random run in
# which every request admitted is completed exactly once. Then the mutants:
# copies of rdcuvdfl.c each with one rule broken, each built and run, and
# caught when the test fails. Exit 0 when the policy built alone with no
# external symbol, the test built without a warning and passed, and every
# mutant was caught; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow")]
    [string[]]$Compiler = @("msvc6", "ow"),
    [switch]$Rebuild,
    [string]$Out = "",
    [switch]$NoMutants,
    [int]$AlterJobs = 0,
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300,
    [ValidateRange(0, 2000000)][int]$MutantTimeoutSec = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$HostSuiteTimes = @{}
$HostSuiteCopy = $null
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
. (Join-Path $PSScriptRoot "review.ps1")
$Compiler = Select-ReviewCompiler $Compiler $PSBoundParameters.ContainsKey("Compiler")
if ($Out -eq "") { $Out = Join-Path $Root "out\videofl-test" }
$Out = Resolve-HostTestOut $Out

$Video = "$Root\src\class\video"
$Policy = "$Video\rdcuvdfl.c"
$Srcs = @("$Root\tests\host\rdcuvdtl.c", "$Root\tests\host\rdcuvdto.c", "$Root\tests\host\rdcuvdtr.c", $Policy)
$Inc = @("$Video")

$NL = "`r`n"
# Each mutant: a name, the rule it breaks, and its edits (fragment,
# replacement) of rdcuvdfl.c.
$Mutants = @(
    @{ Name = "fill-when-cancelled"; Rule = "a cancelled read given with Fill set (question 891)";
       Edits = @(, @("    if(action==UVFLOW_READ && !entry.Cancelled) {", "    if(action==UVFLOW_READ) work->Fill=1;$NL    if(action==UVFLOW_READ && !entry.Cancelled) {")) },
    @{ Name = "fill-never"; Rule = "a read to fill given with Fill clear (question 891)";
       Edits = @(, @("        work->Frame=++f->Frame; work->Fill=1;", "        work->Frame=++f->Frame;")) },
    @{ Name = "work-cancel-unseen"; Rule = "the worker never told that the read it holds was cancelled (question 895)";
       Edits = @(, @("    return entry.Cancelled?1:0;", "    return 0;")) },
    @{ Name = "interval-ignored"; Rule = "the next read due after uvc98's fixed 100 ms, not the interval set (question 890)";
       Edits = @(, @("        f->Deadline=now+f->Interval;", "        f->Deadline=now+UVFLOW_INTERVAL_MS;")) },
    @{ Name = "interval-ignored-at-run"; Rule = "the first read after RUN due after the fixed 100 ms (question 890)";
       Edits = @(, @("f->Deadline=work.Tick+f->Interval;", "f->Deadline=work.Tick+UVFLOW_INTERVAL_MS;")) },
    @{ Name = "interval-not-kept"; Rule = "UvFlowSetInterval answers OK and keeps nothing";
       Edits = @(, @("    f->Interval=interval; return UVFLOW_OK;", "    return UVFLOW_OK;")) },
    @{ Name = "interval-unbounded"; Rule = "an interval of 2^31 or more taken, which the deadline's wrapped comparison cannot hold";
       Edits = @(, @("interval>=0x80000000u", "interval>0x80000000u")) },
    @{ Name = "interval-default-zero"; Rule = "the interval starts at 0, not at uvc98's 100 ms";
       Edits = @(, @("f->Interval=UVFLOW_INTERVAL_MS;", "f->Interval=0;")) },
    @{ Name = "cancelled-read-keeps-bytes"; Rule = "a read cancelled while the worker has it completed with the worker's bytes";
       Edits = @(, @("        else if(entry.Cancelled) result=UVFLOW_CANCELLED;", "        ;")) },
    @{ Name = "bytes-on-failure"; Rule = "a read the worker failed completed with bytes";
       Edits = @(, @("done->Bytes=entry.Kind==UVOWN_READ && result==UVFLOW_OK?bytes:0;", "done->Bytes=entry.Kind==UVOWN_READ?bytes:0;")) },
    @{ Name = "no-notification-gate"; Rule = "work given again before the class's notification has returned";
       Edits = @(, @("    f->Busy=0; f->Notifying=1;", "    f->Busy=0; f->Notifying=0;")) },
    @{ Name = "teardown-keeps-reads"; Rule = "a teardown admitted with the held reads left uncancelled";
       Edits = @(, @("        UvOwnCancelKinds(&f->Own,UVOWN_READ); Gate(f);", "        Gate(f);")) },
    @{ Name = "uninitialize-cancellable"; Rule = "SRB_UNINITIALIZE_DEVICE cancelled";
       Edits = @(, @("           f->Slot[i].Command==UVFLOW_UNINITIALIZE) return UVFLOW_BUSY;", "           0) return UVFLOW_BUSY;")) },
    @{ Name = "release-before-join"; Rule = "the uninitialize released without the worker's end and the callbacks' rundown";
       Edits = @(@("int UvFlowAfterJoin(UVFLOW *f,int joined,int drained,UVFLOW_COMPLETION *done)$NL{$NL    UVOWN_ENTRY entry;$NL", "int UvFlowAfterJoin(UVFLOW *f,int joined,int drained,UVFLOW_COMPLETION *done)$NL{$NL    UVOWN_ENTRY entry;$NL    (void)joined;$NL    (void)drained;$NL"),
                 @("    if(!joined || !drained) return UVFLOW_BUSY;$NL", "    ;$NL")) },
    @{ Name = "teardown-before-reads"; Rule = "a teardown run while reads are still held, one of them still being mapped among them";
       Edits = @(, @("        if(Teardown(slot->Command,slot->State) && f->Own.Reads) return UVFLOW_OK;", "        ;")) },
    @{ Name = "close-not-reserved"; Rule = "no slot kept for SRB_CLOSE_STREAM beyond the ordinary requests";
       Edits = @(, @("    if(command==UVFLOW_CLOSE) limit=UVOWN_CAPACITY-1;", "    if(command==UVFLOW_CLOSE) limit=UVFLOW_NORMAL_LIMIT;")) },
    @{ Name = "unmapped-read-worked"; Rule = "a read worked before its mapping is done";
       Edits = @(, @("           f->Slot[i].AdmissionDone) {", "           1) {")) },
    @{ Name = "newest-first"; Rule = "the newest queued request worked first, not the oldest";
       Edits = @(, @("(oldest == UVOWN_CAPACITY || entry->Serial < serial)", "(oldest == UVOWN_CAPACITY || entry->Serial > serial)")) },
    @{ Name = "serial-reused"; Rule = "a token's serial used again, so a stale token names a new request";
       Edits = @(, @("    entry->Serial = ++table->Serial;", "    entry->Serial = table->Serial + 1;")) },
    @{ Name = "finish-keeps-ownership"; Rule = "a finished request left in the table";
       Edits = @(, @("    UvOwnRetire(&f->Own,work.Token,&entry);", "    ;")) },
    @{ Name = "failed-mapping-filled"; Rule = "a read whose mapping failed left uncancelled";
       Edits = @(, @("    if(!mapped) UvOwnCancel(&f->Own,entry.Request,0,0,0);", "    ;")) },
    @{ Name = "reads-in-acquire"; Rule = "reads admitted while the stream is in ACQUIRE";
       Edits = @(, @("    int closed=!f->Stream || f->State<UVFLOW_PAUSE ||", "    int closed=!f->Stream || f->State<UVFLOW_ACQUIRE ||")) },
    @{ Name = "zero-half"; Rule = "Zero clears half of what it is given";
       Edits = @(, @("    while(n) { *b++=0; n--; }", "    while(n) { *b++=0; n-=2; }")) },
    @{ Name = "duplicate-admitted"; Rule = "the ownership table admits an address it already holds";
       Edits = @(, @("        if (table->Entry[i].Request == request) return UVOWN_DUPLICATE;", "        ;")) },
    @{ Name = "retired-still-found"; Rule = "a retired entry still found by its address";
       Edits = @(, @("    found->Request = 0;", "    ;")) }
)

function Build-Test {
    # Builds the test from $Srcs into $Dir. Returns the exe path, or "" when
    # the build failed; $script:Warn gets the warnings. The image's lock,
    # taken by the reuse check, is kept for the caller, which lets it go
    # (Exit-TestLock) once the test program has run, so the image built or
    # checked is the one run; it is let go here on a failed build and on
    # anything that throws.
    param([string]$C, [string]$Dir, [string[]]$Srcs)
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcuvdtl.exe"
    $log = Join-Path $Dir "rdcuvdtl.build.log"
    $srcs = $Srcs
    $inc = $Inc
    $old = $ErrorActionPreference
    $since = [DateTime]::UtcNow
    $built = 0
    $ok = $false
    try {
        $ErrorActionPreference = "Continue"
        if ($C -eq "msvc6") {
            $i = @($inc | ForEach-Object { "-I$_" })
            $stamp = Get-TestStamp "cl.exe" (@($srcs) + $HostTestManifestInputs) $inc "-nologo -W3 /WX $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log }; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
        }
        $ErrorActionPreference = $old
        $script:Warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
        if ($script:Warn.Count -ne 0) { $built = 1 }
        if (-not $reuse -or $script:Warn.Count -ne 0) { Set-TestStamp $exe $stamp $since $built $log -Hold }
        if ($built -ne 0 -or (-not $reuse -and -not (Test-TestBuilt $exe $since $built))) {
            Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
            return ""
        }
        $ok = $true
        return $exe
    } finally {
        $ErrorActionPreference = $old
        if (-not $ok) { Exit-TestLock $exe }
    }
}

function Get-AloneFault {
    # One copy of the policy compiled by itself, with no kit header
    # reachable (INCLUDE empty, MSVC -X, Open Watcom -x) and, with MSVC, its
    # object's symbol table read by DUMPBIN for an external it would call.
    # Returns "" when it holds, else what failed.
    param([string]$C, [string]$Src, [string]$Dir)
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $obj = Join-Path $Dir "rdcuvdfl.obj"
    $log = Join-Path $Dir "alone.log"
    if (Test-Path -LiteralPath $obj) { Remove-Item -LiteralPath $obj -Force }
    $savedInc = $env:INCLUDE
    $old = $ErrorActionPreference
    try {
        $env:INCLUDE = ""
        $ErrorActionPreference = "Continue"
        if ($C -eq "msvc6") {
            Invoke-HostBuildTool "cl.exe" @("-nologo", "-W3", "/WX", "-X", "-c", "-I$Video", "-Fo$obj", $Src) $log *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostBuildTool "cl.exe" @("-nologo", "-W3", "/WX", "-X", "-c", "-I$Video", "-Fo$obj", $Src) $log *> $log }
        } else {
            Invoke-HostBuildTool "wcc386.exe" @("-zq", "-w3", "-we", "-x", "-i=$Video", "-fo=$obj", $Src) $log *> $log
        }
        $rc = $LASTEXITCODE
    } finally {
        $env:INCLUDE = $savedInc
        $ErrorActionPreference = $old
    }
    $warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
    if ($rc -ne 0 -or -not (Test-Path -LiteralPath $obj) -or $warn.Count -ne 0) {
        return "did not build with no kit header, or warned: " + ((Get-Content -LiteralPath $log | Select-Object -First 3) -join " / ")
    }
    if ($C -eq "msvc6") {
        $ErrorActionPreference = "Continue"
        $sym = @(Invoke-HostBuildTool "dumpbin.exe" @("/symbols", $obj) $log 2>&1 | ForEach-Object { "$_" })
        $ErrorActionPreference = $old
        if ($sym.Count -eq 0 -or -not ($sym | Where-Object { $_ -match "_UvFlowNext" })) {
            return "DUMPBIN gave no symbol table"
        }
        $ext = @($sym | Where-Object { $_ -match "\bUNDEF\b" -and $_ -match "\bExternal\b" })
        if ($ext.Count -ne 0) {
            return "$($ext.Count) external symbols it would call: " + ($ext -join " / ")
        }
    }
    return ""
}

function Test-Alone {
    # The policy alone (Get-AloneFault), then two copies the check must
    # refuse: one that includes a header of the kit, and, with MSVC, one that
    # calls a function from outside. Returns $true when all three hold.
    param([string]$C, [string]$Dir)
    $ok = $true
    $fault = Get-AloneFault $C $Policy (Join-Path $Dir "alone")
    if ($fault -ne "") {
        Write-Host "$C rdcuvdfl.c alone: $fault"
        $ok = $false
    } elseif ($C -eq "msvc6") {
        Write-Host "$C rdcuvdfl.c alone: built with no kit header; no external symbol"
    } else {
        Write-Host "$C rdcuvdfl.c alone: built with no kit header"
    }
    $copies = @(@{ Name = "kit-header"; Text = "#include <stddef.h>$NL" + $PolicyText })
    if ($C -eq "msvc6") {
        $copies += @{ Name = "calls-out"; Text = $PolicyText + "void RdcuVdNoSuch(void);${NL}void RdcuVdCallsOut(void) { RdcuVdNoSuch(); }$NL" }
    }
    foreach ($cp in $copies) {
        $cdir = Join-Path $Dir ("alone-" + $cp.Name)
        New-Item -ItemType Directory -Force -Path $cdir | Out-Null
        $csrc = Join-Path $cdir "rdcuvdfl.c"
        [System.IO.File]::WriteAllText($csrc, $cp.Text, (New-Object System.Text.ASCIIEncoding))
        $fault = Get-AloneFault $C $csrc $cdir
        if ($fault -eq "") {
            Write-Host "$C rdcuvdfl.c alone, copy $($cp.Name): NOT CAUGHT"
            $ok = $false
        } else {
            Write-Host "$C rdcuvdfl.c alone, copy $($cp.Name): caught ($fault)"
        }
    }
    return $ok
}

$bad = $false
$PolicyText = [System.IO.File]::ReadAllText($Policy)
foreach ($c in $Compiler) {
    $dir = Join-Path $Out $c
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $oldPath = $env:PATH
    $oldInc = $env:INCLUDE
    $oldLib = $env:LIB
    # The whole of this compiler's folder is this run's while it writes the
    # policy alone, its refused copies and the mutants' sources there: a
    # second run with the same -Out waits for it.
    $runLock = Join-Path $dir "videofl-run"
    try {
        if (-not (Enter-TestLock $runLock)) { Write-Host "$c`: another run holds $dir"; $bad = $true; continue }
        if ($c -eq "msvc6") {
            if (-not $env:RDCU_MSVC6) { Write-Host "$c`: RDCU_MSVC6 not set"; $bad = $true; continue }
            $m = $env:RDCU_MSVC6
            $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$oldPath"
            $env:INCLUDE = "$m\VC98\INCLUDE"
            $env:LIB = "$m\VC98\LIB"
            $kitDirs = @("$m\VC98\BIN", "$m\Common\MSDev98\Bin")
        } else {
            if (-not $env:WATCOM) { Write-Host "$c`: WATCOM not set"; $bad = $true; continue }
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$oldPath"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
            $env:LIB = ""
            $kitDirs = @($bin)
        }
        if (-not (Test-Alone $c $dir)) { $bad = $true }
        $exe = Build-Test $c $dir $Srcs
        if ($exe -eq "") {
            Write-Host "$c rdcuvdtl: BUILD FAILED"
            $bad = $true
            continue
        }
        try { $outText = Invoke-SuiteTestImage $exe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $exe }
        $outText | ForEach-Object { Write-Host "   $_" }
        Write-Host ("{0} rdcuvdtl: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
        $script:Warn | ForEach-Object { Write-Host "   $_" }
        if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        if ($NoMutants) { continue }
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $text = $PolicyText
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in rdcuvdfl.c" -f $c, $mu.Name)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            $mfile = Join-Path $mdir "rdcuvdfl.c"
            [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
            $msrc = @($Srcs | ForEach-Object { if ($_ -eq $Policy) { $mfile } else { $_ } })
            $mexe = Build-Test $c $mdir $msrc
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fail an assertion of uvc98's carried cases,
            # and its runtime's report on standard error must not stop this
            # script
            $ErrorActionPreference = "Continue"
            try { $mout = @(Invoke-SuiteTestImage $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^(rdcuvdtl:|FAIL|Assertion)" } | Select-Object -Last 1)
            if ($mrc -eq 0) {
                Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT" -f $c, $mu.Name, $mu.Rule)
                return "not caught"
            }
            Write-Host ("{0} mutant {1}: caught, exit {2}, {3}" -f $c, $mu.Name, $mrc, $summary)
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host ("{0} mutants: {1} of {2} caught" -f $c, $caught, $Mutants.Count)
    } finally {
        $env:PATH = $oldPath
        $env:INCLUDE = $oldInc
        $env:LIB = $oldLib
        Exit-TestLock $runLock
    }
}
if ($bad) { exit 1 }
exit 0
