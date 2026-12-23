# test-hidmini.ps1 - the host tests of this project's HID minidriver (design
# record 0036, section 2.6; question 691): its WDM file
# src\basic\hid\rdcuhdmw.c over the test's small kernel (tests\host\hmwdm)
# with a WDM host and a USB half for a minidriver of the test's, by
# tests\host\rdcuhmwt.c with src\common\rdcuclut.c; and the HID core's USB
# half for a minidriver (RdcuHidPassClass in src\basic\hid\rdcuhdco.c) on a
# fake lower edge and host, by tests\host\rdcuhdtm.c, the report half
# by tests\host\rdcuhdth.c, and the core's device reset on a host with no
# thread (record 0112, section 7, I1) by tests\host\rdcuhdts.c. The
# three link the core's three files and
# src\common\rdcuclut.c. Built with MSVC 6.0 (x86: rdcuhmwt.c at /W4 /WX,
# as C with /Za (not with the WDK 7.1), unoptimized and with /O2;
# rdcuhdtm.c, rdcuhdth.c and rdcuhdts.c at /W3 /WX,
# as scripts\test-hid.ps1 builds the core's suites, unoptimized and with
# /O2), with Open Watcom 2's wcl386 and, where RDCU_WDK71 (else tools\WinDDK71) holds the WDK 7.1,
# with its amd64 compiler; run on the build host; then the altered copies of
# rdcuhdmw.c and rdcuhdco.c, each of which must fail.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-hidmini.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>] [-TimeoutSec <seconds>]
#
# Each program is given TimeoutSec seconds (60 by default); one still running
# then is ended: a test that does so fails, an altered copy that does so is
# caught.
#
# Every test is built at every run. Exit 0 when each test built with no warning
# and passed and every altered copy was caught; 1 otherwise. Without WATCOM
# or the WDK 7.1 (RDCU_WDK71, else tools\WinDDK71) that leg is not run and the run says so.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [string]$Out = "",
    [ValidateRange(1, 3600)]
    [int]$TimeoutSec = 60,
    [int]$AlterJobs = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs
# RDCU_WDK71 wins when set; else tools\WinDDK71, as test-mswd.ps1 finds it.
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\hidmini-test" }
$Out = Resolve-HostTestOut $Out
$Hid = Join-Path $Root "src\basic\hid"
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Inc = Join-Path $Root "src\include"
$KFake = Join-Path $Root "tests\host\hmwdm"
# Each test: its file, its units (name and folder), its include folders (the
# test's kernel before any kit's), MSVC 6.0's warning flags
$Tests = [ordered]@{
    "rdcuhmwt" = @{ Test = (Join-Path $Root "tests\host\rdcuhmwt.c"); Units = [ordered]@{ "rdcuhdmw.c" = $Hid; "rdcuclut.c" = $Common };
                    Incs = @($KFake, $Hid, $Adapt, $Common, $Inc); Warn = @("/W4", "/WX"); Za = @("/Za") }
    "rdcuhdtm" = @{ Test = (Join-Path $Root "tests\host\rdcuhdtm.c");
                    Units = [ordered]@{ "rdcuhdco.c" = $Hid; "rdcuhdrp.c" = $Hid; "rdcuhdtp.c" = $Hid; "rdcuclut.c" = $Common };
                    Incs = @($Hid, $Inc, $Common, $Inc); Warn = @("/W3", "/WX"); Za = @() }
    "rdcuhdth" = @{ Test = (Join-Path $Root "tests\host\rdcuhdth.c");
                    Units = [ordered]@{ "rdcuhdco.c" = $Hid; "rdcuhdrp.c" = $Hid; "rdcuhdtp.c" = $Hid; "rdcuclut.c" = $Common };
                    Incs = @($Hid, $Inc, $Common, $Inc); Warn = @("/W3", "/WX"); Za = @() }
    "rdcuhdts" = @{ Test = (Join-Path $Root "tests\host\rdcuhdts.c");
                    Units = [ordered]@{ "rdcuhdco.c" = $Hid; "rdcuhdrp.c" = $Hid; "rdcuhdtp.c" = $Hid; "rdcuclut.c" = $Common };
                    Incs = @($Hid, $Inc, $Common, $Inc); Warn = @("/W3", "/WX"); Za = @() }
}

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-hidmini.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-hidmini.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: a name, its file, the test that must catch it, the fragment and its replacement.
$Mutants = @(
    @{ Name = "start-single-wait"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = 'RdcuClAwWaitSignal(&done);'; New = '(void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);'; Expected = "an early start wait retries before HID uses the IRP" },
    @{ Name = "host-before-down"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "        s = HmDownWait(d, Irp);`r`n        if (NT_SUCCESS(s)) {`r`n            s = HmBind(d);`r`n        }"; New = "        s = HmBind(d);`r`n        if (NT_SUCCESS(s)) {`r`n            s = HmDownWait(d, Irp);`r`n        }" },
    @{ Name = "reads-not-ended"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    HmEndReads(d, STATUS_DEVICE_NOT_CONNECTED);"; New = "    HmEndReads(d, STATUS_SUCCESS);" },
    @{ Name = "calls-not-waited"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    wait = (BOOLEAN)(d->Calls != 0);"; New = "    wait = FALSE;" },
    @{ Name = "image-not-given"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    RdcuClAwImage(Driver);"; New = "    (void)0;" },
    @{ Name = "desc-count-early"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    RdcuHidPassDescs(inst, &ds);"; New = "    HmLeave(d);`r`n    RdcuHidPassDescs(inst, &ds);`r`n    d->Calls++;" },
    @{ Name = "cancel-begun-taken"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "        if (IoSetCancelRoutine(irp, NULL) != NULL) {"; New = "        if ((IoSetCancelRoutine(irp, NULL), 1)) {" },
    @{ Name = "cancel-not-waited"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    wait = (BOOLEAN)!IsListEmpty(&d->Reads);"; New = "    wait = FALSE;" },
    @{ Name = "read-room-unchecked"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "        n = Len < room ? Len : room;"; New = "        n = Len;" },
    @{ Name = "next-read-not-asked"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    if (d->Open && !IsListEmpty(&d->Reads)) {"; New = "    if (d->Open && IsListEmpty(&d->Reads)) {" },
    @{ Name = "read-before-open"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    if (!d->Open) {`r`n        KeReleaseSpinLock(&d->Lock, irql);`r`n        return HmComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);"; New = "    if (!d->Open && d->Calls < 0) {`r`n        KeReleaseSpinLock(&d->Lock, irql);`r`n        return HmComplete(Irp, STATUS_DEVICE_NOT_CONNECTED, 0);" },
    @{ Name = "status-stall"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    case RDCUCL_E_STALL:`r`n        return STATUS_NOT_SUPPORTED;"; New = "    case RDCUCL_E_STALL:`r`n        return STATUS_UNSUCCESSFUL;" },
    @{ Name = "status-refused"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    case RDCUCL_E_REFUSED:`r`n"; New = "" },
    @{ Name = "feature-got-lost"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "R->Kind == RDCUHID_PR_FEATURE_GET ? R->Got : R->Len"; New = "R->Len" },
    @{ Name = "pending-after-queue"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "       the call returns */`r`n    IoMarkIrpPending(Irp);"; New = "       the call returns */" },
    @{ Name = "packet-unchecked"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "have < sizeof(HID_XFER_PACKET) || "; New = "have < 1 || " },
    @{ Name = "attributes-room"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "if (room < sizeof(HID_DEVICE_ATTRIBUTES)) {"; New = "if (room < 1) {" },
    @{ Name = "report-desc-room"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "if (room < ds.ReportLen) {"; New = "if (room < 1) {" },
    @{ Name = "stop-not-run-down"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    case IRP_MN_STOP_DEVICE:`r`n    case IRP_MN_SURPRISE_REMOVAL:`r`n"; New = "    case IRP_MN_SURPRISE_REMOVAL:`r`n" },
    @{ Name = "polled"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    reg.DevicesArePolled = FALSE;"; New = "    reg.DevicesArePolled = TRUE;" },
    @{ Name = "power-next-unstarted"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    PoStartNextPowerIrp(Irp);`r`n"; New = "" },
    @{ Name = "query-status-unset"; File = "rdcuhdmw.c"; Test = "rdcuhmwt"; Old = "    case IRP_MN_CANCEL_REMOVE_DEVICE:`r`n        Irp->IoStatus.Status = STATUS_SUCCESS;"; New = "    case IRP_MN_CANCEL_REMOVE_DEVICE:" },
    @{ Name = "scale-abs-range"; File = "rdcuhdco.c"; Test = "rdcuhdth"; Old = "    return (LONG)(val * 65535UL / range);"; New = "    return (LONG)(val * 65535UL / 65535UL);" },
    @{ Name = "armed-without-read"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "(h->Pass && (!h->Want || h->PassLen != 0))"; New = "(h->Pass && h->PassLen != 0)" },
    @{ Name = "read-left-asked"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "        h->PassCtx = NULL;`r`n        h->Want = 0;"; New = "        h->PassCtx = NULL;" },
    @{ Name = "two-reads"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "    if (h->Want) {`r`n        RdcuClUnlock(h->Host, tok);`r`n        return RDCUCL_E_BUSY;"; New = "    if (0) {`r`n        RdcuClUnlock(h->Host, tok);`r`n        return RDCUCL_E_BUSY;" },
    @{ Name = "no-split"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "        n = h->RpNIn != 0 ? RpInBytes(h, h->Buf + off, avail) : avail;"; New = "        n = avail;" },
    @{ Name = "cut-report-given"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "        if (n > avail && off == 0) {"; New = "        if (n > avail) {" },
    @{ Name = "desc-unbounded"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "    if (rlen == 0 || rlen > maxc) {"; New = "    if (rlen == 0) {" },
    @{ Name = "short-desc-taken"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "    if (r == RDCUCL_OK && got != rlen) {"; New = "    if (r == RDCUCL_OK && got > rlen) {" },
    @{ Name = "feature-read-as-write"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "            q->Status = HidUsbFeatureGet(h, q->Id, q->Data, q->Len, &q->Got);"; New = "            q->Status = HidUsbFeatureSet(h, q->Id, q->Data, q->Len);" },
    @{ Name = "requests-reversed"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "    if (h->PassTail != NULL) {`r`n        h->PassTail->Next = Req;`r`n    } else {`r`n        h->PassHead = Req;`r`n    }`r`n    h->PassTail = Req;"; New = "    Req->Next = h->PassHead;`r`n    h->PassHead = Req;`r`n    if (h->PassTail == NULL) {`r`n        h->PassTail = Req;`r`n    }" },
    @{ Name = "queued-not-done"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "        q->Status = RDCUCL_E_CANCELLED;`r`n        q->Done(q);"; New = "        q->Status = RDCUCL_E_CANCELLED;" },
    @{ Name = "request-after-gone"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "    if (h->Gone) {`r`n        RdcuClUnlock(h->Host, tok);`r`n        return RDCUCL_E_REFUSED;`r`n    }`r`n    if (h->PassTail"; New = "    if (h->PassTail" },
    @{ Name = "protocol-to-any"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "    if (h->Subclass == 1) {`r`n        r = HidClassReq(Dev, HID_REQ_SET_PROTOCOL, 1,"; New = "    if (h->Subclass <= 1) {`r`n        r = HidClassReq(Dev, HID_REQ_SET_PROTOCOL, 1," },
    @{ Name = "completion-past-reset"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "            if (h->Gone || h->Paused) {`r`n                /* a reset or the detach began since the look above"; New = "            if (0) {`r`n                /* a reset or the detach began since the look above" },
    @{ Name = "short-endpoint-read"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "        if (ep[0] < 7) {"; New = "        if (ep[0] < 2) {" },
    @{ Name = "buffer-one-packet"; File = "rdcuhdco.c"; Test = "rdcuhdtm"; Old = "    if (mp != 0 && mp <= 1024 && longest > h->BufSize) {"; New = "    if (0) {" },
    @{ Name = "reset-wait-unbounded"; File = "rdcuhdco.c"; Test = "rdcuhdts"; Old = "        if (waited >= HID_RESET_WAIT_MS) {"; New = "        if (0) {"; Expected = "the reset's wait ended within the harness limit of 1,000,000 sleeps" },
    @{ Name = "stale-arm-active-left"; File = "rdcuhdco.c"; Test = "rdcuhdts"; Old = "    if (r != RDCUCL_OK || crossed) {"; New = "    if (r != RDCUCL_OK) {"; Expected = "the arm owed: once, on the restored pipe (Active was cleared)" },
    @{ Name = "stale-reset-result-kept"; File = "rdcuhdco.c"; Test = "rdcuhdts"; Old = "        if (r == RDCUCL_E_KEPT && !again) {"; New = "        if (r == RDCUCL_E_KEPT) {"; Expected = "the restored pipe armed once" },
    @{ Name = "stale-reset-goes-on"; File = "rdcuhdco.c"; Test = "rdcuhdts"; Old = "        if (again) {`r`n            /* a reset began inside or beside the pipe's reset"; New = "        if (0) {`r`n            /* a reset began inside or beside the pipe's reset"; Expected = "the stale Work sends no LED request" },
    @{ Name = "stale-arm-not-gated"; File = "rdcuhdco.c"; Test = "rdcuhdts"; Old = "|| h->Kept || h->Stale || h->In == NULL ||"; New = "|| h->Kept || h->In == NULL ||"; Expected = "the reset's end arms nothing while the holder is unsettled" },
    @{ Name = "cancelled-turn-uncounted"; File = "rdcuhdco.c"; Test = "rdcuhdts"; Old = "            RdcuClStall(100);"; New = "            RdcuClStall(100);`r`n            waited -= HID_RESET_TURN_MS;"; Expected = "the reset's wait ended within the harness limit of 1,000,000 sleeps" },
    @{ Name = "stale-waited-again"; File = "rdcuhdco.c"; Test = "rdcuhdts"; Old = "    busy = (BOOLEAN)(h->PipeUsers != 0 && !h->Stale);"; New = "    busy = (BOOLEAN)(h->PipeUsers != 0);"; Expected = "a reset while the holder is stale makes no sleep" },
    @{ Name = "stale-never-ends"; File = "rdcuhdco.c"; Test = "rdcuhdts"; Old = "        h->Stale = 0;`r`n"; New = ""; Expected = "the restored pipe armed once" },
    @{ Name = "passrun-past-reset"; File = "rdcuhdco.c"; Test = "rdcuhdts"; Old = "        q = (h->Gone || h->Paused || h->Kept || h->Stale || h->ResetGen != gen) ? NULL : h->PassHead;"; New = "        q = h->PassHead;"; Expected = "the second request not sent while the reset runs" },
    @{ Name = "passrun-gen-unchecked"; File = "rdcuhdco.c"; Test = "rdcuhdts"; Old = "|| h->Stale || h->ResetGen != gen) ? NULL : h->PassHead;"; New = "|| h->Stale) ? NULL : h->PassHead;"; Expected = "the second request not sent in the pass the reset crossed" }
)

function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # A test with the units of the tree, or, where $From holds a copy of one,
    # that copy in its place; the image or "".
    param([string]$Name, [string]$Dir, [string]$Tool, [string[]]$Opt, [string]$From = "")
    $t = $Tests[$Name]
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "$Name.exe"
    $log = Join-Path $Dir "$Name.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($t.Test)
    foreach ($u in $t.Units.Keys) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $t.Units[$u] $u) }
    }
    $incs = $t.Incs
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        # /Za with MSVC 6.0 alone ("cl"): the WDK 7.1's own headers ("cl64") are not strict C
        $warn = $t.Warn
        if ($Tool -eq "cl") { $warn += $t.Za }
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo @warn @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo @warn @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
    }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-One {
    # The program run with a bound of $TimeoutSec seconds, its output to a file read after it
    # ends; one still running then is ended and answers -1 (an altered copy that hangs is
    # caught; a test that hangs fails).
    param([string]$Exe)
    $runOut = "$Exe.run.log"
    $runErr = "$Exe.run.err"
    Assert-HostTestManifest $Exe
    $p = Start-AltParProgram $Exe $runOut $runErr
    if ($p.WaitForExit($TimeoutSec * 1000)) {
        $p.WaitForExit()
        $code = $p.ExitCode
    } else {
        try { $p.Kill() } catch { if (-not $p.HasExited) { throw } }
        if (-not $p.WaitForExit(30000)) { throw "$Exe still running after $TimeoutSec s and not ended by Kill" }
        $code = -1
    }
    Complete-AltParProgram $p
    $text = @(Get-Content -LiteralPath $runOut) + @(Get-Content -LiteralPath $runErr)
    if ($code -eq -1) { $text += "TIMEOUT after $TimeoutSec s" }
    return @{ Code = $code; Text = $text }
}

function Run-Leg {
    param([string]$Leg, [string]$Tool, [string[]]$Opt)
    $ok = $true
    foreach ($n in $Tests.Keys) {
        $exe = Build-One $n (Join-Path $Out "$Leg\$n") $Tool $Opt
        if ($exe -eq "") { Write-Host "$Leg $n`: BUILD FAILED"; $ok = $false; continue }
        $r = Run-One $exe
        $fails = @($r.Text | Where-Object { $_ -match "^FAIL" })
        $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
        foreach ($f in $fails) { Write-Host "   $f" }
        Write-Host "$Leg $n`: exit $($r.Code), $last"
        if (-not ($r.Code -eq 0 -and $last -match "^$n`: \d+ checks, 0 failures$")) { $ok = $false }
    }
    return $ok
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/O2") })
    foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }

    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $src = Join-Path $Tests[$mu.Test].Units[$mu.File] $mu.File
            $text = [System.IO.File]::ReadAllText($src)
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $exe = Build-One $mu.Test $dir "cl" @("/MD", "/Od") $dir
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            $r = Run-One $exe
            # Caught by a failed check, or by a fault (an exit code below 0).
            $said = @($r.Text | Where-Object { $_ -match "^FAIL" })
            if ($mu.ContainsKey("Expected")) {
                $failed = $said | Where-Object { $_ -clike "FAIL* $($mu.Expected)" } | Select-Object -First 1
                if ($r.Code -eq 0 -or -not $failed) { Write-Host "altered copy $($mu.Name): NOT CAUGHT BY THE EXPECTED CHECK"; return "not caught" }
                Write-Host "altered copy $($mu.Name): exit $($r.Code), $failed"
            }
            if ($r.Code -ge 0 -and ($r.Code -eq 0 -or $said.Count -eq 0)) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host "altered copies: $caught of $($Mutants.Count) caught"
    }

    if (-not $env:WATCOM) {
        Write-Host "ow: NOT RUN (WATCOM)"
    } else {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$($env:WATCOM)\binw;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        $env:LIB = $null
        if (-not (Run-Leg "ow" "ow" @("-ox"))) { $bad = $true }
    }

    $w = $env:RDCU_WDK71
    if (-not $w -or -not (Test-Path -LiteralPath "$w\bin\x86\amd64\cl.exe")) {
        Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
    } else {
        $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
        $env:INCLUDE = "$w\inc\crt;$w\inc\api"
        $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
        if (-not (Run-Leg "wdk71-amd64" "cl64" @("/MT", "/O2"))) { $bad = $true }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}

if ($bad) { exit 1 }
exit 0
