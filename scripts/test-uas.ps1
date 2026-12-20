# test-uas.ps1 - the host tests of the UAS core's pure part, its decisions and
# its transport engine (src\basic\uas; design record 0006, section 5, and record
# 0012, sections 11 and 12) built and run with the project's compilers on the build host (Windows),
# as console programs with each compiler's own C library (a host test is not
# driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-uas.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild] [-NoMutants] [-AlterJobs <n>]
#
# The tests:
#   rdcuasti  tests\host\rdcuasti.c, xHCI98's test\test_uas.c less the
#             vectors of what has not arrived (record 0006, section 2), with
#             its check helpers tests\host\rdcuasth.h, linked with
#             src\basic\uas\rdcuasiu.c;
#   rdcuastw  tests\host\rdcuastw.c, the vectors of test_uas.c of the storage
#             ids (record 0037, section 4) and of pass-through and SMART
#             (record 0046, section 6.1), with the same check helpers,
#             linked with src\basic\uas\rdcuaswp.c, rdcuasdc.c (uasBytes,
#             uasClear and the drive's settings' answers) and rdcuasiu.c;
#   rdcuastd  tests\host\rdcuastd.c, the vectors of test_uas.c of the
#             engine's decisions (record 0012, section 11), with the same
#             check helpers, linked with src\basic\uas\rdcuasdc.c and rdcuasiu.c;
#   rdcuastx  tests\host\rdcuastx.c, the engine's suite (record 0012, section
#             12; its sub-steps so far, streamless, then streamed and the
#             contract recovery, then the device reset, then the power
#             entries with the hold of a unit's queue and the instance's
#             turn, then a drive's own settings), on the fake UAS device
#             tests\host\rdcuasfk.c over the fake lower edge and the fake
#             host (rdcuclfl.c, rdcuclfh.c, rdcuclfw.c, rdcuclfb.c), linked
#             with src\basic\uas\rdcuasxp.c, rdcuasdc.c and rdcuasiu.c.
# The base types are in src/include/rdcutypes.h.
#
# Then the deliberately broken copies: each mutant below is rdcuasdc.c with
# one decision broken (the first occurrence of each fragment replaced),
# written under -Out, and built with rdcuastd in its place; each engine
# mutant is rdcuasxp.c with one rule of the engine broken, built with
# rdcuastx in its place. Each must build and its test must fail (exit not
# 0). A fragment that is not found fails the run, so that a mutant never
# silently tests nothing. -NoMutants skips them.
#
# Exit 0 when each test built with no warning and passed, and every mutant
# was caught, every way asked for; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow")]
    [string[]]$Compiler = @("msvc6", "ow"),
    [switch]$Rebuild,
    [string]$Out = "",
    [switch]$NoMutants,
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
. (Join-Path $PSScriptRoot "testcache.ps1")
. (Join-Path $PSScriptRoot "review.ps1")
$Compiler = Select-ReviewCompiler $Compiler $PSBoundParameters.ContainsKey("Compiler")
if ($Out -eq "") { $Out = Join-Path $Root "out\uas-test" }
$Out = Resolve-HostTestOut $Out

$NL = "`r`n"
# Each mutant: a name, the rule it breaks, and its edits (fragment, replacement).
$Mutants = @(
    @{ Name = "sense-fixed-asc"; Rule = "the ASC of fixed sense read from byte 13";
       Edits = @(, @("        asc = sense[12];$NL    } else if (code == 0x72UL", "        asc = sense[13];$NL    } else if (code == 0x72UL")) },
    @{ Name = "sense-ua-medium"; Rule = "a medium change not told from another unit attention";
       Edits = @(, @("(asc == 0x28UL) ? UAS_SENSE_UA_MEDIUM : UAS_SENSE_UA", "UAS_SENSE_UA")) },
    @{ Name = "sense-becoming"; Rule = "NOT READY, becoming ready, taken for no medium";
       Edits = @(, @("(asc == 0x04UL) ? UAS_SENSE_BECOMING : UAS_SENSE_OTHER", "UAS_SENSE_NO_MEDIUM")) },
    @{ Name = "vpd-partial"; Rule = "a vital product data list that did not come whole taken";
       Edits = @(, @("    return (uasGet16(page0 + 2) <= length - 4) ? 1UL : 0UL;", "    return 1UL;")) },
    @{ Name = "id-medium-either"; Rule = "a medium matched when only one read found none";
       Edits = @(, @("    if (was->CapState == UAS_ID_CAP_NO_MEDIUM &&", "    if (was->CapState == UAS_ID_CAP_NO_MEDIUM ||")) },
    @{ Name = "id-no-capacity"; Rule = "the capacity not compared";
       Edits = @(, @("    return uasSame(was->Cap, now->Cap, sizeof(was->Cap));", "    return 1;")) },
    @{ Name = "id-no-source"; Rule = "an absent serial source accepted";
       Edits = @(, @("was->SerialSource == 0 || was->SerialSource != now->SerialSource", "was->SerialSource != now->SerialSource")) },
    @{ Name = "id-source-ignored"; Rule = "a different serial source accepted";
       Edits = @(, @("was->SerialSource == 0 || was->SerialSource != now->SerialSource", "was->SerialSource == 0")) },
    @{ Name = "id-block-ignored"; Rule = "a changed LBA 0 CRC accepted";
       Edits = @(, @("        !was->BlockCrcValid || !now->BlockCrcValid ||$NL        was->BlockCrc != now->BlockCrc)", "        !was->BlockCrcValid || !now->BlockCrcValid)")) },
    @{ Name = "id-block-validity"; Rule = "an incomplete LBA 0 CRC accepted";
       Edits = @(, @("        !was->BlockCrcValid || !now->BlockCrcValid ||$NL", "")) },
    @{ Name = "id-sleep-attention"; Rule = "medium change at sleep ignored";
       Edits = @(, @("        was->MediumChanged || now->MediumChanged ||", "        now->MediumChanged ||")) },
    @{ Name = "id-wake-attention"; Rule = "medium change at wake ignored";
       Edits = @(, @("        was->MediumChanged || now->MediumChanged ||", "        was->MediumChanged ||")) },
    @{ Name = "id-rmb-ignored"; Rule = "a changed INQUIRY removable bit accepted";
       Edits = @(, @("        was->Removable != now->Removable)", "        0)")) },
    @{ Name = "id-crc-without-length"; Rule = "the block length omitted from the CRC";
       Edits = @(, @("    for (i = 4; i != 0; i--) {", "    for (i = 0; i != 0; i--) {")) },
    @{ Name = "noata-16-only"; Rule = "ATA PASS-THROUGH (12) sent to a drive set to have it answered";
       Edits = @(, @("    return (cdb[0] == 0x85 || cdb[0] == 0xA1) ? 1UL : 0UL;", "    return (cdb[0] == 0x85) ? 1UL : 0UL;")) },
    @{ Name = "refusal-any-ascq"; Rule = "a refusal read from ASC 20h whatever its ASCQ";
       Edits = @(, @("    if (key != 0x05 || asc != 0x20 || ascq != 0x00) {", "    if (key != 0x05 || asc != 0x20) {")) },
    @{ Name = "refusal-no-descriptor"; Rule = "a refusal in descriptor sense not read";
       Edits = @(, @("    } else if (senseLength >= 4 && (sense[0] & 0x7E) == 0x72) {$NL        key = sense[1] & 0x0FUL;$NL        asc = sense[2];$NL        ascq = sense[3];$NL", "")) },
    @{ Name = "invalid-cdb-asc"; Rule = "the answer to a drive set so given ASC 20h, not 24h";
       Edits = @(, @("    fixed[12] = 0x24;", "    fixed[12] = 0x20;")) },
    @{ Name = "opcode-sense-room"; Rule = "the replayed refusal's sense written past its room";
       Edits = @(, @("    fixed[12] = 0x20;$NL    n = (room < UAS_INVALID_CDB_SENSE) ? room : UAS_INVALID_CDB_SENSE;", "    fixed[12] = 0x20;$NL    n = (room < 8) ? room : 8;")) },
    @{ Name = "fast-before-abort"; Rule = "a command started before the answered abort sent to the faster reset";
       Edits = @(@("                      ULONG abortAt, ULONG startedAt)$NL{$NL", "                      ULONG abortAt, ULONG startedAt)$NL{$NL    (void)startedAt;$NL"),
                 @("    if (startedAt - abortAt > 0x7FFFFFFFUL) {$NL        return 0;$NL    }$NL", "")) },
    @{ Name = "fast-progress"; Rule = "the faster reset taken after a command ended GOOD";
       Edits = @(, @("    if (!fast || !armed || progress) {$NL", "    (void)progress;$NL    if (!fast || !armed) {$NL")) },
    @{ Name = "final-age"; Rule = "the device reset held one tick longer after the final IU";
       Edits = @(, @("(finalAge >= UAS_FINAL_TIMEOUT_AGE)", "(finalAge > UAS_FINAL_TIMEOUT_AGE)")) },
    @{ Name = "giveup-late"; Rule = "the drive given up only after a fourth reset";
       Edits = @(, @("    return (resets >= UAS_FINAL_RESET_LIMIT) ? 1UL : 0UL;", "    return (resets > UAS_FINAL_RESET_LIMIT) ? 1UL : 0UL;")) },
    @{ Name = "delivered-empty"; Rule = "a transfer with no byte taken for data delivered";
       Edits = @(, @("    return (ok && bytes != 0) ? 1UL : 0UL;$NL", "    (void)bytes;$NL    return ok ? 1UL : 0UL;$NL")) },
    @{ Name = "count-wraps"; Rule = "the reset count let wrap to 0";
       Edits = @(, @("    if ((dirs & UAS_FINAL_DIR_IN) != 0 && counts[0] != 0xFFFFFFFFUL) {", "    if ((dirs & UAS_FINAL_DIR_IN) != 0) {")) },
    @{ Name = "clear-both"; Rule = "data delivered in one direction clearing the other's count";
       Edits = @(, @("    if ((dir & UAS_FINAL_DIR_IN) != 0) {$NL        counts[0] = 0;", "    if ((dir & UAS_FINAL_DIR_IN) != 0) {$NL        counts[0] = 0;$NL        counts[1] = 0;")) },
    @{ Name = "due-in-only"; Rule = "the data-out count not asked";
       Edits = @(, @("    if ((dirs & UAS_FINAL_DIR_OUT) != 0 && UasFinalGiveUpDue(counts[1])) {", "    if (0) {")) },
    @{ Name = "cancel-wait-late"; Rule = "the final IU's cancel wait a second longer";
       Edits = @(, @("            waited >= UAS_FAST_CANCEL_WAIT) ? 1UL : 0UL;", "            waited > UAS_FAST_CANCEL_WAIT) ? 1UL : 0UL;")) },
    @{ Name = "owe-ask-recovering"; Rule = "a cancel made during a recovery asking for another";
       Edits = @(@("ULONG UasStreamOnCancel(ULONG contract, ULONG streamXfer, ULONG recovering)$NL{$NL", "ULONG UasStreamOnCancel(ULONG contract, ULONG streamXfer, ULONG recovering)$NL{$NL    (void)recovering;$NL"),
                 @("    return recovering ? UAS_SO_OWE : (UAS_SO_OWE | UAS_SO_ASK);$NL", "    return UAS_SO_OWE | UAS_SO_ASK;$NL")) },
    @{ Name = "proof-quarantine"; Rule = "a tag in quarantine not sending the stream recovery to the reset";
       Edits = @(, @("    if (active != 0 || tmf != 0 || quarantined != 0 || tmfFailed != 0) {$NL", "    (void)quarantined;$NL    if (active != 0 || tmf != 0 || tmfFailed != 0) {$NL")) },
    @{ Name = "proof-waits-forever"; Rule = "the proof's wait not ended by its budget";
       Edits = @(@("                     ULONG budgetGone)$NL{$NL", "                     ULONG budgetGone)$NL{$NL    (void)budgetGone;$NL"),
                 @("        return budgetGone ? UAS_SP_RESET : UAS_SP_WAIT;$NL", "        return UAS_SP_WAIT;$NL")) },
    @{ Name = "phase-fifth-attention"; Rule = "a fifth UNIT ATTENTION read past";
       Edits = @(, @("(tries < UAS_RP_TRIES) ? UAS_RP_AGAIN", "(tries <= UAS_RP_TRIES) ? UAS_RP_AGAIN")) },
    @{ Name = "phase-resource-again"; Rule = "a second allocation failure tried again";
       Edits = @(, @("(resourceFails < UAS_RP_RESOURCE_TRIES) ? UAS_RP_RETRY", "(resourceFails <= UAS_RP_RESOURCE_TRIES) ? UAS_RP_RETRY")) },
    @{ Name = "contract-partial"; Rule = "acknowledgments that disagree taken for a contract device";
       Edits = @(@("ULONG UasStreamsContract(ULONG acked, ULONG n)$NL{$NL", "ULONG UasStreamsContract(ULONG acked, ULONG n)$NL{$NL    (void)n;$NL"),
                 @("    return (acked == n) ? UAS_SC_CONTRACT : UAS_SC_FAULT;$NL", "    return UAS_SC_CONTRACT;$NL")) },
    @{ Name = "barrier-ended"; Rule = "a dead device's queue held at the barrier";
       Edits = @(@("                     ULONG ended)$NL{$NL", "                     ULONG ended)$NL{$NL    (void)ended;$NL"),
                 @("    return (streamOwed && !ended) ? 1UL : 0UL;$NL", "    return streamOwed ? 1UL : 0UL;$NL")) },
    @{ Name = "barrier-phase"; Rule = "the recovery's own command phase held at its barrier";
       Edits = @(, @("    if (phase) {$NL        return 0;$NL    }$NL", "    (void)phase;$NL")) }
)

# Each engine mutant's run is bounded twice: the suite ends itself past a
# limit of the host's services called (tests\host\rdcuclfh.c,
# ClFhCallLimit, exit 3), and the run is stopped after these seconds and
# counted caught; a run that cannot be stopped fails this script by name.
$EngineRunLimit = 60
# Each engine mutant replaces one source in rdcuastx.
# When an edit removes a helper's only call, sizeof keeps a reference
# without running the helper or changing the planted fault.
$EngineMutants = @(
    @{ Name = "alternate-begin-zero-generation"; File = "rdcuasiu.c"; Rule = "a scan begun with a departed generation";
       Assertion = "UasAlternateBegin(&scan, NULL, length, 32, 0) == UAS_CFG_STALE";
       Failures = 1;
       Edits = @(, @("    if (generation == 0) {$NL        return alt->Status = UAS_CFG_STALE;", "    if (0) {$NL        return alt->Status = UAS_CFG_STALE;")) },
    @{ Name = "alternate-short-descriptor"; File = "rdcuasiu.c"; Rule = "a descriptor under two bytes allowed to advance the scan";
       Assertion = "UasAlternateStep(&scan, 1) == UAS_CFG_MALFORMED && scan.Offset == 41";
       Failures = 2;
       Edits = @(, @("remaining < 2 || p[0] < 2 || p[0] > remaining", "remaining < 2 || p[0] > remaining")) },
    @{ Name = "alternate-direction"; File = "rdcuasiu.c"; Rule = "an endpoint accepted in the wrong direction";
       Edits = @(, @("alt->Endpoint[id - 1] != NULL ||$NL            ((ep[2] & 0x80) != 0) != (id == UAS_PIPE_STATUS || id == UAS_PIPE_DATA_IN)", "alt->Endpoint[id - 1] != NULL")) },
    @{ Name = "alternate-duplicate"; File = "rdcuasiu.c"; Rule = "a second endpoint accepted for an already assigned pipe usage";
       Edits = @(, @("            alt->Endpoint[id - 1] != NULL ||$NL", "")) },
    @{ Name = "alternate-departed"; File = "rdcuasiu.c"; Rule = "a descriptor read after the generation was invalidated";
       Edits = @(, @("    if (generation == 0 || generation != alt->Generation)", "    (void)generation;$NL    if (0)")) },
    @{ Name = "alternate-replaced"; File = "rdcuasiu.c"; Rule = "a descriptor read after a replacement generation";
       Edits = @(, @("    if (generation == 0 || generation != alt->Generation)", "    if (generation == 0)")) },
    @{ Name = "alternate-endpoint-without-usage"; File = "rdcuasiu.c"; Rule = "an endpoint left without a pipe usage when the next endpoint comes";
       Edits = @(, @("        if (scan->Pending != NULL) {$NL            return alt->Status = UAS_CFG_BAD_PIPES;$NL        }$NL        bit = ", "        bit = ")) },
    @{ Name = "alternate-last-without-usage"; File = "rdcuasiu.c"; Rule = "an endpoint left without a pipe usage at the alternate's end";
       Edits = @(, @("UAS_DESC_INTERFACE) {$NL        if (scan->Pending != NULL) {", "UAS_DESC_INTERFACE) {$NL        if (0) {")) },
    @{ Name = "alternate-companion-placement"; File = "rdcuasiu.c"; Rule = "a companion accepted when it does not follow its endpoint directly";
       Edits = @(, @(" ||$NL            p != scan->Pending + scan->Pending[0])", ")")) },
    @{ Name = "alternate-reserved-streams"; File = "rdcuasiu.c"; Rule = "a reserved MaxStreams value accepted";
       Edits = @(, @("        if (exp > 16) {", "        if (0) {")) },
    @{ Name = "alternate-partial-companions"; File = "rdcuasiu.c"; Rule = "companions present for only some endpoints accepted";
       Edits = @(, @("        if (scan->Companions != 0 && scan->Companions != scan->Endpoints) {", "        if (0) {")) },
    @{ Name = "attach-companion-free-super"; Rule = "a companion-free alternate admitted at SuperSpeed";
       Edits = @(, @("    if (alternate != NULL && info.Speed >= RDCUCL_SPEED_SUPER &&$NL        !alternate->Info.SuperSpeed) {", "    if (0) {")) },
    @{ Name = "attach-first-pipe-refused"; Rule = "the command pipe rejected before partial-open cleanup is exercised";
       Edits = @(, @("            caps.MaxLength = UAS_IU_COMMAND_LENGTH;", "            caps.MaxLength = UAS_IU_COMMAND_LENGTH + (u->CommandBytes == 32 ? 1 : 0);")) },
    @{ Name = "attach-generation"; Rule = "the selected alternate accepted after its generation changed";
       Edits = @(, @("alternate->Status != UAS_CFG_OK ||$NL        generation != alternate->Generation", "alternate->Status != UAS_CFG_OK")) },
    @{ Name = "attach-configuration-length"; Rule = "the selected alternate accepted after the configuration length changed";
       Edits = @(, @("alternate->Config != info.Config ||$NL                              alternate->ConfigLength != info.ConfigLength", "alternate->Config != info.Config")) },
    @{ Name = "perf-loses-final-status-irp";
       Edits = @(, @("req->PerfRoute.FinalStatus = x->PerfStatusIrp;",
                    "req->PerfRoute.FinalStatus = 0;")) },
    @{ Name = "perf-loses-previous-status";
       Edits = @(, @("req->PerfRoute.PreviousStatus = u->PerfLastStatus[lun];",
                    "req->PerfRoute.PreviousStatus = 0;")) },
    @{ Name = "command-submit-refusal-loses-proof"; Rule = "lose the command-pipe submission refusal before completion";
       Edits = @(, @("x->Slot->CommandRefused = TRUE;", "x->Slot->CommandRefused = FALSE;")) },
    @{ Name = "refused-command-preposted-data-uncertain"; Rule = "treat a zero-byte data cancel as uncertain after the command IU was refused";
       Edits = @(, @("slot->CommandRefused && !slot->Kept && !slot->Progress && req->Transferred == 0",
                    "slot->CommandRefused && !slot->Kept && !slot->Progress && !slot->UncertainData")) },
    @{ Name = "optical-rundown-leaves-queue"; Rule = "leave unsent optical maintenance in the queue at rundown";
       Edits = @(, @('uasOpticalMaintenance(u, req) || (req->Flags & RDCUUAS_RF_ASYNC_IOS) != 0',
                     '(!u->OpticalRundown && uasOpticalMaintenance(u, req)) || (req->Flags & RDCUUAS_RF_ASYNC_IOS) != 0')) },
    @{ Name = "optical-rundown-late-admission"; Rule = "admit optical maintenance after its queue rundown";
       Edits = @(, @('if (admitted && u->OpticalRundown && uasOpticalMaintenance(u, req)) {',
                     'if (admitted && !u->OpticalRundown && uasOpticalMaintenance(u, req)) {')) },
    @{ Name = "optical-no-stream-role-replacement"; Rule = "leave a streamed management tag quarantined when an eligible replacement is free";
       Edits = @(, @("    if (u->Streamed && u->WriterTag != 0) {", "    if (u->Streamed && u->WriterTag != 0 && u->Active == 0) {")) },
    @{ Name = "optical-reset-keeps-deferral"; Rule = "carry deferred optical recovery past a device reset";
       Edits = @(, @("    uasOpticalClearDeferred(u);$NL    u->OpticalSharedFault = FALSE;$NL    u->InReset = FALSE;", "    u->OpticalDeferred = TRUE;$NL    u->OpticalSharedFault = FALSE;$NL    u->InReset = FALSE;")) },
    @{ Name = "optical-tmf-borrow-sibling"; Rule = "count an unused sibling tag as available for management";
       Edits = @(, @('ULONG allow = u->ManagementTag != 0 ? uasTagBit(u->ManagementTag) : ~0UL;', 'ULONG allow = u->ManagementTag != 0 ? uasTagBit(u->ManagementTag) | uasTagBit(u->ReserveTag) : ~0UL;')) },
    @{ Name = "optical-loan-silence-sticks"; Rule = "carry loan suspension into the next writer";
       Edits = @(, @("    u->SilentLoans = 0;$NL", "")) },
    @{ Name = "optical-internal-held"; Rule = "let an internal sibling command cross its queue hold";
       Edits = @(, @("lun < u->LunCount && u->LunHeld[lun]", "lun < u->LunCount && u->LunHeld[lun] && req->Core[1] == NULL")) },
    @{ Name = "optical-internal-abandoned"; Rule = "keep an unsent internal request queued after its waiter expires";
       Edits = @(, @("        queued = (BOOLEAN)((opticalWait || uasAnyProtected(u)) &&$NL                           uasQueueTake(&u->QHead, &u->QTail, req));", "        queued = (BOOLEAN)(opticalWait && !uasAnyProtected(u));")) },
    @{ Name = "optical-fault-no-abort"; File = "rdcuasrp.c"; Rule = "reset a live protected task before aborting a local transport fault";
       Edits = @(, @("(ending || (f->ProtectedVictim && f->Trigger == RdcuUasRpFault && !f->SharedPathFailed)) &&", "ending &&")) },
    @{ Name = "optical-learn-from-refusal"; Rule = "infer a shared target limit without independent evidence";
       Edits = @(, @('RdcuOmSharedLimit(u->Inquiry[writer] + 8, u->OpticalProfile[writer])', '((void)RdcuOmSharedLimit, TRUE)')) },
    @{ Name = "optical-no-tag-deferred"; Rule = "leave a sole protected victim deferred when no TMF tag is usable";
       Edits = @(, @("            f.Abort = RdcuUasRpFailed;", "            f.Abort = RdcuUasRpFailed;$NL            f.OnlyVictim = FALSE;")) },
    @{ Name = "optical-loan-silence"; Rule = "lend after two silent attempts with answered aborts";
       Edits = @(, @("u->SilentLoans < 2", "u->SilentLoans < 3")) },
    @{ Name = "optical-data-owner"; Rule = "ignore held data when a second READY arrives";
       Edits = @(, @("        if (x->Busy || x->CancelRefs != 0 || x->Kept) {$NL            return;", "        if (x->Busy || x->CancelRefs != 0 || x->Kept) {$NL            continue;")) },
    @{ Name = "optical-private-disabled"; Rule = "keep qualified work synchronous on two streams";
       Edits = @(, @("(!u->Streamed || u->Granted != 2)) ||", "(!u->Streamed || u->Granted == 2)) ||")) },
    @{ Name = "optical-private-no-predicate"; Rule = "treat probe GOOD as terminal evidence";
       Edits = @(, @("RdcuOmProbeMatches(form, p->Data, req->Transferred)", "(form != NULL)")) },
    @{ Name = "optical-private-original-format"; Rule = "send the caller's unchanged synchronous FORMAT list";
       Edits = @(, @("u->PrivateOptical.Format : slot->Request->Buffer", "slot->Request->Buffer : slot->Request->Buffer")) },
    @{ Name = "optical-private-no-fallback"; Rule = "never return to the original after a proved IMMED rejection";
       Edits = @(, @("(!slot->Progress || p->Operation == RdcuOmFormat)", "(slot->Progress && p->Operation == RdcuOmFormat)")) },
    @{ Name = "optical-private-ignore-deferred"; Rule = "drop correlated deferred sense";
       Edits = @(, @("if (deferred != NULL) {$NL            status", "if (deferred != NULL) {$NL            senseBytes = 0;$NL            status")) },
    @{ Name = "optical-defer-sibling"; Rule = "ignore a protected sibling on recovery";
       Edits = @(, @("        RdcuUasRpDecide(&f, &d);$NL        if (u->OpticalRundown)", "        f.OtherProtected = FALSE;$NL        RdcuUasRpDecide(&f, &d);$NL        if (u->OpticalRundown)")) },
    @{ Name = "optical-reserve-never"; Rule = "keep legacy command depth during a writer";
       Edits = @(, @("(optical.Long && (!u->Streamed || u->Granted >= 3)", "(optical.Long && u->Granted > UAS_MAX_TAGS")) },
    @{ Name = "optical-reserve-raw-cap"; Rule = "gate the reserve on any nonzero MaxCommands";
       Edits = @(@("u->DepthCapped || u->FixedTag", "u->MaxCommands != 0 || u->FixedTag"),
                 @("u->DepthCapped && u->QueueDepth == 1", "u->MaxCommands != 0 && u->QueueDepth == 1")) },
    @{ Name = "optical-second-writer"; Rule = "let a second long command take the reserve";
       Edits = @(, @("!= 0 || optical.Long ||", "!= 0 ||")) },
    @{ Name = "optical-retry-lost"; Rule = "complete a clean transient refusal without retry";
       Edits = @(, @("slot->ReserveLoan && busy && slot->FinalStatus", "slot->ReserveLoan && !busy && slot->FinalStatus")) },
    @{ Name = "optical-retry-cap-paging"; Rule = "falsely expire paging I/O on reserve refusal";
       Edits = @(, @("        (req->Flags & RDCUUAS_RF_PAGING) == 0 &&$NL        now - req->ReserveAcceptedMs", "        now - req->ReserveAcceptedMs")) },
    @{ Name = "optical-marker-missing"; Rule = "discard long background protection on acknowledgement";
       Edits = @(, @("slot->MarkerCeiling = optical.SynchronousCeiling;", "slot->MarkerCeiling = 0;")) },
    @{ Name = "mmc-blank-tuning"; Rule = "refuse optical BLANK with ATA disabled";
       Edits = @(, @(" &&$NL                     !uasMmcBlank(u, uasLunIndex(u, req->Lun), req)", "")) },
    @{ Name = "mmc-blank-refusal"; Rule = "remember a device BLANK error as SAT rejection";
       Edits = @(, @("refused = uasMmcBlank(u, i, req) ? 0 :", "refused =")) },
    @{ Name = "mmc-blank-replay"; Rule = "apply a learned SAT rejection to MMC BLANK";
       Edits = @(, @(" && !uasMmcBlank(u, i, req)", "")) },
    @{ Name = "mmc-blank-pdt"; Rule = "treat the NT request flag alone as optical proof";
       Edits = @(, @("pdt = (UCHAR)(u->Inquiry[i][0] & 0x1F);", "pdt = RDCU_OM_PDT;")) },
    @{ Name = "optical-old-clamp"; File = "rdcuomc.c"; Rule = "discard CLOSE seconds beyond 120";
       Edits = @(, @("seconds > policy->Ceiling ? policy->Ceiling : seconds",
                    "(policy->Operation == RdcuOmClose && seconds > 120) ? 120 : (seconds > policy->Ceiling ? policy->Ceiling : seconds)")) },
    @{ Name = "optical-abort-first"; File = "rdcuasrp.c"; Rule = "skip available ABORT TASK";
       Edits = @(, @("f->Abort == RdcuUasRpUntried && f->TmfTag", "f->Abort == RdcuUasRpUntried && !f->TmfTag")) },
    @{ Name = "optical-generation"; File = "rdcuasrp.c"; Rule = "ignore the retired blocker generation";
       Edits = @(, @("blocker->Generation == retired->Generation", "blocker->Generation != retired->Generation")) },
    @{ Name = "optical-sibling"; File = "rdcuasrp.c"; Rule = "reset the LUN of an ordinary sibling";
       Edits = @(, @("(f->OtherProtected || f->OtherProtectedOnLun) && !d->Unresponsive",
                    "f->OtherProtectedOnLun && !d->Unresponsive")) },
    @{ Name = "optical-response-proof"; File = "rdcuasrp.c"; Rule = "reset without proof of a successful TMF send";
       Edits = @(, @("f->TmfSendCompleted && f->ResponseExpired", "(f->TmfSendCompleted || f->TmfTag) && f->ResponseExpired")) },
    @{ Name = "optical-one-reset"; File = "rdcuasrp.c"; Rule = "allow repeating the only-victim reset";
       Edits = @(, @("|| f->DeviceResetTried)", "|| (f->DeviceResetTried && f->Gone))")) },
    @{ Name = "optical-final-handback"; File = "rdcuasrp.c"; Rule = "ignore a proved handback";
       Edits = @(, @("f->HasVictim && f->Handback", "f->HasVictim && !f->Handback")) },
    @{ Name = "optical-final-grace"; File = "rdcuasrp.c"; Rule = "skip unresolved final data";
       Edits = @(, @("(f->FinalIu && f->DrainOrGrace)", "(f->FinalIu && !f->DrainOrGrace)")) },
    @{ Name = "pump-stops-at-refusal"; Rule = "a refused timed dispatch blocks followers";
       Edits = @(, @(("                /* Deferred owns the refused entry's expiry callback. */" + $NL +
           "                if (roles != 0) {$NL                    (void)UasTagFree(&u->Tags, tag);$NL                    tag = 0;$NL                }"),
           "                (void)UasTagFree(&u->Tags, tag);$NL                RdcuClUnlock(u->Host, tok);$NL                return;")) },
    @{ Name = "expiry-does-not-pump"; Rule = "queue expiry leaves dispatchable work idle";
       Edits = @(, @("    if (reserveWork) {$NL        uasPump(u);$NL    }", "    (void)reserveWork;")) },
    @{ Name = "probe-gate-reports-gone"; Rule = "private admission refusal reports permanent removal";
       Edits = @(, @("        return RDCUCL_E_BUSY;$NL    }$NL    if (admitted", "        return RDCUCL_E_GONE;$NL    }$NL    if (admitted")) },
    @{ Name = "ended-abort-escalates"; Rule = "a completed ABORT TASK victim causes a LUN reset";
       Edits = @(, @("                return UAS_RC_TMF_SKIPPED;$NL            }$NL        }$NL        left = RDCUST_LEFT", "                return UAS_RC_TMF_FAILED;$NL            }$NL        }$NL        left = RDCUST_LEFT")) },
    @{ Name = "gone-refusal-no-wake"; Rule = "a refused submit reporting removal relies on a slot fault for recovery";
       Edits = @(, @("    if (st == RDCUCL_E_GONE) {$NL        u->Gone = TRUE;$NL        a.Recover = TRUE;", "    if (st == RDCUCL_E_GONE) {$NL        u->Gone = TRUE;")) },
    @{ Name = "gone-cancel-no-wake"; Rule = "a cancelled transfer reporting removal relies on a slot fault for recovery";
       Edits = @(, @("    if (xx->Status == RDCUCL_E_GONE) {$NL        u->Gone = TRUE;$NL        a.Recover = TRUE;", "    if (xx->Status == RDCUCL_E_GONE) {$NL        u->Gone = TRUE;")) },
    @{ Name = "gone-seal-no-wake"; Rule = "the seal blocks removal recovery";
       Edits = @(, @("u->RecoveryQueued || (u->Sealed && !u->Gone)", "u->RecoveryQueued || (u->Sealed)")) },
    @{ Name = "gone-no-abort"; Rule = "removal recovery leaves active slots to detach";
       Edits = @(, @("        uasAbortAll(u, RDCUUAS_SRB_NO_DEVICE, TRUE);$NL    }$NL    uasPump(u);", "    }$NL    uasPump(u);")) },

    @{ Name = "command-cap"; Rule = "the engine bounds the lower edge's answer at 2 MiB";
       Edits = @(, @("value <= RDCUUAS_COMMAND_MAX ? value : RDCUUAS_COMMAND_MAX", "value")) },

    @{ Name = "quarantine-freed"; Rule = "a quarantined command's tag given back at its finish";
       Edits = @(, @("    if (slot->Quarantine || slot->Kept) {$NL        u->Quarantined |= 1UL << (slot->Tag - 1);$NL    } else {$NL        (void)UasTagFree(&u->Tags, slot->Tag);$NL    }$NL    if (u->Active != 0) {", "    (void)UasTagFree(&u->Tags, slot->Tag);$NL    if (u->Active != 0) {")) },
    @{ Name = "reuse-scoped-ladder"; Rule = "a later piece gets a second IOS recovery ladder";
       Edits = @(, @('                               !req->Timing.ClaimLadder(req->Timing.Context));', '                               !req->Timing.ClaimLadder(req->Timing.Context) && req->Timing.Id == 0);')) },
    @{ Name = "probe-stale-generation"; Rule = "a probe can cross a different generation's gate";
       Edits = @(, @('req->Timing.ProbeGeneration == u->ProbeGeneration);', 'req->Timing.ProbeGeneration != 0);')) },
    @{ Name = "probe-spent-cutoff-late"; Rule = "the active cutoff is unpublished until work runs";
       Edits = @(, @('if (RDCUST_RESERVE(&req->Timing) == RDCUST_COMPLETION_MS &&', 'if (RDCUST_RESERVE(&req->Timing) == RDCUST_RESERVED_MS && req->Timing.Id == 0 &&')) },
    @{ Name = "tmf-unanswered-freed"; Rule = "an unanswered task management function's tag not held";
       Edits = @(, @("    slot->Quarantine = (BOOLEAN)!answered;", "    slot->Quarantine = FALSE;")) },
    @{ Name = "answer-from-wait"; Rule = "a function's answer not read from its slot";
       Edits = @(, @("    answered = (BOOLEAN)(slot->State == UAS_SLOT_FINAL && !slot->Failed);", "    answered = FALSE;")) },
    @{ Name = "untimed-write-progress-lost"; Rule = "omit progress from untimed completion proof";
       Edits = @(, @("        /* An untimed request still says whether its data may have moved:$NL           the unit core keeps a write dirty on that evidence. */$NL        if (slot->Progress) {$NL            req->Proof.Flags |= RDCUST_PROGRESS;$NL        }$NL", "        /* An untimed request still says whether its data may have moved:$NL           the unit core keeps a write dirty on that evidence. */$NL")) },
    @{ Name = "untimed-write-uncertainty-lost"; Rule = "omit uncertainty from untimed completion proof";
       Edits = @(, @("        /* An untimed request still says whether its data may have moved:$NL           the unit core keeps a write dirty on that evidence. */$NL        if (slot->Progress) {$NL            req->Proof.Flags |= RDCUST_PROGRESS;$NL        }$NL        if (slot->UncertainData) {$NL            req->Proof.Flags |= RDCUST_UNCERTAIN;$NL        }$NL", "        /* An untimed request still says whether its data may have moved:$NL           the unit core keeps a write dirty on that evidence. */$NL        if (slot->Progress) {$NL            req->Proof.Flags |= RDCUST_PROGRESS;$NL        }$NL")) },
    @{ Name = "busy-ignores-data-uncertainty"; Rule = "BUSY proves no start even when the data transfer is uncertain";
       Edits = @(, @('if (!slot->Kept && !slot->Progress && !slot->UncertainData &&', 'if (!slot->Kept && !slot->Progress &&')) },
    @{ Name = "data-not-cancelled"; Rule = "the data transfer left out after a SENSE that is not GOOD";
       Edits = @(, @("        if (iu.Status != UAS_SCSI_GOOD) {$NL            uasActCancel(a, &target->Xfer[UAS_XFER_DATA]);$NL        }$NL", "        ;$NL")) },
    @{ Name = "refusal-ignored"; Rule = "a refused submit not taken as its transfer's failed end";
       Edits = @(, @("            uasXferRefused(u, x, st);", "            (void)uasXferRefused;")) },
    @{ Name = "scoped-write-post-after-refusal"; Rule = "a scoped write reaches the target despite a refused pre-command transfer";
       Edits = @(, @("        st = skip ? RDCUCL_E_REFUSED : RdcuClXferSubmit(&x->X);", "        (void)skip;$NL        st = RdcuClXferSubmit(&x->X);")) },
    @{ Name = "shared-not-reposted"; Rule = "the shared status read not posted again while a command waits";
       Edits = @(, @("    if (x->Kind == UAS_XFER_STATUS && !u->Gone && slot == NULL &&$NL        uasNeedShared(u)) {$NL        uasPostStatus(u, NULL, &a);$NL    }$NL", "")) },
    @{ Name = "scoped-tmf-unclipped"; Rule = "task management renews its full wait after a late tick";
       Edits = @(, @("left = u->ScopedRecovery ? RDCUST_LEFT(RdcuClClockMs(), tmfUntil) :", "left = u->ScopedRecovery ? (LONG)UAS_TMF_TIMEOUT_MS + RDCUST_LEFT(tmfUntil, tmfUntil) :")) },
    @{ Name = "scoped-active-rounded-to-tick"; Rule = "an absolute active deadline gets an extra tick";
       Edits = @(, @("if (RDCUST_LEFT(now, slot->ActiveUntil) > 0)", "if (RDCUST_LEFT(now, slot->ActiveUntil) >= 0)")) },
    @{ Name = "scoped-queue-expiry-skips-equality"; Rule = "a queued tag wait survives its credit cutoff";
       Edits = @(, @("waited >= req->Timing.AdmissionMs", "waited > req->Timing.AdmissionMs")) },
    @{ Name = "scoped-queued-proof-lost"; Rule = "timed queue expiry fails to prove that no command was sent";
       Edits = @(, @("req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;$NL    }$NL    uasCompleteRequest", "req->Proof.Flags = 0;$NL    }$NL    uasCompleteRequest")) },
    @{ Name = "timeout-ignored"; Rule = "a command's timeout not aged by the tick";
       Edits = @(, @("        slot->TimeLeft -= (LONG)aged;", "        ;")) },
    @{ Name = "final-held-ignored"; Rule = "a timeout past the final IU not held for its data";
       Edits = @(, @("            if (final == UAS_FINAL_TIMEOUT_WAIT) {$NL                slot->TimeLeft = 0;$NL                continue;$NL            }$NL", "")) },
    @{ Name = "tmf-kept-freed"; Rule = "a task management function's tag given back though its IU's transfer was kept";
       Edits = @(, @("        if (slot->Aborted) {$NL            if (slot->Quarantine || slot->Kept) {", "        if (slot->Aborted) {$NL            if (slot->Quarantine) {")) },
    @{ Name = "aged-by-run"; Rule = "a command's timeout aged by the instance's time, not its own";
       Edits = @(, @("        aged = (now - slot->AgedMs) / UAS_TICK_MS;", "        aged = elapsed;")) },
    @{ Name = "final-age-by-count"; Rule = "the final IU's age taken from the instance's count of runs";
       Edits = @(, @("                (now - slot->FinalMs) / UAS_TICK_MS);", "                u->Seconds - slot->FinalAt);")) },
    @{ Name = "lun-reset-not-ending"; Rule = "an answered LOGICAL UNIT RESET not ending the unit's commands";
       Edits = @(, @("        uasEndLun(u, lun, RDCUUAS_SRB_BUS_RESET, FALSE);", "        ;")) },
    @{ Name = "icmd-cancel-answer-taken"; Rule = "an internal command answered in the look its wait was cancelled taken";
       Edits = @(, @(("    if (wait == RDCUCL_WAIT_CANCELLED) {",
                 "        if (RDCUUAS_SRB_STATUS(req->SrbStatus) != RDCUUAS_SRB_KEPT) {",
                 "            uasIcmdFree(u, ic);",
                 "        }",
                 "        return RDCUCL_E_CANCELLED;",
                 "    }",
                 "" -join $NL), "")) },
    @{ Name = "icmd-cancel-as-timeout"; Rule = "an internal command whose wait was cancelled answered as timed out";
       Edits = @(, @("        return (wait == RDCUCL_WAIT_CANCELLED) ? RDCUCL_E_CANCELLED$NL                                               : RDCUCL_E_TIMEOUT;", "        return RDCUCL_E_TIMEOUT;")) },
    @{ Name = "luns-cancel-retried"; Rule = "REPORT LUNS tried again after its wait was cancelled";
       Edits = @(, @("            st == RDCUCL_E_KEPT || st == RDCUCL_E_CANCELLED) {", "            st == RDCUCL_E_KEPT) {")) },
    @{ Name = "inquiry-cancel-retried"; Rule = "INQUIRY tried again after its wait was cancelled";
       Edits = @(, @("            status == RDCUCL_E_KEPT || status == RDCUCL_E_CANCELLED) {", "            status == RDCUCL_E_KEPT) {")) },
    @{ Name = "tmf-cancel-ignored"; Rule = "a task management function whose wait was cancelled taken as unanswered";
       Edits = @(, @("    }$NL    if (wait == RDCUCL_WAIT_CANCELLED) {$NL        u->Stopping = TRUE;$NL        code = UAS_RC_TMF_CANCELLED;$NL", "")) },
    @{ Name = "tmf-cancel-answer-taken"; Rule = "a task management function answered in the look its wait was cancelled taken";
       Edits = @(, @("        u->Stopping = TRUE;$NL        code = UAS_RC_TMF_CANCELLED;", "        u->Stopping = TRUE;")) },
    @{ Name = "tmf-cancel-admits"; Rule = "admission left open after a task management function wait was cancelled";
       Edits = @(, @("        u->Stopping = TRUE;$NL        code = UAS_RC_TMF_CANCELLED;", "        code = UAS_RC_TMF_CANCELLED;")) },
    @{ Name = "abort-cancel-escalates"; Rule = "a cancelled ABORT TASK wait escalated to LOGICAL UNIT RESET";
       Edits = @(, @("    if (code == UAS_RC_TMF_CANCELLED || !uasBoundLeft(u)) {$NL        return FALSE;$NL    }$NL    return uasResetLun(u, lun);", "    if (!uasBoundLeft(u)) {$NL        return FALSE;$NL    }$NL    return uasResetLun(u, lun);")) },
    @{ Name = "lunreset-cancel-escalates"; Rule = "a cancelled LOGICAL UNIT RESET wait escalated to the device reset";
       Edits = @(, @("    if (code == UAS_RC_TMF_CANCELLED || !uasBoundLeft(u)) {$NL        return FALSE;$NL    }$NL    return uasResetDevice(u);", "    if (!uasBoundLeft(u)) {$NL        return FALSE;$NL    }$NL    return uasResetDevice(u);")) },
    @{ Name = "work-past-cancel"; Rule = "the recovery pass going on after a cancelled wait";
       Edits = @(, @("        if (!u->Started || u->Stopping || u->Gone || u->Dead) {", "        if (!u->Started || u->Gone || u->Dead) {")) },
    @{ Name = "post-data-past-cancel"; Rule = "a completion posting the data transfer after a cancelled wait";
       Edits = @(, @("    if (u->Stopping || u->InReset || x->Busy || x->CancelRefs != 0 ||$NL        x->Kept || slot->DataPosted || !slot->NeedsData) {", "    if (u->InReset || x->Busy || x->CancelRefs != 0 ||$NL        x->Kept || slot->DataPosted || !slot->NeedsData) {")) },
    @{ Name = "post-status-past-cancel"; Rule = "a completion posting the shared status read after a cancelled wait";
       Edits = @(, @("    if (u->Stopping || u->InReset || x->Busy || x->CancelRefs != 0 ||$NL        x->Kept) {", "    if (u->InReset || x->Busy || x->CancelRefs != 0 ||$NL        x->Kept) {")) },
    @{ Name = "pump-past-cancel"; Rule = "the pump starting a command after a cancelled wait";
       Edits = @(, @("        if (!u->Started || u->Stopping || u->InReset ||$NL            UasPumpBarrier(", "        if (!u->Started || u->InReset ||$NL            UasPumpBarrier(")) },
    @{ Name = "stream-not-owed"; Rule = "a stream transfer cancelled on a contract device owing nothing";
       Edits = @(@("    RDCUCL_INST *u;$NL    ULONG which;$NL", "    RDCUCL_INST *u;$NL"),
                 @(("        if ((so & UAS_SO_OWE) != 0) {",
                   "            which = (x->Kind == UAS_XFER_STATUS) ? UAS_SG_STATUS",
                   "                    : x->Slot->DataIn            ? UAS_SG_DATA_IN",
                   "                                                 : UAS_SG_DATA_OUT;",
                   "            u->StreamOwed = TRUE;",
                   "            u->StreamGated |= 1UL << which;",
                   "        }",
                   "" -join $NL), "")) },
    @{ Name = "barrier-not-owed"; Rule = "the pump not stopped while the stream recovery is owed";
       Edits = @(, @("            UasPumpBarrier(u->Recovering, u->StreamOwed,$NL                           (ULONG)u->RecoveryCommands,", "            UasPumpBarrier(u->Recovering, 0,$NL                           (ULONG)u->RecoveryCommands,")) },
    @{ Name = "proof-skipped"; Rule = "the gated pipes reset with nothing proven idle";
       Edits = @(, @("        gated = 0;$NL        if (verdict == UAS_SP_RECYCLE) {", "        gated = 0;$NL        verdict = UAS_SP_RECYCLE;$NL        if (verdict == UAS_SP_RECYCLE) {")) },
    @{ Name = "gated-not-reset"; Rule = "a gated pipe left held, the barrier dropped";
       Edits = @(@("    ULONG which;$NL$NL", "    ULONG which;$NL$NL    (void)uasResetPipe;$NL"),
                 @(("            }",
                   "            if (uasResetPipe(u, which) != RDCUCL_OK) {",
                   "                /* The failed pipe and those after it stay gated until the",
                   "                   device reset ends the obligation, so a pass that does",
                   "                   not reach it (a Suspend's time run out, below) leaves",
                   "                   them for the next before the barrier drops. */",
                   "                tok = RdcuClLock(u->Host);",
                   "                u->StreamGated |= gated & ~((1UL << which) - 1UL);",
                   "                RdcuClUnlock(u->Host, tok);",
                   "                verdict = UAS_SP_RESET;",
                   "                break;",
                   "" -join $NL), "")) },
    @{ Name = "proof-cancels-unread"; Rule = "the proof not waiting for the cancelled transfers";
       Edits = @(, @("            if (x->CancelRefs != 0 || (x->Cancelling && x->Busy)) {$NL                back = 0;$NL            } else if (x->Busy && slot->State == UAS_SLOT_FINAL) {$NL", "            if (x->Busy && slot->State == UAS_SLOT_FINAL) {$NL")) },
    @{ Name = "status-not-on-stream"; Rule = "a streamed status read posted on no stream";
       Edits = @(, @("        uasXferBuild(x, u->Pipe[UAS_PIPE_STATUS - 1], slot->Stat,$NL                     UAS_STATUS_BUFFER, TRUE);$NL        x->X.StreamId = slot->Tag;", "        uasXferBuild(x, u->Pipe[UAS_PIPE_STATUS - 1], slot->Stat,$NL                     UAS_STATUS_BUFFER, TRUE);")) },
    @{ Name = "data-not-with-command"; Rule = "a streamed command's data transfer not posted with it";
       Edits = @(, @("            if (u->Streamed) {$NL                uasPostData(u, slot, &a);$NL            }$NL", "")) },
    @{ Name = "stream-status-not-reposted"; Rule = "a streamed status read not posted again after a READY";
       Edits = @(, @("        u->Streamed && slot->State == UAS_SLOT_ACTIVE && !slot->Failed &&", "        0 && slot->State == UAS_SLOT_ACTIVE && !slot->Failed &&")) },
    @{ Name = "tmf-failed-ignored"; Rule = "a function answered but not a success taken as proof of an ended task";
       Edits = @(, @("        u->StreamTmfFailed = TRUE;", "        ;")) },
    @{ Name = "streams-undeclared"; Rule = "the streams opened without the declaration";
       Edits = @(, @("    st = RdcuClStreamsOpen(set, UAS_SG_PIPES, wanted,$NL                           RDCUCL_STREAMS_CLIENT_RECOVERS, &answer);", "    st = RdcuClStreamsOpen(set, UAS_SG_PIPES, wanted,$NL                           0, &answer);")) },
    @{ Name = "grant-ignored"; Rule = "tags beyond the streams granted";
       Edits = @(, @("        UasTagInit(&u->Tags, u->Granted);", "        UasTagInit(&u->Tags, UAS_MAX_TAGS);")) },
    @{ Name = "too-few-streams-taken"; Rule = "a device with fewer than 2 streams attached";
       Edits = @(, @("    if (wanted < 2) {$NL        return RDCUCL_E_NOT_SUPPLIED;", "    if (wanted < 1) {$NL        return RDCUCL_E_NOT_SUPPLIED;")) },
    @{ Name = "attach-recovery-skipped"; Rule = "a stream recovery owed inside Attach left to a pass of Work";
       Edits = @(, @("    owed = (BOOLEAN)(u->StreamOwed && !u->Recovering);", "    owed = FALSE;")) },
    @{ Name = "proof-sleep-cancel-ignored"; Rule = "the proof polling on after its sleep was cancelled";
       Edits = @(, @("            if (RdcuClSleep(u->Host, UAS_STREAM_POLL_MS) ==$NL                RDCUCL_WAIT_CANCELLED) {", "            if (RdcuClSleep(u->Host, UAS_STREAM_POLL_MS) ==$NL                99UL) {")) },
    @{ Name = "quarantine-not-released"; Rule = "the quarantine kept after a successful port reset";
       Edits = @(@("    BOOLEAN own;$NL    BOOLEAN queue;$NL$NL", "    BOOLEAN own;$NL    BOOLEAN queue;$NL$NL    (void)uasReleaseQuarantine;$NL"),
                 @("        uasReleaseQuarantine(u);$NL", "")) },
    @{ Name = "restore-ack-ignored"; Rule = "a restore whose acknowledgment differs from the start's taken";
       Edits = @(, @("            (u->StreamContract ? UAS_SC_CONTRACT : UAS_SC_LEGACY)) {", "            UasStreamsContract(acked, UAS_SG_PIPES)) {")) },
    @{ Name = "phase-skipped"; Rule = "no recovery phase after the port reset of a contract device";
       Edits = @(@("    BOOLEAN stopped;$NL", ""),
                 @(("    if (contract && uasPortLeft(u, 1UL) != 0 && !uasRecoveryPhase(u)) {",
                   "        /* No device answer after a successful reset: Dead, the cycle owed;",
                   "           a phase ended by a cancelled wait owes nothing, the detach",
                   "           having begun. */",
                   "        tok = RdcuClLock(u->Host);",
                   "        u->PortScoped = FALSE;",
                   "        stopped = u->Stopping;",
                   "        if (!stopped) {",
                   "            u->Dead = TRUE;",
                   "            u->CycleOwed = (BOOLEAN)(u->Started && !u->Gone);",
                   "        }",
                   "        RdcuClUnlock(u->Host, tok);",
                   "        if (!stopped && !scoped) {",
                   "            uasCycleOwed(u);",
                   "        }",
                   "        return FALSE;",
                   "    }",
                   "" -join $NL), "    (void)uasRecoveryPhase;$NL")) },
    @{ Name = "phase-failure-ignored"; Rule = "a recovery phase with no device answer taken for a device back";
       Edits = @(, @("    if (contract && uasPortLeft(u, 1UL) != 0 && !uasRecoveryPhase(u)) {", "    if (contract && !uasRecoveryPhase(u) && 0) {")) },
    @{ Name = "phase-attention-other"; Rule = "a UNIT ATTENTION in the recovery phase not read past";
       Edits = @(, @("                answer = UAS_RP_A_ATTENTION;", "                answer = UAS_RP_A_OTHER;")) },
    @{ Name = "cycle-not-owed"; Rule = "a failed port reset owing no cycle";
       Edits = @(, @("$NL        u->CycleOwed = (BOOLEAN)(u->Started && !u->Gone);$NL        RdcuClUnlock(u->Host, tok);", "$NL        u->CycleOwed = FALSE;$NL        RdcuClUnlock(u->Host, tok);")) },
    @{ Name = "cycle-nomem-dropped"; Rule = "a cycle refused for want of resources not owed again";
       Edits = @(, @("    if (st == RDCUCL_E_NOMEM) {$NL        return;$NL    }", "    if (0) {$NL        return;$NL    }")) },
    @{ Name = "cycle-not-asked-by-tick"; Rule = "a cycle owed not asked again by the tick";
       Edits = @(, @("    if (expired || u->CycleOwed) {", "    if (expired) {")) },
    @{ Name = "peer-begin-ends-nothing"; Rule = "a peer function's reset not ending the commands in its begin entry";
       Edits = @(, @("    if (!own) {$NL        for (t = 1; t <= UAS_MAX_TAGS; t++) {", "    if (0) {$NL        for (t = 1; t <= UAS_MAX_TAGS; t++) {")) },
    @{ Name = "reset-in-attach"; Rule = "a device reset asked inside Attach";
       Edits = @(, @("    attaching = u->Attaching;", "    attaching = FALSE;")) },
    @{ Name = "giveup-skipped"; Rule = "no give-up before a device reset";
       Edits = @(@("    dHead = NULL;$NL    dTail = NULL;$NL    u->Bound = deadline;", "    (void)uasGiveUp;$NL    dHead = NULL;$NL    dTail = NULL;$NL    u->Bound = deadline;"),
                 @("            if (uasGiveUp(u)) {$NL                break;$NL            }$NL", "            ;$NL")) },
    @{ Name = "close-not-inline"; Rule = "a closing unit's commands ended with no answer of the device's";
       Edits = @(, @("    reach = (BOOLEAN)(turn && live && u->Started", "    reach = (BOOLEAN)(0 && turn && live && u->Started")) },
    @{ Name = "close-not-waiting"; Rule = "the close returning before its unit's requests have completed";
       Edits = @(, @("        if (idle) {$NL            break;$NL        }", "        if (1) {$NL            break;$NL        }")) },
    @{ Name = "closed-admits"; Rule = "a closed unit admitting requests";
       Edits = @(, @("    admitted = (BOOLEAN)(uasAdmit(u) && u->LunOpen[i]);", "    admitted = uasAdmit(u);")) },
    @{ Name = "reset-request-as-lun"; Rule = "a reset of the device asked by the host taken as a reset of its unit";
       Edits = @(, @("    } else if (ctl->Core[3] == (PVOID)&uasAskResetDevice) {$NL        st = uasResetDevice(u) ? RDCUUAS_SRB_SUCCESS : RDCUUAS_SRB_ERROR;$NL", "")) },
    @{ Name = "count-not-dropped"; Rule = "a unit's request count not dropped at its completion";
       Edits = @(, @("        if (u->LunRequests[i] != 0) {$NL            u->LunRequests[i]--;$NL        }$NL", "")) },
    @{ Name = "hold-ignored"; Rule = "a held unit's request started";
       Edits = @(, @("                 !u->LunHeld[uasLunIndex(u, req->Lun)] ||", "                 1 ||")) },
    @{ Name = "past-hold-held"; Rule = "a request past the hold held with the rest";
       Edits = @(, @("                 (req->Flags & RDCUUAS_RF_PAST_HOLD) != 0)) {", "                 0)) {")) },
    @{ Name = "head-only"; Rule = "the pump taking only the head of the queue, so a held request blocks the rest";
       Edits = @(, @("        }$NL        if (req == NULL || tag == 0) {$NL            if (tag != 0) {", "            req = NULL;$NL            break;$NL        }$NL        if (req == NULL || tag == 0) {$NL            if (tag != 0) {")) },
    @{ Name = "release-not-pumped"; Rule = "a release that starts nothing";
       Edits = @(, @("    if (st == RDCUCL_OK) {$NL        uasPump(u);$NL    }$NL", "")) },
    @{ Name = "close-keeps-hold"; Rule = "a unit's hold left standing after its close";
       Edits = @(, @("    u->LunHeld[i] = FALSE;$NL    RdcuClUnlock(u->Host, tok);", "    RdcuClUnlock(u->Host, tok);")) },
    @{ Name = "sleep-hold-ignored"; Rule = "a host's request started during a Suspend's hold";
       Edits = @(, @("                (!u->Holding || req->Core[1] != NULL) &&", "                (1) &&")) },
    @{ Name = "seal-not-set"; Rule = "QUIET answered with no seal";
       Edits = @(, @("        u->Sealed = TRUE;$NL        answer = RDCUCL_SUSPEND_QUIET;", "        answer = RDCUCL_SUSPEND_QUIET;")) },
    @{ Name = "work-past-seal"; Rule = "a pass of Work run while the seal stands";
       Edits = @(, @("        } else if (u->Sealed) {$NL            what = UAS_RECOVER_NONE;$NL", "")) },
    @{ Name = "drain-no-recovery"; Rule = "a recovery owed during the drain not run inside Suspend";
       Edits = @(, @("        if (run) {$NL            uasRecover(u, &deadline);$NL        }$NL", "")) },
    @{ Name = "quiet-unproven"; Rule = "QUIET answered with the drain not ended";
       Edits = @(, @("    if (ok && uasRunning(u) && uasQuiescentLocked(u)) {", "    if (uasRunning(u)) {")) },
    @{ Name = "keep-when-stacked"; Rule = "KEEP answered by a stacked Suspend";
       Edits = @(, @("    declare = (BOOLEAN)(ok && !stacked);", "    declare = ok;")) },
    @{ Name = "id-flush-attention"; Rule = "a cache flush consuming the medium change";
       Edits = @(, @("UasSenseClass(sense, senseLength) == UAS_SENSE_UA_MEDIUM", "UasSenseClass(sense, senseLength) == UAS_SENSE_UA")) },
    @{ Name = "id-block-before-flush"; Rule = "sleep reading identity before the cache flush";
       Edits = @(@("        cdb[0] = 0x35;                      /* SYNCHRONIZE CACHE (10) */$NL", "        cdb[0] = 0x35;                      /* SYNCHRONIZE CACHE (10) */$NL        if (ok && !stacked) {$NL            uasReadId(u, u->Lun[idx[i]], id, &usb, FALSE, &deadline);$NL        }$NL"),
                 @("        if (ok && !stacked) {$NL            uasReadId(u, u->Lun[idx[i]], id, &usb, FALSE, &deadline);$NL            if (!UasIdMatch(id, id))", "        if (ok && !stacked) {$NL            if (!UasIdMatch(id, id))")) },
    @{ Name = "id-read-when-stacked"; Rule = "a stacked Suspend reading the identities again";
       Edits = @(, @("        if (ok && !stacked) {$NL            uasReadId(", "        if (ok) {$NL            uasReadId(")) },
    # These branches are unreachable on a valid instance. Keep the condition
    # dependent on the instance to avoid the compiler warning on if (0).
    @{ Name = "keep-unmatchable"; Rule = "KEEP answered for a unit whose identity no check could pass";
       Edits = @(, @("            if (!UasIdMatch(id, id)) {", "            if (u == NULL) {")) },
    @{ Name = "refusal-as-failure"; Rule = "a flush refused with CHECK CONDITION taken as a failed one";
       Edits = @(, @("        } else if (status == RDCUCL_E_IO &&$NL                   scsi == UAS_SCSI_CHECK_CONDITION) {", "        } else if (u == NULL) {")) },
    @{ Name = "id-wake-no-ready-wait"; Rule = "a waking disk that needs START UNIT and a readiness wait dropped";
       Edits = @(, @("uasReadId(u, u->Lun[idx[i]], &now[i], &usb, TRUE, deadline);", "uasReadId(u, u->Lun[idx[i]], &now[i], &usb, FALSE, deadline);")) },
    @{ Name = "id-wake-no-poll-delay"; Rule = "a waking disk retried before the 500 ms poll interval";
       Edits = @(, @("RdcuClSleep(u->Host, UAS_POWER_READY_MS)", "RdcuClSleep(u->Host, 1)")) },
    @{ Name = "id-capture-starts"; Rule = "a stopped disk started just to capture identity";
       Edits = @(, @("            uasReadId(u, u->Lun[idx[i]], id, &usb, FALSE, &deadline);$NL            if (!UasIdMatch", "            uasReadId(u, u->Lun[idx[i]], id, &usb, TRUE, &deadline);$NL            if (!UasIdMatch")) },
    @{ Name = "id-wake-expired"; Rule = "matching identity accepted after the wake check's deadline";
       Edits = @(, @("    ok = (BOOLEAN)(ok && uasDeadlineLeft(deadline) != 0);$NL", "")) },
    @{ Name = "id-usb-short"; Rule = "a USB serial prefix accepted when bLength exceeds the reply or request";
       Edits = @(, @(" || buf[0] > got || buf[0] > room", "")) },
    @{ Name = "kept-not-checked"; Rule = "KEPT released with no identity read";
       Edits = @(@("    BOOLEAN turn;$NL    ULONG i;$NL$NL", "    BOOLEAN turn;$NL    ULONG i;$NL$NL    (void)uasMediumCheck;$NL"),
                 @("            pass = uasMediumCheck(u, &deadline);$NL", "            pass = TRUE;$NL")) },
    @{ Name = "lost-released"; Rule = "LOST, or an unknown hint, released as SAME";
       Edits = @(, @("        } else {$NL            pass = FALSE;$NL        }", "        } else {$NL            pass = TRUE;$NL        }")) },
    @{ Name = "lost-commands-left"; Rule = "commands in flight left running when Resume ends the instance";
       Edits = @(, @("            uasAbortAll(u, RDCUUAS_SRB_NO_DEVICE, TRUE);$NL            uasCycleOwed(u);", "            uasCycleOwed(u);")) },
    @{ Name = "close-no-turn"; Rule = "the close of a unit reaching the device beside a pass of Work";
       Edits = @(, @("    turn = uasTurnTake(u);$NL    tok = RdcuClLock(u->Host);$NL    for (t = 1;", "    turn = TRUE;$NL    tok = RdcuClLock(u->Host);$NL    for (t = 1;")) },
    @{ Name = "work-no-turn"; Rule = "a pass of Work run beside the close of a unit";
       Edits = @(, @("    if (uasTurnTake(u)) {$NL        uasRecover(u, NULL);", "    if (1) {$NL        uasRecover(u, NULL);")) },
    @{ Name = "turn-kept"; Rule = "the turn not given back by Work";
       Edits = @(, @("        uasRecover(u, NULL);$NL        uasTurnGive(u);", "        uasRecover(u, NULL);")) },
    @{ Name = "lost-no-cycle"; Rule = "no cycle owed when Resume ends the instance";
       Edits = @(, @("            u->CycleOwed = (BOOLEAN)(u->Started && !u->Stopping && !u->Gone);$NL            queue = uasWantRecovery(u);", "            queue = uasWantRecovery(u);")) },
    @{ Name = "drain-recovery-unbounded"; Rule = "a recovery action begun inside Suspend after its 30 s have run out";
       Edits = @(, @(("        } else if (deadline != NULL && uasDeadlineLeft(deadline) == 0) {",
                 "            /* Suspend's time has run out: what is owed is a later pass's,",
                 "               asked of Work now. Nothing is taken off a queue first. */",
                 "            u->Recovering = FALSE;",
                 "            RdcuClUnlock(u->Host, tok);",
                 "            RdcuClWakeWork(u->Host);",
                 "            break;",
                 "" -join $NL), "")) },
    @{ Name = "escalation-unbounded"; Rule = "an escalation begun inside Suspend after its 30 s have run out";
       Edits = @(, @("    return (BOOLEAN)(u->Bound == NULL || uasDeadlineLeft(u->Bound) != 0);$NL", "    (void)u;$NL    return TRUE;$NL")) },
    @{ Name = "proof-past-reset"; Rule = "QUIET proven while a reset of the device runs";
       Edits = @(, @("    if (u->InReset || uasAnyProtected(u) ||$NL", "    if (uasAnyProtected(u) ||$NL")) },
    @{ Name = "restore-past-seal"; Rule = "a peer function's reset restored while the seal stands";
       Edits = @(, @("    if (sealed) {$NL        return RDCUCL_E_NOT_SUPPLIED;", "    if (0) {$NL        return RDCUCL_E_NOT_SUPPLIED;")) },
    @{ Name = "stream-proof-unbounded"; Rule = "the stream recovery's proof polled inside Suspend after its 30 s have run out";
       Edits = @(, @("            if (!uasBoundLeft(u)) {$NL                /* A Suspend's time run out: the recovery stays owed. */", "            if (0) {$NL                /* A Suspend's time run out: the recovery stays owed. */")) },
    @{ Name = "failed-reset-ungated"; Rule = "a gated pipe whose reset failed no longer gated";
       Edits = @(, @("                   them for the next before the barrier drops. */$NL                tok = RdcuClLock(u->Host);$NL                u->StreamGated |= gated & ~((1UL << which) - 1UL);$NL", "                   them for the next before the barrier drops. */$NL                tok = RdcuClLock(u->Host);$NL")) },
    @{ Name = "settings-not-read"; Rule = "a drive's settings not read at Attach";
       Edits = @(@("    BOOLEAN known;$NL$NL", "    BOOLEAN known;$NL$NL    (void)uasReadNoAta;$NL"),
                 @("    uasReadNoAta(u);$NL", "    ;$NL")) },
    @{ Name = "settings-no-table"; Rule = "no settings in the class table";
       Edits = @(@(("/* A drive's own settings (record 0012, section 11; question 129), by the",
                   "   indices UAS_SET_*, read at Attach (uasReadNoAta): name, default, least,",
                   "   most. */",
                   "static const RDCUCL_SETTING uasSettings[UAS_SETTINGS] = {",
                   "    { `"RdcUsbUasNoAtaPassThrough`", 0, 0, 1 },",
                   "    { `"RdcUsbUasFastReset`", 0, 0, 1 },",
                   "    { `"RdcUsbUasMaxCommands`", 0, 0, 0xFFFFFFFFUL },",
                   "    { `"RdcUsbUasFixedTag`", 0, 0, 1 },",
                   "    { `"RdcUsbUasMaxPieceKB`", 0, 0, 0xFFFFFFFFUL }",
                   "};",
                   "",
                   "" -join $NL), ""),
                 @("    uasSettings,$NL    UAS_SETTINGS,", "    NULL,$NL    0,")) },
    @{ Name = "noata-ignored"; Rule = "ATA PASS-THROUGH sent to a drive set to have it answered";
       Edits = @(@("    const UCHAR *local;$NL    BOOLEAN admitted;$NL    ULONG i;$NL$NL", "    const UCHAR *local;$NL    BOOLEAN admitted;$NL    ULONG i;$NL$NL    (void)uasNoAta;$NL    (void)uasLocalNoAta;$NL"),
                 @("        if (uasNoAta(u, req)) {$NL            local = &uasLocalNoAta;$NL        } else if (uasAtaReplay(u, i, req)) {$NL", "        if (uasAtaReplay(u, i, req)) {$NL")) },
    @{ Name = "local-in-submit"; Rule = "a request answered with no device contact completed inside the submit";
       Edits = @(, @("    if (local != NULL) {$NL        RdcuClWakeWork(u->Host);", "    if (local != NULL) {$NL        uasLocalDone(u);")) },
    @{ Name = "local-no-wake"; Rule = "no pass of Work asked for a request answered with no device contact";
       Edits = @(, @("    if (local != NULL) {$NL        RdcuClWakeWork(u->Host);", "    if (local != NULL) {")) },
    @{ Name = "local-sense-unasked"; Rule = "sense given to a request that asked for none";
       Edits = @(, @("        (req->Flags & RDCUUAS_RF_NO_SENSE) == 0) {$NL        req->SenseLength = replay", "        1) {$NL        req->SenseLength = replay")) },
    @{ Name = "replay-ignored"; Rule = "a drive's own refusal of ATA PASS-THROUGH not replayed";
       Edits = @(@("    const UCHAR *local;$NL    BOOLEAN admitted;$NL    ULONG i;$NL$NL", "    const UCHAR *local;$NL    BOOLEAN admitted;$NL    ULONG i;$NL$NL    (void)uasAtaReplay;$NL"),
                 @("        } else if (uasAtaReplay(u, i, req)) {$NL            local = &uasLocalReplay;$NL", "")) },
    @{ Name = "replay-as-noata"; Rule = "a replayed refusal answered as the setting's";
       Edits = @(, @("        uasSrbNoAta(u, req, (BOOLEAN)(req->Core[2] == (PVOID)&uasLocalReplay));", "        uasSrbNoAta(u, req, FALSE);")) },
    @{ Name = "refusal-not-recorded"; Rule = "a drive's refusal of ATA PASS-THROUGH not recorded";
       Edits = @(, @("            u->AtaRefused[i] |= refused;", "            ;")) },
    @{ Name = "refusal-other-unit"; Rule = "a drive's refusal recorded for another unit";
       Edits = @(, @("        i = uasLunIndex(u, target->Lun);", "        i = 0;")) },
    @{ Name = "refusal-kept-at-open"; Rule = "a unit's recorded refusals kept when it is opened again";
       Edits = @(, @("        u->AtaRefused[i] = 0;", "        ;")) },
    @{ Name = "local-left-at-close"; Rule = "a request answered with no device contact left by the close of its unit";
       Edits = @(, @("        if (req->Lun == lun) {$NL            (void)uasQueueTake(&u->LHead, &u->LTail, req);$NL            uasQueuePut(&dHead, &dTail, req);$NL        }$NL", "")) },
    @{ Name = "local-left-at-detach"; Rule = "a request answered with no device contact left by the detach";
       Edits = @(, @("            req = u->LHead;$NL            if (req != NULL) {", "            req = NULL;$NL            if (req != NULL) {")) },
    @{ Name = "fast-not-armed"; Rule = "an answered ABORT TASK not arming the faster reset";
       Edits = @(, @("        if (u->FastReset) {$NL            u->FastArmed = TRUE;$NL            u->FastProgress = FALSE;$NL            u->FastAt = u->Seconds;$NL        }$NL", "")) },
    @{ Name = "fast-due-ignored"; Rule = "a timeout the faster reset takes sent to ABORT TASK";
       Edits = @(@("    dHead = NULL;$NL    dTail = NULL;$NL    u->Bound = deadline;", "    (void)uasFastDue;$NL    dHead = NULL;$NL    dTail = NULL;$NL    u->Bound = deadline;"),
                 @("            if (uasFastDue(u, slot)) {$NL                (void)uasResetDevice(u);$NL                break;$NL            }$NL", "            ;$NL")) },
    @{ Name = "fast-kept-after-reset"; Rule = "the faster reset left armed after a reset of the device";
       Edits = @(, @("after a peer's reset too. */$NL        u->FastArmed = FALSE;", "after a peer's reset too. */")) },
    @{ Name = "fast-progress-ignored"; Rule = "a command ended GOOD not taken as progress";
       Edits = @(, @("        u->FastProgress = TRUE;", "        ;")) },
    @{ Name = "fast-cancel-ignored"; Rule = "the final IU's wait for its data cancel not counted";
       Edits = @(, @(("        if (u->FastReset && slot->State == UAS_SLOT_FINAL &&",
                 "            ((slot->Xfer[UAS_XFER_DATA].Busy &&",
                 "              slot->Xfer[UAS_XFER_DATA].Cancelling) ||",
                 "             slot->Xfer[UAS_XFER_DATA].CancelRefs != 0)) {",
                 "            /* The wait from the final IU by the clock: its data transfer's",
                 "               cancel was asked in the hold that read it (uasStatusIu), so",
                 "               no time before the cancel counts, however late this run. */",
                 "            if (UasFinalCancelDue(1, 1, 1,",
                 "                                  (now - slot->FinalMs) / UAS_TICK_MS)) {",
                 "                uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_FAST_RESET, 0,",
                 "                            slot->ScsiStatus, NULL, 0);",
                 "                slot->Failed = TRUE;",
                 "                expired = TRUE;",
                 "            }",
                 "            continue;",
                 "        }",
                 "" -join $NL), "")) },
    @{ Name = "fast-cancel-from-aging"; Rule = "the final IU's wait counted from the command's aging mark, not from the IU";
       Edits = @(, @("            if (UasFinalCancelDue(1, 1, 1,$NL                                  (now - slot->FinalMs) / UAS_TICK_MS)) {", "            if (UasFinalCancelDue(1, 1, 1, aged)) {")) },
    @{ Name = "fast-cancel-ages-timeout"; Rule = "a command's timeout aged while its final IU waits for its data cancel";
       Edits = @(, @("                expired = TRUE;$NL            }$NL            continue;$NL        }$NL        slot->TimeLeft -= (LONG)aged;", "                expired = TRUE;$NL            }$NL        }$NL        slot->TimeLeft -= (LONG)aged;")) },
    @{ Name = "fail-good-noted"; Rule = "a command that ended GOOD noted in the failure ring";
       Edits = @(, @("        u->FastProgress = TRUE;$NL    } else {$NL        /* a KEPT answer", "        u->FastProgress = TRUE;$NL    }$NL    {$NL        /* a KEPT answer")) },
    @{ Name = "fail-kept-other"; Rule = "a KEPT answer noted as another status, not ENDED";
       Edits = @(, @("(slot->Kept || slot->FinalSrbStatus != 0) ? RDCUUAS_FAIL_E_ENDED", "(slot->FinalSrbStatus != 0) ? RDCUUAS_FAIL_E_ENDED")) },
    @{ Name = "fail-sense-dropped"; Rule = "the sense a request received not noted";
       Edits = @(, @("                    st, req->ScsiStatus, req->Sense,", "                    st, req->ScsiStatus, NULL,")) },
    @{ Name = "fail-timeout-unnoted"; Rule = "a timeout not noted as it runs out";
       Edits = @(, @("            /* what was still outstanding when it ran out */$NL            uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_TIMEOUT, 0,$NL                        slot->ScsiStatus, NULL, 0);$NL", "")) },
    @{ Name = "fail-cancelwait-unnoted"; Rule = "the faster reset at the data cancel's wait not noted";
       Edits = @(, @("                uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_FAST_RESET, 0,$NL                            slot->ScsiStatus, NULL, 0);$NL                slot->Failed = TRUE;", "                slot->Failed = TRUE;")) },
    @{ Name = "fail-fastdue-unnoted"; Rule = "the faster reset at the recovery not noted";
       Edits = @(, @("        uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_FAST_RESET, 0,$NL                    slot->ScsiStatus, NULL, 0);$NL        u->FastArmed = FALSE;", "        u->FastArmed = FALSE;")) },
    @{ Name = "fail-final-unnoted"; Rule = "a final timeout's reset not noted";
       Edits = @(, @("                uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_FINAL_TIMEOUT,$NL                            0, slot->ScsiStatus, NULL, 0);$NL", "")) },
    @{ Name = "fail-giveup-unnoted"; Rule = "the give-up not noted";
       Edits = @(, @("    uasFailNote(u, first, first->Request, RDCUUAS_FAIL_E_GIVEN_UP, 0,$NL                first->ScsiStatus, NULL, 0);$NL", "")) },
    @{ Name = "engine-local-proof-lost"; Rule = "an ATA answer made by the engine loses its local proof";
       Edits = @(, @("    req->SrbStatus = st;${NL}    req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK | RDCUST_ENGINE_LOCAL;", "    req->SrbStatus = st;${NL}    req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK;")) },
    @{ Name = "fail-local-proof-lost"; Rule = "an engine-local answer loses its proof in the FAIL record";
       Edits = @(, @("            req->Proof.Flags = RDCUST_NEVER_STARTED | RDCUST_HANDBACK | RDCUST_ENGINE_LOCAL;${NL}            uasFailNoteLocal", "            uasFailNoteLocal")) },
    @{ Name = "fail-local-unnoted"; Rule = "an answer with no device contact not noted";
       Edits = @(@("    const UCHAR *local;$NL    BOOLEAN admitted;$NL    ULONG i;$NL$NL", "    const UCHAR *local;$NL    BOOLEAN admitted;$NL    ULONG i;$NL$NL    (void)uasFailNoteLocal;$NL"),
                 @("            uasFailNoteLocal(u, req, (BOOLEAN)(local == &uasLocalReplay));$NL", "")) },
    @{ Name = "fail-local-room"; Rule = "an answer with no device contact noted with the request's room for sense";
       Edits = @(, @("    n = replay ? UasInvalidOpcodeSense(sense, sizeof(sense))$NL               : UasInvalidCdbSense(sense, sizeof(sense));", "    n = replay ? UasInvalidOpcodeSense(sense, req->SenseRoom)$NL               : UasInvalidCdbSense(sense, req->SenseRoom);")) },
    @{ Name = "fail-ring-short"; Rule = "the ring holding seven entries, not eight";
       Edits = @(, @("    f = &u->Fail[u->FailCount % RDCUUAS_FAIL_RECORDS];", "    f = &u->Fail[u->FailCount % (RDCUUAS_FAIL_RECORDS - 1)];")) },
    @{ Name = "fail-origin-program"; Rule = "a program's request noted as a class driver's";
       Edits = @(, @("    if ((req->Flags & RDCUUAS_RF_PROGRAM) != 0) {", "    if (0) {")) },
    @{ Name = "fail-origin-internal"; Rule = "the engine's own command noted as a class driver's";
       Edits = @(, @("    if (req == NULL || req->Core[1] != NULL) {", "    if (req == NULL) {")) },
    @{ Name = "fail-timeout-field"; Rule = "a command's timeout not noted";
       Edits = @(, @("    f->TimeoutS = (req != NULL && slot != NULL) ? req->TimeoutS : 0;", "    f->TimeoutS = 0;")) },
    @{ Name = "tele-uncounted"; Rule = "a started command not counted for the telemetry";
       Edits = @(@("        fallbackRefused = FALSE;", "        (void)uasTeleCount;$NL        fallbackRefused = FALSE;"),
                 @("            uasTeleCount(u, slot);$NL", "")) },
    @{ Name = "tele-data-all"; Rule = "a command without a data phase counted as a data command";
       Edits = @(, @("    if (!slot->NeedsData) {$NL        return;$NL    }$NL    u->DataCommands++;", "    u->DataCommands++;")) },
    @{ Name = "high-1024-opened"; Rule = "a bulk pipe above 512 bytes at High Speed attached";
       Edits = @(, @("        if (info.Speed == RDCUCL_SPEED_HIGH &&", "        if (info.Speed == 99UL &&")) },
    @{ Name = "high-512-refused"; Rule = "a 512-byte bulk pipe at High Speed refused";
       Edits = @(, @("& 0x7FFUL) > 512)) {", "& 0x7FFUL) >= 512)) {")) },
    @{ Name = "high-type-wrong"; Rule = "the High Speed check reading the wrong endpoint type";
       Edits = @(, @("        if (info.Speed == RDCUCL_SPEED_HIGH &&$NL            ((u->Ep[id][3] & 3U) == 2U) &&", "        if (info.Speed == RDCUCL_SPEED_HIGH &&$NL            ((u->Ep[id][3] & 3U) == 9U) &&")) },
    @{ Name = "short-descriptor-pre-execution-sense"; Rule = "accept four-byte descriptor sense as proof of refusal before execution";
       Edits = @(, @('length >= 8 && (sense[0] & 0x7FU) == 0x72U', 'length >= 4 && (sense[0] & 0x7FU) == 0x72U')) },
    @{ Name = "fixed-pre-execution-sense-ignores-additional-length"; Rule = "accept fixed sense whose additional length excludes ASC and ASCQ";
       Edits = @(, @('length >= 14 && (sense[0] & 0x7FU) == 0x70U && sense[7] >= 6U', 'length >= 14 && (sense[0] & 0x7FU) == 0x70U')) },
    @{ Name = "async-ios-retained-at-dispatch-hold"; Rule = "leave an unsent async piece behind the dispatch hold";
       Edits = @(, @('if (uasOpticalMaintenance(u, req) || (req->Flags & RDCUUAS_RF_ASYNC_IOS) != 0)', 'if (uasOpticalMaintenance(u, req))')) },
    @{ Name = "async-ios-retained-at-suspend"; Rule = "leave an unsent async piece behind the power hold";
       Edits = @(, @('withdrawn = uasPowerWithdrawIos(u);', 'withdrawn = NULL; (void)sizeof(&uasPowerWithdrawIos);')) },
    @{ Name = "async-ios-admitted-while-suspended"; Rule = "admit async IOS requests during the power hold";
       Edits = @(, @('(u->Holding && (req->Flags & RDCUUAS_RF_ASYNC_IOS) != 0)', '(u->Holding && (req->Flags & RDCUUAS_RF_ASYNC_IOS) == 0)')) }
)

function Build-Test {
    # Builds test $Name from $Srcs with the include path $Inc. Returns the
    # exe path, or "" when the build failed; $script:Warn gets the warnings.
    param([string]$C, [string]$Dir, [string]$Name, [string[]]$Srcs, [string[]]$Inc)
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "$Name.exe"
    $log = Join-Path $Dir "$Name.build.log"
    $srcs = $Srcs
    $inc = $Inc
    $old = $ErrorActionPreference
    $since = [DateTime]::UtcNow
    $built = 0
    # The image's lock, taken by the reuse check, is kept for the caller, which
    # lets it go (Exit-TestLock) once the test program has run, so the image
    # built or checked is the one run; it is let go here on a failed build and
    # on anything that throws.
    $ok = $false
    try {
        $ErrorActionPreference = "Continue"
        if ($C -eq "msvc6") {
            $i = @($inc | ForEach-Object { "-I$_" })
            if ($Name -eq "rdcuastx") { $i += @("/DRDCU_IOS_INSTRUMENT", "/DRDCU_IOS_PERF") }
            $stamp = Get-TestStamp "cl.exe" (@($srcs) + $HostTestManifestInputs) $inc "-nologo -W3 /WX $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log }; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            if ($Name -eq "rdcuastx") { $i += @("-dRDCU_IOS_INSTRUMENT", "-dRDCU_IOS_PERF") }
            $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
        }
        $ErrorActionPreference = $old
        $script:Warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
        # The stamp, written only when this build made the image. An image this
        # build did not make (a failed build that could not replace an older
        # one) is a failed build.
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

# The decisions' test, rdcuasdc.c taken from the folder given (a mutant's, or
# src\basic\uas); the headers from src\basic\uas.
function Build-Decisions {
    param([string]$C, [string]$Dir, [string]$DcDir)
    return Build-Test $C $Dir "rdcuastd" @("$Root\tests\host\rdcuastd.c", "$DcDir\rdcuasdc.c", "$Root\src\basic\uas\rdcuasiu.c") `
        @("$Root\src\basic\uas", "$Root\src\include", "$Root\tests\host")
}

# The engine's suite, rdcuasxp.c taken from the folder given (a mutant's,
# or src\basic\uas).
function Build-Engine {
    param([string]$C, [string]$Dir, [string]$XpDir, [string]$Copy = "")
    $cd = "$Root\src\basic\cdrom"
    $rp = "$Root\src\basic\uas\rdcuasrp.c"
    $iu = "$Root\src\basic\uas\rdcuasiu.c"
    if ($Copy -eq "rdcuasiu.c") { $iu = Join-Path $Dir $Copy }
    $om = "$cd\rdcuomc.c"
    if ($Copy -eq "rdcuasrp.c") { $rp = Join-Path $Dir $Copy }
    if ($Copy -eq "rdcuomc.c") { $om = Join-Path $Dir $Copy }
    # rdcuasxt includes the engine from XpDir and exposes a host-only entry.
    return Build-Test $C $Dir "rdcuastx" @("$Root\tests\host\rdcuastx.c", "$Root\tests\host\rdcuasfk.c",
        "$Root\tests\host\rdcuclfl.c", "$Root\tests\host\rdcuclfh.c", "$Root\tests\host\rdcuclfw.c",
        "$Root\tests\host\rdcuclfb.c", "$Root\tests\host\rdcuasxt.c", "$Root\src\basic\uas\rdcuasdc.c",
        $iu, "$Root\src\basic\uas\rdcuasmu.c", "$Root\src\common\rdcuclut.c",
        "$Root\src\adapt\rdcuclwm.c", $rp, $om) `
        @("$XpDir", "$Root\src\basic\uas", $cd, "$Root\src\basic\storage", "$Root\src\common", "$Root\src\include", "$Root\tests\host")
}

# Build and run rdcuastx in a separate folder for each altered source.
# Each run must fail.
function Run-EngineMutants {
    param([string]$C, [string]$Dir)
    # Each copy's verdict: "caught" ("caught, not stopped" for one whose run
    # outlived the bound and could not be stopped), else what went wrong
    # (altpar.ps1).
    $verdicts = Invoke-AlteredCopies -Items $EngineMutants -Jobs $AltJobs -WorkDir (Join-Path $Dir "altpar-engine") -Body {
        param($mu)
        $stuck = $false
        $file = if ($mu.ContainsKey("File")) { $mu.File } else { "rdcuasxp.c" }
        $xp = "$Root\src\basic\uas"
        $t = switch ($file) {
            "rdcuomc.c" { [System.IO.File]::ReadAllText("$Root\src\basic\cdrom\$file") }
            "rdcuasrp.c" { [System.IO.File]::ReadAllText("$xp\$file") }
            "rdcuasiu.c" { [System.IO.File]::ReadAllText("$xp\$file") }
            default { $engineSource }
        }
        $applies = $true
        foreach ($e in $mu.Edits) {
            $at = $t.IndexOf($e[0], [System.StringComparison]::Ordinal)
            if ($at -lt 0) { $applies = $false; break }
            if ($t.IndexOf($e[0], $at + 1, [System.StringComparison]::Ordinal) -ge 0) { $applies = $false; break }
            $t = $t.Substring(0, $at) + $e[1] + $t.Substring($at + $e[0].Length)
        }
        if (-not $applies) {
            Write-Host ("{0} engine mutant {1}: its fragment is not in {2} exactly once" -f $C, $mu.Name, $file)
            return "not applied"
        }
        $mdir = Join-Path $Dir ("engine-mutant-" + $mu.Name)
        New-Item -ItemType Directory -Force -Path $mdir | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $mdir $file), $t, (New-Object System.Text.ASCIIEncoding))
        if ($file -eq "rdcuasxp.c") { $xp = $mdir }
        $mexe = Build-Engine $C $mdir $xp $file
        if ($mexe -eq "") {
            Write-Host ("{0} engine mutant {1}: BUILD FAILED" -f $C, $mu.Name)
            return "build failed"
        }
        # a broken copy may fault, and its runtime's report on standard
        # error must not stop this script; it may also loop (a recovery
        # pass that never ends), so its run is bounded, as test-serial.ps1
        # bounds its broken copies, and one that outlives the bound is
        # caught. The unaltered suite's run is never bounded.
        $ErrorActionPreference = "Continue"
        $timedOut = $false
        try {
            $so = "$mexe.out"; $se = "$mexe.err"
            Assert-HostTestManifest $mexe
            $pr = Start-AltParProgram $mexe $so $se
            if (-not $pr.WaitForExit($EngineRunLimit * 1000)) {
                $timedOut = $true
                # the process itself first (an account that may not use
                # taskkill can still end its own child), then its tree
                try { $pr.Kill() } catch { }
                & taskkill.exe /T /F /PID $pr.Id *> $null
                $pr.WaitForExit(10000) | Out-Null
                $mrc = -1
                if (-not $pr.HasExited) {
                    # not caught silently: a process left running is a failure of this run
                    Write-Host ("{0} engine mutant {1}: its run outlived the bound and could not be stopped (process {2} still running)" -f $C, $mu.Name, $pr.Id)
                    $stuck = $true
                }
            } else { $pr.WaitForExit(); $mrc = $pr.ExitCode }
            Complete-AltParProgram $pr
            $mout = @(Get-Content -LiteralPath $so, $se -ErrorAction SilentlyContinue | ForEach-Object { "$_" })
        } finally { Exit-TestLock $mexe }
        $ErrorActionPreference = "Stop"
        $summary = ($mout | Where-Object { $_ -match "checks, .* failures" } | Select-Object -Last 1)
        if ($timedOut) { $summary = "timed out after $EngineRunLimit s" }
        if ($mrc -eq 0) {
            Write-Host ("{0} engine mutant {1} ({2}): NOT CAUGHT" -f $C, $mu.Name, $mu.Rule)
            return "not caught"
        }
        if ($mu.ContainsKey("Assertion")) {
            $failed = @($mout | Where-Object { $_ -match '^FAIL line [0-9]+: ' })
            $expected = @($failed | Where-Object { $_ -match (': ' + [regex]::Escape($mu.Assertion) + '$') })
            if ($mrc -ne 1 -or $failed.Count -ne $mu.Failures -or $expected.Count -ne $mu.Failures) {
                Write-Host ("{0} engine mutant {1}: expected {2} failures of {3}, exit 1; got exit {4}" -f $C, $mu.Name, $mu.Failures, $mu.Assertion, $mrc)
                $failed | ForEach-Object { Write-Host "   $_" }
                return "wrong failure"
            }
            $expected | ForEach-Object { Write-Host "   $_" }
        }
        Write-Host ("{0} engine mutant {1}: caught, exit {2}, {3}" -f $C, $mu.Name, $mrc, $summary)
        if ($stuck) { return "caught, not stopped" }
        return "caught"
    }
    $caught = @($verdicts | Where-Object { $_ -like "caught*" }).Count
    if (@($verdicts | Where-Object { $_ -eq "caught" }).Count -ne $EngineMutants.Count) { $script:bad = $true }
    Write-Host ("{0} engine mutants: {1} of {2} caught" -f $C, $caught, $EngineMutants.Count)
}

$bad = $false
$source = [System.IO.File]::ReadAllText((Join-Path $Root "src\basic\uas\rdcuasdc.c"))
$engineSource = [System.IO.File]::ReadAllText((Join-Path $Root "src\basic\uas\rdcuasxp.c"))
foreach ($c in $Compiler) {
    $dir = Join-Path $Out $c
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
        $exe = Build-Test $c $dir "rdcuasti" @("$Root\tests\host\rdcuasti.c", "$Root\src\basic\uas\rdcuasiu.c") `
            @("$Root\src\basic\uas", "$Root\src\include", "$Root\tests\host")
        if ($exe -eq "") {
            Write-Host "$c rdcuasti: BUILD FAILED"
            $bad = $true
        } else {
            try { $outText = Invoke-HostTestImage $exe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $exe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} rdcuasti: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        $wexe = Build-Test $c $dir "rdcuastw" @("$Root\tests\host\rdcuastw.c", "$Root\src\basic\uas\rdcuaswp.c",
                                                 "$Root\src\basic\uas\rdcuasdc.c", "$Root\src\basic\uas\rdcuasiu.c",
                                                 "$Root\src\basic\cdrom\rdcuomc.c") `
            @("$Root\src\basic\uas", "$Root\src\basic\cdrom", "$Root\src\include", "$Root\tests\host")
        if ($wexe -eq "") {
            Write-Host "$c rdcuastw: BUILD FAILED"
            $bad = $true
        } else {
            try { $outText = Invoke-HostTestImage $wexe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $wexe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} rdcuastw: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        $dexe = Build-Decisions $c $dir "$Root\src\basic\uas"
        if ($dexe -eq "") {
            Write-Host "$c rdcuastd: BUILD FAILED"
            $bad = $true
            continue
        }
        try { $outText = Invoke-HostTestImage $dexe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $dexe }
        $outText | ForEach-Object { Write-Host "   $_" }
        Write-Host ("{0} rdcuastd: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
        $script:Warn | ForEach-Object { Write-Host "   $_" }
        if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        $xexe = Build-Engine $c $dir "$Root\src\basic\uas"
        if ($xexe -eq "") {
            Write-Host "$c rdcuastx: BUILD FAILED"
            $bad = $true
        } else {
            try { $outText = Invoke-HostTestImage $xexe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $xexe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} rdcuastx: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        if ($NoMutants) { continue }
        Run-EngineMutants $c $dir
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $text = $source
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                if ($text.IndexOf($e[0], $at + 1, [System.StringComparison]::Ordinal) -ge 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in rdcuasdc.c exactly once" -f $c, $mu.Name)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $mdir "rdcuasdc.c"), $text, (New-Object System.Text.ASCIIEncoding))
            $mexe = Build-Decisions $c $mdir $mdir
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fault, and its runtime's report on standard
            # error must not stop this script
            $ErrorActionPreference = "Continue"
            try { $mout = @(Invoke-HostTestImage $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "checks, .* failures" } | Select-Object -Last 1)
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
# The front-end fixture explicitly builds inline retirement both ways.
$ps = (Get-Process -Id $PID).Path
$front = @("-MapperOnly", "-AlterJobs", $AltJobs, "-Out", (Join-Path $Out "mapper"))
if ($NoMutants) { $front += "-NoMutants" }
& $ps -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "test-uasfe.ps1") @front
if ($LASTEXITCODE -ne 0) { $bad = $true }
if ($bad) { exit 1 }
exit 0
