# test-videosm.ps1 - the host test of the webcam's WDM file
# (src\class\video\rdcuvdsm.c; design record 0044, sections 10 and 16;
# roadmap task 8.2, step 4) built and run with the project's compilers on the
# build host (Windows), as a console program with each compiler's own C
# library (a host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-videosm.ps1
#       [-Compiler msvc6,ow] [-Ddk <Windows 2000 DDK>]
#       [-Ddk98 <Windows 98 DDK>] [-Out <dir>] [-Rebuild] [-NoMutants] [-AlterJobs <n>] [-NoKit]
#
# First, with MSVC 6.0, the WDM file compiled against the Windows 2000 DDK's
# headers as a driver is (-Ddk, else RDCU_W2KDDK, else tools\ntddk), with no
# warning, and its object's external symbols read with DUMPBIN: each must be
# a function of the image's other files (the WDM host, the video core, the
# policy, the formats, the controls map), a kernel or HAL export in both of
# scripts\imports\win98-first.exports and win98-second.exports, or a
# StreamClass name the Windows 98 DDK's STREAM.LIB carries (-Ddk98, else
# RDCU_DDK98, else tools\win98ddk-extracted, its all\LIBS_DDK\
# LIB_I386_FREE_STREAM.LIB, else lib\i386\free\STREAM.LIB under it; read as
# text). Where either kit is not found, a line says the kit compile was not
# run. Not the image's link, which is scripts\build-video.ps1's (record 0044,
# section 9, step 5).
#
# Then the test, tests\host\rdcuvdtw.c with tests\host\rdcuvdtx.c (threads
# that take turns), the policy as it is (rdcuvdfl.c) and the test's own small
# stream class and kernel (tests\host\vdsmwdm); the formats' and the controls
# map's headers are src\class\video's (record 0044, section 16, question 918). Then the mutants: copies of rdcuvdsm.c each with
# one rule broken, each built and run, and caught when the test fails.
#
# The base types are in src/include/rdcutypes.h. Exit 0 when the kit compile held,
# the test built without a warning and passed, and every mutant was caught;
# 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow")]
    [string[]]$Compiler = @("msvc6", "ow"),
    [string]$Ddk = "",
    [string]$Ddk98 = "",
    [switch]$Rebuild,
    [string]$Out = "",
    [switch]$NoMutants,
    [switch]$NoKit,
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
if (-not $Ddk) { $Ddk = $env:RDCU_W2KDDK }
if (-not $Ddk) { $Ddk = Join-Path $Root "tools\ntddk" }
if (-not $Ddk98) { $Ddk98 = $env:RDCU_DDK98 }
if (-not $Ddk98) { $Ddk98 = Join-Path $Root "tools\win98ddk-extracted" }
. (Join-Path $PSScriptRoot "testcache.ps1")
. (Join-Path $PSScriptRoot "review.ps1")
$Compiler = Select-ReviewCompiler $Compiler $PSBoundParameters.ContainsKey("Compiler")
if ($Out -eq "") { $Out = Join-Path $Root "out\videosm-test" }
$Out = Resolve-HostTestOut $Out

$Video = "$Root\src\class\video"
$File = "$Video\rdcuvdsm.c"
$Srcs = @("$Root\tests\host\rdcuvdtw.c", "$Root\tests\host\rdcuvdtx.c", $File, "$Video\rdcuvdfl.c")
$Inc = @("$Root\tests\host\vdsmwdm", $Video, "$Root\src\include", "$Root\src\adapt",
    "$Root\src\common", "$Root\tests\host")

$NL = "`r`n"
# Each mutant: a name, the rule it breaks, and its edits (fragment,
# replacement) of rdcuvdsm.c, each fragment found in it exactly once; a
# fragment that begins with a line break ($NL) fixes the line's indent.
$Mutants = @(
    @{ Name = "early-job-wait"; Rule = "a job wait that returns early is accepted";
       Expected = "early video job wait: retry before using the job slot";
       Edits = @(, @('RdcuClAwWaitSignal(&d->JobReady);', '(void)KeWaitForSingleObject(&d->JobReady, Executive, KernelMode, FALSE, NULL);')) },
    @{ Name = "early-exit-wait"; Rule = "an exit wait that returns early is accepted";
       Expected = "early video exit wait: retry before accepting the exit fence";
       Edits = @(, @('RdcuClAwWaitSignal(&d->Exited);', '(void)KeWaitForSingleObject(&d->Exited, Executive, KernelMode, FALSE, NULL);')) },
    @{ Name = "failed-start-join-once"; Rule = "a failed start answered after one join that did not take the thread's end";
       Edits = @(, @(("            while (!d->JoinOk) {",
                 "                LARGE_INTEGER t;",
                 "                t.QuadPart = -10 * 10000;",
                 "                (void)KeDelayExecutionThread(KernelMode, FALSE, &t);",
                 "                VsJoinAsk(d);",
                 "            }",
                 "" -join $NL), "")) },
    @{ Name = "timer-before-start"; Rule = "the class timer armed before the start has its result (question 838)";
       Edits = @(, @("        /* the device's queue stays not ready while the start is held */", "        d->TimerArmed = TRUE; StreamClassScheduleTimer(NULL, d, VS_TIMER_US, VsTimer, d);")) },
    @{ Name = "start-completed-at-low"; Rule = "the start completed from the Low callback, not by the LowToHigh step";
       Edits = @(, @("    StreamClassCallAtNewPriority(NULL, d, LowToHigh, VsHigh, d);", "    VsHigh(d);")) },
    @{ Name = "failed-start-not-joined"; Rule = "a failed start completed before its thread has ended";
       Edits = @(, @(("        if (!NT_SUCCESS(d->BootStatus)) {",
                 "            VsJoinAsk(d);",
                 "            while (!d->JoinOk) {",
                 "                LARGE_INTEGER t;",
                 "                t.QuadPart = -10 * 10000;",
                 "                (void)KeDelayExecutionThread(KernelMode, FALSE, &t);",
                 "                VsJoinAsk(d);",
                 "            }",
                 "        }",
                 "" -join $NL), "")) },
    @{ Name = "thread-object-on-98"; Rule = "the thread object referenced and waited on where WDM 1.10 is not available (question 894)";
       Edits = @(, @("        if (d->WaitThread &&", "        if (1 &&")) },
    @{ Name = "thread-object-not-waited"; Rule = "the thread object not waited on where WDM 1.10 is available (question 894)";
       Edits = @(, @("        KeWaitForSingleObject(d->ThreadObj, Executive, KernelMode, FALSE, NULL);", "        ;")) },
    @{ Name = "host-started-by-item"; Rule = "the WDM host started on the executive work item, not the private thread";
       Edits = @(, @("    st = PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, VsThread, d);", "    (void)VsStart(d); st = PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, VsThread, d);")) },
    @{ Name = "read-completed-empty"; Rule = "a read with no frame after one wait completed empty (question 895)";
       Edits = @(, @("        } else d->HaveFill = TRUE;      /* held for its next wait, or its cancel */", "        } else { d->HaveFill = FALSE; VsFinish(d, &d->Work, UVFLOW_OK, 0); }")) },
    @{ Name = "wait-not-ended"; Rule = "the fill's wait not ended for a cancel or a property request (questions 895, 921)";
       Edits = @(, @("            InterlockedExchange(&d->StopWait, 1);", "            ;")) },
    @{ Name = "error-frames-given"; Rule = "a frame with an error or cut short given to a read";
       Edits = @(, @(("            if (h->Flags & 3) {",
                 "                /* an error in it (bit 0) or cut short (bit 1): not given */",
                 "                d->FillDrops++;",
                 "                continue;",
                 "            }",
                 "" -join $NL), "")) },
    @{ Name = "missed-frames-uncounted"; Rule = "frames no read took not counted as drops";
       Edits = @(, @("            if (d->HaveSeq && h->Sequence > d->LastSeq + 1) d->FillDrops += h->Sequence - d->LastSeq - 1;", "            ;")) },
    @{ Name = "drops-not-kept"; Rule = "a fill's drops not added to the stream's";
       Edits = @(, @("        d->Drops += d->FillDrops;", "        ;")) },
    @{ Name = "stop-after-completion"; Rule = "a stop or close completed before the camera is stopped";
       Edits = @(, @("            VsGive(d, VS_JOB_STOP);", "            VsFinish(d, &w, UVFLOW_OK, 0); VsGive(d, VS_JOB_STOP);")) },
    @{ Name = "power-down-keeps-camera"; Rule = "a power-down that leaves the camera streaming";
       Edits = @(, @("        if (w.Command == UVFLOW_CLOSE || w.Command == UVFLOW_POWER_DOWN ||", "        if (w.Command == UVFLOW_CLOSE ||")) },
    @{ Name = "host-kept-at-removal"; Rule = "the WDM host not stopped by a surprise removal";
       Edits = @(, @("    if (d->Removed && d->HostRunning) {$NL        RdcuClWhStop(d->Host);$NL        d->HostRunning = FALSE;$NL        d->Inst = NULL;$NL    }$NL", "")) },
    @{ Name = "timer-after-last"; Rule = "a class timer armed after SRB_UNINITIALIZE_DEVICE is completed";
       Edits = @(, @("$NL        VsDone(s, STATUS_SUCCESS);  /* the last access */", "$NL        VsDone(s, STATUS_SUCCESS); d->TimerArmed = TRUE; StreamClassScheduleTimer(NULL, d, VS_TIMER_US, VsTimer, d);")) },
    @{ Name = "write-after-last"; Rule = "the device's storage written after SRB_UNINITIALIZE_DEVICE is completed";
       Edits = @(, @("$NL        VsDone(s, STATUS_SUCCESS);  /* the last access */", "$NL        VsDone(s, STATUS_SUCCESS); d->Ready = FALSE;")) },
    @{ Name = "end-by-timer"; Rule = "the uninitialize left to a class timer armed beside the end's LowToHigh step";
       Edits = @(, @("    d->Joined = d->JoinOk;", "    d->Joined = d->JoinOk; d->TimerArmed = TRUE; StreamClassScheduleTimer(NULL, d, VS_TIMER_US, VsTimer, d);")) },
    @{ Name = "vmm-handle-kept"; Rule = "9x closes the creation handle without using it to join";
       Edits = @(, @("            (void)ZwClose(h);", "            d->ThreadHandle = h;")) },
    @{ Name = "vmm-stale-thread-object"; Rule = "a stale object remains available to the 9x join";
       Edits = @(, @("            d->ThreadObj = NULL;$NL            d->ThreadHandle = NULL;", "            d->ThreadObj = (PVOID)h;$NL            d->ThreadHandle = NULL;")) },
    @{ Name = "vmm-stale-thread-handle"; Rule = "a stale handle remains available to the 9x join";
       Edits = @(, @("            d->ThreadHandle = NULL;$NL            (void)ZwClose(h);", "            d->ThreadHandle = h;$NL            (void)ZwClose(h);")) },
    @{ Name = "thread-handle-not-waited"; Rule = "the thread's end taken from its Exited event alone where its object is not waited on (question 894)";
       Edits = @(, @("NTSTATUS st = ZwWaitForSingleObject(d->ThreadHandle, FALSE, NULL);", "NTSTATUS st = STATUS_SUCCESS;")) },
    @{ Name = "thread-handle-not-kept"; Rule = "the thread's handle closed where its object is not waited on, so the join has nothing to wait for (question 894)";
       Edits = @(, @("            else d->ThreadHandle = h;", "            else (void)ZwClose(h);")) },
    @{ Name = "stop-busy-taken"; Rule = "a stop the core refuses as busy completed as if the camera had stopped (question 922)";
       Edits = @(, @("        if (r != RDCUCL_E_BUSY) return r;", "        if (1) return (r == RDCUCL_E_BUSY) ? RDCUCL_OK : r;")) },
    @{ Name = "boot-pause-restored"; Rule = "a timed pause in place of the start's item having left this image (question 894)";
       Edits = @(, @("    RdcuClAwWaitSignal(&d->Boot.Done);$NL", "    RdcuClAwWaitSignal(&d->Boot.Done);$NL    {$NL        LARGE_INTEGER p;$NL        p.QuadPart = -100000;$NL        (void)KeDelayExecutionThread(KernelMode, FALSE, &p);$NL    }$NL")) },
    @{ Name = "write-after-end-step"; Rule = "the device's storage written by the end's Low step after it asks the LowToHigh step";
       Edits = @(, @("    StreamClassCallAtNewPriority(NULL, d, LowToHigh, VsEnd, d);", "    StreamClassCallAtNewPriority(NULL, d, LowToHigh, VsEnd, d); d->Joined = FALSE;")) },
    @{ Name = "range-kind-wrong"; Rule = "a control's range given as plain ranges, not stepped";
       Edits = @(, @("        d->PcMembers[i][0].MembersHeader.MembersFlags = KSPROPERTY_MEMBER_STEPPEDRANGES;", "        d->PcMembers[i][0].MembersHeader.MembersFlags = KSPROPERTY_MEMBER_RANGES;")) },
    @{ Name = "default-unmarked"; Rule = "a control's default, but contrast's, not marked as the default";
       Edits = @(, @("        d->PcMembers[i][1].MembersHeader.Flags = KSPROPERTY_MEMBER_FLAG_DEFAULT;", "        d->PcMembers[i][1].MembersHeader.Flags = i == 1 ? KSPROPERTY_MEMBER_FLAG_DEFAULT : 0;")) },
    @{ Name = "close-keeps-camera"; Rule = "a close that leaves the camera streaming";
       Edits = @(, @("        if (w.Command == UVFLOW_CLOSE || w.Command == UVFLOW_POWER_DOWN ||", "        if (w.Command == UVFLOW_POWER_DOWN ||")) },
    @{ Name = "map-cancel-dropped"; Rule = "a read whose IRP was cancelled at its mapping made ready uncancelled";
       Edits = @(, @("        if (d->MapCancel) (void)UvFlowCancel(&d->Flow, rd->Srb);", "        ;")) },
    @{ Name = "mapped-mdl-remapped"; Rule = "an MDL mapped already mapped again";
       Edits = @(, @(("    if (mdl->MdlFlags & (MDL_MAPPED_TO_SYSTEM_VA | MDL_SOURCE_IS_NONPAGED_POOL))",
                 "        rd->Data = (PUCHAR)mdl->MappedSystemVa;",
                 "    else",
                 "        rd->Data = (PUCHAR)MmMapLockedPages(mdl, KernelMode);",
                 "" -join $NL), "    rd->Data = (PUCHAR)MmMapLockedPages(mdl, KernelMode);$NL")) },
    @{ Name = "mdl-bound-unchecked"; Rule = "a read whose extent passes its MDL mapped";
       Edits = @(, @("        h->FrameExtent < need || h->FrameExtent > MmGetMdlByteCount(mdl)) return;", "        h->FrameExtent < need) return;")) },
    @{ Name = "stop-word-late"; Rule = "the timer's word heard only when the core has no frame";
       Edits = @(, @("        if (InterlockedCompareExchange(&d->StopWait, 0, 0)) {$NL            d->FillOutcome = VS_FILL_NONE;$NL            return;$NL        }$NL", "")) },
    @{ Name = "frame-failure-held"; Rule = "a read whose frame call failed held for another wait (question 924)";
       Edits = @(, @("            d->FillOutcome = VS_FILL_FAILED;", "            d->FillOutcome = VS_FILL_NONE;")) },
    @{ Name = "mjpeg-any-size"; Rule = "an MJPEG frame of another size given";
       Edits = @(, @("        if (h->FourCC != WINUSB_FCC_MJPG || h->Width != e->Width || h->Height != e->Height ||", "        if (h->FourCC != WINUSB_FCC_MJPG ||")) },
    @{ Name = "interval-kept"; Rule = "the policy's 100 ms interval kept at the open (question 890)";
       Edits = @(, @("        (void)UvFlowSetInterval(&d->Flow, 0);", "        ;")) },
    @{ Name = "extent-unchecked"; Rule = "a read whose buffer is shorter than the open format's frame mapped";
       Edits = @(, @("        h->FrameExtent < need || h->FrameExtent > MmGetMdlByteCount(mdl)) return;", "        h->FrameExtent > MmGetMdlByteCount(mdl)) return;")) },
    @{ Name = "set-format-any"; Rule = "a format other than the open one set while open";
       Edits = @(, @("            (s->Command == SRB_SET_DATA_FORMAT && i != d->OpenIndex) ? STATUS_NOT_SUPPORTED :", "            0 ? STATUS_NOT_SUPPORTED :")) },
    @{ Name = "picture-number-unset"; Rule = "the frame information's picture number not given";
       Edits = @(, @("                    fi->PictureNumber = (LONGLONG)(d->Pictures + d->Drops);", "                    ;")) },
    @{ Name = "duration-unset"; Rule = "a frame's duration not given";
       Edits = @(, @("                h->Duration = d->Committed;", "                ;")) },
    @{ Name = "start-retried"; Rule = "a failed camera start tried again by every read of the open (question 924)";
       Edits = @(, @("            /* kept until a stop: later reads of this open fail too (question 924) */$NL            d->StartFailed = TRUE;", "            /* kept until a stop: later reads of this open fail too (question 924) */$NL            ;")) },
    @{ Name = "removed-read-taken"; Rule = "a read after a surprise removal not failed STATUS_DEVICE_REMOVED";
       Edits = @(, @("       a client stops reading (uvcm1.c 118-122) */$NL    if (d->Removed) {$NL        VsDone(s, STATUS_DEVICE_REMOVED);$NL        return;$NL    }$NL", "       a client stops reading (uvcm1.c 118-122) */ $NL")) },
    @{ Name = "join-inside-class"; Rule = "the private thread's end waited for inside the serialization";
       Edits = @(, @("    KeSetEvent(&d->JobReady, IO_NO_INCREMENT, FALSE);$NL    StreamClassCallAtNewPriority(NULL, d, Low, VsEndLow, d);", "    KeSetEvent(&d->JobReady, IO_NO_INCREMENT, FALSE);$NL    VsJoinAsk(d); StreamClassCallAtNewPriority(NULL, d, Low, VsEndLow, d);")) },
    @{ Name = "start-not-cleared"; Rule = "a start after an uninitialize begun from what the last one left";
       Edits = @(, @("        VsZero(d, sizeof(*d));", "        ;")) },
    @{ Name = "close-after-uninit-refused"; Rule = "the client's close after the uninitialize not succeeding";
       Edits = @(, @("           (uvcm1.c 281-287) */$NL        if (!d->Ready) {$NL            VsDone(s, STATUS_SUCCESS);$NL            return;$NL        }$NL", "           (uvcm1.c 281-287) */ ;$NL")) },
    @{ Name = "cancel-ignored"; Rule = "a cancel not passed to the policy";
       Edits = @(, @("    if (d->Ready) (void)UvFlowCancel(&d->Flow, s);", "    ;")) },
    @{ Name = "mapped-in-class"; Rule = "a read's buffer mapped inside the serialization, not on the private thread";
       Edits = @(, @("    d->Read[t.Slot].State = VS_RD_MAP;", "    d->Read[t.Slot].State = VS_RD_MAP; d->MapSlot = t.Slot; VsMapJob(d);")) },
    @{ Name = "property-in-class"; Rule = "a property's call of the core made inside the serialization (question 921)";
       Edits = @(, @("            VsGive(d, VS_JOB_PROP);", "            VsPropJob(d); VsGive(d, VS_JOB_PROP);")) },
    @{ Name = "image-not-held"; Rule = "the driver object given to the URB adapter for the image's hold (record 0031, section 14)";
       Edits = @(, @("    RdcuClAwImage(Driver);", "    ;")) },
    @{ Name = "frames-not-told"; Rule = "the device not in the image's list, so the core's word of a frame is lost (question 920)";
       Edits = @(@("    ULONG i, n;$NL", "    ULONG i, n;$NL    (void)VsListAdd;$NL"),
                 @("    VsListAdd(d);$NL", "    ;$NL")) },
    @{ Name = "s2-size-unchecked"; Rule = "white balance component's request taken at KSPROPERTY_VIDEOPROCAMP_S's size, short of its Value2";
       Edits = @(, @("    if ((set ? p->PropertyInputSize : p->PropertyOutputSize) < VsProcAmpSize(c)) {", "    if ((set ? p->PropertyInputSize : p->PropertyOutputSize) < sizeof(KSPROPERTY_VIDEOPROCAMP_S)) {")) },
    @{ Name = "s2-value2-not-answered"; Rule = "white balance component's blue not answered in Value2";
       Edits = @(, @("            ((VS_PROCAMP_S2 *)out)->Value2 = d->PropOut.Value2;", "")) },
    @{ Name = "s2-value2-not-passed"; Rule = "white balance component's blue not passed to the map on a set";
       Edits = @(, @("    d->PropValue2 = set && c->Values == 2 ? ((VS_PROCAMP_S2 *)v)->Value2 : 0;", "    d->PropValue2 = 0;")) },
    @{ Name = "set-offered-read-only"; Rule = "a set offered in the tables for a control the map gives no mode";
       Edits = @(, @("        if (c->Capabilities == 0) d->PcItem[i].SetPropertyHandler = NULL;", "")) },
    @{ Name = "set-read-only-taken"; Rule = "a set of a control the map gives no mode passed to the map";
       Edits = @(, @("    if (set && c->Capabilities == 0) {$NL        VsDone(s, STATUS_NOT_SUPPORTED);             /* its item offers no set (question 1065) */$NL        return;$NL    }$NL", "")) },
    @{ Name = "component-one-range"; Rule = "white balance component given one range and one default";
       Edits = @(, @("        ULONG n = c->Values == 2 ? 2 : 1;", "        ULONG n = 1;")) },
    @{ Name = "component-data-size"; Rule = "white balance component's data given KSPROPERTY_VIDEOPROCAMP_S's size";
       Edits = @(, @("        d->PcItem[i].MinData = VsProcAmpSize(c);", "        d->PcItem[i].MinData = sizeof(KSPROPERTY_VIDEOPROCAMP_S);")) },
    @{ Name = "blue-step-from-red"; Rule = "white balance component's blue step taken from red's";
       Edits = @(, @("        d->PcStep[i][1].SteppingDelta = c->Step2;", "        d->PcStep[i][1].SteppingDelta = c->Step;")) },
    @{ Name = "mismatch-not-detected"; Rule = "the camera's differing start answer not caught (question 1119)";
       Edits = @(, @(("        if (out.FourCC != e->SourceFourCC || out.Width != e->Width || out.Height != e->Height) {",
                 "            RDCUCL_STATUS sr = VsStopCore(d);",
                 "            if (sr == RDCUCL_OK || sr == RDCUCL_E_GONE) d->Streaming = FALSE;",
                 "            d->StartFailed = TRUE;",
                 "            return;",
                 "        }",
                 "" -join $NL), "")) }
)

function Build-Test {
    # Builds the test from $Srcs into $Dir. Returns the exe path, or "" when
    # the build failed; $script:Warn gets the warnings. The image's lock,
    # taken by the reuse check, is kept for the caller, which lets it go
    # (Exit-TestLock) once the test program has run; it is let go here on a
    # failed build and on anything that throws.
    param([string]$C, [string]$Dir, [string[]]$Srcs)
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcuvdtw.exe"
    $log = Join-Path $Dir "rdcuvdtw.build.log"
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
            $stamp = Get-TestStamp "cl.exe" (@($srcs) + $HostTestManifestInputs) $inc "-nologo -W3 /WX -MT $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestCl $exe -nologo -W3 /WX -MT @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX -MT @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log }; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt -bm $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt -bm @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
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

function Read-List([string]$Path) {
    # The module!name lines of a list, comments and blank lines left out.
    $set = @{}
    foreach ($l in [System.IO.File]::ReadAllLines($Path)) {
        $t = $l.Trim()
        if ($t -eq "" -or $t.StartsWith("#")) { continue }
        $set[$t.ToLowerInvariant()] = 1
    }
    return $set
}

function Test-Kit {
    # The WDM file compiled against the 2000 DDK's headers, as a driver is,
    # and its externals checked (see the head of this file). Returns $true
    # when it holds.
    param([string]$Dir)
    $vc = "$($env:RDCU_MSVC6)\VC98\BIN"
    if (-not (Test-Path -LiteralPath "$Ddk\inc\ddk\wdm\strmini.h")) { Write-Host "kit: not run, no Windows 2000 DDK at $Ddk"; return $true }
    # the extracted layout of docs\build-and-test.md, else the DDK's own
    $stream = "$Ddk98\all\LIBS_DDK\LIB_I386_FREE_STREAM.LIB"
    if (-not (Test-Path -LiteralPath $stream)) { $stream = "$Ddk98\lib\i386\free\STREAM.LIB" }
    if (-not (Test-Path -LiteralPath $stream)) { Write-Host "kit: not run, no Windows 98 DDK STREAM.LIB under $Ddk98"; return $true }
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $obj = Join-Path $Dir "rdcuvdsm.obj"
    $log = Join-Path $Dir "kit.log"
    if (Test-Path -LiteralPath $obj) { Remove-Item -LiteralPath $obj -Force }
    $cf = @("/nologo", "/c", "/W3", "/WX", "/Gz", "/Gy", "/GF", "/Zp8", "/Zl", "/D_X86_=1", "/Di386=1", "/DSTD_CALL",
            "/DCONDITION_HANDLING=1", "/DNT_UP=1", "/DNT_INST=0", "/DWIN32=100", "/D_NT1X_=100", "/DWINNT=1",
            "/D_WIN32_WINNT=0x0500", "/DWIN32_LEAN_AND_MEAN=1", "/DDEVL=1", "/Oxs", "/DDBG=0")
    $inc = @("/I$Ddk\inc\ddk\wdm", "/I$Ddk\inc\ddk", "/I$Ddk\inc", "/I$($env:RDCU_MSVC6)\VC98\Include",
             "/I$Video", "/I$Root\src\include", "/I$Root\src\adapt", "/I$Root\src\common")
    $savedInc = $env:INCLUDE
    $old = $ErrorActionPreference
    try {
        $env:INCLUDE = ""
        $ErrorActionPreference = "Continue"
        Invoke-HostBuildTool "$vc\CL.EXE" ($cf + $inc + @("/Fo$obj", $File)) $log *> $log
        if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) {
            Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log))
            Invoke-HostBuildTool "$vc\CL.EXE" ($cf + $inc + @("/Fo$obj", $File)) $log *> $log
        }
        $rc = $LASTEXITCODE
    } finally {
        $env:INCLUDE = $savedInc
        $ErrorActionPreference = $old
    }
    if ($rc -ne 0 -or -not (Test-Path -LiteralPath $obj) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Write-Host "kit: rdcuvdsm.c did not compile against the 2000 DDK with no warning:"
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return $false
    }
    $ErrorActionPreference = "Continue"
    $sym = @(Invoke-HostBuildTool "$vc\DUMPBIN.EXE" @("/symbols", $obj) $log 2>&1 | ForEach-Object { "$_" })
    $dumpRc = $LASTEXITCODE
    $ErrorActionPreference = $old
    if ($dumpRc -ne 0) { Write-Host "kit: DUMPBIN failed, exit $dumpRc"; return $false }
    # The image's other files: each function and table their headers declare
    # (the formats' and the controls map's from src\class\video; the URB
    # adapter's, for the image's hold).
    $own = @{}
    $heads = @("$Root\src\adapt\rdcuclwh.h", "$Root\src\adapt\rdcuclaw.h", "$Video\rdcuvdco.h", "$Video\rdcuvdfl.h")
    $heads += @("$Root\src\common\rdcuplat.h", "$Video\rdcuvdfm.h", "$Video\rdcuvdpc.h")
    foreach ($h in $heads) {
        $t = [System.IO.File]::ReadAllText($h)
        foreach ($m in [regex]::Matches($t, '\b((RdcuClWh|RdcuClAw|RdcuPlat|RdcuVd|UvFlow|UvOwn|UvdPc)\w+)\s*\(')) { $own[$m.Groups[1].Value] = 1 }
        foreach ($m in [regex]::Matches($t, 'extern\s+const\s+\w+\s+(\w+)\s*;')) { $own[$m.Groups[1].Value] = 1 }
    }
    $first = Read-List "$Root\scripts\imports\win98-first.exports"
    $second = Read-List "$Root\scripts\imports\win98-second.exports"
    $streamText = [System.Text.Encoding]::ASCII.GetString([System.IO.File]::ReadAllBytes($stream))
    $names = @{}
    foreach ($t in $sym) {
        if ($t -notmatch '\bUNDEF\b' -or $t -notmatch '\bExternal\b' -or $t -notmatch '\|\s*(\S+)') { continue }
        # the name for the lists; the decorated symbol, its import prefix
        # alone taken off, for the library
        $raw = $Matches[1] -replace '^__imp_', ''
        $n = $raw -replace '^[_@]', '' -replace '@\d+$', ''
        $names[$n] = $raw
    }
    if ($names.Count -eq 0) { Write-Host "kit: DUMPBIN gave no external symbol"; return $false }
    $ok = $true
    foreach ($n in ($names.Keys | Sort-Object)) {
        if ($own.ContainsKey($n)) { continue }
        if ($n -like "StreamClass*") {
            # a symbol of the library, its stdcall decoration whole
            if ($streamText -match ('(?<![A-Za-z0-9_@])' + [regex]::Escape($names[$n]) + '(?![A-Za-z0-9_@])')) { continue }
            Write-Host "kit: $n is not in the Windows 98 DDK's STREAM.LIB"
            $ok = $false
            continue
        }
        $both = $false
        foreach ($m in @("ntoskrnl.exe", "hal.dll")) {
            $k = "$m!$n".ToLowerInvariant()
            if ($first.ContainsKey($k) -and $second.ContainsKey($k)) { $both = $true }
        }
        if (-not $both) {
            Write-Host "kit: $n is not a kernel or HAL export of both Windows 98 lists, nor the image's"
            $ok = $false
        }
    }
    if ($ok) { Write-Host ("kit: rdcuvdsm.c compiled against the 2000 DDK, no warning; {0} externals, each the image's, both Windows 98 lists' or STREAM.LIB's" -f $names.Count) }
    Write-Host ("kit: externals: " + (($names.Keys | Sort-Object) -join " "))
    return $ok
}

$bad = $false
if ($Compiler -notcontains "msvc6") { Write-Host "kit: not run, MSVC 6.0 is not among the compilers asked" }
$FileText = [System.IO.File]::ReadAllText($File)
foreach ($c in $Compiler) {
    $dir = Join-Path $Out $c
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $oldPath = $env:PATH
    $oldInc = $env:INCLUDE
    $oldLib = $env:LIB
    # The whole of this compiler's folder is this run's while it writes the
    # mutants' sources there: a second run with the same -Out waits for it.
    $runLock = Join-Path $dir "videosm-run"
    try {
        if (-not (Enter-TestLock $runLock)) { Write-Host "$c`: another run holds $dir"; $bad = $true; continue }
        if ($c -eq "msvc6") {
            if (-not $env:RDCU_MSVC6) { Write-Host "$c`: RDCU_MSVC6 not set"; $bad = $true; continue }
            $m = $env:RDCU_MSVC6
            $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$oldPath"
            $env:INCLUDE = "$m\VC98\INCLUDE"
            $env:LIB = "$m\VC98\LIB"
            $kitDirs = @("$m\VC98\BIN", "$m\Common\MSDev98\Bin")
            if ($NoKit) { Write-Host "kit: not run, -NoKit given" }
            elseif (-not (Test-Kit (Join-Path $dir "kit"))) { $bad = $true }
        } else {
            if (-not $env:WATCOM) { Write-Host "$c`: WATCOM not set"; $bad = $true; continue }
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$oldPath"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
            $env:LIB = ""
            $kitDirs = @($bin)
        }
        $exe = Build-Test $c $dir $Srcs
        if ($exe -eq "") {
            Write-Host "$c rdcuvdtw: BUILD FAILED"
            $bad = $true
            continue
        }
        try { $outText = Invoke-SuiteTestImage $exe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $exe }
        $outText | ForEach-Object { Write-Host "   $_" }
        Write-Host ("{0} rdcuvdtw: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
        $script:Warn | ForEach-Object { Write-Host "   $_" }
        if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        if ($NoMutants) { continue }
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $text = $FileText
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0 -or $text.IndexOf($e[0], $at + 1, [System.StringComparison]::Ordinal) -ge 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in rdcuvdsm.c once" -f $c, $mu.Name)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            $mfile = Join-Path $mdir "rdcuvdsm.c"
            [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
            $msrc = @($Srcs | ForEach-Object { if ($_ -eq $File) { $mfile } else { $_ } })
            $mexe = Build-Test $c $mdir $msrc
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may crash the test; its report on standard error
            # must not stop this script
            $ErrorActionPreference = "Continue"
            try { $mout = @(Invoke-SuiteTestImage $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^(rdcuvdtw:|FAIL|FATAL)" } | Select-Object -Last 1)
            if ($mrc -eq 0) {
                Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT" -f $c, $mu.Name, $mu.Rule)
                return "not caught"
            }
            if ($mu.ContainsKey("Expected")) {
                $summary = $mout | Where-Object { $_ -clike "FAIL*: $($mu.Expected)" } | Select-Object -First 1
                if (-not $summary) {
                    Write-Host ("{0} mutant {1}: NOT CAUGHT BY THE EXPECTED CHECK" -f $c, $mu.Name)
                    return "not caught"
                }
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
