# test-uas.ps1 - the host tests of the UAS core's pure part, its decisions and
# its transport engine (src\class\uas; design record 0006, section 5, and record
# 0012, sections 11 and 12) built and run with the project's compilers on the build host (Windows),
# as console programs with each compiler's own C library (a host test is not
# driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-uas.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild] [-NoMutants]
#
# The tests:
#   rdcuasti  tests\host\rdcuasti.c, xHCI98's test\test_uas.c less the
#             vectors of what has not arrived (record 0006, section 2), with
#             its check helpers tests\host\rdcuasth.h, linked with
#             src\class\uas\rdcuasiu.c;
#   rdcuastw  tests\host\rdcuastw.c, the vectors of test_uas.c of the storage
#             ids (record 0037, section 4) and of pass-through and SMART
#             (record 0046, section 6.1), with the same check helpers,
#             linked with src\class\uas\rdcuaswp.c, rdcuasdc.c (uasBytes,
#             uasClear and the drive's settings' answers) and rdcuasiu.c;
#   rdcuastd  tests\host\rdcuastd.c, the vectors of test_uas.c of the
#             engine's decisions (record 0012, section 11), with the same
#             check helpers, linked with src\class\uas\rdcuasdc.c and rdcuasiu.c;
#   rdcuastx  tests\host\rdcuastx.c, the engine's suite (record 0012, section
#             12; its sub-steps so far, streamless, then streamed and the
#             contract recovery, then the device reset, then the power
#             entries with the hold of a unit's queue and the instance's
#             turn, then a drive's own settings), on the fake UAS device
#             tests\host\rdcuasfk.c over the fake lower edge and the fake
#             host (rdcuclfl.c, rdcuclfh.c, rdcuclfw.c, rdcuclfb.c), linked
#             with src\class\uas\rdcuasxp.c, rdcuasdc.c and rdcuasiu.c.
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
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
if ($Out -eq "") { $Out = Join-Path $Root "out\uas-test" }
# A full path: the altered copies run in working folders of their own (altpar.ps1).
$Out = $ExecutionContext.SessionState.Path.GetUnresolvedProviderPathFromPSPath($Out)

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
    @{ Name = "id-removable-either"; Rule = "a removable medium matched when only one read found none";
       Edits = @(, @("        return (was->CapState == UAS_ID_CAP_NO_MEDIUM &&", "        return (was->CapState == UAS_ID_CAP_NO_MEDIUM ||")) },
    @{ Name = "id-no-capacity"; Rule = "the capacity not compared";
       Edits = @(, @("    return uasSame(was->Cap, now->Cap, sizeof(was->Cap));", "    return 1;")) },
    @{ Name = "id-no-serial"; Rule = "a fixed medium with neither serial nor identification matched";
       Edits = @(, @("    if (was->SerialLength == 0 && was->DevIdLength == 0) {", "    if (0) {")) },
    @{ Name = "noata-16-only"; Rule = "ATA PASS-THROUGH (12) sent to a drive set to have it answered";
       Edits = @(, @("    return (cdb[0] == 0x85 || cdb[0] == 0xA1) ? 1UL : 0UL;", "    return (cdb[0] == 0x85) ? 1UL : 0UL;")) },
    @{ Name = "refusal-any-ascq"; Rule = "a refusal read from ASC 20h whatever its ASCQ";
       Edits = @(, @("    if (key != 0x05 || asc != 0x20 || ascq != 0x00) {", "    if (key != 0x05 || asc != 0x20) {")) },
    @{ Name = "refusal-no-descriptor"; Rule = "a refusal in descriptor sense not read";
       Edits = @(, @("    } else if (senseLength >= 4 && (sense[0] & 0x7E) == 0x72) {", "    } else if (0) {")) },
    @{ Name = "invalid-cdb-asc"; Rule = "the answer to a drive set so given ASC 20h, not 24h";
       Edits = @(, @("    fixed[12] = 0x24;", "    fixed[12] = 0x20;")) },
    @{ Name = "opcode-sense-room"; Rule = "the replayed refusal's sense written past its room";
       Edits = @(, @("    n = (room < UAS_INVALID_CDB_SENSE) ? room : UAS_INVALID_CDB_SENSE;", "    n = (room < 8) ? room : 8;")) },
    @{ Name = "fast-before-abort"; Rule = "a command started before the answered abort sent to the faster reset";
       Edits = @(, @("    if (startedAt - abortAt > 0x7FFFFFFFUL) {", "    if (0) {")) },
    @{ Name = "fast-progress"; Rule = "the faster reset taken after a command ended GOOD";
       Edits = @(, @("    if (!fast || !armed || progress) {", "    if (!fast || !armed) {")) },
    @{ Name = "final-age"; Rule = "the device reset held one tick longer after the final IU";
       Edits = @(, @("(finalAge >= UAS_FINAL_TIMEOUT_AGE)", "(finalAge > UAS_FINAL_TIMEOUT_AGE)")) },
    @{ Name = "giveup-late"; Rule = "the drive given up only after a fourth reset";
       Edits = @(, @("    return (resets >= UAS_FINAL_RESET_LIMIT) ? 1UL : 0UL;", "    return (resets > UAS_FINAL_RESET_LIMIT) ? 1UL : 0UL;")) },
    @{ Name = "delivered-empty"; Rule = "a transfer with no byte taken for data delivered";
       Edits = @(, @("    return (ok && bytes != 0) ? 1UL : 0UL;", "    return ok ? 1UL : 0UL;")) },
    @{ Name = "count-wraps"; Rule = "the reset count let wrap to 0";
       Edits = @(, @("    if ((dirs & UAS_FINAL_DIR_IN) != 0 && counts[0] != 0xFFFFFFFFUL) {", "    if ((dirs & UAS_FINAL_DIR_IN) != 0) {")) },
    @{ Name = "clear-both"; Rule = "data delivered in one direction clearing the other's count";
       Edits = @(, @("    if ((dir & UAS_FINAL_DIR_IN) != 0) {$NL        counts[0] = 0;", "    if ((dir & UAS_FINAL_DIR_IN) != 0) {$NL        counts[0] = 0;$NL        counts[1] = 0;")) },
    @{ Name = "due-in-only"; Rule = "the data-out count not asked";
       Edits = @(, @("    if ((dirs & UAS_FINAL_DIR_OUT) != 0 && UasFinalGiveUpDue(counts[1])) {", "    if (0) {")) },
    @{ Name = "cancel-wait-late"; Rule = "the final IU's cancel wait a second longer";
       Edits = @(, @("            waited >= UAS_FAST_CANCEL_WAIT) ? 1UL : 0UL;", "            waited > UAS_FAST_CANCEL_WAIT) ? 1UL : 0UL;")) },
    @{ Name = "owe-ask-recovering"; Rule = "a cancel made during a recovery asking for another";
       Edits = @(, @("    return recovering ? UAS_SO_OWE : (UAS_SO_OWE | UAS_SO_ASK);", "    return UAS_SO_OWE | UAS_SO_ASK;")) },
    @{ Name = "proof-quarantine"; Rule = "a tag in quarantine not sending the stream recovery to the reset";
       Edits = @(, @("    if (active != 0 || tmf != 0 || quarantined != 0 || tmfFailed != 0) {", "    if (active != 0 || tmf != 0 || tmfFailed != 0) {")) },
    @{ Name = "proof-waits-forever"; Rule = "the proof's wait not ended by its budget";
       Edits = @(, @("        return budgetGone ? UAS_SP_RESET : UAS_SP_WAIT;", "        return UAS_SP_WAIT;")) },
    @{ Name = "phase-fifth-attention"; Rule = "a fifth UNIT ATTENTION read past";
       Edits = @(, @("(tries < UAS_RP_TRIES) ? UAS_RP_AGAIN", "(tries <= UAS_RP_TRIES) ? UAS_RP_AGAIN")) },
    @{ Name = "phase-resource-again"; Rule = "a second allocation failure tried again";
       Edits = @(, @("(resourceFails < UAS_RP_RESOURCE_TRIES) ? UAS_RP_RETRY", "(resourceFails <= UAS_RP_RESOURCE_TRIES) ? UAS_RP_RETRY")) },
    @{ Name = "contract-partial"; Rule = "acknowledgments that disagree taken for a contract device";
       Edits = @(, @("    return (acked == n) ? UAS_SC_CONTRACT : UAS_SC_FAULT;", "    return UAS_SC_CONTRACT;")) },
    @{ Name = "barrier-ended"; Rule = "a dead device's queue held at the barrier";
       Edits = @(, @("    return (streamOwed && !ended) ? 1UL : 0UL;", "    return streamOwed ? 1UL : 0UL;")) },
    @{ Name = "barrier-phase"; Rule = "the recovery's own command phase held at its barrier";
       Edits = @(, @("    if (phase) {", "    if (0) {")) }
)

# Each engine mutant's run is bounded twice: the suite ends itself past a
# limit of the host's services called (tests\host\rdcuclfh.c,
# ClFhCallLimit, exit 3), and the run is stopped after these seconds and
# counted caught; a run that cannot be stopped fails this script by name.
$EngineRunLimit = 60
# Each engine mutant: rdcuasxp.c with one rule broken, caught by rdcuastx.
# When an edit removes a helper's only call, sizeof keeps a reference
# without running the helper or changing the planted fault.
$EngineMutants = @(
    @{ Name = "gone-refusal-no-wake"; Rule = "a refused submit reporting removal relies on a slot fault for recovery";
       Edits = @(, @("    if (st == RDCUCL_E_GONE) {$NL        u->Gone = TRUE;$NL        a.Recover = TRUE;", "    if (st == RDCUCL_E_GONE) {$NL        u->Gone = TRUE;")) },
    @{ Name = "gone-cancel-no-wake"; Rule = "a cancelled transfer reporting removal relies on a slot fault for recovery";
       Edits = @(, @("    if (xx->Status == RDCUCL_E_GONE) {$NL        u->Gone = TRUE;$NL        a.Recover = TRUE;", "    if (xx->Status == RDCUCL_E_GONE) {$NL        u->Gone = TRUE;")) },
    @{ Name = "gone-seal-no-wake"; Rule = "the seal blocks removal recovery";
       Edits = @(, @("u->RecoveryQueued || (u->Sealed && !u->Gone)", "u->RecoveryQueued || (u->Sealed)")) },
    @{ Name = "gone-no-abort"; Rule = "removal recovery leaves active slots to detach";
       Edits = @(, @("           reach Detach. The lower edge still owns any busy transfers. */$NL        uasAbortAll(u, RDCUUAS_SRB_NO_DEVICE, TRUE);", "           reach Detach. The lower edge still owns any busy transfers. */")) },

    @{ Name = "command-cap"; Rule = "the engine bounds the lower edge's answer at 2 MiB";
       Edits = @(, @("value <= RDCUUAS_COMMAND_MAX ? value : RDCUUAS_COMMAND_MAX", "value")) },

    @{ Name = "quarantine-freed"; Rule = "a quarantined command's tag given back at its finish";
       Edits = @(, @("    if (slot->Quarantine || slot->Kept) {$NL        u->Quarantined |= 1UL << (slot->Tag - 1);$NL    } else {$NL        (void)UasTagFree(&u->Tags, slot->Tag);$NL    }$NL    if (u->Active != 0) {", "    (void)UasTagFree(&u->Tags, slot->Tag);$NL    if (u->Active != 0) {")) },
    @{ Name = "tmf-unanswered-freed"; Rule = "an unanswered task management function's tag not held";
       Edits = @(, @("    slot->Quarantine = (BOOLEAN)!answered;", "    slot->Quarantine = FALSE;")) },
    @{ Name = "answer-from-wait"; Rule = "a function's answer not read from its slot";
       Edits = @(, @("    answered = (BOOLEAN)(slot->State == UAS_SLOT_FINAL && !slot->Failed);", "    answered = FALSE;")) },
    @{ Name = "data-not-cancelled"; Rule = "the data transfer left out after a SENSE that is not GOOD";
       Edits = @(, @("        if (iu.Status != UAS_SCSI_GOOD) {$NL            uasActCancel(a, &target->Xfer[UAS_XFER_DATA]);", "        if (0) {$NL            uasActCancel(a, &target->Xfer[UAS_XFER_DATA]);")) },
    @{ Name = "refusal-ignored"; Rule = "a refused submit not taken as its transfer's failed end";
       Edits = @(, @("        if (st != RDCUCL_OK) {$NL            uasXferRefused(u, x, st);", "        if (0) {$NL            uasXferRefused(u, x, st);")) },
    @{ Name = "shared-not-reposted"; Rule = "the shared status read not posted again while a command waits";
       Edits = @(, @("    if (x->Kind == UAS_XFER_STATUS && !u->Gone && slot == NULL &&$NL        uasNeedShared(u)) {", "    if (0) {")) },
    @{ Name = "timeout-ignored"; Rule = "a command's timeout not aged by the tick";
       Edits = @(, @("        slot->TimeLeft -= (LONG)aged;", "        ;")) },
    @{ Name = "final-held-ignored"; Rule = "a timeout past the final IU not held for its data";
       Edits = @(, @("            if (final == UAS_FINAL_TIMEOUT_WAIT) {", "            if (0) {")) },
    @{ Name = "tmf-kept-freed"; Rule = "a task management function's tag given back though its IU's transfer was kept";
       Edits = @(, @("        if (slot->Aborted) {$NL            if (slot->Quarantine || slot->Kept) {", "        if (slot->Aborted) {$NL            if (slot->Quarantine) {")) },
    @{ Name = "aged-by-run"; Rule = "a command's timeout aged by the instance's time, not its own";
       Edits = @(, @("        aged = (now - slot->AgedMs) / UAS_TICK_MS;", "        aged = elapsed;")) },
    @{ Name = "final-age-by-count"; Rule = "the final IU's age taken from the instance's count of runs";
       Edits = @(, @("                (now - slot->FinalMs) / UAS_TICK_MS);", "                u->Seconds - slot->FinalAt);")) },
    @{ Name = "lun-reset-not-ending"; Rule = "an answered LOGICAL UNIT RESET not ending the unit's commands";
       Edits = @(, @("        uasEndLun(u, lun, RDCUUAS_SRB_BUS_RESET, FALSE);", "        ;")) },
    @{ Name = "icmd-cancel-answer-taken"; Rule = "an internal command answered in the look its wait was cancelled taken";
       Edits = @(, @("    if (wait == RDCUCL_WAIT_CANCELLED) {$NL        if (RDCUUAS_SRB_STATUS(req->SrbStatus) != RDCUUAS_SRB_KEPT) {", "    if (0) {$NL        if (RDCUUAS_SRB_STATUS(req->SrbStatus) != RDCUUAS_SRB_KEPT) {")) },
    @{ Name = "icmd-cancel-as-timeout"; Rule = "an internal command whose wait was cancelled answered as timed out";
       Edits = @(, @("        return (wait == RDCUCL_WAIT_CANCELLED) ? RDCUCL_E_CANCELLED$NL                                               : RDCUCL_E_TIMEOUT;", "        return RDCUCL_E_TIMEOUT;")) },
    @{ Name = "luns-cancel-retried"; Rule = "REPORT LUNS tried again after its wait was cancelled";
       Edits = @(, @("            st == RDCUCL_E_KEPT || st == RDCUCL_E_CANCELLED) {", "            st == RDCUCL_E_KEPT) {")) },
    @{ Name = "inquiry-cancel-retried"; Rule = "INQUIRY tried again after its wait was cancelled";
       Edits = @(, @("            status == RDCUCL_E_KEPT || status == RDCUCL_E_CANCELLED) {", "            status == RDCUCL_E_KEPT) {")) },
    @{ Name = "tmf-cancel-ignored"; Rule = "a task management function whose wait was cancelled taken as unanswered";
       Edits = @(, @("    if (wait == RDCUCL_WAIT_CANCELLED) {$NL        u->Stopping = TRUE;$NL        code = UAS_RC_TMF_CANCELLED;", "    if (0) {$NL        u->Stopping = TRUE;$NL        code = UAS_RC_TMF_CANCELLED;")) },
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
       Edits = @(, @("        if ((so & UAS_SO_OWE) != 0) {", "        if (0) {")) },
    @{ Name = "barrier-not-owed"; Rule = "the pump not stopped while the stream recovery is owed";
       Edits = @(, @("            UasPumpBarrier(u->Recovering, u->StreamOwed,$NL                           (ULONG)u->RecoveryCommands,", "            UasPumpBarrier(u->Recovering, 0,$NL                           (ULONG)u->RecoveryCommands,")) },
    @{ Name = "proof-skipped"; Rule = "the gated pipes reset with nothing proven idle";
       Edits = @(, @("        gated = 0;$NL        if (verdict == UAS_SP_RECYCLE) {", "        gated = 0;$NL        verdict = UAS_SP_RECYCLE;$NL        if (verdict == UAS_SP_RECYCLE) {")) },
    @{ Name = "gated-not-reset"; Rule = "a gated pipe left held, the barrier dropped";
       Edits = @(, @("            if (uasResetPipe(u, which) != RDCUCL_OK) {", "            if ((void)sizeof(&uasResetPipe), 0) {")) },
    @{ Name = "proof-cancels-unread"; Rule = "the proof not waiting for the cancelled transfers";
       Edits = @(, @("            if (x->CancelRefs != 0 || (x->Cancelling && x->Busy)) {$NL                back = 0;", "            if (0) {$NL                back = 0;")) },
    @{ Name = "status-not-on-stream"; Rule = "a streamed status read posted on no stream";
       Edits = @(, @("        uasXferBuild(x, u->Pipe[UAS_PIPE_STATUS - 1], slot->Stat,$NL                     UAS_STATUS_BUFFER, TRUE);$NL        x->X.StreamId = slot->Tag;", "        uasXferBuild(x, u->Pipe[UAS_PIPE_STATUS - 1], slot->Stat,$NL                     UAS_STATUS_BUFFER, TRUE);")) },
    @{ Name = "data-not-with-command"; Rule = "a streamed command's data transfer not posted with it";
       Edits = @(, @("            if (u->Streamed) {$NL                uasPostData(u, slot, &a);", "            if (0) {$NL                uasPostData(u, slot, &a);")) },
    @{ Name = "stream-status-not-reposted"; Rule = "a streamed status read not posted again after a READY";
       Edits = @(, @("        u->Streamed && slot->State == UAS_SLOT_ACTIVE && !slot->Failed &&", "        0 && slot->State == UAS_SLOT_ACTIVE && !slot->Failed &&")) },
    @{ Name = "tmf-failed-ignored"; Rule = "a function answered but not a success taken as proof of an ended task";
       Edits = @(, @("        u->StreamTmfFailed = TRUE;", "        ;")) },
    @{ Name = "streams-undeclared"; Rule = "the streams opened without the declaration";
       Edits = @(, @("                           RDCUCL_STREAMS_CLIENT_RECOVERS, &answer);", "                           0, &answer);")) },
    @{ Name = "grant-ignored"; Rule = "tags beyond the streams granted";
       Edits = @(, @("        UasTagInit(&u->Tags, u->Granted);", "        UasTagInit(&u->Tags, UAS_MAX_TAGS);")) },
    @{ Name = "too-few-streams-taken"; Rule = "a device with fewer than 2 streams attached";
       Edits = @(, @("    if (wanted < 2) {$NL        return RDCUCL_E_NOT_SUPPLIED;", "    if (wanted < 1) {$NL        return RDCUCL_E_NOT_SUPPLIED;")) },
    @{ Name = "attach-recovery-skipped"; Rule = "a stream recovery owed inside Attach left to a pass of Work";
       Edits = @(, @("    owed = (BOOLEAN)(u->StreamOwed && !u->Recovering);", "    owed = FALSE;")) },
    @{ Name = "proof-sleep-cancel-ignored"; Rule = "the proof polling on after its sleep was cancelled";
       Edits = @(, @("            if (RdcuClSleep(u->Host, UAS_STREAM_POLL_MS) ==$NL                RDCUCL_WAIT_CANCELLED) {", "            if (RdcuClSleep(u->Host, UAS_STREAM_POLL_MS) ==$NL                99UL) {")) },
    @{ Name = "quarantine-not-released"; Rule = "the quarantine kept after a successful port reset";
       Edits = @(, @("        uasReleaseQuarantine(u);$NL        u->StreamOwed = FALSE;", "        u->StreamOwed = FALSE;")) },
    @{ Name = "restore-ack-ignored"; Rule = "a restore whose acknowledgment differs from the start's taken";
       Edits = @(, @("            (u->StreamContract ? UAS_SC_CONTRACT : UAS_SC_LEGACY)) {", "            UasStreamsContract(acked, UAS_SG_PIPES)) {")) },
    @{ Name = "phase-skipped"; Rule = "no recovery phase after the port reset of a contract device";
       Edits = @(, @("    if (contract && !uasRecoveryPhase(u)) {", "    if ((void)sizeof(&uasRecoveryPhase), 0) {")) },
    @{ Name = "phase-failure-ignored"; Rule = "a recovery phase with no device answer taken for a device back";
       Edits = @(, @("    if (contract && !uasRecoveryPhase(u)) {", "    if (contract && !uasRecoveryPhase(u) && 0) {")) },
    @{ Name = "phase-attention-other"; Rule = "a UNIT ATTENTION in the recovery phase not read past";
       Edits = @(, @("                answer = UAS_RP_A_ATTENTION;", "                answer = UAS_RP_A_OTHER;")) },
    @{ Name = "cycle-not-owed"; Rule = "a failed port reset owing no cycle";
       Edits = @(, @("        u->CycleOwed = (BOOLEAN)(u->Started && !u->Gone);", "        u->CycleOwed = FALSE;")) },
    @{ Name = "cycle-nomem-dropped"; Rule = "a cycle refused for want of resources not owed again";
       Edits = @(, @("    if (st == RDCUCL_E_NOMEM) {$NL        return;$NL    }", "    if (0) {$NL        return;$NL    }")) },
    @{ Name = "cycle-not-asked-by-tick"; Rule = "a cycle owed not asked again by the tick";
       Edits = @(, @("    if (expired || u->CycleOwed) {", "    if (expired) {")) },
    @{ Name = "peer-begin-ends-nothing"; Rule = "a peer function's reset not ending the commands in its begin entry";
       Edits = @(, @("    if (!own) {$NL        for (t = 1; t <= UAS_MAX_TAGS; t++) {", "    if (0) {$NL        for (t = 1; t <= UAS_MAX_TAGS; t++) {")) },
    @{ Name = "reset-in-attach"; Rule = "a device reset asked inside Attach";
       Edits = @(, @("    attaching = u->Attaching;", "    attaching = FALSE;")) },
    @{ Name = "giveup-skipped"; Rule = "no give-up before a device reset";
       Edits = @(, @("            if (uasGiveUp(u)) {", "            if (0) {")) },
    @{ Name = "close-not-inline"; Rule = "a closing unit's commands ended with no answer of the device's";
       Edits = @(, @("    reach = (BOOLEAN)(turn && live && u->Started", "    reach = (BOOLEAN)(0 && turn && live && u->Started")) },
    @{ Name = "close-not-waiting"; Rule = "the close returning before its unit's requests have completed";
       Edits = @(, @("        if (idle) {$NL            break;$NL        }", "        if (1) {$NL            break;$NL        }")) },
    @{ Name = "closed-admits"; Rule = "a closed unit admitting requests";
       Edits = @(, @("    admitted = (BOOLEAN)(uasAdmit(u) && u->LunOpen[i]);", "    admitted = uasAdmit(u);")) },
    @{ Name = "reset-request-as-lun"; Rule = "a reset of the device asked by the host taken as a reset of its unit";
       Edits = @(, @("    } else if (ctl->Core[3] == (PVOID)&uasAskResetDevice) {", "    } else if (0) {")) },
    @{ Name = "count-not-dropped"; Rule = "a unit's request count not dropped at its completion";
       Edits = @(, @("        if (u->LunRequests[i] != 0) {$NL            u->LunRequests[i]--;$NL        }", "        if (0) {$NL            u->LunRequests[i]--;$NL        }")) },
    @{ Name = "hold-ignored"; Rule = "a held unit's request started";
       Edits = @(, @("                 !u->LunHeld[uasLunIndex(u, req->Lun)] ||", "                 1 ||")) },
    @{ Name = "past-hold-held"; Rule = "a request past the hold held with the rest";
       Edits = @(, @("                 (req->Flags & RDCUUAS_RF_PAST_HOLD) != 0)) {", "                 0)) {")) },
    @{ Name = "head-only"; Rule = "the pump taking only the head of the queue, so a held request blocks the rest";
       Edits = @(, @("                break;$NL            }$NL        }$NL        if (req == NULL) {", "                break;$NL            }$NL            req = NULL;$NL            break;$NL        }$NL        if (req == NULL) {")) },
    @{ Name = "release-not-pumped"; Rule = "a release that starts nothing";
       Edits = @(, @("    if (st == RDCUCL_OK) {$NL        uasPump(u);", "    if (0) {$NL        uasPump(u);")) },
    @{ Name = "close-keeps-hold"; Rule = "a unit's hold left standing after its close";
       Edits = @(, @("    u->LunHeld[i] = FALSE;$NL    RdcuClUnlock(u->Host, tok);", "    RdcuClUnlock(u->Host, tok);")) },
    @{ Name = "sleep-hold-ignored"; Rule = "a host's request started during a Suspend's hold";
       Edits = @(, @("            if ((!u->Holding || req->Core[1] != NULL) &&", "            if ((1) &&")) },
    @{ Name = "seal-not-set"; Rule = "QUIET answered with no seal";
       Edits = @(, @("        u->Sealed = TRUE;$NL        answer = RDCUCL_SUSPEND_QUIET;", "        answer = RDCUCL_SUSPEND_QUIET;")) },
    @{ Name = "work-past-seal"; Rule = "a pass of Work run while the seal stands";
       Edits = @(, @("        } else if (u->Sealed) {", "        } else if (0) {")) },
    @{ Name = "drain-no-recovery"; Rule = "a recovery owed during the drain not run inside Suspend";
       Edits = @(, @("        if (run) {$NL            uasRecover(u, &deadline);", "        if (0) {$NL            uasRecover(u, &deadline);")) },
    @{ Name = "quiet-unproven"; Rule = "QUIET answered with the drain not ended";
       Edits = @(, @("    if (ok && uasRunning(u) && uasQuiescentLocked(u)) {", "    if (uasRunning(u)) {")) },
    @{ Name = "keep-when-stacked"; Rule = "KEEP answered by a stacked Suspend";
       Edits = @(, @("    declare = (BOOLEAN)(ok && !stacked);", "    declare = ok;")) },
    @{ Name = "id-read-when-stacked"; Rule = "a stacked Suspend reading the identities again";
       Edits = @(, @("        if (!stacked) {$NL            uasReadId(", "        if (1) {$NL            uasReadId(")) },
    @{ Name = "keep-unmatchable"; Rule = "KEEP answered for a unit whose identity no check could pass";
       Edits = @(, @("            declare = FALSE;$NL        }$NL        UasZero(cdb, sizeof(cdb));", "        }$NL        UasZero(cdb, sizeof(cdb));")) },
    @{ Name = "refusal-as-failure"; Rule = "a flush refused with CHECK CONDITION taken as a failed one";
       Edits = @(, @("        } else if (status == RDCUCL_E_IO &&$NL                   scsi == UAS_SCSI_CHECK_CONDITION) {", "        } else if (0) {")) },
    @{ Name = "kept-not-checked"; Rule = "KEPT released with no identity read";
       Edits = @(, @("            pass = uasMediumCheck(u, &deadline);", "            pass = TRUE;")) },
    @{ Name = "lost-released"; Rule = "LOST, or an unknown hint, released as SAME";
       Edits = @(, @("        } else {$NL            pass = FALSE;$NL        }", "        } else {$NL            pass = TRUE;$NL        }")) },
    @{ Name = "lost-commands-left"; Rule = "commands in flight left running when Resume ends the instance";
       Edits = @(, @("            uasAbortAll(u, RDCUUAS_SRB_NO_DEVICE, TRUE);$NL            uasCycleOwed(u);", "            uasCycleOwed(u);")) },
    @{ Name = "close-no-turn"; Rule = "the close of a unit reaching the device beside a pass of Work";
       Edits = @(, @("    turn = uasTurnTake(u);", "    turn = TRUE;")) },
    @{ Name = "work-no-turn"; Rule = "a pass of Work run beside the close of a unit";
       Edits = @(, @("    if (uasTurnTake(u)) {$NL        uasRecover(u, NULL);", "    if (1) {$NL        uasRecover(u, NULL);")) },
    @{ Name = "turn-kept"; Rule = "the turn not given back by Work";
       Edits = @(, @("        uasRecover(u, NULL);$NL        uasTurnGive(u);", "        uasRecover(u, NULL);")) },
    @{ Name = "lost-no-cycle"; Rule = "no cycle owed when Resume ends the instance";
       Edits = @(, @("            u->CycleOwed = (BOOLEAN)(u->Started && !u->Stopping && !u->Gone);$NL            queue = uasWantRecovery(u);", "            queue = uasWantRecovery(u);")) },
    @{ Name = "drain-recovery-unbounded"; Rule = "a recovery action begun inside Suspend after its 30 s have run out";
       Edits = @(, @("        } else if (deadline != NULL && uasDeadlineLeft(deadline) == 0) {", "        } else if (0) {")) },
    @{ Name = "escalation-unbounded"; Rule = "an escalation begun inside Suspend after its 30 s have run out";
       Edits = @(, @("    return (BOOLEAN)(u->Bound == NULL || uasDeadlineLeft(u->Bound) != 0);", "    return TRUE;")) },
    @{ Name = "proof-past-reset"; Rule = "QUIET proven while a reset of the device runs";
       Edits = @(, @("    if (u->InReset ||$NL", "    if (")) },
    @{ Name = "restore-past-seal"; Rule = "a peer function's reset restored while the seal stands";
       Edits = @(, @("    if (sealed) {$NL        return RDCUCL_E_NOT_SUPPLIED;", "    if (0) {$NL        return RDCUCL_E_NOT_SUPPLIED;")) },
    @{ Name = "stream-proof-unbounded"; Rule = "the stream recovery's proof polled inside Suspend after its 30 s have run out";
       Edits = @(, @("            if (!uasBoundLeft(u)) {$NL                /* A Suspend's time run out: the recovery stays owed. */", "            if (0) {$NL                /* A Suspend's time run out: the recovery stays owed. */")) },
    @{ Name = "failed-reset-ungated"; Rule = "a gated pipe whose reset failed no longer gated";
       Edits = @(, @("                   them for the next before the barrier drops. */$NL                tok = RdcuClLock(u->Host);$NL                u->StreamGated |= gated & ~((1UL << which) - 1UL);$NL", "                   them for the next before the barrier drops. */$NL                tok = RdcuClLock(u->Host);$NL")) },
    @{ Name = "settings-not-read"; Rule = "a drive's settings not read at Attach";
       Edits = @(, @("    uasReadNoAta(u);", "    ;")) },
    @{ Name = "settings-no-table"; Rule = "no settings in the class table";
       Edits = @(, @("    uasSettings,$NL    UAS_SETTINGS,", "    NULL,$NL    0,")) },
    @{ Name = "noata-ignored"; Rule = "ATA PASS-THROUGH sent to a drive set to have it answered";
       Edits = @(, @("        if (uasNoAta(u, req)) {", "        if ((void)sizeof(&uasNoAta), 0) {")) },
    @{ Name = "local-in-submit"; Rule = "a request answered with no device contact completed inside the submit";
       Edits = @(, @("    if (local != NULL) {$NL        RdcuClWakeWork(u->Host);", "    if (local != NULL) {$NL        uasLocalDone(u);")) },
    @{ Name = "local-no-wake"; Rule = "no pass of Work asked for a request answered with no device contact";
       Edits = @(, @("    if (local != NULL) {$NL        RdcuClWakeWork(u->Host);", "    if (local != NULL) {")) },
    @{ Name = "local-sense-unasked"; Rule = "sense given to a request that asked for none";
       Edits = @(, @("        (req->Flags & RDCUUAS_RF_NO_SENSE) == 0) {$NL        req->SenseLength = replay", "        1) {$NL        req->SenseLength = replay")) },
    @{ Name = "replay-ignored"; Rule = "a drive's own refusal of ATA PASS-THROUGH not replayed";
       Edits = @(, @("        } else if (uasAtaReplay(u, i, req)) {", "        } else if ((void)sizeof(&uasAtaReplay), 0) {")) },
    @{ Name = "replay-as-noata"; Rule = "a replayed refusal answered as the setting's";
       Edits = @(, @("        uasSrbNoAta(u, req, (BOOLEAN)(req->Core[2] == (PVOID)&uasLocalReplay));", "        uasSrbNoAta(u, req, FALSE);")) },
    @{ Name = "refusal-not-recorded"; Rule = "a drive's refusal of ATA PASS-THROUGH not recorded";
       Edits = @(, @("            u->AtaRefused[i] |= refused;", "            ;")) },
    @{ Name = "refusal-other-unit"; Rule = "a drive's refusal recorded for another unit";
       Edits = @(, @("        i = uasLunIndex(u, target->Lun);", "        i = 0;")) },
    @{ Name = "refusal-kept-at-open"; Rule = "a unit's recorded refusals kept when it is opened again";
       Edits = @(, @("        u->AtaRefused[i] = 0;", "        ;")) },
    @{ Name = "local-left-at-close"; Rule = "a request answered with no device contact left by the close of its unit";
       Edits = @(, @("        if (req->Lun == lun) {$NL            (void)uasQueueTake(&u->LHead, &u->LTail, req);", "        if (0) {$NL            (void)uasQueueTake(&u->LHead, &u->LTail, req);")) },
    @{ Name = "local-left-at-detach"; Rule = "a request answered with no device contact left by the detach";
       Edits = @(, @("            req = u->LHead;$NL            if (req != NULL) {", "            req = NULL;$NL            if (req != NULL) {")) },
    @{ Name = "fast-not-armed"; Rule = "an answered ABORT TASK not arming the faster reset";
       Edits = @(, @("        if (u->FastReset) {$NL            u->FastArmed = TRUE;", "        if (0) {$NL            u->FastArmed = TRUE;")) },
    @{ Name = "fast-due-ignored"; Rule = "a timeout the faster reset takes sent to ABORT TASK";
       Edits = @(, @("            if (uasFastDue(u, slot)) {", "            if ((void)sizeof(&uasFastDue), 0) {")) },
    @{ Name = "fast-kept-after-reset"; Rule = "the faster reset left armed after a reset of the device";
       Edits = @(, @("after a peer's reset too. */$NL        u->FastArmed = FALSE;", "after a peer's reset too. */")) },
    @{ Name = "fast-progress-ignored"; Rule = "a command ended GOOD not taken as progress";
       Edits = @(, @("        u->FastProgress = TRUE;", "        ;")) },
    @{ Name = "fast-cancel-ignored"; Rule = "the final IU's wait for its data cancel not counted";
       Edits = @(, @("        if (u->FastReset && slot->State == UAS_SLOT_FINAL &&", "        if (0 && slot->State == UAS_SLOT_FINAL &&")) },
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
       Edits = @(, @("            uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_TIMEOUT, 0,$NL                        slot->ScsiStatus, NULL, 0);$NL", "")) },
    @{ Name = "fail-cancelwait-unnoted"; Rule = "the faster reset at the data cancel's wait not noted";
       Edits = @(, @("                uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_FAST_RESET, 0,$NL                            slot->ScsiStatus, NULL, 0);$NL                slot->Failed = TRUE;", "                slot->Failed = TRUE;")) },
    @{ Name = "fail-fastdue-unnoted"; Rule = "the faster reset at the recovery not noted";
       Edits = @(, @("        uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_FAST_RESET, 0,$NL                    slot->ScsiStatus, NULL, 0);$NL        u->FastArmed = FALSE;", "        u->FastArmed = FALSE;")) },
    @{ Name = "fail-final-unnoted"; Rule = "a final timeout's reset not noted";
       Edits = @(, @("                uasFailNote(u, slot, slot->Request, RDCUUAS_FAIL_E_FINAL_TIMEOUT,$NL                            0, slot->ScsiStatus, NULL, 0);$NL", "")) },
    @{ Name = "fail-giveup-unnoted"; Rule = "the give-up not noted";
       Edits = @(, @("    uasFailNote(u, first, first->Request, RDCUUAS_FAIL_E_GIVEN_UP, 0,$NL                first->ScsiStatus, NULL, 0);$NL", "")) },
    @{ Name = "fail-local-unnoted"; Rule = "an answer with no device contact not noted";
       Edits = @(, @("            uasFailNoteLocal(u, req, (BOOLEAN)(local == &uasLocalReplay));$NL", "")) },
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
       Edits = @(, @("            uasTeleCount(u, slot);$NL", "")) },
    @{ Name = "tele-data-all"; Rule = "a command without a data phase counted as a data command";
       Edits = @(, @("    if (!slot->NeedsData) {$NL        return;$NL    }$NL    u->DataCommands++;", "    u->DataCommands++;")) },
    @{ Name = "high-1024-opened"; Rule = "a bulk pipe above 512 bytes at High Speed attached";
       Edits = @(, @("        if (info.Speed == RDCUCL_SPEED_HIGH &&", "        if (info.Speed == 99UL &&")) },
    @{ Name = "high-512-refused"; Rule = "a 512-byte bulk pipe at High Speed refused";
       Edits = @(, @("& 0x7FFUL) > 512)) {", "& 0x7FFUL) >= 512)) {")) },
    @{ Name = "high-type-wrong"; Rule = "the High Speed check reading the wrong endpoint type";
       Edits = @(, @("        if (info.Speed == RDCUCL_SPEED_HIGH &&$NL            ((u->Ep[id][3] & 3U) == 2U) &&", "        if (info.Speed == RDCUCL_SPEED_HIGH &&$NL            ((u->Ep[id][3] & 3U) == 9U) &&")) }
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
            $stamp = Get-TestStamp "cl.exe" $srcs $inc "-nologo -W3 $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { & cl.exe -nologo -W3 @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); & cl.exe -nologo -W3 @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log }; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            $stamp = Get-TestStamp "wcl386.exe" $srcs $inc "-zq -w3 -bt=nt $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { & wcl386.exe -zq -w3 -bt=nt @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
        }
        $ErrorActionPreference = $old
        $script:Warn = @(Get-Content -LiteralPath $log | Where-Object { $_ -match "warning|Warning!" })
        # The stamp, written only when this build made the image. An image this
        # build did not make (a failed build that could not replace an older
        # one) is a failed build.
        if (-not $reuse) { Set-TestStamp $exe $stamp $since $built $log -Hold }
        if (-not $reuse -and -not (Test-TestBuilt $exe $since $built)) {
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
# src\class\uas); the headers from src\class\uas.
function Build-Decisions {
    param([string]$C, [string]$Dir, [string]$DcDir)
    return Build-Test $C $Dir "rdcuastd" @("$Root\tests\host\rdcuastd.c", "$DcDir\rdcuasdc.c", "$Root\src\class\uas\rdcuasiu.c") `
        @("$Root\src\class\uas", "$Root\src\include", "$Root\tests\host")
}

# The engine's suite, rdcuasxp.c taken from the folder given (a mutant's,
# or src\class\uas).
function Build-Engine {
    param([string]$C, [string]$Dir, [string]$XpDir)
    # rdcuasxt includes the engine from XpDir and exposes a host-only entry.
    return Build-Test $C $Dir "rdcuastx" @("$Root\tests\host\rdcuastx.c", "$Root\tests\host\rdcuasfk.c",
        "$Root\tests\host\rdcuclfl.c", "$Root\tests\host\rdcuclfh.c", "$Root\tests\host\rdcuclfw.c",
        "$Root\tests\host\rdcuclfb.c", "$Root\tests\host\rdcuasxt.c", "$Root\src\class\uas\rdcuasdc.c",
        "$Root\src\class\uas\rdcuasiu.c", "$Root\src\adapt\rdcuclwm.c") `
        @("$XpDir", "$Root\src\class\uas", "$Root\src\include", "$Root\tests\host")
}

# Runs the engine's mutants: each written from rdcuasxp.c, built with
# rdcuastx in its own folder, and run; each must fail.
function Run-EngineMutants {
    param([string]$C, [string]$Dir)
    # Each copy's verdict: "caught" ("caught, not stopped" for one whose run
    # outlived the bound and could not be stopped), else what went wrong
    # (altpar.ps1).
    $verdicts = Invoke-AlteredCopies -Items $EngineMutants -Jobs $AltJobs -WorkDir (Join-Path $Dir "altpar-engine") -Body {
        param($mu)
        $stuck = $false
        $t = $engineSource
        $applies = $true
        foreach ($e in $mu.Edits) {
            $at = $t.IndexOf($e[0], [System.StringComparison]::Ordinal)
            if ($at -lt 0) { $applies = $false; break }
            $t = $t.Substring(0, $at) + $e[1] + $t.Substring($at + $e[0].Length)
        }
        if (-not $applies) {
            Write-Host ("{0} engine mutant {1}: its fragment is not in rdcuasxp.c" -f $C, $mu.Name)
            return "not applied"
        }
        $mdir = Join-Path $Dir ("engine-mutant-" + $mu.Name)
        New-Item -ItemType Directory -Force -Path $mdir | Out-Null
        [System.IO.File]::WriteAllText((Join-Path $mdir "rdcuasxp.c"), $t, (New-Object System.Text.ASCIIEncoding))
        $mexe = Build-Engine $C $mdir $mdir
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
        Write-Host ("{0} engine mutant {1}: caught, exit {2}, {3}" -f $C, $mu.Name, $mrc, $summary)
        if ($stuck) { return "caught, not stopped" }
        return "caught"
    }
    $caught = @($verdicts | Where-Object { $_ -like "caught*" }).Count
    if (@($verdicts | Where-Object { $_ -eq "caught" }).Count -ne $EngineMutants.Count) { $script:bad = $true }
    Write-Host ("{0} engine mutants: {1} of {2} caught" -f $C, $caught, $EngineMutants.Count)
}

$bad = $false
$source = [System.IO.File]::ReadAllText((Join-Path $Root "src\class\uas\rdcuasdc.c"))
$engineSource = [System.IO.File]::ReadAllText((Join-Path $Root "src\class\uas\rdcuasxp.c"))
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
        $exe = Build-Test $c $dir "rdcuasti" @("$Root\tests\host\rdcuasti.c", "$Root\src\class\uas\rdcuasiu.c") `
            @("$Root\src\class\uas", "$Root\src\include", "$Root\tests\host")
        if ($exe -eq "") {
            Write-Host "$c rdcuasti: BUILD FAILED"
            $bad = $true
        } else {
            try { $outText = & $exe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $exe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} rdcuasti: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        $wexe = Build-Test $c $dir "rdcuastw" @("$Root\tests\host\rdcuastw.c", "$Root\src\class\uas\rdcuaswp.c",
                                                 "$Root\src\class\uas\rdcuasdc.c", "$Root\src\class\uas\rdcuasiu.c") `
            @("$Root\src\class\uas", "$Root\src\include", "$Root\tests\host")
        if ($wexe -eq "") {
            Write-Host "$c rdcuastw: BUILD FAILED"
            $bad = $true
        } else {
            try { $outText = & $wexe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $wexe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} rdcuastw: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        $dexe = Build-Decisions $c $dir "$Root\src\class\uas"
        if ($dexe -eq "") {
            Write-Host "$c rdcuastd: BUILD FAILED"
            $bad = $true
            continue
        }
        try { $outText = & $dexe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $dexe }
        $outText | ForEach-Object { Write-Host "   $_" }
        Write-Host ("{0} rdcuastd: exit {1}, {2} build warnings" -f $c, $rc, $script:Warn.Count)
        $script:Warn | ForEach-Object { Write-Host "   $_" }
        if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        $xexe = Build-Engine $c $dir "$Root\src\class\uas"
        if ($xexe -eq "") {
            Write-Host "$c rdcuastx: BUILD FAILED"
            $bad = $true
        } else {
            try { $outText = & $xexe 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $xexe }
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
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in rdcuasdc.c" -f $c, $mu.Name)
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
            try { $mout = @(& $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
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
if ($bad) { exit 1 }
exit 0
