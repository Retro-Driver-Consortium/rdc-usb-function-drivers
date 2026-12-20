# test-printer.ps1 - the host tests of the printer core (src\class\printer;
# design record 0040, sections 2 and 9; roadmap task 11.1) built and run with
# the project's compilers on the build host (Windows), as console programs
# with each compiler's own C library (a host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-printer.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild]
#       [-NoMutants] [-AlterJobs <n>] [-TimeoutSec <seconds, 600>]
#
# The tests: tests\host\rdcuprtp.c, made from usb-wdm-free's hosttest.c by the
# range map scripts\arrival-prn\prn-ranges.json, linked with
# src\class\printer\rdcuprco.c, the pure part; and tests\host\rdcuprte.c, the
# engine (rdcupren.c) over the fake lower edge bound to the fake host
# (rdcuclfl.c, rdcuclfb.c, rdcuclfh.c with its stacks rdcuclfw.c), with the
# pure part of the adapter over URBs (src\adapt\rdcuclau.c) for the SETUP
# packets the engine sends; and tests\host\rdcuprwt.c, the Windows 98 front
# end (rdcuprwd.c) over the small kernel tests\host\prnwdm with an engine and
# a WDM host of the test's, its races on real threads (tests\host\rdcuprrc.h),
# so every test is built with each compiler's multithreaded C library (-MT,
# -bm). Then the mutants: copies of rdcupren.c each with one rule broken,
# each built into rdcuprte, and copies of rdcuprwd.c, each built into
# rdcuprwt (record 0040, sections 9.6 and 10.2); each caught when it fails.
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
    [int]$TimeoutSec = 600,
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
& python (Join-Path $Root "tests\guests\printer\run_printer.py") --self-test
if ($LASTEXITCODE -ne 0) { exit 1 }
if ($Out -eq "") { $Out = Join-Path $Root "out\printer-test" }
$Out = Resolve-HostTestOut $Out

$Prn = "$Root\src\class\printer"
$TestDir = "$Root\tests\host"
$Tests = [ordered]@{
    "rdcuprtp" = @("$TestDir\rdcuprtp.c", "$Prn\rdcuprco.c")
    "rdcuprte" = @("$TestDir\rdcuprte.c", "$Prn\rdcupren.c", "$Prn\rdcuprco.c", "$Root\src\adapt\rdcuclau.c",
                   "$TestDir\rdcuclfh.c", "$TestDir\rdcuclfw.c", "$TestDir\rdcuclfb.c", "$TestDir\rdcuclfl.c")
    "rdcuprwt" = @("$TestDir\rdcuprwt.c", "$Prn\rdcuprwd.c", "$Prn\rdcuprco.c", "$Root\src\common\rdcuclut.c")
}
$Inc = @("$Prn", "$Root\src\include", "$Root\src\adapt", "$Root\src\include", "$TestDir")
# The front end's test reads the small kernel's wdm.h first, and the helpers.
$TestInc = @{ "rdcuprwt" = @("$TestDir\prnwdm") + $Inc + @("$Root\src\common") }

# Each mutant: a name, the rule it breaks, and its edits (fragment,
# replacement) of rdcupren.c (record 0040, section 9.6).
$NL = "`r`n"
$Mutants = @(
    @{ Name = 'alt-retry-none'; Rule = 'the transfer size not asked again at the stack''s default';
       Edits = @(, @('        if (st == RDCUCL_E_NOMEM || st == RDCUCL_E_GONE)', '        if (1)')) },
    @{ Name = 'alt-retry-memory'; Rule = 'asked again after a failure for memory';
       Edits = @(, @('        if (st == RDCUCL_E_NOMEM || st == RDCUCL_E_GONE)', '        if (st == RDCUCL_E_GONE)')) },
    @{ Name = 'size-default'; Rule = 'each pipe asked at the stack''s default first';
       Edits = @(, @('    size = SizeOf(dev, RDCUPR_XFER_WANT);', '    size = SizeOf(dev, RDCUPR_XFER_DEFAULT);')) },
    @{ Name = 'size-no-clamp'; Rule = 'RDCUCL_Q_MAX_TRANSFER not heeded';
       Edits = @(, @("    if (RdcuClDevQuery(dev, RDCUCL_Q_MAX_TRANSFER, &most) == RDCUCL_OK &&$NL        most != 0 && most < want)$NL        return most;$NL", "    (void)RdcuClDevQuery(dev, RDCUCL_Q_MAX_TRANSFER, &most);$NL")) },
    @{ Name = 'alt-not-selected'; Rule = 'the chosen alternate not selected';
       Edits = @(, @(("    if (inst->Alt.Alternate != 0) {",
                 "        st = RdcuClIfSelect(inst->Dev, inst->Alt.Interface, inst->Alt.Alternate);",
                 "        if (st != RDCUCL_OK)",
                 "            return st;",
                 "    }",
                 "" -join $NL), "")) },
    @{ Name = 'quirk-ignored'; Rule = 'the bidirectional quirk not applied';
       Edits = @(, @('                        RdcuPrQuirks((RDCUPR_U16)', '                        0 * RdcuPrQuirks((RDCUPR_U16)')) },
    @{ Name = 'wrong-interface'; Rule = 'the alternate chosen outside the interface the host names';
       Edits = @(, @('        OnlyInterface(cfg, info.ConfigLength, interface_number);', '        OnlyInterface(cfg, info.ConfigLength, 0);')) },
    @{ Name = 'read-limit-takes-babble'; Rule = 'a read limit hides a babble failure';
       Edits = @(, @('        } else if (op->GiveUp && st != RDCUCL_E_BABBLE) {', '        } else if (op->GiveUp) {')) },
    @{ Name = 'read-cancel-copies-babble'; Rule = 'a cancelled read copies a babble count';
       Edits = @(, @('    ULONG got = st == RDCUCL_E_BABBLE ? 0 : x->Actual;', '    ULONG got = x->Actual;')) },
    @{ Name = 'no-data-taken'; Rule = 'data taken on protocol 03 alone';
       Edits = @(, @("    else if (write && inst->Alt.Protocol == RDCUPR_PROTO_1284_4)$NL        st = RDCUPR_E_NO_DATA;$NL", "")) },
    @{ Name = 'id-no-fallback'; Rule = 'GET_DEVICE_ID not asked again with the plain interface';
       Edits = @(, @('        if ((st == RDCUCL_OK && *got >= 2) || inst->Alt.Interface == 0)', '        if (1)')) },
    @{ Name = 'id-short-taken'; Rule = 'an id answer under 2 bytes taken';
       Edits = @(, @('        if ((st == RDCUCL_OK && *got >= 2) || inst->Alt.Interface == 0)', '        if ((st == RDCUCL_OK && *got >= 1) || inst->Alt.Interface == 0)')) },
    @{ Name = 'id-not-kept'; Rule = 'the form of GET_DEVICE_ID that worked not kept';
       Edits = @(, @('        inst->IdPlain = TRUE;', '        inst->IdPlain = FALSE;')) },
    @{ Name = 'id-spec-index'; Rule = 'the alternate left out of GET_DEVICE_ID''s wIndex';
       Edits = @(, @('    ULONG spec = ((ULONG)inst->Alt.Interface << 8) | inst->Alt.Alternate;', '    ULONG spec = ((ULONG)inst->Alt.Interface << 8);')) },
    @{ Name = 'id-wide'; Rule = 'the id''s data stage not cut to RDCUCL_Q_MAX_CONTROL';
       Edits = @(, @("    if (inst->MaxControl != 0 && cap > inst->MaxControl)$NL        cap = inst->MaxControl;$NL", "")) },
    @{ Name = 'reset-no-other'; Rule = 'SOFT_RESET never tried as 23h';
       Edits = @(, @('    st = Class(inst, 0x23, 2,', '    st = Class(inst, 0x21, 2,')) },
    @{ Name = 'reset-other-not-kept'; Rule = 'SOFT_RESET''s 23h form not kept';
       Edits = @(, @('        inst->ResetOther = TRUE;', '        inst->ResetOther = FALSE;')) },
    @{ Name = 'reset-other-first'; Rule = 'SOFT_RESET''s forms tried the other way round';
       Edits = @(, @('    if (!inst->ResetOther) {', '    if (inst->ResetOther) {')) },
    @{ Name = 'status-index'; Rule = 'GET_PORT_STATUS to another wIndex';
       Edits = @(, @('    st = Class(inst, 0xA1, 1, inst->Alt.Interface,', '    st = Class(inst, 0xA1, 1, 0x0100UL | inst->Alt.Interface,')) },
    @{ Name = 'poll-none'; Rule = 'no status read while a transfer waits';
       Edits = @(, @('                w->PollDue = TRUE;', '                w->PollDue = FALSE;')) },
    @{ Name = 'poll-slice'; Rule = 'the status read before 1,500 ms';
       Edits = @(, @('        op->NextPoll = op->SubmitAt + RDCUPR_SLICE_MS;', '        op->NextPoll = op->SubmitAt + 1000UL;')) },
    @{ Name = 'poll-after-end-none'; Rule = 'no status read after a failure or the limit';
       Edits = @(, @(("    if (write && !op->Cancel && !op->Next) {",
                 "        op->Polling = TRUE;",
                 "        RdcuClUnlock(inst->Host, tok);",
                 "        (void)ReadStatus(inst, NULL);",
                 "        tok = RdcuClLock(inst->Host);",
                 "        op->Polling = FALSE;",
                 "        if (op->Phase != PH_WORK) {",
                 "            RdcuClUnlock(inst->Host, tok);",
                 "            return;",
                 "        }",
                 "    }",
                 "" -join $NL), "")) },
    @{ Name = 'limit-none'; Rule = 'a write never given up';
       Edits = @(@(("        if (w->Limit != 0 && Reached(now, w->SubmitAt + w->Limit)) {",
                   "            w->GiveUp = TRUE;",
                   "            cw = AskCancel(&inst->Out);",
                   "        } else {",
                   "            if (!w->PollDue && !w->Polling && Reached(now, w->NextPoll)) {",
                   "                w->PollDue = TRUE;",
                   "                wake = TRUE;",
                   "            }",
                   "            if (!w->PollDue && !w->Polling)",
                   "                Earliest(&have, &due, w->NextPoll);",
                   "            if (w->Limit != 0)",
                   "                Earliest(&have, &due, w->SubmitAt + w->Limit);",
                   "" -join $NL), "        if (!w->PollDue && !w->Polling && Reached(now, w->NextPoll)) {$NL            w->PollDue = TRUE;$NL            wake = TRUE;$NL"),
                 @("        }$NL    }$NL    if (!inst->Stop && r->Phase == PH_XFER && !r->GiveUp && !r->Cancel) {$NL", ("        }",
                   "        if (!w->PollDue && !w->Polling)",
                   "            Earliest(&have, &due, w->NextPoll);",
                   "        if (w->Limit != 0)",
                   "            Earliest(&have, &due, w->SubmitAt + w->Limit);",
                   "    }",
                   "    if (!inst->Stop && r->Phase == PH_XFER && !r->GiveUp && !r->Cancel) {",
                   "" -join $NL))) },
    @{ Name = 'limit-from-start'; Rule = 'the write''s limit from its start, not each transfer''s';
       Edits = @(, @('        op->SubmitAt = RdcuClClockMs();', '        op->SubmitAt = op->Done == 0 ? RdcuClClockMs() : op->SubmitAt;')) },
    @{ Name = 'limit-status'; Rule = 'a write given up ends as cancelled';
       Edits = @(, @('        op->Fail = RDCUCL_E_TIMEOUT;', '        op->Fail = RDCUCL_E_CANCELLED;')) },
    @{ Name = 'fail-no-reset'; Rule = 'a failed transfer''s pipe not reset';
       Edits = @(, @('            (void)RdcuClPipeReset(handle);', '            (void)handle;')) },
    @{ Name = 'moved-failed'; Rule = 'the bytes of a failed transfer not counted';
       Edits = @(, @('    op->Done += moved;', '    op->Done += st == RDCUCL_OK ? moved : 0;')) },
    @{ Name = 'no-copy'; Rule = 'a write''s bytes not copied into the transfer buffer';
       Edits = @(, @('            Copy(p->Buffer, from, n);', '            (void)from;')) },
    @{ Name = 'chunk-whole'; Rule = 'a write in one transfer';
       Edits = @(, @('        n = (ULONG)RdcuPrChunk((RDCUPR_U32)(op->Len - op->Done), (RDCUPR_U32)p->Size);', '        n = op->Len - op->Done;')) },
    @{ Name = 'next-during-poll'; Rule = 'the next transfer submitted while the status is read';
       Edits = @(, @('        if (op->Polling || p->Cancelling != 0 || p->Starting != 0) {', '        if (p->Cancelling != 0 || p->Starting != 0) {')) },
    @{ Name = 'next-never'; Rule = 'the next transfer after a status read never submitted';
       Edits = @(, @(("    }",
                 "    if (op->Next && !op->Cancel) {",
                 "        if (p->Cancelling != 0 || p->Starting != 0 || inst->Resetting) {",
                 "            /* CancelXfer, Submit or ResetEnd wakes Work again */",
                 "            RdcuClUnlock(inst->Host, tok);",
                 "            return;",
                 "        }",
                 "        p->Starting++;",
                 "        RdcuClUnlock(inst->Host, tok);",
                 "        (void)Submit(inst, write, FALSE);",
                 "        return;",
                 "" -join $NL), "")) },
    @{ Name = 'cancel-ignored'; Rule = 'a cancel not marked';
       Edits = @(, @('        op->Cancel = TRUE;', '        op->Cancel = FALSE;')) },
    @{ Name = 'cancel-work-status'; Rule = 'a cancel that Work ends reports the failure';
       Edits = @(, @('    End(inst, op, op->Cancel ? RDCUCL_E_CANCELLED : op->Fail, &t);', '    End(inst, op, op->Fail, &t);')) },
    @{ Name = 'busy-taken'; Rule = 'a second write taken';
       Edits = @(, @('    else if (op->Phase != PH_IDLE || inst->OwedFn[write ? 0 : 1] != NULL)', '    else if (inst->OwedFn[write ? 0 : 1] != NULL)')) },
    @{ Name = 'bind-busy'; Rule = 'callbacks taken away under a write';
       Edits = @(, @('    if (inst->W.Phase != PH_IDLE || inst->R.Phase != PH_IDLE ||', '    if (0 ||')) },
    @{ Name = 'read-no-short'; Rule = 'a read that may not end short';
       Edits = @(, @('        p->X.Flags = write ? 0UL : RDCUCL_XF_SHORT_OK;', '        p->X.Flags = 0UL;')) },
    @{ Name = 'read-no-copy'; Rule = 'a read''s bytes not copied to the caller';
       Edits = @(, @('        Copy(to, p->Buffer, got);', '        (void)to;')) },
    @{ Name = 'read-fail-at-once'; Rule = 'a failed read ended before its pipe reset';
       Edits = @(, @('            ends = FALSE;', '            ends = TRUE;')) },
    @{ Name = 'read-limit-default'; Rule = 'a read with no limit of its own given up at once';
       Edits = @(, @('        op->Limit = inst->ReadMs != 0 ? inst->ReadMs : RDCUPR_READ_MS;', '        op->Limit = inst->ReadMs;')) },
    @{ Name = 'read-limit-status'; Rule = 'a read at its limit ends as a failure';
       Edits = @(, @('            end = RDCUCL_OK;                /* at the read''s limit: what came */', '            end = RDCUCL_E_TIMEOUT;')) },
    @{ Name = 'gone-twice'; Rule = 'Gone told more than once';
       Edits = @(, @('    inst->GoneTold = TRUE;', '    inst->GoneTold = FALSE;')) },
    @{ Name = 'gone-never'; Rule = 'Gone not told at the detach';
       Edits = @(, @('    TellGone(inst, &tg);', '    tg.Done = NULL;tg.Gone = NULL;')) },
    @{ Name = 'detach-owed'; Rule = 'a write Work owed not ended at the detach';
       Edits = @(, @('        End(inst, &inst->W, RDCUCL_E_GONE, &tw);', '        tw.Done = NULL;')) },
    @{ Name = 'kept-reused'; Rule = 'a write taken on a kept transfers pipe';
       Edits = @(, @("    else if (p->Kept)$NL        st = RDCUCL_E_KEPT;$NL", "")) },
    @{ Name = 'kept-freed'; Rule = 'the instance freed with a kept transfer in it';
       Edits = @(, @('    if (!inst->AnyKept)', '    if (1)')) },
    @{ Name = 'suspend-no-wait'; Rule = 'a suspend that ends a write whose transfer is still in flight';
       Edits = @(, @('            if (!p->Busy || p->Kept) {', '            if (1) {')) },
    @{ Name = 'paused-taken'; Rule = 'a write taken while asleep';
       Edits = @(@('        st = RDCUCL_E_REFUSED;', '        st = RDCUCL_OK;'), @('        return RDCUCL_E_REFUSED;', '        return RDCUCL_OK;')) },
    @{ Name = 'reset-not-reopened'; Rule = 'the pipes not opened again after a device reset';
       Edits = @(, @("    return OpenPipes(inst);$NL", "    (void)inst;$NL    return RDCUCL_OK;$NL")) },
    @{ Name = 'suspend-quiet-kept'; Rule = 'a suspend answered quiet with a transfer kept';
       Edits = @(, @('    return kept ? 0UL : RDCUCL_SUSPEND_QUIET;', '    return RDCUCL_SUSPEND_QUIET;')) },
    @{ Name = 'cancel-late-lost'; Rule = 'a cancel asked while the transfer is submitted lost';
       Edits = @(, @('        p->CancelLate = TRUE;', '        p->CancelLate = FALSE;')) },
    @{ Name = 'owed-at-once'; Rule = 'a callback made inside a class request';
       Edits = @(, @(("    if (t->Done != NULL && inst->Upcall != 0) {",
                 "        inst->OwedFn[k] = t->Done;",
                 "        inst->OwedCtx[k] = t->Context;",
                 "        inst->OwedMoved[k] = t->Moved;",
                 "        inst->OwedStatus[k] = status;",
                 "        t->Done = NULL;",
                 "        RdcuClWakeWork(inst->Host);",
                 "    } else if (t->Done != NULL) {",
                 "" -join $NL), "    if (t->Done != NULL) {$NL")) },
    @{ Name = 'owed-busy'; Rule = 'a write taken while the last one is owed its callback';
       Edits = @(, @('    else if (op->Phase != PH_IDLE || inst->OwedFn[write ? 0 : 1] != NULL)', '    else if (op->Phase != PH_IDLE)')) },
    @{ Name = 'chain-over-submit'; Rule = 'the next transfer submitted while another context is still in its submit';
       Edits = @(, @('        if (op->Polling || p->Cancelling != 0 || p->Starting != 0) {', '        if (op->Polling || p->Cancelling != 0) {')) }
)

# The front end's mutants: edits of rdcuprwd.c, each built into rdcuprwt
# (record 0040, section 10.2).
$FeMutants = @(
    @{ Name = "early-assign-wait"; Expected = "early printer assignment wait: acquire the gate before assigning a port";
       Edits = @(, @('RdcuClAwWaitSignal(&WdAssignLock);', '(void)KeWaitForSingleObject(&WdAssignLock, Executive, KernelMode, FALSE, NULL);')) },
    @{ Name = "early-noholds-wait"; Expected = "early printer removal wait: wait for the last hold before removing the device";
       Edits = @(, @('RdcuClAwWaitSignal(&d->NoHolds);', '(void)KeWaitForSingleObject(&d->NoHolds, Executive, KernelMode, FALSE, NULL);')) },
    @{ Name = 'early-start-wait';
       Rule = 'a pending start must complete below before starting the printer';
       Expected = 'early start wait: the printer waits for the lower completion';
       Edits = @(, @('RdcuClAwWaitSignal(&done);', '(void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);')) },
    @{ Name = 'interface-not-match'; Rule = 'the interface not left to the match';
       Edits = @(, @('    s = RdcuClWhStart(host, d->Lower, NULL, RDCUCL_WH_IF_MATCH);', '    s = RdcuClWhStart(host, d->Lower, NULL, 0);')) },
    @{ Name = 'callback-context-wrong'; Rule = 'the callbacks bound with the wrong context';
       Edits = @(, @('    cb.Context = d;', '    cb.Context = NULL;')) },
    @{ Name = 'port-name-wrong'; Rule = 'the PortName written for the wrong number';
       Edits = @(, @('        if (n != 0 && !NT_SUCCESS(WdWritePortName(d, n))) {', '        if (n != 0 && !NT_SUCCESS(WdWritePortName(d, n + 1))) {')) },
    @{ Name = 'link-not-made'; Rule = 'the link not made';
       Edits = @(, @('    st = IoCreateSymbolicLink(&link, &dev);', '    st = STATUS_SUCCESS;')) },
    @{ Name = 'link-not-dropped'; Rule = 'the link not dropped';
       Edits = @(, @('        IoDeleteSymbolicLink(&link);', '        (void)link;')) },
    @{ Name = 'port-not-freed'; Rule = 'the port not freed';
       Edits = @(, @('        WdLive[d->PortNumber >> 3] &= (UCHAR)~(1u << (d->PortNumber & 7));', '        WdLive[d->PortNumber >> 3] &= (UCHAR)~(1u << ((d->PortNumber - 1) & 7));')) },
    @{ Name = 'write-failed-not-short'; Rule = 'a failed write not success, short';
       Edits = @(, @("           UpWrite, 1058-1080) */`r`n        return STATUS_SUCCESS;", "           UpWrite, 1058-1080) */`r`n        return STATUS_DEVICE_DATA_ERROR;")) },
    @{ Name = 'cancel-meets-end'; Rule = 'a cancel that meets a benign end not STATUS_CANCELLED';
       Edits = @(, @('    if (irp->Cancel && (op->AnyCancel || *st == STATUS_SUCCESS || *st == STATUS_CANCELLED)) {', '    if (irp->Cancel && op->AnyCancel) {')) },
    @{ Name = 'gone-mapped-wrong'; Rule = 'a gone write not STATUS_DEVICE_NOT_CONNECTED';
       Edits = @(@("static NTSTATUS WdWriteStatus(WD_DEV *d, RDCUCL_STATUS status)$NL{$NL", "static NTSTATUS WdWriteStatus(WD_DEV *d, RDCUCL_STATUS status)$NL{$NL    (void)d;$NL"),
                 @(("    switch (status) {",
                   "    case RDCUCL_OK:",
                   "        return STATUS_SUCCESS;",
                   "    case RDCUCL_E_CANCELLED:",
                   "        return STATUS_CANCELLED;",
                   "    case RDCUCL_E_GONE:",
                   "    case RDCUCL_E_KEPT:",
                   "        return d->Removed ? STATUS_DEVICE_NOT_CONNECTED : STATUS_DEVICE_NOT_READY;",
                   "    default:",
                   "" -join $NL), ("    switch (status) {",
                   "    case RDCUCL_OK:",
                   "        return STATUS_SUCCESS;",
                   "    case RDCUCL_E_CANCELLED:",
                   "        return STATUS_CANCELLED;",
                   "    case RDCUCL_E_GONE:",
                   "    case RDCUCL_E_KEPT:",
                   "        return STATUS_DEVICE_NOT_READY;",
                   "    default:",
                   "" -join $NL))) },
    @{ Name = 'read-failed-mapped-wrong'; Rule = 'a read''s failure not STATUS_DEVICE_DATA_ERROR';
       Edits = @(, @('        return STATUS_DEVICE_DATA_ERROR;', '        return STATUS_SUCCESS;')) },
    @{ Name = 'write-nothing-sent'; Rule = 'a write of nothing sent to the engine';
       Edits = @(, @("    if (len == 0) {`r`n        /* a write of nothing", "    if (len == 0 && FALSE) {`r`n        /* a write of nothing")) },
    @{ Name = 'second-write-taken'; Rule = 'a second write taken';
       Edits = @(, @('    if (op->Irp != NULL) {', '    if (op->Irp != NULL && FALSE) {')) },
    @{ Name = 'cancel-lost'; Rule = 'a cancel lost';
       Edits = @(, @('            op->CancelWanted = TRUE;', '            op->CancelWanted = FALSE;')) },
    @{ Name = 'cancel-before-submit'; Rule = 'a write cancelled before its registration still sent to the engine';
       Edits = @(, @(("    if (Irp->Cancel) {",
                 "        /* cancelled before the routine was installed, or as it was: the",
                 "           operation is never begun; the routine, if the I/O manager has",
                 "           selected it, still runs before the IRP is completed */",
                 "        if (IoSetCancelRoutine(Irp, NULL) != NULL) {",
                 "            op->RoutineOff = TRUE;",
                 "        }",
                 "        cancelled = TRUE;",
                 "    }",
                 "" -join $NL), "")) },
    @{ Name = 'refused-mapped-wrong'; Rule = 'a refused write or read mapped wrongly';
       Edits = @(, @('        return STATUS_INVALID_DEVICE_REQUEST;', '        return STATUS_UNSUCCESSFUL;')) },
    @{ Name = 'writer-exclusivity'; Rule = 'the writer exclusivity broken';
       Edits = @(, @('    if (writer && d->Writers != 0) {', '    if (writer && d->Writers != 0 && FALSE) {')) },
    @{ Name = 'deferred-deletion'; Rule = 'the deferred deletion broken';
       Edits = @(, @('    last = (BOOLEAN)(d->OpenCount == 0 && d->DeletePending);', '    last = (BOOLEAN)(d->OpenCount == 0 && FALSE);')) },
    @{ Name = 'sleep-not-refused'; Rule = 'the sleep flag not set';
       Edits = @(, @('        d->Suspended = (BOOLEAN)(d->DevAsleep || d->SysAsleep);', '        d->Suspended = FALSE;')) },
    @{ Name = 'sleep-race'; Rule = 'a sleep between the dispatch''s checks not seen where the IRP is published';
       Edits = @(, @('    if (d->Removed || d->Suspended || inst == NULL) {', '    if (d->Removed || inst == NULL) {')) },
    @{ Name = 'power-query-wakes'; Rule = 'a power request other than a set changes the sleep flag';
       Edits = @(, @('    if (sl->MinorFunction != IRP_MN_SET_POWER ||', '    if (FALSE ||')) },
    @{ Name = 'sleep-states-shared'; Rule = 'the system''s and the device''s sleep not kept apart';
       Edits = @(, @('        d->Suspended = (BOOLEAN)(d->DevAsleep || d->SysAsleep);', '        d->Suspended = (BOOLEAN)(sl->Parameters.Power.Type == DevicePowerState ? d->DevAsleep : d->SysAsleep);')) },
    @{ Name = 'power-not-drained'; Rule = 'a sleep passed down while a write or a read is in flight';
       Edits = @(, @(("    if ((d->W.Irp != NULL || d->R.Irp != NULL) && d->PowerPend[dev ? 0 : 1] == NULL) {",
                 "        d->PowerPend[dev ? 0 : 1] = Irp;",
                 "        IoMarkIrpPending(Irp);",
                 "        if (d->W.Irp != NULL && !d->W.Ended) {",
                 "            d->W.CancelWanted = TRUE;",
                 "        }",
                 "        if (d->R.Irp != NULL && !d->R.Ended) {",
                 "            d->R.CancelWanted = TRUE;",
                 "        }",
                 "        WdKick(d);",
                 "        KeReleaseSpinLock(&d->Lock, irql);",
                 "        return STATUS_PENDING;",
                 "    }",
                 "" -join $NL), "")) },
    @{ Name = 'wake-on-failure'; Rule = 'I/O let in by a wake the stack below failed';
       Edits = @(, @("    if (NT_SUCCESS(Irp->IoStatus.Status)) {`r`n        KeAcquireSpinLock(&d->Lock, &irql);`r`n        if (sl->Parameters.Power.Type == DevicePowerState) {", "    if (TRUE) {`r`n        KeAcquireSpinLock(&d->Lock, &irql);`r`n        if (sl->Parameters.Power.Type == DevicePowerState) {")) },
    @{ Name = 'removal-before-drain'; Rule = 'the removal passed down before every request of the device has ended';
       Edits = @(@("    WdStopDevice(d);`r`n    WdRelease(d);", "    WdStopDevice(d);`r`n    Irp->IoStatus.Status = STATUS_SUCCESS;`r`n    IoSkipCurrentIrpStackLocation(Irp);`r`n    s = IoCallDriver(d->Lower, Irp);`r`n    WdRelease(d);"),
                 @("    RdcuClAwWaitSignal(&d->NoHolds);`r`n    Irp->IoStatus.Status = STATUS_SUCCESS;`r`n    IoSkipCurrentIrpStackLocation(Irp);`r`n    s = IoCallDriver(d->Lower, Irp);", '    RdcuClAwWaitSignal(&d->NoHolds);')) },
    @{ Name = 'control-busy-answers-not-ready'; Rule = 'executor busy is returned to the control caller';
       Expected = 'a control on the turn owner answers busy, the engine not called';
       Edits = @(, @("            st = STATUS_DEVICE_BUSY;`r`n            c.Info = 0;", "            st = STATUS_DEVICE_NOT_READY;`r`n            c.Info = 0;")) },
    @{ Name = 'control-off-executor'; Rule = 'a waiting control made beside the instance''s executor';
       Edits = @(, @('            s = RdcuClWhCall(host, WdCtlFn, &c);', "            WdCtlFn(RdcuClWhInst(host), &c);`r`n            s = RDCUCL_OK;")) },
    @{ Name = 'bind-off-executor'; Rule = 'the callbacks bound beside the instance''s executor';
       Edits = @(, @('    s = RdcuClWhCall(host, WdBindFn, &bc);', "    WdBindFn(RdcuClWhInst(host), &bc);`r`n    s = RDCUCL_OK;")) },
    @{ Name = 'cancel-irql-fixed'; Rule = 'the cancel lock let go to DISPATCH_LEVEL, not the IRP''s CancelIrql';
       Edits = @(, @('    IoReleaseCancelSpinLock(Irp->CancelIrql);', '    IoReleaseCancelSpinLock(DISPATCH_LEVEL);')) },
    @{ Name = 'cancel-lock-kept'; Rule = 'the cancel routine returns with the cancel lock held';
       Edits = @(, @('    IoReleaseCancelSpinLock(Irp->CancelIrql);', '    (void)Irp->CancelIrql;')) },
    @{ Name = 'routine-not-awaited'; Rule = 'an IRP completed while its selected cancel routine has not run';
       Edits = @(, @('        if (IoSetCancelRoutine(irp, NULL) == NULL) {', '        if (IoSetCancelRoutine(irp, NULL) == NULL && FALSE) {')) },
    @{ Name = 'two-cancel-workers'; Rule = 'a second cancel work item beside the first';
       Edits = @(, @('    if (!d->CancelQueued) {', '    if (TRUE) {')) },
    @{ Name = 'cancel-not-pinned'; Rule = 'an operation completed and replaced while RdcuPrCancel names it';
       Edits = @(@('                    op->Users++;', '                    ;'), @('                op->Users--;', '                ;')) },
    @{ Name = 'stale-cancel-kept'; Rule = 'an old cancellation made to end a later write';
       Edits = @(, @("    op->CancelWanted = FALSE;`r`n    op->RoutineOff = FALSE;", '    op->RoutineOff = FALSE;')) },
    @{ Name = 'cancel-lost-during-start'; Rule = 'a cancel that comes while the engine takes the write lost';
       Edits = @(, @('        if (op->CancelWanted && !op->Ended) {', '        if (op->CancelWanted && !op->Ended && FALSE) {')) },
    @{ Name = 'end-inside-start'; Rule = 'an end inside RdcuPrWrite completed before the engine has returned';
       Edits = @(@('    op->Users = 1;', '    op->Users = 0;'), @("    op->Users--;`r`n    if (cancelled) {", '    if (cancelled) {')) },
    @{ Name = 'host-published-early'; Rule = 'the host published before its start and bind';
       Edits = @(, @('    s = RdcuClWhStart(host, d->Lower, NULL, RDCUCL_WH_IF_MATCH);', "    WdSetHost(d, host);`r`n    s = RdcuClWhStart(host, d->Lower, NULL, RDCUCL_WH_IF_MATCH);")) },
    @{ Name = 'control-work-no-hold'; Rule = 'the control work item with no hold of its own';
       Edits = @(, @("        (void)InterlockedIncrement(&d->Holds);`r`n        ExInitializeWorkItem(&d->ControlWork", '        ExInitializeWorkItem(&d->ControlWork')) }
)
$MutantSets = @(
    @{ Test = 'rdcuprte'; File = "$Prn\rdcupren.c"; Leaf = 'rdcupren.c'; List = $Mutants },
    @{ Test = 'rdcuprwt'; File = "$Prn\rdcuprwd.c"; Leaf = 'rdcuprwd.c'; List = $FeMutants }
)

# Runs a test program, stopped and counted a failure when it has not ended
# after $TimeoutSec seconds (a broken copy may leave a thread waiting).
# Answers its output lines and exit code.
function Invoke-Bounded {
    param([string]$Exe)
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    Assert-HostTestManifest $Exe
    $psi.FileName = $Exe
    $psi.UseShellExecute = $false
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $p = [System.Diagnostics.Process]::Start($psi)
    $so = $p.StandardOutput.ReadToEndAsync()
    $se = $p.StandardError.ReadToEndAsync()
    $code = 0
    $late = @()
    if (-not $p.WaitForExit($TimeoutSec * 1000)) {
        try { $p.Kill() } catch { }
        $p.WaitForExit()
        $code = 124
        $late = @("FAIL: the test program did not end within $TimeoutSec s and was stopped")
    } else {
        $p.WaitForExit()
        $code = $p.ExitCode
    }
    $lines = @((($so.Result + $se.Result) -split "`r?`n") | Where-Object { $_ -ne "" }) + $late
    return @{ Out = $lines; Code = $code }
}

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
    if ($TestInc.ContainsKey($Name)) { $inc = $TestInc[$Name] }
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
            try { $run = Invoke-Bounded $exe; $outText = $run.Out; $rc = $run.Code } finally { Exit-TestLock $exe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $c, $t, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        if ($NoMutants) { continue }
        foreach ($set in $MutantSets) {
            $source = [System.IO.File]::ReadAllText($set.File)
            # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
            $verdicts = Invoke-AlteredCopies -Items $set.List -Jobs $AltJobs -WorkDir (Join-Path $dir ("altpar-" + $set.Test)) -Body {
                param($mu)
                $text = $source
                $applies = $true
                foreach ($e in $mu.Edits) {
                    $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                    if ($at -lt 0) { $applies = $false; break }
                    $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
                }
                if (-not $applies) {
                    Write-Host ("{0} mutant {1}: its fragment is not in {2}" -f $c, $mu.Name, $set.Leaf)
                    return "not applied"
                }
                $mdir = Join-Path $dir ("mutant-" + $set.Test + "-" + $mu.Name)
                New-Item -ItemType Directory -Force -Path $mdir | Out-Null
                $mfile = Join-Path $mdir $set.Leaf
                [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
                $msrc = @($Tests[$set.Test] | ForEach-Object { if ($_ -eq $set.File) { $mfile } else { $_ } })
                $mexe = Build-Test $c $mdir $set.Test $msrc
                if ($mexe -eq "") {
                    Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                    return "build failed"
                }
                # a broken copy may fault, and its runtime's report on standard
                # error must not stop this script
                $ErrorActionPreference = "Continue"
                try { $run = Invoke-Bounded $mexe; $mout = @($run.Out); $mrc = $run.Code } finally { Exit-TestLock $mexe }
                $ErrorActionPreference = "Stop"
                $summary = ($mout | Where-Object { $_ -match "^(rdcupr\w+:|FAIL)" } | Select-Object -Last 1)
                if ($mrc -eq 0) {
                    Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT" -f $c, $mu.Name, $mu.Rule)
                    return "not caught"
                }
                if ($mu.ContainsKey("Expected")) {
                    $failed = $mout | Where-Object { $_ -like "FAIL*$($mu.Expected)" } | Select-Object -First 1
                    if (-not $failed) {
                        Write-Host ("{0} mutant {1}: expected failure missing, {2}" -f $c, $mu.Name, $summary)
                        return "wrong failure"
                    }
                    $summary = $failed
                }
                Write-Host ("{0} mutant {1}: caught, exit {2}, {3}" -f $c, $mu.Name, $mrc, $summary)
                return "caught"
            }
            $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
            if ($caught -ne $set.List.Count) { $bad = $true }
            Write-Host ("{0} mutants of {1}: {2} of {3} caught" -f $c, $set.Leaf, $caught, $set.List.Count)
        }
    } finally {
        $env:PATH = $oldPath
        $env:INCLUDE = $oldInc
        $env:LIB = $oldLib
    }
}
if ($bad) { exit 1 }
exit 0
