# test-video.ps1 - the host test of the video core (src\class\video; design
# record 0041, sections 5 and 7; roadmap task 8.1) built and run with the
# project's compilers on the build host (Windows), as a console program with
# each compiler's own C library (a host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-video.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild]
#       [-NoMutants] [-AlterJobs <n>] [-NoLegs]
#
# The test, tests\host\rdcuvdtc.c, holds the core to its rules on the
# class-driver contract, over the fake lower edge bound to the fake host
# (tests\host\rdcuclfl.c, rdcuclfb.c, rdcuclfh.c, rdcuclfw.c), with a camera
# of its own: the formats and frames of a configuration, the probe built from
# the camera's GET_DEF defaults and set at 48, 34 and 26 bytes in turn, the
# isochronous setting chosen for a payload and its transfers' packets, the
# bulk transfers, the payloads put together into frames, the stream's
# refused resubmits, a kept transfer, a reset's gate and a device reset.
# Record 0106 adds the DOS host's queue, plan and piece-reader cases.
# Then the mutants: copies of the core each with one rule broken, among them
# the two changes carried in from WINUSB 1.4-pre's uvc.c (record 0014,
# section 4) and the rules of the move onto the contract (record 0041,
# section 7), each built and run, and caught when the test fails.
# The base types are in src/include/rdcutypes.h. Exit 0 when the test built without a warning and passed, and
# every mutant was caught; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow")]
    [string[]]$Compiler = @("msvc6", "ow"),
    [switch]$Rebuild,
    [string]$Out = "",
    [switch]$NoMutants,
    [switch]$NoLegs,
    [int]$AlterJobs = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# The compile-only legs' kits (record 0044, section 22; task 8.3): the NT 4.0 DDK
# and WDK 7.1, as test-contract.ps1 finds them.
if (-not $env:RDCU_NT4DDK) { $kitDir = Join-Path $Root "tools\nt4ddk"; if (Test-Path -LiteralPath (Join-Path $kitDir "inc\ntddk.h")) { $env:RDCU_NT4DDK = $kitDir } }
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
if ($Out -eq "") { $Out = Join-Path $Root "out\video-test" }
$Out = Resolve-HostTestOut $Out

$Video = "$Root\src\class\video"
$Tests = @{
    "rdcuvdtc" = @("$Root\tests\host\rdcuvdtc.c", "$Video\rdcuvdco.c", "$Video\rdcuvdfm.c", "$Root\src\common\rdcuclut.c",
                   "$Root\tests\host\rdcuclfh.c", "$Root\tests\host\rdcuclfw.c", "$Root\tests\host\rdcuclfb.c",
                   "$Root\tests\host\rdcuclfl.c", "$Root\tests\host\rdcuvdtx.c")
}
$Inc = @("$Video", "$Root\src\include", "$Root\src\common", "$Root\src\include", "$Root\tests\host")

$NL = "`r`n"
# Each mutant: a name, the rule it breaks, and its edits (fragment,
# replacement) of rdcuvdco.c.
$Mutants = @(
    @{ Name = "bulk-stop-stall-unmarked"; Rule = "a bulk stall completed while stopping leaves the pipe unmarked";
       Edits = @(, @("    if (!u->HostCfg.Pieces && X->Packets == NULL && X->Status != USB_OK && X->Status != RDCUCL_E_SHORT &&",
                     "    if (!u->HostCfg.Pieces && !u->Stopping && X->Packets == NULL && X->Status != USB_OK && X->Status != RDCUCL_E_SHORT &&")) },
    @{ Name = "bulk-stop-lost-pipe-closed"; Rule = "a stop closes the pipe even if the device reset invalidated it during the pipe reset";
       Edits = @(, @("            if (lost) continue;$NL", "")) },
    @{ Name = "bulk-stop-reset-mark-kept"; Rule = "the stop leaves the bulk failure marked after trying to reset the pipe";
       Edits = @(, @("            u->BulkFailed = 0;$NL            resetPipe = TRUE;", "            resetPipe = TRUE;")) },
    @{ Name = "bulk-skip-short-transfer-ignored"; Rule = "a short completion of whole packets does not end the discard";
       Edits = @(, @("if (len < size || (packet && len % packet != 0) || len >= u->BulkSkip)",
                     "if ((packet && len % packet != 0) || len >= u->BulkSkip)")) },
    @{ Name = "bulk-loss-unflagged"; Rule = "a failed bulk transfer does not flag the current frame";
       Edits = @(, @("            MarkLoss(u);$NL            u->PayloadLeft = 0;$NL            u->PendingEof = 0;$NL            u->BulkSkip", "            u->PayloadLeft = 0;$NL            u->PendingEof = 0;$NL            u->BulkSkip")) },
    @{ Name = "bulk-loss-bytes-owed"; Rule = "a failed bulk transfer leaves the old payload's bytes owed";
       Edits = @(, @("            u->PayloadLeft = 0;$NL            u->PendingEof = 0;$NL            u->BulkSkip", "            u->PendingEof = 0;$NL            u->BulkSkip")) },
    @{ Name = "bulk-loss-eof-owed"; Rule = "a failed bulk transfer leaves the old payload's end bit deferred";
       Edits = @(, @("            u->PendingEof = 0;$NL            u->BulkSkip = X->Status", "            u->BulkSkip = X->Status")) },
    @{ Name = "bulk-loss-no-skip"; Rule = "a failed bulk transfer never causes a discard";
       Edits = @(, @("    if (u->BulkSkip) {", "    if (u->BulkSkip && !u->Running) {")) },
    @{ Name = "bulk-skip-full-packets-end"; Rule = "a full completion of whole packets ends the discard";
       Edits = @(, @("len < size || (packet && len % packet != 0) || len >= u->BulkSkip",
                     "len < size || (packet && len % packet != 0) || len == size || len >= u->BulkSkip")) },
    @{ Name = "bulk-skip-short-packet-ignored"; Rule = "a short packet in a full completion does not end the discard";
       Edits = @(@("        ULONG packet = GET16(u->BulkEp + 4) & 0x7FF;$NL", ""),
                 @("len < size || (packet && len % packet != 0) || len >= u->BulkSkip",
                   "len < size || len >= u->BulkSkip")) },
    @{ Name = "bulk-skip-unbounded"; Rule = "the discard has no bound when completions never end short";
       Edits = @(@(" || len >= u->BulkSkip) u->BulkSkip", ") u->BulkSkip"),
                 @("        else u->BulkSkip -= len;$NL", "")) },
    @{ Name = "bulk-gap-lost-at-toggle"; Rule = "a bulk gap does not flag the frame after a frame ID toggle";
       Edits = @(, @("        } else if (u->LossOpen) {$NL            u->FillErr = 1;", "        } else if (u->LossOpen && u->NAlts) {$NL            u->FillErr = 1;")) },
    @{ Name = "iso-gap-unmarked"; Rule = "a lost isochronous packet does not mark a gap";
       Edits = @(, @("} else if (x->Pkt[i].Status != USB_OK) MarkLoss(u);", "} else if (x->Pkt[i].Status != USB_OK) (void)0;")) },
    @{ Name = "bulk-short-error-skips"; Rule = "a short-transfer error starts a discard";
       Edits = @(, @("X->Status == RDCUCL_E_SHORT ? 0 : u->FrameAlloc", "u->FrameAlloc")) },
    @{ Name = "host-clear-ignored"; Rule = "clearing the host settings leaves the old plan and queue (question 1451)";
       Edits = @(, @("    else UsbMemSet(&u->HostCfg, 0, sizeof(u->HostCfg));", "    else r = RDCUCL_OK;")) },
    @{ Name = "host-changed-running"; Rule = "the host can change settings while the camera streams (question 1451)";
       Edits = @(, @("    if (u->Running || u->Pipe != NULL || u->Kept || u->Resetting ||", "    if (u->Running) r = RDCUCL_OK;$NL    else if (u->Pipe != NULL || u->Kept || u->Resetting ||")) },
    @{ Name = "host-changed-open-pipe"; Rule = "the host can change settings while a stopped stream still has its pipe";
       Edits = @(, @("u->Running || u->Pipe != NULL || u->Kept || u->Resetting ||", "u->Running || u->Kept || u->Resetting ||")) },
    @{ Name = "host-changed-kept"; Rule = "the host can change settings after a transfer is kept";
       Edits = @(, @("u->Running || u->Pipe != NULL || u->Kept || u->Resetting ||", "u->Running || u->Pipe != NULL || u->Resetting ||")) },
    @{ Name = "queue-interval-ignored"; Rule = "queue sizing ignores bInterval (question 1452)";
       Edits = @(, @("base << (interval - 1)", "base")) },
    @{ Name = "queue-interval-reserved"; Rule = "zero and reserved intervals use twice the base interval";
       Edits = @(, @("base << (interval - 1) : base;", "base << (interval - 1) : base * 2;")) },
    @{ Name = "queue-rounded-down"; Rule = "queue sizing adds a transfer interval to the requested time (question 1452)";
       Edits = @(, @("if (queueMs <= (span / 1000)", "if (queueMs + span / 1000 <= (span / 1000)")) },
    @{ Name = "queue-max-transfer-ignored"; Rule = "queue sizing grows packets past the pipe limit (question 1452)";
       Edits = @(, @("maxPackets = maxXfer / u->Alts[a].Bytes;", "maxPackets = RDCUVD_PKT_MAX;")) },
    @{ Name = "queue-drains-six"; Rule = "completions past the first six slots are never assembled (question 1452)";
       Edits = @(, @("k < u->Transfers; k++) if (u->X[k].Done", "k < NXFER; k++) if (u->X[k].Done")) },
    @{ Name = "queue-submits-six"; Rule = "submits beyond the first six slots are missed (question 1452)";
       Edits = @(, @("k < u->Transfers && y == NULL", "k < NXFER && y == NULL")) },
    @{ Name = "queue-work-retries-six"; Rule = "Work never gives a transfer past slot six (question 1452)";
       Edits = @(, @("for (k = 0; k < u->Transfers; k++) {$NL            if (u->X[k].Buf", "for (k = 0; k < NXFER; k++) {$NL            if (u->X[k].Buf")) },
    @{ Name = "work-scan-no-raise"; Rule = "Stop can free the transfer table while Work is scanning";
       Edits = @(, @("        u->Submitting++;                           /* StopNow must wait for the table scan too. */$NL", "")) },
    @{ Name = "work-scan-no-lower"; Rule = "Stop keeps waiting after Work finishes scanning";
       Edits = @(, @("        if (retry) u->Retry = 1;$NL        u->Submitting--;", "    if (retry) u->Retry = 1;")) },
    @{ Name = "queue-frees-six"; Rule = "a stop leaks the buffers beyond slot six (question 1452)";
       Edits = @(, @("for (i = 0; i < u->Transfers; i++) {", "for (i = 0; i < u->Transfers && i < NXFER; i++) {")) },
    @{ Name = "plan-count-requested"; Rule = "the plan reports requested transfers when allocation stopped early (question 1453)";
       Edits = @(, @("plan.Transfers = u->Transfers;", "plan.Transfers = caps.Transfers;")) },
    @{ Name = "plan-after-submit"; Rule = "the host sees its plan after transfers were submitted (question 1453)";
       Edits = @(@("    u->Running = TRUE;$NL    u->Stopping = FALSE;$NL    u->Pub.Streaming = 1;$NL    for (i = 0; Give && i < u->Transfers; i++) {$NL        r = Submit(&u->X[i]);$NL        if (r != USB_OK) { StopNow(u, TRUE, FALSE); return r; }$NL    }$NL", ""),
                 @("    if (u->HostCfg.Plan != NULL) {", ("    u->Running = TRUE;$NL    u->Stopping = FALSE;$NL    u->Pub.Streaming = 1;$NL    for (i = 0; Give && i < u->Transfers; i++) {$NL        r = Submit(&u->X[i]);$NL        if (r != USB_OK) { StopNow(u, TRUE, FALSE); return r; }$NL    }$NL" + "    if (u->HostCfg.Plan != NULL) {"))) },
    @{ Name = "plan-refusal-ignored"; Rule = "a refused plan still starts submitting (question 1453)";
       Edits = @(, @("r = u->HostCfg.Plan(u->HostCfg.Context, &plan);", "r = u->HostCfg.Plan(u->HostCfg.Context, &plan); r = USB_OK;")) },
    @{ Name = "plan-refusal-leaks"; Rule = "the pipe and allocations are left after refusal (question 1453)";
       Edits = @(, @("            if (Give) {$NL                StopNow(u, TRUE, FALSE);", "            if (Give) {")) },
    @{ Name = "plan-skipped-on-restart"; Rule = "a restart skips the host plan";
       Edits = @(, @("if (u->HostCfg.Plan != NULL) {", "if (u->HostCfg.Plan != NULL && In != &u->Request) {")) },
    @{ Name = "pieces-stop-holds"; Rule = "a new stream can use the old piece reader hold";
       Edits = @(, @("    u->Running = FALSE;$NL    u->ReadLen = 0;", "    u->Running = FALSE;")) },
    @{ Name = "pieces-errored-ready"; Rule = "a bad frame takes the ready slot in piece mode (question 1454)";
       Edits = @(, @("if (u->HostCfg.Pieces && (u->FillErr || u->FidLost)) goto clear;", "if (u->HostCfg.Pieces && u->FillErr && u->FillLen == 0) goto clear;")) },
    @{ Name = "pieces-short-payload-fields"; Rule = "a payload header too short for its PTS or SCR is accepted";
       Edits = @(, @("    if (u->HostCfg.Pieces && hl < HeaderMin(fl)) {$NL        MarkLoss(u);$NL        return;$NL    }$NL", "")) },
    @{ Name = "pieces-eof-keeps-loss"; Rule = "an intact EOF leaves the FID lost";
       Edits = @(, @("    FrameDone(u);$NL    if (u->HostCfg.Pieces) {$NL        u->FidLost = FALSE;", "    FrameDone(u);$NL    if (u->HostCfg.Pieces) {")) },
    @{ Name = "pieces-count-after-eof"; Rule = "a loss before the next header counts against the frame already ended";
       Edits = @(, @("        if (!u->AfterEof || u->FillLen != 0) FrameDone(u);", "        FrameDone(u);")) },
    @{ Name = "pieces-start-keeps-loss-run"; Rule = "a new start inherits the old open loss run";
       Edits = @(, @("    u->LossOpen = FALSE;$NL    u->AfterEof = FALSE;", "    u->AfterEof = FALSE;")) },
    @{ Name = "pieces-start-keeps-count-mark"; Rule = "a new start inherits the old error count mark";
       Edits = @(, @("    u->FidErrorCounted = u->BulkUnsure;", "    if (u->BulkUnsure) u->FidErrorCounted = TRUE;")) },
    @{ Name = "pieces-empty-error-ignored"; Rule = "a damaged empty fill does not count as an error";
       Edits = @(, @("u->HostCfg.Pieces && !ready && !u->FidErrorCounted &&", "u->HostCfg.Pieces && u->FillLen != 0 && !ready && !u->FidErrorCounted &&")) },
    @{ Name = "pieces-error-counted-twice"; Rule = "EOF and the next FID both count the same damaged frame";
       Edits = @(, @("u->HostCfg.Pieces && !ready && !u->FidErrorCounted &&", "u->HostCfg.Pieces && !ready &&")) },
    @{ Name = "pieces-repeated-sequence-hidden"; Rule = "an unread frame whose sequence equals the last read is hidden";
       Edits = @(, @("        if (u->ReadyLen == 0) {", "        if (u->ReadySeq == u->ReadSeq || u->ReadyLen == 0) {")) },
    @{ Name = "pieces-abandoned-hold"; Rule = "an offset zero without a new frame leaves the old hold active (question 1454)";
       Edits = @(, @("        u->ReadLen = 0;$NL        if (u->ReadyLen", "        if (u->ReadyLen")) },
    @{ Name = "pieces-last-slice-holds"; Rule = "the last slice leaves the hold active (question 1454)";
       Edits = @(, @("    if (len == u->ReadLen - Offset) u->ReadLen = 0;$NL", "")) },
    @{ Name = "pieces-jpeg-missing-soi"; Rule = "a JPEG without SOI can become ready (question 1455)";
       Edits = @(, @("len < 4 || p[0] != 0xFF || p[1] != 0xD8", "len < 4")) },
    @{ Name = "pieces-jpeg-search-too-far"; Rule = "the EOI window extends past the last 64 bytes (question 1455)";
       Edits = @(, @("len > 64 ? len - 64 : 0", "len > 65 ? len - 65 : 0")) },
    @{ Name = "pieces-jpeg-padding-kept"; Rule = "padding remains after EOI (question 1455)";
       Edits = @(, @("if (len) u->FillLen = len;", "if (len) u->FillLen += 0;")) },
    @{ Name = "bulk-loss-no-wake"; Rule = "a failed bulk transfer does not ask for recovery work";
       Edits = @(, @("                    u->PendingEof = 0;$NL                    RdcuClWakeWork(u->Host);", "                    u->PendingEof = 0;")) },
    @{ Name = "bulk-loss-resubmitted"; Rule = "completion and submit admit a transfer on the failed bulk pipe";
       Edits = @(@("!u->PipeLost && !u->BulkLost);$NL    RdcuClUnlock(u->Host, tok);$NL    if (again", "!u->PipeLost);$NL    RdcuClUnlock(u->Host, tok);$NL    if (again"),
                 @("if (u->BulkLost || x->Busy)", "if (x->Busy)"),
                 @("        if (u->BulkLost) {$NL            y->Busy = 0;$NL            u->Pending--;$NL            continue;$NL        }$NL", "")) },
    @{ Name = "bulk-loss-work-scan"; Rule = "Work admits a resubmit scan on the failed bulk pipe";
       Edits = @(, @("u->Retry && u->Running && !u->Stopping && !u->Kept && !u->PipeLost && !u->BulkLost", "u->Retry && u->Running && !u->Stopping && !u->Kept && !u->PipeLost")) },
    @{ Name = "bulk-loss-sure"; Rule = "automatic bulk restart trusts the first byte";
       Edits = @(, @("u->HostCfg.Pieces && a < 0 && u->BulkRan", "u->HostCfg.Pieces && a < 0 && u->BulkRan && In != &u->Request")) },
    @{ Name = "bulk-host-start-sure"; Rule = "host Stop and Start trust the first byte on the second start";
       Edits = @(, @("u->HostCfg.Pieces && a < 0 && u->BulkRan", "u->HostCfg.Pieces && a < 0 && u->BulkRan && In == &u->Request")) },
    @{ Name = "bulk-ran-after-submits"; Rule = "a later refused submit forgets the accepted bulk transfer";
       Edits = @(@("        if (r == USB_OK && !y->NPkt && u->ResetGen == gen) u->BulkRan = TRUE;", "        (void)gen;"),
                 @("    u->Request = *In;", "    tok = RdcuClLock(u->Host);$NL    if (a < 0 && u->ResetGen == gen) u->BulkRan = TRUE;$NL    RdcuClUnlock(u->Host, tok);$NL    u->Request = *In;")) },
    @{ Name = "bulk-ran-at-restore"; Rule = "reset restore marks bulk history before any transfer is accepted";
       Edits = @(, @("    u->FidLost = u->BulkUnsure;", "    if (a < 0 && u->ResetGen == gen) u->BulkRan = TRUE;$NL    u->FidLost = u->BulkUnsure;")) },
    @{ Name = "bulk-spill-ignored"; Rule = "bytes past the committed payload end are silently discarded";
       Edits = @(, @("BOOLEAN spill = (BOOLEAN)(u->HostCfg.Pieces && len > left);", "BOOLEAN spill = FALSE;")) },
    @{ Name = "bulk-spill-dropped"; Rule = "the next payload is discarded even when its header matches";
       Edits = @(, @("if (!BulkSpillHeader(u, p + left, len - left)) {", "if (BulkSpillHeader(u, p + left, len - left) || spill) {")) },
    @{ Name = "bulk-spill-no-shape"; Rule = "extra bytes are taken as a payload without checking their header shape";
       Edits = @(, @("    return (BOOLEAN)(p[0] == min || (p[0] == u->HdrLen && p[0] >= min));", "    return (BOOLEAN)(p[0] >= min || p[0] == u->HdrLen);")) },
    @{ Name = "bulk-spill-strict-shape"; Rule = "a known boundary requires the learned header shape";
       Edits = @(, @("    return (BOOLEAN)(p[0] == min || (p[0] == u->HdrLen && p[0] >= min));", "    return (BOOLEAN)(p[0] >= min && BulkHeaderShape(u, p, len));")) },
    @{ Name = "bulk-spill-exact-only"; Rule = "a known boundary cannot take padding with the learned length";
       Edits = @(, @("    return (BOOLEAN)(p[0] == min || (p[0] == u->HdrLen && p[0] >= min));", "    (void)u;$NL    return (BOOLEAN)(p[0] == min);")) },
    @{ Name = "bulk-short-keeps-remainder"; Rule = "a short-transfer error leaves the split payload open";
       Edits = @(, @("                MarkLoss(u);$NL                u->PayloadLeft = 0;", "                MarkLoss(u);")) },
    @{ Name = "bulk-malformed-keeps-alignment"; Rule = "a malformed bulk header at a completion boundary keeps the old position";
       Edits = @(, @("    if (u->HostCfg.Pieces && len &&$NL        (len < 2 || p[0] > len || p[0] < HeaderMin(p[1]))) {$NL        BulkMalformed(u, (BOOLEAN)(len < size || packetEnd));$NL        return;$NL    }$NL", "")) },
    @{ Name = "bulk-malformed-keeps-candidate"; Rule = "a malformed bulk header keeps a stale alignment candidate";
       Edits = @(, @("    u->BulkUnsure = TRUE;$NL    u->HuntHeld = FALSE;", "    u->BulkUnsure = TRUE;")) },
    @{ Name = "iso-queue-gap-ignored"; Rule = "an isochronous submission after the queue ran dry leaves no loss mark";
       Edits = @(, @("y->IsoGap = (BOOLEAN)(u->IsoHeld == 0 && u->IsoGiven);", "y->IsoGap = FALSE;")) },
    @{ Name = "iso-queue-refusal-counted"; Rule = "a refused isochronous submission is still counted as held";
       Edits = @(, @("            else u->IsoHeld--;", "")) },
    @{ Name = "iso-queue-completion-counted"; Rule = "a completed isochronous submission is still counted as held";
       Edits = @(, @("    if (u->HostCfg.Pieces && x->NPkt) u->IsoHeld--;", "")) },
    @{ Name = "iso-first-give-gap"; Rule = "the first isochronous submission is treated as following a gap";
       Edits = @(, @("u->IsoHeld == 0 && u->IsoGiven", "u->IsoHeld == 0")) },
    @{ Name = "iso-queue-gap-default"; Rule = "the default reader treats an empty isochronous queue as a gap";
       Edits = @(@("if (u->HostCfg.Pieces && x->NPkt) u->IsoHeld--;", "if (x->NPkt) u->IsoHeld--;"),
                 @("if (u->HostCfg.Pieces && y->NPkt)", "if (y->NPkt)"),
                 @("if (u->HostCfg.Pieces && y->NPkt)", "if (y->NPkt)"),
                 @("        if (X->Packets != NULL) {$NL            if (u->HostCfg.Pieces)", "        if (X->Packets != NULL) {$NL            if (x->IsoGap) MarkLoss(u);$NL            if (u->HostCfg.Pieces)")) },
    @{ Name = "iso-frame-gap-ignored"; Rule = "a later start frame leaves no loss mark";
       Edits = @(, @("(known && u->IsoFrameKnown &&", "(FALSE && known && u->IsoFrameKnown &&")) },
    @{ Name = "iso-frame-unknown-missing"; Rule = "the isochronous submission leaves StartFrame at zero";
       Edits = @(, @("        if (u->HostCfg.Pieces) x->X.StartFrame = RDCUCL_FRAME_UNKNOWN;", "")) },
    @{ Name = "iso-frame-unknown-trusted"; Rule = "an unknown start frame is taken as known";
       Edits = @(, @("X->Status == USB_OK && X->StartFrame != RDCUCL_FRAME_UNKNOWN", "X->Status == USB_OK")) },
    @{ Name = "iso-span-truncated"; Rule = "the expected start frame rounds the preceding span down";
       Edits = @(, @("(u->X[0].NPkt * serviceUs + 999) / 1000", "(u->X[0].NPkt * serviceUs) / 1000")) },
    @{ Name = "iso-reset-keeps-frame"; Rule = "a new stream inherits the previous start frame";
       Edits = @(, @("    u->IsoFrameKnown = FALSE;", "")) },
    @{ Name = "iso-reset-keeps-given"; Rule = "a new stream treats its first submit as following a dry queue";
       Edits = @(, @("    u->IsoGiven = FALSE;", "")) },
    @{ Name = "first-fid-keeps-loss-open"; Rule = "the first intact header leaves the loss run open";
       Edits = @(, @("    u->LossOpen = FALSE;$NL    u->AfterEof = FALSE;", "    if (u->FidValid) u->LossOpen = FALSE;$NL    u->AfterEof = FALSE;")) },
    @{ Name = "default-gap-current-only"; Rule = "the default reader flags only the frame before a gap crossing a FID";
       Edits = @(, @("        } else if (u->LossOpen) {$NL            u->FillErr = 1;", "        } else if (u->LossOpen) {")) },
    @{ Name = "read-owed-stream-stopped"; Rule = "piece reads treat a stream waiting for recovery as stopped";
       Edits = @(, @("    if (u->Want && (u->RetryStart || u->RestoreOwed)) {$NL        RdcuClUnlock(u->Host, tok);$NL        return RDCUCL_E_BUSY;$NL    }$NL", "")) },
    @{ Name = "host-changed-owed-stream"; Rule = "host settings can change while recovery is owed";
       Edits = @(, @(" || u->Resetting ||$NL        (u->Want && (u->RetryStart || u->RestoreOwed))) r", " || u->Resetting) r")) },
    @{ Name = "default-bulk-unsure"; Rule = "the default host hunts for alignment after Stop and Start";
       Edits = @(, @("u->HostCfg.Pieces && a < 0 && u->BulkRan", "a < 0 && u->BulkRan")) },
    @{ Name = "default-bulk-halt-clear"; Rule = "the default host clears the bulk halt at Stop";
       Edits = @(, @("Select && u->HostCfg.Pieces && u->NAlts == 0", "Select && u->NAlts == 0")) },
    @{ Name = "default-bulk-restart-on-failure"; Rule = "the default reader restarts a bulk pipe after a failed transfer";
       Edits = @(, @("u->HostCfg.Pieces && X->Packets == NULL && X->Status != USB_OK", "X->Packets == NULL && X->Status != USB_OK")) },
    @{ Name = "default-alternate-retry"; Rule = "an alternate select refusal arms Work with the default host";
       Edits = @(, @("r != RDCUCL_OK && !u->Kept && HasHostSettings(u)", "r != RDCUCL_OK && !u->Kept")) },
    @{ Name = "default-open-records-alt"; Rule = "the default host records alternate select status after a failed open";
       Edits = @(, @("if (HasHostSettings(u)) SelectZero(u);", "if (TRUE) SelectZero(u);")) },
    @{ Name = "default-start-retry"; Rule = "the default host retries when the reset gate refuses recovery";
       Edits = @(, @("gated && HasHostSettings(u) && u->Want", "gated && u->Want")) },
    @{ Name = "default-bulk-packet-end"; Rule = "the default host uses the packet multiple to end a bulk payload";
       Edits = @(, @("u->HostCfg.Pieces ? GET16(u->BulkEp + 4) & 0x7FF : 0", "GET16(u->BulkEp + 4) & 0x7FF")) },
    @{ Name = "default-bulk-malformed-search"; Rule = "the default host rechecks alignment after a malformed payload";
       Edits = @(, @("    if (u->HostCfg.Pieces && len &&", "    if (len &&")) },
    @{ Name = "default-jpeg-validation"; Rule = "the default host validates JPEG markers in the core";
       Edits = @(, @("u->HostCfg.Pieces && u->FourCC == WINUSB_FCC_MJPG", "u->FourCC == WINUSB_FCC_MJPG")) },
    @{ Name = "default-header-minimum"; Rule = "the default host rejects a header with missing optional fields";
       Edits = @(, @("u->HostCfg.Pieces && hl < HeaderMin(fl)", "hl < HeaderMin(fl)")) },
    @{ Name = "default-errors-withheld"; Rule = "the default host withholds errored frames";
       Edits = @(, @("u->HostCfg.Pieces && (u->FillErr || u->FidLost)", "(u->FillErr || u->FidLost)")) },
    @{ Name = "host-settings-pieces-ignored"; Rule = "Pieces alone fails to enable host settings";
       Edits = @(, @("u->HostCfg.Pieces || u->HostCfg.Plan != NULL || u->HostCfg.QueueMs", "u->HostCfg.Plan != NULL || u->HostCfg.QueueMs")) },
    @{ Name = "host-settings-plan-ignored"; Rule = "Plan alone fails to enable host settings";
       Edits = @(, @("u->HostCfg.Pieces || u->HostCfg.Plan != NULL || u->HostCfg.QueueMs", "u->HostCfg.Pieces || u->HostCfg.QueueMs")) },
    @{ Name = "host-settings-xfermax-ignored"; Rule = "XferMax alone fails to enable host settings";
       Edits = @(, @("u->HostCfg.QueueMs ||$NL                     u->HostCfg.XferMax);", "u->HostCfg.QueueMs);")) },
    @{ Name = "host-xfer-limit-ignored"; Rule = "the isochronous queue always uses the default limit";
       Edits = @(, @("IsoTransfers(u->HostCfg.QueueMs, u->HostCfg.XferMax,", "IsoTransfers(u->HostCfg.QueueMs, 0,")) },
    @{ Name = "host-xfer-ceiling-ignored"; Rule = "a host can exceed the hard transfer ceiling";
       Edits = @(, @("return xferMax > RDCUVD_XFER_CEIL ? RDCUVD_XFER_CEIL : xferMax;", "return xferMax;")) },
    @{ Name = "host-xfer-zero-ceiling"; Rule = "zero uses the hard ceiling";
       Edits = @(, @("if (xferMax == 0) return RDCUVD_XFER_MAX;", "if (xferMax == 0) return RDCUVD_XFER_CEIL;")) },
    @{ Name = "host-xfer-fallback-default"; Rule = "the backoff path uses the default limit";
       Edits = @(, @("if (*packets > maxPackets / 2) return limit;", "if (*packets > maxPackets / 2) return RDCUVD_XFER_MAX;")) },
    @{ Name = "host-settings-queue-ignored"; Rule = "QueueMs alone fails to enable host settings";
       Edits = @(, @("u->HostCfg.Pieces || u->HostCfg.Plan != NULL || u->HostCfg.QueueMs", "u->HostCfg.Pieces || u->HostCfg.Plan != NULL")) },
    @{ Name = "explicit-start-keeps-retry"; Rule = "an explicit start keeps the old pending restart";
       Edits = @(, @("    u->RetryStart = FALSE;$NL    u->BulkRetryArmed = FALSE;$NL    RdcuClUnlock(u->Host, tok);$NL    r = StartNow(u, In", "    u->BulkRetryArmed = FALSE;$NL    RdcuClUnlock(u->Host, tok);$NL    r = StartNow(u, In")) },
    @{ Name = "bulk-host-start-keeps-pacing"; Rule = "an explicit start carries the old bulk deadline into the new stream";
       Edits = @(, @("    u->BulkRetryArmed = FALSE;$NL    RdcuClUnlock(u->Host, tok);$NL    r = StartNow(u, In", "    RdcuClUnlock(u->Host, tok);$NL    r = StartNow(u, In")) },
    @{ Name = "bulk-short-keeps-eof"; Rule = "a short-transfer error keeps the deferred EOF";
       Edits = @(, @("                u->PendingEof = 0;$NL                if (!u->BulkLost", "                if (!u->BulkLost")) },
    @{ Name = "bulk-short-keeps-fid"; Rule = "a short error proving alignment keeps the old FID valid";
       Edits = @(, @("                    BulkProved(u);$NL                    u->FidValid = 0;", "                    BulkProved(u);")) },
    @{ Name = "bulk-short-keeps-loss-open"; Rule = "a short error proving alignment keeps the old loss run open";
       Edits = @(, @("    u->FidLost = TRUE;$NL    u->LossOpen = FALSE;$NL    u->PayloadLeft", "    u->FidLost = TRUE;$NL    u->PayloadLeft")) },
    @{ Name = "bulk-reset-keeps-pacing"; Rule = "a device reset carries the bulk retry deadline into a restored stream";
       Edits = @(, @("    u->BulkRan = FALSE;$NL    u->RetryStart = FALSE;$NL    u->BulkRetryArmed = FALSE;", "    u->BulkRan = FALSE;$NL    u->RetryStart = FALSE;")) },
    @{ Name = "alternate-retry-during-reset"; Rule = "an alternate select retry can run during device reset";
       Edits = @(, @("u->Pipe == NULL && !u->Kept && u->ResetsEnded == u->ResetGen);", "u->Pipe == NULL && !u->Kept);")) },
    @{ Name = "bulk-start-ignores-packet-end"; Rule = "a full request with a short packet starts a split payload";
       Edits = @(, @("if (len == size && !packetEnd && u->BulkPayload > len", "if (len == size && u->BulkPayload > len")) },
    @{ Name = "bulk-continuation-ignores-packet-end"; Rule = "a full continuation with a short packet leaves a split payload open";
       Edits = @(, @("(len < size || packetEnd || len >= left)", "(len < size || len >= left)")) },
    @{ Name = "bulk-ran-refused-submit"; Rule = "a refused bulk submit marks the camera as having run";
       Edits = @(, @("if (r == USB_OK && !y->NPkt && u->ResetGen == gen) u->BulkRan = TRUE;", "if (!y->NPkt && u->ResetGen == gen) u->BulkRan = TRUE;")) },
    @{ Name = "bulk-ran-stale-generation"; Rule = "an accepted bulk submit from before reset marks the new generation";
       Edits = @(, @("if (r == USB_OK && !y->NPkt && u->ResetGen == gen) u->BulkRan = TRUE;", "if (r == USB_OK && !y->NPkt) u->BulkRan = TRUE; (void)gen;")) },
    @{ Name = "open-cleanup-no-retry"; Rule = "a failed open discards a failed alternate-0 select";
       Edits = @(, @("            if (HasHostSettings(u)) SelectZero(u);$NL            else RdcuClIfSelect(u->Dev, u->VsIf, 0);", "            RdcuClIfSelect(u->Dev, u->VsIf, 0);")) },
    @{ Name = "bulk-spill-wrong-left"; Rule = "the whole completion counts toward the next payload";
       Edits = @(@("    ULONG mps = u->HostCfg.Pieces ?", "    ULONG actual = len;$NL    ULONG mps = u->HostCfg.Pieces ?"),
                 @("u->PayloadLeft = u->BulkPayload - len;", "u->PayloadLeft = u->BulkPayload - actual;")) },
    @{ Name = "bulk-hunt-uneven-spacing"; Rule = "whole-transfer spacing can prove alignment for an uneven payload";
       Edits = @(, @("        if (u->HdrVariable || u->BulkPayload % size != 0) return;", "        if (u->HdrVariable) return;")) },
    @{ Name = "bulk-hunt-varying-headers"; Rule = "header spacing proves alignment despite observed header variation";
       Edits = @(, @("        if (u->HdrVariable || u->BulkPayload % size != 0) return;", "        if (u->BulkPayload % size != 0) return;")) },
    @{ Name = "bulk-hunt-same-fid"; Rule = "matching headers prove alignment without a new FID";
       Edits = @(, @("u->HuntHeld && (p[1] & 1) != u->HuntFid", "u->HuntHeld")) },
    @{ Name = "bulk-hunt-no-shape"; Rule = "any plausible header length proves header shape";
       Edits = @(, @("    if (u->HdrLen)$NL        return (BOOLEAN)(p[0] == u->HdrLen && (p[1] & 0x8C) == u->HdrFlags);$NL    return (BOOLEAN)(p[0] == HeaderMin(p[1]));", "    (void)u;$NL    return TRUE;")) },
    @{ Name = "bulk-hunt-ignores-learned-length"; Rule = "learned header flags suffice even when the length differs";
       Edits = @(, @("p[0] == u->HdrLen && (p[1] & 0x8C) == u->HdrFlags", "(p[1] & 0x8C) == u->HdrFlags")) },
    @{ Name = "bulk-start-keeps-hunt-header"; Rule = "a new start can prove alignment using the previous stream's candidate";
       Edits = @(, @("    u->HuntHeld = FALSE;$NL    u->HuntLeft = 0;$NL    RdcuClUnlock(u->Host, tok);$NL    u->Running = TRUE;", "    u->HuntLeft = 0;$NL    RdcuClUnlock(u->Host, tok);$NL    u->Running = TRUE;")) },
    @{ Name = "bulk-start-keeps-hunt-spacing"; Rule = "a new start skips a candidate while waiting for the previous stream's spacing";
       Edits = @(, @("    u->HuntHeld = FALSE;$NL    u->HuntLeft = 0;$NL    RdcuClUnlock(u->Host, tok);$NL    u->Running = TRUE;", "    u->HuntHeld = FALSE;$NL    RdcuClUnlock(u->Host, tok);$NL    u->Running = TRUE;")) },
    @{ Name = "bulk-hunt-early-header"; Rule = "the header can match before the committed payload spacing";
       Edits = @(, @("u->HuntLeft = u->BulkPayload ? (u->BulkPayload - 1) / size : 0;", "u->HuntLeft = 0;")) },
    @{ Name = "bulk-hunt-ignores-packet-end"; Rule = "a full transfer ending in a short USB packet fails to prove alignment";
       Edits = @(, @("        if (len < size || packetEnd) {", "        if (len < size) {")) },
    @{ Name = "bulk-stop-no-halt-clear"; Rule = "piece-mode bulk stop closes the pipe without clearing halt";
       Edits = @(, @("            RdcuClPipeReset(p);$NL", "")) },
    @{ Name = "bulk-stop-stale-pipe"; Rule = "a stop closes a handle lost during the halt clear";
       Edits = @(, @("            resetPipe = FALSE;$NL            tok = RdcuClLock(u->Host);$NL            lost = u->PipeLost;$NL            RdcuClUnlock(u->Host, tok);$NL            if (lost) continue;", "            resetPipe = FALSE;")) },
    @{ Name = "bulk-loss-unpaced"; Rule = "another failure before proof restarts immediately";
       Edits = @(, @("u->BulkRetryArmed &&$NL        (LONG)", "u->BulkRetryArmed && FALSE &&$NL        (LONG)")) },
    @{ Name = "bulk-loss-uncounted"; Rule = "the failed bulk transfer does not increment Errors";
       Edits = @(, @("                        u->Errors++;", "                        u->Errors += 0;")) },
    @{ Name = "bulk-loss-counted-twice"; Rule = "another loss before proof also increments Errors";
       Edits = @(, @("                    if (!u->BulkFailureCounted) {", "                    if (TRUE) {")) },
    @{ Name = "bulk-host-start-failure-ignored"; Rule = "the withheld FID suppresses the first failure after a host start";
       Edits = @(, @("                    if (!u->BulkFailureCounted) {", "                    if (!u->BulkFailureCounted && !u->FidErrorCounted) {")) },
    @{ Name = "bulk-host-start-keeps-failure"; Rule = "a host start inherits an earlier bulk failure's count mark";
       Edits = @(, @("    if (!u->BulkUnsure || In != &u->Request) u->BulkFailureCounted = FALSE;", "    if (!u->BulkUnsure) u->BulkFailureCounted = FALSE;")) },
    @{ Name = "bulk-reset-start-keeps-failure"; Rule = "reset restore inherits an earlier bulk failure's count mark";
       Edits = @(, @("    if (!u->BulkUnsure || In != &u->Request) u->BulkFailureCounted = FALSE;", "    if (In != &u->Request) u->BulkFailureCounted = FALSE;")) },
    @{ Name = "bulk-proof-keeps-failure"; Rule = "proof of alignment leaves an earlier bulk failure's count mark";
       Edits = @(, @("    u->BulkUnsure = FALSE;$NL    u->BulkFailureCounted = FALSE;", "    u->BulkUnsure = FALSE;")) },
    @{ Name = "iso-start-frame-must-match"; Rule = "one-microframe transfers starting in the same frame mark a gap";
       Edits = @(, @("(LONG)(X->StartFrame - u->IsoNextFrame) > 0", "X->StartFrame != u->IsoNextFrame")) },
    @{ Name = "plan-no-submitting"; Rule = "the peer reset can close a pipe still in use by the host plan";
       Edits = @(@("        if (plan.Pipe != NULL) u->Submitting++;$NL", ""),
                 @("            u->Submitting--;$NL            if (r == USB_OK", "            if (r == USB_OK")) },
    @{ Name = "bulk-restart-clears-want"; Rule = "a restart failure forgets the request even during a peer reset";
       Edits = @(, @("        /* An overlapping reset can interrupt any step of the restart. */", "        u->Want = FALSE;")) },
    @{ Name = "restart-status-clears-restore-want"; Rule = "a failed restart with host settings loses a stream owed by a reset";
       Edits = @(, @("    if (planRefused) {$NL        u->Want = FALSE;", "    if (planRefused || (!gated && r != RDCUCL_E_CANCELLED && HasHostSettings(u))) {$NL        u->Want = FALSE;")) },
    @{ Name = "work-clears-restore-late"; Rule = "a reset between Work taking ownership and Recover loses its mark";
       Edits = @(@("        u->Owned = TRUE;$NL        u->RestoreOwed = FALSE;$NL        u->RetryStart", "        u->Owned = TRUE;$NL        u->RetryStart"),
                 @("    int r;$NL    RestoreControls(u, FALSE);", "    int r;$NL    tok = RdcuClLock(u->Host);$NL    u->RestoreOwed = FALSE;$NL    RdcuClUnlock(u->Host, tok);$NL    RestoreControls(u, FALSE);")) },
    @{ Name = "reset-end-keeps-restore-mark"; Rule = "ResetEnd leaves the restore mark for Work to repeat recovery";
       Edits = @(, @("    if (took) u->RestoreOwed = FALSE;$NL", "")) },
    @{ Name = "gate-refusal-ends-recovery"; Rule = "the gate refuses recovery before ResetBegin and the wanted stream is lost";
       Edits = @(, @("    } else if (gated && HasHostSettings(u) && u->Want && !u->Kept) {", "    } else if (!gated && HasHostSettings(u) && u->Want && !u->Kept) {")) },
    @{ Name = "gate-retry-unpaced"; Rule = "Work retries a gate refusal before the deadline";
       Edits = @(, @("recover && !u->RestoreOwed && u->RetryStart &&", "recover && !u->RestoreOwed && FALSE && u->RetryStart &&")) },
    @{ Name = "gate-retries-plan-refusal"; Rule = "a plan refusing busy or refused is treated as a lower-edge gate";
       Edits = @(, @("    if (planRefused) {$NL        u->Want = FALSE;", "    if (planRefused && !gated) {$NL        u->Want = FALSE;")) },
    @{ Name = "control-leave-no-bulk-wake"; Rule = "Leave fails to wake Work for a lost bulk pipe";
       Edits = @(, @("(!u->Resetting && !u->Gone && RecoveryOwed(u)) || AltRetryOwed(u)", "(!u->Resetting && !u->Gone && !u->BulkLost && RecoveryOwed(u)) || AltRetryOwed(u)")) },
    @{ Name = "work-recover-no-leave"; Rule = "releasing recovery ownership fails to wake Work for a restore still owed";
       Edits = @(, @("        RdcuClUnlock(u->Host, tok);$NL        Leave(u);$NL        if (retry)", "        u->Owned = FALSE;$NL        RdcuClUnlock(u->Host, tok);$NL        if (retry)")) },
    @{ Name = "bulk-hunt-learns-discarded-header"; Rule = "continuation bytes overwrite the learned header shape before proof";
       Edits = @(, @("    if (u->BulkUnsure) {", "    if (u->BulkUnsure && len >= 2 && p[0] >= 2 && p[0] <= len) {$NL        u->HdrLen = p[0];$NL        u->HdrFlags = (UCHAR)(p[1] & 0x8C);$NL    }$NL    if (u->BulkUnsure) {")) },
    @{ Name = "stop-busy-as-done"; Rule = "a stop that finds Work's recovery holding the stream once the resets have ended answers done, not busy";
       Edits = @(, @("            if (u->Owned) r = RDCUCL_E_BUSY;", "            if (u->Owned) r = USB_OK;")) },
    @{ Name = "stop-close-refused-done"; Rule = "a stop whose close a later reset's gate refused answered done with the pipe standing";
       Edits = @(, @("    r = u->Pipe != NULL ? RDCUCL_E_BUSY : u->AltLast;", "    r = u->AltLast;")) },
    @{ Name = "stop-kept-done"; Rule = "a stop with a kept transfer answered done while the streaming alternate stays selected";
       Edits = @(, @("    else if (u->Kept) r = RDCUCL_E_KEPT;", "    else if (u->Kept) r = RDCUCL_OK;")) },
    @{ Name = "stop-alt-refused-done"; Rule = "a stop whose selection of alternate 0 was refused answered done while the camera may still stream";
       Edits = @(, @("    r = u->Pipe != NULL ? RDCUCL_E_BUSY : u->AltLast;", "    r = u->Pipe != NULL ? RDCUCL_E_BUSY : USB_OK;")) },
    @{ Name = "stop-resets-not-awaited"; Rule = "a stop taken during a reset does not wait for every reset begun to end";
       Edits = @(, @("        if (u->ResetsEnded == u->ResetGen) {", "        if (u->ResetGen != 0) {")) },
    @{ Name = "format-21-byte-taken"; Rule = "an uncompressed format descriptor of 21 bytes taken (its bBitsPerPixel one byte past it), as the file arrived";
       Edits = @(@("            ULONG fixed = (d[2] == VS_FORMAT_UNCOMPRESSED ? 27 : 28);$NL", ""),
                 @("            if (d[0] < fixed) {                 /* a fixed part shorter than the checks need */$NL", "            if (d[0] < 21) {                 /* a fixed part shorter than the checks need */$NL")) },
    @{ Name = "mjpeg-short-taken"; Rule = "an MJPEG format descriptor shorter than its 11-byte fixed part taken, as the file arrived";
       Edits = @(, @(("            if (d[0] < 11) {",
                 "                RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: a format left out (short)\n`", u->Vid, u->Pid);",
                 "                break;",
                 "            }",
                 "" -join $NL), "")) },
    @{ Name = "get-cur-start"; Rule = "the probe starts from GET_CUR, as usbvideo.c did, not from the camera's defaults (uvc.c, record 0014 section 4)";
       Edits = @(, @("VsCtl(u, GET_DEF, VS_PROBE_CONTROL, probe, plen, NULL) != USB_OK", "VsCtl(u, GET_CUR, VS_PROBE_CONTROL, probe, plen, NULL) != USB_OK")) },
    @{ Name = "def-garbage-kept"; Rule = "what a refused GET_DEF left in the structure kept (against a camera that leaves garbage)";
       Edits = @(, @("if (VsCtl(u, GET_DEF, VS_PROBE_CONTROL, probe, plen, NULL) != USB_OK) UsbMemSet(probe, 0, sizeof(probe));", "VsCtl(u, GET_DEF, VS_PROBE_CONTROL, probe, plen, NULL);")) },
    @{ Name = "def-required"; Rule = "a refused GET_DEF ends the start";
       Edits = @(, @("!= USB_OK) UsbMemSet(probe, 0, sizeof(probe));", "!= USB_OK) return RDCUCL_E_IO;")) },
    @{ Name = "probe-one-length"; Rule = "the probe set at one length, no shorter form tried";
       Edits = @(, @("    for (i = 0; i < 3; i++) {$NL        if (lens[i] > *Len) continue;", "    for (i = 0; i < 1; i++) {$NL        if (lens[i] > *Len) continue;")) },
    @{ Name = "probe-longer-than-version"; Rule = "a form longer than the version names sent";
       Edits = @(, @("        if (lens[i] > *Len) continue;", "        ;")) },
    @{ Name = "probe-length-kept"; Rule = "the length taken not the one the rest of the negotiation uses";
       Edits = @(, @("            *Len = lens[i];", "            ;")) },
    @{ Name = "probe-order"; Rule = "the shortest form tried first";
       Edits = @(, @("{ 48, 34, 26 }", "{ 26, 34, 48 }")) },
    @{ Name = "probe-no-26"; Rule = "the shortest form never tried";
       Edits = @(, @("{ 48, 34, 26 }", "{ 48, 34, 34 }")) },
    @{ Name = "probe-none-taken"; Rule = "a probe no length of which was taken answered as taken";
       Edits = @(, @("    return r;$NL}$NL${NL}/* USB 2.0, Table 9-13.", "    return USB_OK;$NL}$NL${NL}/* USB 2.0, Table 9-13.")) },
    @{ Name = "commit-ignored"; Rule = "a refused commit taken as done";
       Edits = @(, @("r = VsCtl(u, SET_CUR, VS_COMMIT_CONTROL, probe, plen, NULL);", "VsCtl(u, SET_CUR, VS_COMMIT_CONTROL, probe, plen, NULL); r = USB_OK;")) },
    @{ Name = "chosen-format-ignored"; Rule = "the format the camera chose not taken";
       Edits = @(, @("            if (u->FmtIdx[f] != probe[2]) continue;", "            if (f != (int)In->Format) continue;")) },
    @{ Name = "alt-largest-fit"; Rule = "the largest setting that carries the payload, not the smallest";
       Edits = @(, @("if (u->Alts[i].Bytes >= payload && u->Alts[i].Bytes < best)", "if (u->Alts[i].Bytes >= payload)")) },
    @{ Name = "alt-fallback"; Rule = "the first setting when none carries the payload";
       Edits = @(, @("if (u->Alts[i].Bytes == largest) a = (int)i;", "if (u->Alts[i].Bytes == largest) a = 0;")) },
    @{ Name = "intervals-unsorted"; Rule = "a discrete interval list kept in the descriptor's order";
       Edits = @(, @("for (j = n; j > 0 && R->Interval[j - 1] > v; j--)", "for (j = n; j > 0 && 0; j--)")) },
    @{ Name = "eof-not-held"; Rule = "the end bit of a payload that goes on taken at once";
       Edits = @(, @("        if (u->DeferEof) u->PendingEof = 1;                     /* after the rest of the payload */$NL        else FrameEof(u);$NL", "        FrameEof(u);$NL")) },
    @{ Name = "bulk-no-split"; Rule = "a bulk payload that spans transfers not followed";
       Edits = @(, @("    if (len == size && !packetEnd && u->BulkPayload > len &&$NL        (u->HostCfg.Pieces || (len >= 2 && p[0] >= 2 && p[0] <= len))) {$NL        u->PayloadLeft = u->BulkPayload - len;$NL        u->DeferEof = 1;$NL    }$NL", "")) },
    @{ Name = "fid-ignored"; Rule = "a new frame id not a new frame";
       Edits = @(, @(("    if (u->FidValid && (fl & 1) != u->Fid) {             /* a new frame began */",
                      "        /* A loss after EOF belongs to the new frame. */",
                      "        if (!u->AfterEof || u->FillLen != 0) FrameDone(u);",
                      "        if (u->HostCfg.Pieces) {",
                      "            u->FidLost = u->LossOpen;",
                      "            u->FidErrorCounted = FALSE;",
                      "        } else if (u->LossOpen) {",
                      "            u->FillErr = 1;",
                      "        }",
                      "    }",
                      "" -join $NL), "")) },
    @{ Name = "fid-open-loss-ignored"; Rule = "an open loss run is dropped at a FID toggle";
       Edits = @(, @("            u->FidLost = u->LossOpen;", "            u->FidLost = FALSE;")) },
    @{ Name = "error-bit-ignored"; Rule = "the header's error bit not carried to the frame";
       Edits = @(, @("    if (fl & 0x40) u->FillErr = 1;", "    ;")) },
    @{ Name = "size-ignored"; Rule = "a frame of the wrong size not flagged";
       Edits = @(, @("    if (u->Expected && u->FillLen != u->Expected) u->FillErr = 1;", "    ;")) },
    @{ Name = "lost-packet-ignored"; Rule = "a lost packet not flagged";
       Edits = @(, @("} else if (x->Pkt[i].Status != USB_OK) MarkLoss(u);", "}")) },
    @{ Name = "overflow-ignored"; Rule = "a frame larger than the buffer not flagged";
       Edits = @(, @("    if (u->FillOver) u->FillErr = 1;", "    ;")) },
    @{ Name = "truncated-unflagged"; Rule = "a read cut short not flagged";
       Edits = @(, @("        h->Flags |= 2;", "        ;")) },
    @{ Name = "iso-not-asap"; Rule = "an isochronous transfer not started as soon as possible (question 833)";
       Edits = @(, @("x->X.Flags = RDCUCL_XF_ISO_ASAP | RDCUCL_XF_SHORT_OK;", "x->X.Flags = RDCUCL_XF_SHORT_OK;")) },
    @{ Name = "iso-packets-overlap"; Rule = "the packets not back to back (question 833)";
       Edits = @(, @("x->Pkt[i].Offset = i * per;", "x->Pkt[i].Offset = 0;")) },
    @{ Name = "iso-max-ignored"; Rule = "packets beyond the layer below's largest transfer (question 833)";
       Edits = @(, @("        if (maxXfer && npkt * u->Alts[a].Bytes > maxXfer) npkt = maxXfer / u->Alts[a].Bytes ? maxXfer / u->Alts[a].Bytes : 1;$NL", "")) },
    @{ Name = "bulk-max-ignored"; Rule = "a bulk transfer beyond the layer below's largest (question 834)";
       Edits = @(, @(("        if (maxXfer && size > maxXfer) {",
                 "            /* a payload larger than the layer below's transfers: it then spans",
                 "               several transfers, each ending on a whole number of packets */",
                 "            size = maxXfer;",
                 "        }",
                 "" -join $NL), "")) },
    @{ Name = "bulk-short-error"; Rule = "a short bulk transfer an error (question 834)";
       Edits = @(, @("    } else {$NL        x->X.Flags = RDCUCL_XF_SHORT_OK;$NL    }", "    } else {$NL        x->X.Flags = 0;$NL    }")) },
    @{ Name = "bulk-one-transfer"; Rule = "the bulk pipe stated with one transfer, six given (question 834)";
       Edits = @(, @("caps.Transfers = NXFER;$NL        caps.MaxLength = size;", "caps.Transfers = 1;$NL        caps.MaxLength = size;")) },
    @{ Name = "retry-lost"; Rule = "a refused resubmit not given to Work (question 835)";
       Edits = @(, @("        u->Retry = 1;                                   /* Work tries again */", "        ;")) },
    @{ Name = "retry-not-again"; Rule = "Work not asked again while the resubmit is refused (question 835)";
       Edits = @(, @("    *NotBefore = RdcuClClockMs() + RETRY_MS;$NL    return RDCUCL_WORK_PASS_DONE;$NL", "    return RDCUCL_WORK_IDLE;$NL")) },
    @{ Name = "kept-freed"; Rule = "the buffers a kept transfer may hold freed at the stop (question 835)";
       Edits = @(, @("    if (!u->Kept) FreeBuffers(u);", "    FreeBuffers(u);")) },
    @{ Name = "kept-detach-frees"; Rule = "the instance that holds a kept transfer freed at the detach (question 835)";
       Edits = @(, @("if (!u->Kept) RdcuClMemFree(u);", "RdcuClMemFree(u);")) },
    @{ Name = "gate-frees"; Rule = "a close refused by a reset's gate taken as done (question 835)";
       Edits = @(, @("            if (!Wait) return;", "            if (!Wait) break;")) },
    @{ Name = "reset-gives-in-restore"; Rule = "the transfers given inside the reset's restore (question 836)";
       Edits = @(, @("r = StartNow(u, &u->Request, &status, FALSE, NULL);", "r = StartNow(u, &u->Request, &status, TRUE, NULL);")) },
    @{ Name = "reset-not-resumed"; Rule = "Work not asked to give the transfers after the reset (question 836)";
       Edits = @(, @("u->Retry = u->Running;", "u->Retry = 0;")) },
    @{ Name = "reset-controls-lost"; Rule = "the controls not set again after a reset";
       Edits = @(, @("    r = RestoreControls(u, TRUE);", "    r = USB_OK;")) },
    @{ Name = "frame-not-told"; Rule = "the host not told of a frame (question 832)";
       Edits = @(, @("    if (ready) RdcuVdFrameReady(u->Host);", "    if (ready) return;")) },
    @{ Name = "frame-told-locked"; Rule = "the host told of a frame with the lock held (question 832)";
       Edits = @(, @("    u->ReadyTime = RdcuClClockMs();$NL    RdcuClUnlock(u->Host, tok);", "    u->ReadyTime = RdcuClClockMs();$NL    RdcuVdFrameReady(u->Host);$NL    RdcuClUnlock(u->Host, tok);")) },
    @{ Name = "stream-if-not-given"; Rule = "a streaming interface not given to the core taken (question 831)";
       Edits = @(, @(" && ((info.InterfaceMask[d[2] / 32] >> (d[2] % 32)) & 1)", "")) },
    @{ Name = "frame-read-stopped"; Rule = "a frame read from a camera that does not stream (question 832)";
       Edits = @(, @("    if (!u->Running || u->Stopping) return USB_ERR_PARAM;", "    if (0) return USB_ERR_PARAM;")) },
    @{ Name = "order-ignored"; Rule = "completions put together in the order they come, not the order given (question 835)";
       Edits = @(, @("if (u->X[k].Done && u->X[k].Order == u->NextDone) x = &u->X[k];", "if (u->X[k].Done) x = &u->X[k];")) },
    @{ Name = "nested-assembles"; Rule = "a completion that comes while another is put together puts its own together at once (question 835)";
       Edits = @(, @("    if (u->Assembling) {$NL        RdcuClUnlock(u->Host, tok);$NL        return;$NL    }$NL", "")) },
    @{ Name = "kept-restart-reused"; Rule = "a restart whose stop found a kept transfer goes on (question 835)";
       Edits = @(, @("    if (u->Kept) return RDCUCL_E_KEPT;             /* the stop found", "    if (0) return RDCUCL_E_KEPT;             /* the stop found")) },
    @{ Name = "control-if-not-given"; Rule = "a control interface not given to the core taken (question 831)";
       Edits = @(, @(" ||$NL        !((info.InterfaceMask[Number / 32] >> (Number % 32)) & 1)", "")) },
    @{ Name = "stop-in-reset-lost"; Rule = "a stop taken during the reset not ended at its end (question 836)";
       Edits = @(, @("            if (!u->Want && (u->Running || u->Pipe != NULL)) {$NL                RdcuClUnlock(u->Host, tok);$NL                StopNow(u, TRUE, FALSE);$NL                continue;$NL            }$NL", "")) },
    @{ Name = "detach-no-wait"; Rule = "the detach not waiting out a reset's gate (question 835)";
       Edits = @(, @("    StopNow(u, TRUE, TRUE);", "    StopNow(u, TRUE, FALSE);")) },
    @{ Name = "refused-place-kept"; Rule = "a refused submit's place in the order not given back (question 835)";
       Edits = @(, @("            u->NextSeq--;                           /* the one giver", "            ;                           /* the one giver")) },
    @{ Name = "held-not-recovered"; Rule = "the stream and controls a reset left owed under a call not recovered by Work (question 835)";
       Edits = @(, @("    recover = (BOOLEAN)(!u->Resetting && !u->Gone && !u->Owned && RecoveryOwed(u));", "    recover = FALSE;")) },
    @{ Name = "held-controls-lost"; Rule = "the controls not set again by the recovery (question 835)";
       Edits = @(, @("    RestoreControls(u, FALSE);$NL    StopNow(u, TRUE, FALSE);", "    StopNow(u, TRUE, FALSE);")) },
    @{ Name = "short-pu"; Rule = "a processing unit's bitmap read past its length";
       Edits = @(, @(" && 8 + k < d[0]", "")) },
    @{ Name = "control-get-refused-read"; Rule = "a refused GET of a control's value, range, step or default read back as the camera's";
       Edits = @(, @("    if (r != USB_OK) return r;$NL    if (got != Len) return USB_ERR_IO;", "    if (got != Len) return USB_ERR_IO;")) },
    @{ Name = "control-get-short-read"; Rule = "a short GET of a control's value, range, step or default read back as the camera's";
       Edits = @(, @("    if (got != Len) return USB_ERR_IO;", "")) },
    @{ Name = "bitmap-bit18-any-version"; Rule = "contrast auto taken from a camera of UVC 1.1, which reserves the bit (question 1069)";
       Edits = @(, @("            if (k == 18 && u->Bcd < 0x0150) continue;", "")) },
    @{ Name = "bitmap-no-autos"; Rule = "the automatic controls' bits not taken as selectors";
       Edits = @(, @("0x0C, 0, 4, 5, 0x10, 0x0B, 0x0D, 0, 0, 0, 0, 0x13 }", "0x0C, 0, 4, 5, 0, 0, 0, 0, 0, 0, 0, 0x13 }")) },
    @{ Name = "auto-len-two"; Rule = "an automatic control sent and read as two bytes, not one";
       Edits = @(, @("    if (Sel == WINUSB_VCTL_POWERLINE || IsAuto(Sel)) return 1;", "    if (Sel == WINUSB_VCTL_POWERLINE) return 1;")) },
    @{ Name = "component-len-two"; Rule = "white balance component sent and read as two bytes, not four";
       Edits = @(, @("    return (USHORT)(Sel == WINUSB_VCTL_WB_COMP ? 4 : 2);", "    return 2;")) },
    @{ Name = "auto-range-asked"; Rule = "an automatic control asked GET_MIN, GET_MAX and GET_RES, which it need not answer (question 1064)";
       Edits = @(@(("    if (IsAuto(s)) {",
                   "        /* SET_CUR, GET_CUR, GET_INFO and GET_DEF alone are mandatory; the value is 0 or 1",
                   "           (UVC 1.5, Tables 4-33, 4-37, 4-42 and 4-44; question 1064) */",
                   "        c->Min = 0; c->Max = 1; c->Res = 1;",
                   "    } else if (s == WINUSB_VCTL_POWERLINE) {",
                   "" -join $NL), "    if (s == WINUSB_VCTL_POWERLINE) {$NL"),
                 @("    if (!IsAuto(s) && s != WINUSB_VCTL_POWERLINE) {$NL", "    if (s != WINUSB_VCTL_POWERLINE) {$NL")) },
    @{ Name = "powerline-top-any-version"; Rule = "power line frequency's value 3 taken from a camera of UVC 1.1";
       Edits = @(, @("top = u->Bcd >= 0x0150 ? 3 : 2;", "top = 3;")) },
    @{ Name = "powerline-reversed-taken"; Rule = "power line frequency's range taken with its minimum above its maximum";
       Edits = @(, @(" || lo > hi || hi > top) {", " || hi > top) {")) },
    @{ Name = "powerline-camera-ignored"; Rule = "power line frequency's range never the camera's";
       Edits = @(, @("        if (CtlGet(u, s, GET_MIN, 1, &lo) != USB_OK ||", "        if (1 ||")) },
    @{ Name = "info-refused-fails"; Rule = "a refused GET_INFO refusing the call (question 1065)";
       Edits = @(, @("    c->Info = CtlGet(u, s, GET_INFO, 1, &info) == USB_OK ? ((ULONG)info & 0xFFUL) | WINUSB_VCTL_INFO_READ : 0;", "    r = CtlGet(u, s, GET_INFO, 1, &info);$NL    if (r != USB_OK) return r;$NL    c->Info = (ULONG)info | WINUSB_VCTL_INFO_READ;")) },
    @{ Name = "info-no-read-bit"; Rule = "GET_INFO's answer given without its read bit";
       Edits = @(, @("| WINUSB_VCTL_INFO_READ : 0;", ": 0;")) },
    @{ Name = "info-wrong-request"; Rule = "GET_INFO asked by GET_LEN's code (0x85)";
       Edits = @(, @("#define GET_INFO                0x86", "#define GET_INFO                0x85")) },
    @{ Name = "manual-auto-not-off"; Rule = "a manual set made while its automatic control is on (question 1063)";
       Edits = @(, @("            if (on != 0) {$NL                r = CtlSet(u, a, 0);$NL                if (r != USB_OK) return r;$NL            }$NL", "")) },
    @{ Name = "manual-auto-always-set"; Rule = "the automatic control set off by every manual set, though it is off";
       Edits = @(, @("            if (on != 0) {", "            if (1) {")) },
    @{ Name = "manual-mode-not-kept"; Rule = "manual mode not kept for a reset where no set of the automatic control was needed (question 1066)";
       Edits = @(, @("            u->ControlSet |= 1UL << a;$NL            u->ControlValue[a] = 0;", "            ;")) },
    @{ Name = "restore-number-order"; Rule = "the controls set again in selector order, an automatic control after its manual one";
       Edits = @(, @("            if (!(u->ControlSet & (1UL << k)) || (IsAuto(k) ? pass != 0 : pass != 1)) continue;", "            if (!(u->ControlSet & (1UL << k)) || pass != 0) continue;")) },
    @{ Name = "restore-auto-on-not-left"; Rule = "a manual control set again while its automatic control was last set on";
       Edits = @(, @("            if (a != 0 && (u->ControlSet & (1UL << a)) && u->ControlValue[a] != 0) continue;", "")) },
    @{ Name = "restore-refusal-ignored"; Rule = "a refused set of the restore not answered by the reset's restore";
       Edits = @(@("    int pass, r;$NL", "    int pass, r;$NL    (void)Stop;$NL"),
                 @("            if (r != USB_OK && Stop) return r;$NL", "$NL")) },
    # the merge's descriptor checks (record 0044, section 22; questions 1110 to 1118)
    @{ Name = "even-sides-unchecked"; Rule = "a 12-bit frame of odd sides taken (question 1118)";
       Edits = @(, @("        if ((w & 1) || (h & 1)) return 1;      /* the chroma planes halve the sides */", "        ;")) },
    @{ Name = "frame-bound-unchecked"; Rule = "a frame above the size bound kept at the parse (question 1118)";
       Edits = @(, @("        if (VdBytes(R->Width, R->Height, F->BitsPerPixel, &exact) || exact > MAX_FRAME_BYTES) {", "        if (VdBytes(R->Width, R->Height, F->BitsPerPixel, &exact)) {")) },
    @{ Name = "discrete-full-list"; Rule = "a default past the public eight not sought in the whole list (question 1111)";
       Edits = @(, @("        for (k = 0; k < type; k++) {", "        for (k = 0; k < type && k < WINUSB_VID_INTERVALS; k++) {")) },
    @{ Name = "endpoint-reserved-address"; Rule = "an endpoint address with its reserved bits set taken (question 1113)";
       Edits = @(, @("            if (d[2] & 0x70) continue;          /* bEndpointAddress's reserved bits 6 to 4 set (USB 2.0, Table 9-13) */", "            ;")) },
    @{ Name = "endpoint-zero"; Rule = "an endpoint 0 taken (question 1113)";
       Edits = @(, @("            if ((d[2] & 0x0F) == 0) continue;   /* no endpoint 0 */", "            ;")) },
    @{ Name = "transaction-encoding"; Rule = "the reserved fourth transaction encoding taken (question 1113)";
       Edits = @(, @("                if (((mp >> 11) & 3) == 3) continue;  /* the reserved fourth transaction encoding (USB 2.0, Table 9-13) */", "                ;")) },
    @{ Name = "block-crossed"; Rule = "a class descriptor that runs past wTotalLength published (question 1113)";
       Edits = @(, @("        if (d >= csEnd || (ULONG)(csEnd - d) < d[0]) break;   /* a class descriptor at or past the header's block ends the walk */", "        if (d >= csEnd) break;")) },
    @{ Name = "block-beyond"; Rule = "a class descriptor starting beyond wTotalLength published (question 1113)";
       Edits = @(, @("        if (d >= csEnd || (ULONG)(csEnd - d) < d[0]) break;   /* a class descriptor at or past the header's block ends the walk */", "        if ((ULONG)(csEnd - d) < d[0]) break;")) },
    @{ Name = "mjpeg-flag-kept"; Rule = "a reused format slot keeps its MJPEG flag (question 1112)";
       Edits = @(, @("            u->Mjpeg[f] = 0;                    /* a reused slot must not keep its MJPEG flag (question 1112) */", "            ;")) },
    @{ Name = "mjpeg-bpp-kept"; Rule = "a reused format slot keeps an uncompressed format's bits per pixel for MJPEG (question 1112)";
       Edits = @(, @("            u->Pub.Format[f].BitsPerPixel = 0;    /* MJPEG is compressed: 0 (question 1112) */", "            ;")) },
    @{ Name = "still-bit-ignored"; Rule = "the payload header's still bit not set (question 1116)";
       Edits = @(, @("    if (fl & 0x20) u->FillStill = 1;", "    ;")) },
    @{ Name = "still-not-published"; Rule = "the still bit not published with the frame (question 1116)";
       Edits = @(, @("    u->ReadyFlags = (u->FillErr ? 1 : 0) | (u->FillStill ? WINUSB_VID_FRAME_HDR_STILL : 0);", "    u->ReadyFlags = (u->FillErr ? 1 : 0);")) },
    @{ Name = "still-not-cleared-empty"; Rule = "a header-only still payload marks the next frame (question 1116)";
       Edits = @(, @("        u->FillStill = 0;$NL        return;$NL", "        return;$NL")) },
    @{ Name = "signed-ignored"; Rule = "brightness and hue not signed (question 1117)";
       Edits = @(, @(("    if (s == WINUSB_VCTL_BRIGHTNESS || s == WINUSB_VCTL_HUE) {",
                 "        c->Value = (LONG)(SHORT)(c->Value & 0xFFFF);",
                 "        c->Min   = (LONG)(SHORT)(c->Min & 0xFFFF);",
                 "        c->Max   = (LONG)(SHORT)(c->Max & 0xFFFF);",
                 "        c->Def   = (LONG)(SHORT)(c->Def & 0xFFFF);",
                 "    }",
                 "" -join $NL), "")) },
    @{ Name = "getcur-short-ignored"; Rule = "a short GET_CUR of the probe taken as answered (question 1114)";
       Edits = @(, @(("        if (got < plen) {",
                 "            RdcuClUtLog(RDCUCL_UT_ERR, `"video %04x:%04x: probe rejected: GET_CUR answered %u of %u bytes\n`",",
                 "                        u->Vid, u->Pid, got, plen);",
                 "            return USB_ERR_IO;",
                 "        }",
                 "" -join $NL), "")) },
    @{ Name = "payload-1-accepted"; Rule = "a probe payload below 2 taken (question 1114)";
       Edits = @(, @(("        if (payload < 2) {",
                 "            RdcuClUtLog(RDCUCL_UT_ERR, `"video %04x:%04x: probe rejected: payload %u\n`", u->Vid, u->Pid, payload);",
                 "            return USB_ERR_PARAM;",
                 "        }",
                 "" -join $NL), "")) },
    @{ Name = "frame-index-taken"; Rule = "a frame index 0 or above the count taken (question 1111)";
       Edits = @(@("       before any field of the frame is read */$NL", "       before any field of the frame is read */$NL    (void)bNumFrames;$NL"),
                 @(("    if (idx == 0 || idx > bNumFrames) {",
                   "        RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: format %u frame %u left out (index)\n`", u->Vid, u->Pid, u->FmtIdx[f], idx);",
                   "        return;",
                   "    }",
                   "" -join $NL), "")) },
    @{ Name = "frame-seen-taken"; Rule = "a frame index seen before taken again (question 1111)";
       Edits = @(, @(("    for (k = 0; k < F->NumFrames; k++) if (u->FrIdx[f][k] == idx) {",
                 "        RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: format %u frame %u left out (seen before)\n`", u->Vid, u->Pid, u->FmtIdx[f], idx);",
                 "        return;",
                 "    }",
                 "" -join $NL), "    for (k = 0; k < F->NumFrames; k++) ;$NL")) },
    @{ Name = "format-index-taken"; Rule = "a format index 0 taken (question 1112)";
       Edits = @(, @(("            if (d[0] < fixed) {                 /* a fixed part shorter than the checks need */",
                 "                RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: a format left out (short)\n`", u->Vid, u->Pid);",
                 "                break;",
                 "            }",
                 "            if (d[3] == 0) {                    /* bFormatIndex 0 */",
                 "                RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: a format left out (index)\n`", u->Vid, u->Pid);",
                 "" -join $NL), ("            if (d[0] < fixed) {                 /* a fixed part shorter than the checks need */",
                 "                RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: a format left out (short)\n`", u->Vid, u->Pid);",
                 "" -join $NL))) },
    @{ Name = "format-seen-taken"; Rule = "a format index seen before taken again (question 1112)";
       Edits = @(, @(("            if (d[0] < fixed) {                 /* a fixed part shorter than the checks need */",
                 "                RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: a format left out (short)\n`", u->Vid, u->Pid);",
                 "                break;",
                 "            }",
                 "            if (d[3] == 0) {                    /* bFormatIndex 0 */",
                 "                RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: a format left out (index)\n`", u->Vid, u->Pid);",
                 "                break;",
                 "            }",
                 "            seen = 0;",
                 "            for (k = 0; k < (int)u->Pub.NumFormats; k++) if (u->FmtIdx[k] == d[3]) seen = 1;",
                 "" -join $NL), ("            if (d[0] < fixed) {                 /* a fixed part shorter than the checks need */",
                 "                RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: a format left out (short)\n`", u->Vid, u->Pid);",
                 "                break;",
                 "            }",
                 "            if (d[3] == 0) {                    /* bFormatIndex 0 */",
                 "                RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: a format left out (index)\n`", u->Vid, u->Pid);",
                 "                break;",
                 "            }",
                 "            seen = 0;",
                 "            for (k = 0; k < (int)u->Pub.NumFormats; k++) ;",
                 "" -join $NL))) },
    @{ Name = "frame-subtype-taken"; Rule = "a frame under a format of another subtype taken (question 1111)";
       Edits = @(, @("            if ((d[2] == VS_FRAME_UNCOMPRESSED && fmtSub[f] != VS_FORMAT_UNCOMPRESSED) ||", "            if ((0) ||")) },
    @{ Name = "frame-length-taken"; Rule = "a frame of a length other than 26 + 4n or 38 taken (question 1111)";
       Edits = @(, @(("    if (type == 0 ? d[0] != 38 : d[0] != 26 + 4 * type) {",
                 "        RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: format %u frame %u left out (length)\n`", u->Vid, u->Pid, u->FmtIdx[f], idx);",
                 "        return;",
                 "    }",
                 "" -join $NL), "")) },
    @{ Name = "frame-bitrate-taken"; Rule = "a frame whose minimum bit rate is above its maximum taken (question 1111)";
       Edits = @(, @(("    if (d[2] != VS_FRAME_FRAME_BASED && GET32(d + 9) > GET32(d + 13)) {",
                 "        RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: format %u frame %u left out (bit rate)\n`", u->Vid, u->Pid, u->FmtIdx[f], idx);",
                 "        return;",
                 "    }",
                 "" -join $NL), "")) },
    @{ Name = "continuous-min-zero"; Rule = "a continuous range whose minimum is 0 taken (question 1111)";
       Edits = @(, @("mn == 0 || ", "")) },
    @{ Name = "continuous-zero-step"; Rule = "a continuous range whose step is 0 taken (question 1111)";
       Edits = @(, @(" || step == 0 || ", " || ")) },
    @{ Name = "continuous-default-outside"; Rule = "a continuous range whose default is outside it taken (question 1111)";
       Edits = @(, @(" || def < mn || def > mx || ", " || ")) },
    @{ Name = "continuous-off-step"; Rule = "a continuous range whose default is off its step taken (question 1111)";
       Edits = @(, @(" || (def - mn) % step != 0) {", " || 0) {")) },
    @{ Name = "discrete-zero-kept"; Rule = "a zero discrete value kept (question 1111)";
       Edits = @(, @("            if (v == 0) continue;", "            ;")) },
    @{ Name = "discrete-default-taken"; Rule = "a discrete frame whose default is not among its values taken (question 1111)";
       Edits = @(, @(("            return;",
                 "        }",
                 "        if (!found) {",
                 "            RdcuClUtLog(RDCUCL_UT_INFO, `"video %04x:%04x: format %u frame %u left out (default)\n`", u->Vid, u->Pid, u->FmtIdx[f], idx);",
                 "" -join $NL), "")) },
    @{ Name = "bpp-pairing-taken"; Rule = "a GUID whose bits per pixel do not match taken (question 1111)";
       Edits = @(, @("            if (d[2] == VS_FORMAT_UNCOMPRESSED && GuidBpp(d + 5, &want) && d[21] != want) {", "            if (d[2] == VS_FORMAT_UNCOMPRESSED && GuidBpp(d + 5, &want) && 0) {")) },
    @{ Name = "input-header-taken"; Rule = "a VS input header whose length does not match its counts taken (question 1113)";
       Edits = @(, @("    if (hdr == NULL || hdr[0] < 13 || hdr[0] != 13 + hdr[3] * hdr[12]) {", "    if (hdr == NULL) {")) },
    @{ Name = "two-byte-walk"; Rule = "a descriptor of two bytes not ending the walk (question 1113)";
       Edits = @(, @("        if (d[0] < 3) break;                    /* a bLength below 3 ends the walk */", "        ;")) },
    @{ Name = "iso-alt-zero-taken"; Rule = "an isochronous endpoint at alternate 0 taken (question 1113)";
       Edits = @(, @("                if (alt == 0) continue;         /* no isochronous endpoint at alternate 0 */", "                ;")) },
    @{ Name = "full-transactions-taken"; Rule = "a full-speed endpoint with more than one transaction taken (question 1113)";
       Edits = @(, @("                if (u->Speed == RDCUCL_SPEED_FULL && ((mp >> 11) & 3) != 0) continue;", "                ;")) },
    @{ Name = "hb-undersized-taken"; Rule = "an undersized high-bandwidth packet taken (question 1113)";
       Edits = @(, @("                if (u->Speed == RDCUCL_SPEED_HIGH && ((mp >> 11) & 3) == 1 && (mp & 0x7FF) < 513) continue;", "                ;")) },
    @{ Name = "bulk-alt-taken"; Rule = "a bulk endpoint at an alternate other than 0 taken (question 1113)";
       Edits = @(, @("                if (alt == 0 && u->BulkEp == NULL) u->BulkEp = d;", "                u->BulkEp = d;")) },
    @{ Name = "endpoint-named-taken"; Rule = "an endpoint the header does not name taken (question 1113)";
       Edits = @(, @("            if (d[2] != vsEp) continue;         /* only the endpoint the header names */", "            ;")) },
    @{ Name = "wmax-reserved-taken"; Rule = "wMaxPacketSize's reserved bits taken (question 1113)";
       Edits = @(, @("            if (mp & 0xE000) continue;          /* wMaxPacketSize's reserved bits 15 to 13 set (USB 2.0, Table 9-13) */", "            ;")) },
    @{ Name = "still-not-cleared-start"; Rule = "the still bit not cleared at the start (question 1116)";
       Edits = @(, @("    u->FillLen = 0; u->FidValid = 0; u->FillErr = 0; u->FillOver = 0; u->FillStill = 0;", "    u->FillLen = 0; u->FidValid = 0; u->FillErr = 0; u->FillOver = 0;")) },
    @{ Name = "probe-interval-taken"; Rule = "a negotiated interval not the frame's taken (question 1114)";
       Edits = @(@("    int r, a = -1;$NL$NL", "    int r, a = -1;$NL$NL    (void)IntervalOk;$NL"),
                 @(("        if (interval == 0 || !IntervalOk(u->IvPtr[fi][fr], u->IvCount[fi][fr], interval)) {",
                   "            RdcuClUtLog(RDCUCL_UT_ERR, `"video %04x:%04x: probe rejected: interval %u not the frame's\n`",",
                   "                        u->Vid, u->Pid, interval);",
                   "            return USB_ERR_PARAM;",
                   "        }",
                   "" -join $NL), "")) }
)

function Build-Test {
    # Builds test $Name from $Srcs. Returns the exe path, or "" when the
    # build failed; $script:Warn gets the warnings. The image's lock, taken
    # by the reuse check, is kept for the caller, which lets it go
    # (Exit-TestLock) once the test program has run, so the image built or
    # checked is the one run; it is let go here on a failed build and on
    # anything that throws.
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
            $stamp = Get-TestStamp "cl.exe" (@($srcs) + $HostTestManifestInputs) $inc "-nologo -W3 /WX -DRDCUVD_HOST_TEST $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestCl $exe -nologo -W3 /WX -DRDCUVD_HOST_TEST @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX -DRDCUVD_HOST_TEST @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log }; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt -dRDCUVD_HOST_TEST $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt -dRDCUVD_HOST_TEST @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
        }
        $ErrorActionPreference = $old
        $script:Warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
        # The stamp, written only when this build made the image. An image
        # this build did not make (a failed build that could not replace an
        # older one) is a failed build.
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
$CoreText = [System.IO.File]::ReadAllText((Join-Path $Video "rdcuvdco.c"))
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
            try { $outText = Invoke-HostTestImage $exe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $exe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $c, $t, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        if ($NoMutants) { continue }
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $text = $CoreText
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in rdcuvdco.c" -f $c, $mu.Name)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            $mfile = Join-Path $mdir "rdcuvdco.c"
            [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
            $msrc = @($Tests["rdcuvdtc"] | ForEach-Object { if ($_ -eq "$Video\rdcuvdco.c") { $mfile } else { $_ } })
            $mexe = Build-Test $c $mdir "rdcuvdtc" $msrc
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fault, and its runtime's report on standard
            # error must not stop this script
            $ErrorActionPreference = "Continue"
            try { $mout = @(Invoke-HostTestImage $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^(rdcuvdtc:|FAIL)" } | Select-Object -Last 1)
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
    }
}
# The compile-only legs (record 0044, section 22; task 8.3): rdcuvdco.c and
# rdcuvdfm.c compiled with the NT 4.0 DDK (MSVC 6.0) and with WDK 7.1 for amd64,
# warnings as errors, taking the flags from test-contract.ps1's legs. -NoLegs
# skips them; a kit not found fails the run.
if (-not $NoLegs) {
    $LegFlags = @{
        "nt4" = @("-nologo", "-c", "-W3", "-WX", "-Gz", "-Zp8", "-Gy", "-Oxs", "-Oy", "-GF", "-Zl", "-GX-",
            "-D_X86_=1", "-Di386=1", "-DSTD_CALL", "-DCONDITION_HANDLING=1", "-DNT_UP=1", "-DNT_INST=0",
            "-DWIN32=100", "-D_NT1X_=100", "-DWINNT=1", "-DDEVL=1", "-DFPO=1", "-DNDEBUG", "-D_WIN32_WINNT=0x0400");
        "wdk71" = @("-nologo", "-c", "-W3", "-WX", "-Zl", "-GS-", "-D_AMD64_", "-D_WIN64", "-DNDEBUG")
    }
    foreach ($k in @("nt4", "wdk71")) {
        $msvc = $env:RDCU_MSVC6
        if ($k -eq "nt4") {
            $d = $env:RDCU_NT4DDK
            if (-not $msvc -or -not $d -or -not (Test-Path -LiteralPath "$d\inc\ntddk.h")) {
                Write-Host "compile leg $k`: NOT FOUND (its kit)"; $bad = $true; continue
            }
            $cexe = "$msvc\VC98\BIN\CL.EXE"
            $cpath = "$msvc\VC98\BIN;$msvc\Common\MSDev98\Bin"
            $cargs = $LegFlags[$k] + @("-I$Video", "-I$Root\src\include", "-I$Root\src\common", "-I$Root\src\include", "-I$d\inc", "-I$msvc\VC98\INCLUDE")
        } else {
            $d = $env:RDCU_WDK71
            if (-not $d -or -not (Test-Path -LiteralPath "$d\bin\x86\amd64\cl.exe")) {
                Write-Host "compile leg $k`: NOT FOUND (its kit)"; $bad = $true; continue
            }
            $cexe = "$d\bin\x86\amd64\cl.exe"
            $cpath = "$d\bin\x86\amd64;$d\bin\x86"
            $cargs = $LegFlags[$k] + @("-I$Video", "-I$Root\src\include", "-I$Root\src\common", "-I$Root\src\include", "-I$d\inc\ddk", "-I$d\inc\api", "-I$d\inc\crt")
        }
        $legDir = Join-Path $Out "legs\$k"
        New-Item -ItemType Directory -Force -Path $legDir | Out-Null
        foreach ($src in @("$Video\rdcuvdco.c", "$Video\rdcuvdfm.c")) {
            $name = [System.IO.Path]::GetFileNameWithoutExtension($src)
            $obj = Join-Path $legDir "$name.obj"
            $log = Join-Path $legDir "$name.log"
            if (Test-Path -LiteralPath $obj) { Remove-Item -LiteralPath $obj -Force }
            $oldPath = $env:PATH; $oldInc = $env:INCLUDE; $oldLib = $env:LIB
            try {
                $env:PATH = "$cpath;$oldPath"
                $env:INCLUDE = ""; $env:LIB = ""
                & $cexe @($cargs) "/Fo$obj" $src *> $log
                if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) {
                    Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log))
                    & $cexe @($cargs) "/Fo$obj" $src *> $log
                }
                $rc = $LASTEXITCODE
            } finally {
                $env:PATH = $oldPath; $env:INCLUDE = $oldInc; $env:LIB = $oldLib
            }
            $text = @()
            if (Test-Path -LiteralPath $log) { $text = @(Get-Content -LiteralPath $log) }
            $warn = @($text | Where-Object { $_ -match "warning|Warning!|error|Error!" })
            if ($rc -ne 0 -or -not (Test-Path -LiteralPath $obj) -or $warn.Count -gt 0) {
                Write-Host "compile leg $k $name`: FAILED"
                $warn | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
                $bad = $true
            } else {
                Write-Host "compile leg $k $name`: ok"
            }
        }
    }
}
if ($bad) { exit 1 }
exit 0
