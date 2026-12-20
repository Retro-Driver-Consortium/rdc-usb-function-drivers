# test-aues.ps1 - the host test of the audio core's stream engine
# (src\class\audio\rdcuaues.c; design record 0043; roadmap task 7.10, step 1),
# built and run with the project's compilers on the build host (Windows), as
# console programs with each compiler's own C library (a host test is not
# driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-aues.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild]
#       [-NoMutants] [-AlterJobs <n>]
#
# The test: tests\host\rdcuautp.c, the engine on fake isochronous rows (the
# fake lower edge tests\host\rdcuclfl.c, with the frame query and each
# packet's own answer, bound to the fake host tests\host\rdcuclfh.c by
# rdcuclfb.c, with its stacks rdcuclfw.c). The bus frame query's answer
# over the interim seam (src\adapt\rdcuclsf.c, record 0008, section 20) and
# its test tests\host\rdcuclsft.c were removed with the seam (record 0016, section 20). Then the mutants: copies of rdcuaues.c each with one rule
# broken, each built and run with rdcuautp.c, and caught when a test fails.
# The base types are in src/include/rdcutypes.h. Exit 0 when every test built without a warning and
# passed, and every mutant was caught; 1 otherwise.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\aues-test" }
$Out = Resolve-HostTestOut $Out

$Audio = "$Root\src\class\audio"
$H = "$Root\tests\host"
$WatchRefs = Join-Path $H "rdcuauwk.h"
$Engine = @("$Audio\rdcuaues.c", "$Audio\rdcuaupl.c", "$Audio\rdcuaura.c", "$Audio\rdcuaufb.c",
            "$Audio\rdcuaupc.c", "$Audio\rdcuaucv.c")
$Tests = [ordered]@{
    "rdcuautp"  = @("$H\rdcuautp.c", "$H\rdcuclfl.c", "$H\rdcuclfb.c", "$H\rdcuclfh.c", "$H\rdcuclfw.c") + $Engine
}
$Inc = @("$Audio", "$Root\src\include", "$H")

$NL = "`r`n"
# Each mutant: a name, the rule it breaks, and its edits (fragment,
# replacement) of rdcuaues.c.
$AdmitBlock = @(
    "    if (cfg->Admit != NULL) {",
    "        pl.MemoryBytes = total;",
    "        pl.DataPipe = es->DataPipe;",
    "        pl.FbPipe = es->FbPipe;",
    "        st = cfg->Admit(cfg->Context, &pl);",
    "        if (st != RDCUCL_OK)",
    "            goto fail;",
    "    }",
    ""
) -join "`r`n"
$Mutants = @(
    @{ Name = "host-admit-keeps-planned-slots"; Rule = "the initial submissions do not follow admission";
       Assertion = "admit: lower the in-flight queue and growth limit to three";
       Edits = @(@("        s->Used = s->Feedback;", "        s->Used = (UCHAR)(s->Feedback || i - RDCUAU_ES_FB_SLOTS < es->Queue);"),
                 @("    for (i = 0; i < RDCUAU_ES_DATA_MAX; i++)$NL        es->Slot[RDCUAU_ES_FB_SLOTS + i].Used = (UCHAR)(i < es->Queue);$NL", "")) },
    @{ Name = "host-admit-raises-queue"; Rule = "the host raises Queue above the plan";
       Assertion = "admit: cap a raised queue and adopt a lowered maximum";
       Edits = @(, @("    if (pl.Queue > es->Queue)$NL        pl.Queue = es->Queue;$NL", "")) },
    @{ Name = "host-admit-raises-maximum"; Rule = "the host raises QueueMax above the plan";
       Assertion = "admit: cap a raised maximum and adopt a lowered queue";
       Edits = @(, @("    if (pl.QueueMax > es->QueueMax)$NL        pl.QueueMax = es->QueueMax;$NL", "")) },
    @{ Name = "host-admit-lowers-below-three"; Rule = "the host lowers Queue below three";
       Assertion = "admit: refuse a queue below the minimum";
       Edits = @(, @("    if (pl.Queue < (es->Queue < 3 ? es->Queue : 3)) {$NL        st = RDCUCL_E_PARAM;$NL        goto fail;$NL    }$NL", "")) },
    @{ Name = "host-admit-maximum-below-queue"; Rule = "the maximum is smaller than the queue";
       Assertion = "admit: refuse a maximum below the queue";
       Edits = @(, @("    if (pl.QueueMax < pl.Queue) {$NL        st = RDCUCL_E_PARAM;$NL        goto fail;$NL    }$NL", "")) },
    @{ Name = "host-admit-before-open"; Rule = "the host sees no open pipes at admission";
       Edits = @(@($AdmitBlock, ""),
                 @("    /* question 360: the alternate selected under the pacing */", "${AdmitBlock}    /* question 360: the alternate selected under the pacing */")) },
    @{ Name = "host-repeat-growth"; Rule = "each failed transfer in one gap grows the queue";
       Edits = @(, @("            if (!es->GrowRun)", "            if (es->Cfg.GrowMs != 0)")) },
    @{ Name = "host-admit-ignored"; Rule = "a host admission failure is ignored";
       Assertion = "admit: callback status passes through";
       Edits = @(, @("        st = cfg->Admit(cfg->Context, &pl);", "        (void)cfg->Admit(cfg->Context, &pl); st = RDCUCL_OK;")) },
    @{ Name = "host-no-doubling"; Rule = "the original packets per transfer cap the host target";
       Edits = @(, @("n > RDCUAU_ES_DATA_MAX / 2 && packets", "n > RDCUAU_ES_DATA_MAX && packets")) },
    @{ Name = "v1-ff-gone-cancel"; Rule = "a gone source or unasked synch cancel is retried";
       Edits = @(, @("            EsFail(es, st);$NL        } else if (!stop && (st == RDCUCL_E_CANCELLED || st == RDCUCL_E_GONE)) {$NL", "")) },
    @{ Name = "v1-ff-version"; Rule = "UAC2 enables feed-forward";
       Edits = @(, @("*ff = (BOOLEAN)(cfg->Version == 1 && cfg->Capture && sync == 2 &&", "*ff = (BOOLEAN)(cfg->Capture && sync == 2 &&")) },
    @{ Name = "v1-ff-capacity"; Rule = "too small a synch endpoint accepted";
       Edits = @(, @("EsCapacity(cfg->FbEp) >= (cfg->HighSpeed ? 4UL : 3UL));", "EsCapacity(cfg->FbEp) >= 1UL);")) },
    @{ Name = "v1-ff-rate"; Rule = "feed-forward rate changed";
       Edits = @(, @("es->FfValue = RdcuUacConvFf(cfg->Rate, (int)cfg->HighSpeed);", "es->FfValue = RdcuUacConvFf(48000, (int)cfg->HighSpeed);")) },
    @{ Name = "v1-ff-stride"; Rule = "full-speed Ff sent as four bytes";
       Edits = @(, @("es->FbStride = es->Feedforward ? (cfg->HighSpeed ? 4 : 3)", "es->FbStride = es->Feedforward ? 4")) },
    @{ Name = "v1-ff-each-packet"; Rule = "only first synch packet filled";
       Edits = @(, @("if (s->Feedback && es->Feedforward) {$NL        for (i = 0; i < s->Packets; i++)", "if (s->Feedback && es->Feedforward) {$NL        for (i = 0; i < 1; i++)")) },
    @{ Name = "v1-ff-delivery-forgotten"; Rule = "delivery not remembered";
       Edits = @(, @("                es->FfDelivered = TRUE;", "                es->FfDelivered = FALSE;")) },
    @{ Name = "v1-ff-run-not-reset"; Rule = "successful delivery keeps failed startup run";
       Edits = @(, @("                es->FfRun = 0;", "                ;")) },
    @{ Name = "v1-ff-eighth-ignored"; Rule = "startup never ends after eight failures";
       Edits = @(, @("!es->FfDelivered && ++es->FfRun >= UAC_FB_RESTART_LIMIT", "!es->FfDelivered && ++es->FfRun > UAC_FB_RESTART_LIMIT")) },
    @{ Name = "v1-ff-partial-lost"; Rule = "partial synch delivery treated as lost";
       Edits = @(, @("good && EsFailedPackets(s) < s->Packets", "good && EsFailedPackets(s) == 0")) },
    @{ Name = "v1-ff-badframe"; Rule = "refused synch start frame ignores resync";
       Edits = @(, @("                if (st == RDCUCL_E_BAD_FRAME)$NL                    es->Rec.Resync = 1;$NL", "")) },
    @{ Name = "v1-ff-watchdog"; Rule = "incoming feedback watchdog applied to feed-forward";
       Edits = @(, @("if (!stop && es->FbPipe != NULL && !es->Feedforward && !es->FbOffNow)", "if (!stop && es->FbPipe != NULL && !es->FbOffNow)")) },
    @{ Name = "v1-mpo-out-unpadded"; Rule = "OUT audio sent without padding";
       Edits = @(, @("            if (es->MpoOut && n != 0)$NL                n = es->Capacity;$NL", "")) },
    @{ Name = "v1-mpo-out-null-padded"; Rule = "null cadence intervals padded";
       Edits = @(, @("if (es->MpoOut && n != 0)", "if (es->MpoOut)")) },
    @{ Name = "v1-mpo-out-silence"; Rule = "padding contains nonzero bytes";
       Edits = @(, @("            EsZero(s->Buf, size);", "            for (j = 0; j < size; j++) s->Buf[j] = 1;")) },
    @{ Name = "v1-mpo-out-fill"; Rule = "padding consumes host audio";
       Edits = @(, @("s->Buf + s->Pk[i].Offset, s->Audio[i]);", "s->Buf + s->Pk[i].Offset, s->Pk[i].Length);")) },
    @{ Name = "v1-mpo-out-position"; Rule = "wire padding advances playback position";
       Edits = @(, @("es->Cfg.Capture ? 0 : s->AudioBytes, failed", "es->Cfg.Capture ? 0 : s->X.Length, failed")) },
    @{ Name = "v1-mpo-out-stats"; Rule = "wire padding counted as audio";
       Edits = @(, @("es->Stats.Bytes += s->AudioBytes;", "es->Stats.Bytes += s->X.Length;")) },
    @{ Name = "v1-mpo-in-nominal"; Rule = "capture intervals do not pass";
       Edits = @(, @("                    (void)RdcuUacConvNominal(&es->Cadence);", "                    ;")) },
    @{ Name = "v1-mpo-in-balance"; Rule = "failed and null packet keep debt";
       Edits = @(, @("                        RdcuUacConvLost(&es->Cadence);", "                        ;")) },
    @{ Name = "v1-mpo-in-lost-phase"; Rule = "whole lost capture intervals do not pass";
       Edits = @(, @("        RdcuUacConvLostPackets(&es->Cadence, s->Packets);", "        RdcuUacConvLost(&es->Cadence);")) },
    @{ Name = "v1-mpo-in-untrimmed"; Rule = "IN padding delivered as audio";
       Edits = @(, @("es->Cfg.FrameBytes, NULL) * es->Cfg.FrameBytes;", "es->Cfg.FrameBytes, NULL) * es->Cfg.FrameBytes + es->Cfg.FrameBytes;")) },
    @{ Name = "v1-mpo-in-ff-cadence"; Rule = "MPO cadence ignores Ff sent";
       Edits = @(, @("(unsigned int)es->Interval, es->FfValue);", "(unsigned int)es->Interval, 0);")) },
    @{ Name = "v1-mpo-in-format"; Rule = "companded MPO IN accepted";
       Edits = @(, @("(cfg->FormatTag != UAC_TAG_PCM && cfg->FormatTag != UAC_TAG_FLOAT)", "(0)")) },
    @{ Name = "v1-mpo-in-async"; Rule = "asynchronous MPO source accepted";
       Edits = @(, @("(sync != 2 && sync != 3)", "(0)")) },
    @{ Name = "resync-asap"; Rule = "a resync submits ASAP, not at explicit frames";
       Edits = @(, @("        st = EsSubmit(es, s, FALSE, start, FALSE, 0);", "        st = EsSubmit(es, s, TRUE, start, FALSE, 0);")) },
    @{ Name = "resync-with-out"; Rule = "a resync runs while a transfer is out";
       Edits = @(, @("    if (!stop && es->Rec.Resync && pending == 0) {", "    if (!stop && es->Rec.Resync) {")) },
    @{ Name = "resync-no-limit"; Rule = "resyncs with no audio between them never end the stream";
       Edits = @(, @("    if (!RdcuUacPlanResyncStart(&es->Rec)) {", "    if (!RdcuUacPlanResyncStart(&es->Rec) && es->Rec.ResyncRun > 99) {")) },
    @{ Name = "idle-in-resync"; Rule = "an idle slot submitted while a resync is wanted";
       Edits = @(, @("if (stop || ph != RDCUAU_ES_P_IDLE || es->Rec.Resync ||", "if (stop || ph != RDCUAU_ES_P_IDLE ||")) },
    @{ Name = "lost-at-once"; Rule = "one lost interval ends the stream";
       Edits = @(, @("        if (es->LostRun >= es->LostLimit)", "        if (es->LostRun >= 1)")) },
    @{ Name = "lost-never"; Rule = "lost intervals never end the stream";
       Edits = @(, @("        if (es->LostRun >= es->LostLimit)$NL            EsFail(es, refused ? RDCUCL_E_BAD_FRAME : st);$NL", "")) },
    @{ Name = "lost-run-kept"; Rule = "a good transfer does not end a run of lost ones";
       Edits = @(, @("    else if (good)$NL        es->LostRun = 0;", "    else if (good)$NL        ;")) },
    @{ Name = "no-lag-frame"; Rule = "no bus frame read before a submission while a lag is suspected";
       Edits = @(, @("            gate = RdcuUacPlanDataGate(es->Rec.LagSuspect, taken, 0, 0);", "            gate = UAC_GATE_SUBMIT;")) },
    @{ Name = "behind-ignored"; Rule = "a transfer placed behind the bus begins no resync";
       Edits = @(, @("        behind = RdcuUacPlanBehind(", "        behind = 0 * RdcuUacPlanBehind(")) },
    @{ Name = "frame-unknown-dropped"; Rule = "an ASAP transfer's start frame not marked unknown";
       Edits = @(, @("    x->StartFrame = asap ? RDCUCL_FRAME_UNKNOWN : start;", "    x->StartFrame = start;")) },
    @{ Name = "stale-frame-used"; Rule = "a frame read too long ago used for the resync";
       Edits = @(@("    ULONG i, pending = 0, frame = 0, t0, age, ahead;$NL", "    ULONG i, pending = 0, frame = 0, t0, age;$NL"),
                 @("            else if (RdcuUacPlanResyncAhead(frame, age, &ahead))$NL                EsResync(es, ahead);$NL", "            else$NL                EsResync(es, frame);$NL")) },
    @{ Name = "hold-unbounded"; Rule = "a resync held for ever";
       Edits = @(, @("    if (!stop && es->HoldOn &&", "    if (!stop && 0 &&")) },
    @{ Name = "fb-refused-ends"; Rule = "a feedback transfer refused for its start frame ends the stream";
       Edits = @(, @("        refused = RdcuUacPlanFbRefused(st == RDCUCL_E_BAD_FRAME ? UAC_ISO_BAD_START_STATUS : 0UL,", "        refused = RdcuUacPlanFbRefused(0UL,")) },
    @{ Name = "fb-run-not-counted"; Rule = "refused feedback never stops its polls";
       Edits = @(, @("        if (refused != UAC_FB_NONE)$NL            es->FbRefusedRun++;", "        if (refused != UAC_FB_NONE)$NL            ;")) },
    @{ Name = "fb-values-dropped"; Rule = "feedback values never reach the cadence";
       Edits = @(, @("            r = RdcuUacDetectPacket(&es->Detect, &es->Rate, s->Buf, s->BufBytes,", "            r = RdcuUacDetectPacket(&es->Detect, &es->Rate, s->Buf, 0,")) },
    @{ Name = "loss-ignored"; Rule = "a feedback loss under the default policy plays on";
       Edits = @(, @("        if (loss == UAC_LOSS_STOP) {$NL            EsFail(es, RDCUCL_E_TIMEOUT);$NL            stop = TRUE;$NL        }$NL", "")) },
    @{ Name = "grow-no-room"; Rule = "no transfer allocated or stated for the growth";
       Edits = @(, @("    pl->QueueMax = cfg->GrowMs || cfg->Grow ? ring : n;", "    pl->QueueMax = n;")) },
    @{ Name = "ring-grow-past"; Rule = "the growth goes past the host's ring";
       Edits = @(, @("    pl->QueueMax = cfg->GrowMs || cfg->Grow ? ring : n;", "    pl->QueueMax = cfg->Grow ? RDCUAU_ES_DATA_MAX : n;")) },
    @{ Name = "ring-not-lowered"; Rule = "the planned queue not lowered to the host's ring";
       Edits = @(, @("    if (n > ring)$NL        n = ring;$NL", "")) },
    @{ Name = "ring-small-taken"; Rule = "a ring under three transfers started";
       Edits = @(, @("    if (ring < 2)$NL        return RDCUCL_E_PARAM;", "    if (ring < 1)$NL        return RDCUCL_E_PARAM;")) },
    @{ Name = "ring-no-eighth"; Rule = "a transfer counted without the fastest feedback's eighth";
       Edits = @(, @("    urb += (urb + 7UL) / 8UL + cfg->FrameBytes * packets;", "    urb += cfg->FrameBytes * packets;")) },
    @{ Name = "grow-unused"; Rule = "a transfer added to the queue never submitted";
       Edits = @(, @("        es->Slot[RDCUAU_ES_FB_SLOTS + es->Queue].Used = 1;", "        ;")) },
    @{ Name = "capture-part-frame"; Rule = "a part of a frame delivered";
       Edits = @(, @("                len -= len % es->Cfg.FrameBytes;", "                ;")) },
    @{ Name = "capture-failed-packet"; Rule = "a failed packet's bytes delivered";
       Edits = @(, @("                if (k->Status != RDCUCL_OK || len == 0)", "                if (len == 0)")) },
    @{ Name = "empty-is-audio"; Rule = "an empty capture transfer taken as audio";
       Edits = @(, @("        kind = !es->Cfg.Capture || delivered != 0 ? UAC_DATA_AUDIO : UAC_DATA_EMPTY;", "        kind = UAC_DATA_AUDIO;")) },
    @{ Name = "ended-early"; Rule = "the end told while transfers are out";
       Edits = @(, @("        if (es->State == RDCUAU_ES_S_ENDING && EsPending(es) == 0) {", "        if (es->State == RDCUAU_ES_S_ENDING) {")) },
    @{ Name = "kept-freed"; Rule = "a kept transfer's memory freed";
       Edits = @(, @("    } else {$NL        if (es->Memory != NULL)$NL            RdcuClMemFree(es->Memory);", "    }$NL    {$NL        if (es->Memory != NULL)$NL            RdcuClMemFree(es->Memory);")) },
    @{ Name = "alt-kept-ignored"; Rule = "an alternate kept by the pacing not used";
       Edits = @(, @("    if (a == UAC_ALT_KEEP)$NL        return RDCUCL_OK;", "    if (0)$NL        return RDCUCL_OK;")) },
    @{ Name = "release-at-once"; Rule = "the alternate released before ReleaseMs";
       Edits = @(, @("    a = RdcuUacPaceAltRelease(es->Alt, es->Pace, RdcuClClockMs(), &wait);", "    a = RdcuUacPaceAltRelease(es->Alt, es->Pace, RdcuClClockMs() + 99999UL, &wait);")) },
    @{ Name = "nobw-lost"; Rule = "a bandwidth refusal not answered as its own status";
       Edits = @(, @("        RdcuUacPaceAltDone(es->Alt, es->Cfg.Alternate, 1, RdcuClClockMs());$NL    return st;", "        RdcuUacPaceAltDone(es->Alt, es->Cfg.Alternate, 1, RdcuClClockMs());$NL    return st == RDCUCL_E_NOBW ? RDCUCL_E_IO : st;")) },
    @{ Name = "cancel-unasked-ignored"; Rule = "a cancel nobody asked for taken as nothing";
       Edits = @(, @("    } else if (!stop && st != RDCUCL_OK) {$NL        EsFail(es, st);$NL    }$NL}", "    } else if (!stop && st != RDCUCL_OK && st != RDCUCL_E_CANCELLED) {$NL        EsFail(es, st);$NL    }$NL}")) },
    @{ Name = "hold-not-read-again"; Rule = "a resync run after the hold ran out during its frame read";
       Edits = @(, @(("            else if (RdcuUacPlanHoldExpired(es->Rec.Resync,",
                 "                                            (unsigned long)(RdcuClClockMs() - es->HoldAt)))",
                 "                /* the hold ran out while the frame was read: read",
                 "                   again before the resync, as uacusb.c's worker does */",
                 "                EsFail(es, RDCUCL_E_TIMEOUT);",
                 "" -join $NL), "")) },
    @{ Name = "hold-renewed"; Rule = "each pass owes a whole new hold";
       Edits = @(, @("        return age <= UAC_RESYNC_WAIT_MS ? UAC_RESYNC_WAIT_MS + 1 - age : 1;", "        return UAC_RESYNC_WAIT_MS + 1;")) },
    @{ Name = "kept-restarted"; Rule = "an engine with a kept transfer started again";
       Edits = @(, @("    if (es->Kept)$NL        return RDCUCL_E_KEPT;", "    if (0)$NL        return RDCUCL_E_KEPT;")) },
    @{ Name = "queue-not-recounted"; Rule = "the queue's transfers not counted again for a shorter span";
       Edits = @(, @("        n = (ULONG)((RdcuUacPlanQueueMs(cfg->QueueMs) * 1000UL + span - 1) / span);", "        n = n;")) },
    @{ Name = "progress-lost-skipped"; Rule = "a lost interval's time not passed";
       Edits = @(, @("    if ((good || lost) && es->Cfg.Progress != NULL)", "    if (good && es->Cfg.Progress != NULL)")) },
    @{ Name = "gone-lost"; Rule = "a device that left taken as a lost interval";
       Edits = @(, @("    lostwhole = (BOOLEAN)(!quiet && st != RDCUCL_OK && st != RDCUCL_E_BAD_FRAME &&$NL                          st != RDCUCL_E_GONE &&$NL                          RdcuUacPlanIsoLost(UAC_ISO_LOST_STATUS, s->Packets, failed));", "    lostwhole = (BOOLEAN)(!quiet && st != RDCUCL_OK && st != RDCUCL_E_BAD_FRAME &&$NL                          RdcuUacPlanIsoLost(UAC_ISO_LOST_STATUS, s->Packets, failed));")) }
)

function Build-Test {
    # Builds test $Name from $Srcs. Returns the exe path, or "" when the
    # build failed; $script:Warn gets the warnings. The image's lock, taken
    # by the reuse check, is kept for the caller, which lets it go
    # (Exit-TestLock) once the test program has run; it is let go here on a
    # failed build and on anything that throws.
    param([string]$C, [string]$Dir, [string]$Name, [string[]]$Srcs)
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "$Name.exe"
    $log = Join-Path $Dir "$Name.build.log"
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
            $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs -ForcedInclude $WatchRefs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt "-fi=$WatchRefs" @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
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

$bad = $false
$Source = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuaues.c"))
foreach ($c in $Compiler) {
    $dir = Join-Path $Out $c
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $oldPath = $env:PATH
    $oldInc = $env:INCLUDE
    $oldLib = $env:LIB
    try {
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
        foreach ($t in $Tests.Keys) {
            $exe = Build-Test $c $dir $t $Tests[$t]
            if ($exe -eq "") {
                Write-Host "$c $t`: BUILD FAILED"
                $bad = $true
                continue
            }
            try { $outText = Invoke-SuiteTestImage $exe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $exe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $c, $t, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        if ($NoMutants) { continue }
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $text = $Source
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in rdcuaues.c" -f $c, $mu.Name)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            $mfile = Join-Path $mdir "rdcuaues.c"
            [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
            $msrc = @($Tests["rdcuautp"] | ForEach-Object { if ($_ -eq "$Audio\rdcuaues.c") { $mfile } else { $_ } })
            $mexe = Build-Test $c $mdir "rdcuautp" $msrc
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fault, and its runtime's report on standard
            # error must not stop this script
            $ErrorActionPreference = "Continue"
            try { $mout = @(Invoke-SuiteTestImage $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^(rdcuautp:|FAIL)" } | Select-Object -Last 1)
            $caught = $mrc -ne 0
            if ($mu.ContainsKey("Assertion")) {
                $expected = "^FAIL line [0-9]+: " + [regex]::Escape($mu.Assertion) + "$"
                $assertion = $mout | Where-Object { $_ -cmatch $expected } | Select-Object -First 1
                $caught = $mrc -eq 1 -and $null -ne $assertion
                if ($caught) { $summary = $assertion }
            }
            if (-not $caught) {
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
    }
}
if ($bad) { exit 1 }
exit 0
