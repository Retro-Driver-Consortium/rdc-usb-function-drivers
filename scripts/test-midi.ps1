# test-midi.ps1 - the host tests of the MIDI 1.0 core (src\class\midi; design
# record 0020, section 5; roadmap task 7.9) built and run with the project's
# compilers on the build host (Windows), as console programs with each
# compiler's own C library (a host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   msvc6o2   MSVC 6.0 /O2, x86 (msvc6 uses /Od)
#   wdk7      WDK 7.1, amd64
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-midi.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild]
#       [-NoMutants] [-AlterJobs <n>]
#
# The tests: tests\host\rdcumdtp.c, the codec and the descriptor model,
# tests\host\rdcumdte.c, the engine, on the fake host of the contract's
# beside edge (tests\host\rdcuclfh.c, with its stacks rdcuclfw.c), and
# tests\host\rdcumdtu.c, the core on the captured set umtab (a Roland
# UM-ONE mk2's descriptors, read from tests\host\captured) over the fake
# lower edge bound to the fake host (rdcuclfl.c, rdcuclfb.c). Then the mutants: copies of a file of
# the core each with one rule broken, among them WINUSB 1.4-pre's rules for a
# stalled input and a full output ring (record 0017, section 3.8), each
# built and run, and caught when a test fails; each named in $UmtabCatch is
# also built into rdcumdtu and must be caught there. The base types are in src/include/rdcutypes.h. Exit 0
# when every test built without a warning and passed, and every mutant was
# caught; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "msvc6o2", "ow", "wdk7")]
    [string[]]$Compiler = @("msvc6", "msvc6o2", "ow", "wdk7"),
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
# RDCU_WDK71 wins when set; else tools\WinDDK71.
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
. (Join-Path $PSScriptRoot "review.ps1")
$Compiler = Select-ReviewCompiler $Compiler $PSBoundParameters.ContainsKey("Compiler")
if ($Out -eq "") { $Out = Join-Path $Root "out\midi-test" }
$Out = Resolve-HostTestOut $Out

$Midi = "$Root\src\class\midi"
$Core = @("$Midi\rdcumden.c", "$Midi\rdcumdpk.c", "$Midi\rdcumdds.c", "$Midi\rdcumdum.c")
$Tests = @{
    "rdcumdt2" = @("$Root\tests\host\rdcumdt2.c", "$Root\tests\host\rdcuclfh.c", "$Root\tests\host\rdcuclfw.c",
                    "$Root\tests\host\rdcuclfb.c", "$Root\tests\host\rdcuclfl.c") + $Core
    "rdcumdtp" = @("$Root\tests\host\rdcumdtp.c", "$Midi\rdcumdpk.c", "$Midi\rdcumdds.c", "$Midi\rdcumdum.c")
    "rdcumdte" = @("$Root\tests\host\rdcumdte.c", "$Root\tests\host\rdcuclfh.c", "$Root\tests\host\rdcuclfw.c") + $Core
    "rdcumdtu" = @("$Root\tests\host\rdcumdtu.c", "$Root\tests\host\rdcuclfh.c", "$Root\tests\host\rdcuclfw.c",
                   "$Root\tests\host\rdcuclfb.c", "$Root\tests\host\rdcuclfl.c") + $Core
}
# A test's arguments: rdcumdtu reads the captured set from its folder.
$TestArgs = @{ "rdcumdtu" = @("$Root\tests\host\captured") }
$Inc = @("$Midi", "$Root\src\include", "$Root\tests\host")

$NL = "`r`n"
# Each mutant: the file of the core, a name, the rule it breaks, and its
# edits (fragment, replacement) of that file.
$Mutants = @(
    @{ File = "rdcumdum"; Name = "ump-size"; Rule = "wrong channel voice packet size";
       Edits = @(, @("{ 1, 1, 1, 2, 2, 4,", "{ 1, 1, 1, 2, 1, 4,")) },
    @{ File = "rdcumdum"; Name = "ump-group"; Rule = "input group erased";
       Edits = @(, @("*grp = (UCHAR)((w[0] >> 24) & 15);", "*grp = 0;")) },
    @{ File = "rdcumdum"; Name = "ump-proto"; Rule = "MIDI 2 protocol ignored";
       Edits = @(, @("if (s->proto != 2)", "if (1)")) },
    @{ File = "rdcumdum"; Name = "ump-gtb"; Rule = "GTB protocol lost";
       Edits = @(, @("if (!*proto) *proto = (UCHAR)(p[8] >= 0x11 ? 2 : 1);", "if (!*proto) *proto = 1;")) },
    @{ File = "rdcumdum"; Name = "ump-blocks"; Rule = "active blocks ignored";
       Edits = @(, @("        if (s->fb[k].active == 0x81 && n < max) {$NL            if (n != k) s->fb[n] = s->fb[k];$NL            n++;$NL        }$NL", "        ;$NL")) },
    @{ File = "rdcumden"; Name = "w-stalled-in"; Rule = "WINUSB 1.4-pre: a stalled input is not submitted again";
       Edits = @(, @("        } else {$NL            mask = Fail(p, st, TRUE);$NL        }$NL        wake = TRUE;$NL    }$NL    s->Busy = FALSE;", "        } else if (st != RDCUCL_E_STALL) {$NL            mask = Fail(p, st, TRUE);$NL        }$NL        wake = TRUE;$NL    }$NL    s->Busy = FALSE;")) },
    @{ File = "rdcumden"; Name = "w-stalled-in-halt"; Rule = "the same, the halt never cleared";
       Edits = @(, @("                act = p->Halted ? ACT_RESET : ACT_START;", "                act = p->Halted ? ACT_NONE : ACT_START;")) },
    @{ File = "rdcumden"; Name = "w-out-ring-drop"; Rule = "WINUSB 1.4-pre: what a full output ring cannot hold dropped, success answered";
       Edits = @(, @("    *used = n;$NL    RdcuClUnlock(inst->Host, tok);$NL    if (n != 0)", "    *used = size;$NL    RdcuClUnlock(inst->Host, tok);$NL    if (n != 0)")) },
    @{ File = "rdcumden"; Name = "w-error-at-once"; Rule = "WINUSB 1.4-pre: an input error submitted again at once";
       Edits = @(, @("        if (status != RDCUCL_E_STALL || p->Errors > 1)$NL            p->RetryAt += RDCUMD_RETRY_MS;$NL", "")) },
    @{ File = "rdcumden"; Name = "out-ring-overrun"; Rule = "a write past the ring accepted";
       Edits = @(, @("    n = q->Run ? RDCUMD_RING - q->Count : 0;$NL    if (n >= size)", "    n = q->Run ? RDCUMD_RING : 0;$NL    if (n >= size)")) },
    @{ File = "rdcumden"; Name = "out-partial-odd"; Rule = "a partial write of any size";
       Edits = @(, @("        n &= ~3UL;$NL    for", "        n &= ~0UL;$NL    for")) },
    @{ File = "rdcumden"; Name = "in-ring-silent"; Rule = "an input loss not counted on its port";
       Edits = @(, @("            q->Lost++;$NL            inst->Stats.InLost++;", "            inst->Stats.InLost++;")) },
    @{ File = "rdcumden"; Name = "in-ring-untold"; Rule = "an input loss not told";
       Edits = @(@("        mask |= 1UL << port;$NL        if (n > RDCUMD_RING - q->Count) {", "        if (n > RDCUMD_RING - q->Count) {"), @("        q->Count += n;$NL    }$NL    return mask;", "        q->Count += n;$NL        mask |= 1UL << port;$NL    }$NL    return mask;")) },
    @{ File = "rdcumden"; Name = "in-ring-partial"; Rule = "a part of an event put in a full ring";
       Edits = @(, @("        if (n > RDCUMD_RING - q->Count) {", "        if (q->Count >= RDCUMD_RING) {")) },
    @{ File = "rdcumden"; Name = "in-ring-none"; Rule = "a full input ring overrun";
       Edits = @(, @("        if (n > RDCUMD_RING - q->Count) {$NL            q->Lost++;$NL            inst->Stats.InLost++;$NL            continue;$NL        }$NL", "")) },
    @{ File = "rdcumden"; Name = "cable-mask"; Rule = "a cable the endpoint lacks accepted";
       Edits = @(, @("(1U << p->Cables) - 1, data);", "0xFFFFU, data);")) },
    @{ File = "rdcumden"; Name = "cable-port"; Rule = "every event to the first port";
       Edits = @(, @("        port--;$NL        q = &inst->InPort[port];", "        port = 0;$NL        q = &inst->InPort[port];")) },
    @{ File = "rdcumden"; Name = "fill-one-port"; Rule = "an OUT transfer filled from its first port alone";
       Edits = @(, @("        for (k = 0; k < p->Ports && n < max; k++) {$NL            index = p->First + (p->Next + k) % p->Ports;", "        for (k = 0; k < p->Ports && n < max; k++) {$NL            index = p->First;")) },
    @{ File = "rdcumden"; Name = "fill-not-in-turn"; Rule = "a port emptied before the next has its turn";
       Edits = @(, @("                    progress = TRUE;$NL                    break;", "                    progress = TRUE;$NL                    if (n < max) continue;$NL                    break;")) },
    @{ File = "rdcumden"; Name = "fill-first"; Rule = "the ports of a second pipe taken as the first pipe's";
       Edits = @(, @("        for (k = 0; k < p->Ports && n < max; k++) {$NL            index = p->First + (p->Next + k) % p->Ports;", "        for (k = 0; k < p->Ports && n < max; k++) {$NL            index = (p->Next + k) % p->Ports;")) },
    @{ File = "rdcumden"; Name = "in-one-slot"; Rule = "the second transfer of an input never submitted";
       Edits = @(, @("    for (k = 0; k < RDCUMD_SLOTS; k++) {$NL        s = &p->Slot[k];$NL        tok", "    for (k = 0; k < 1; k++) {$NL        s = &p->Slot[k];$NL        tok")) },
    @{ File = "rdcumden"; Name = "in-no-resubmit"; Rule = "an input not submitted after its data";
       Edits = @(, @("    if (st == RDCUCL_OK)$NL        StartIn(p);$NL", "")) },
    @{ File = "rdcumden"; Name = "in-over-halt"; Rule = "a halted pipe submitted on";
       Edits = @(, @("                     p->Dead || p->Halted || p->Retry || p->Cancelling ||", "                     p->Dead || p->Retry || p->Cancelling ||")) },
    @{ File = "rdcumden"; Name = "retry-ignored"; Rule = "a waiting pipe submitted on";
       Edits = @(, @("                     p->Dead || p->Halted || p->Retry || p->Cancelling ||", "                     p->Dead || p->Halted || p->Cancelling ||")) },
    @{ File = "rdcumden"; Name = "cancelling-ignored"; Rule = "a pipe whose transfer is being ended submitted on";
       Edits = @(, @("                     p->Dead || p->Halted || p->Retry || p->Cancelling ||", "                     p->Dead || p->Halted || p->Retry ||")) },
    @{ File = "rdcumden"; Name = "stall-twice"; Rule = "two ends of one stall counted as two";
       Edits = @(@("    BOOLEAN waiting = (BOOLEAN)(p->Halted || p->Retry);$NL$NL", "    BOOLEAN waiting = (BOOLEAN)(p->Halted || p->Retry);$NL$NL    (void)waiting;$NL"),
                 @("        if (waiting)$NL            return 0;$NL", "")) },
    @{ File = "rdcumden"; Name = "stall-never-dead"; Rule = "an input that always stalls tried for ever";
       Edits = @(, @("        if (p->Errors >= RDCUMD_ERRORS_MAX)$NL            p->Dead = TRUE;$NL", "")) },
    @{ File = "rdcumden"; Name = "errors-kept"; Rule = "a good transfer does not end a row of failures";
       Edits = @(, @("        inst->Stats.RxBytes += size;$NL        p->Errors = 0;", "        inst->Stats.RxBytes += size;")) },
    @{ File = "rdcumden"; Name = "stall-slow"; Rule = "the first stall waits";
       Edits = @(, @("        if (status != RDCUCL_E_STALL || p->Errors > 1)", "        if (1)")) },
    @{ File = "rdcumden"; Name = "stall-unpaced"; Rule = "a repeated stall not paced";
       Edits = @(, @("        if (status != RDCUCL_E_STALL || p->Errors > 1)", "        if (status != RDCUCL_E_STALL)")) },
    @{ File = "rdcumden"; Name = "dead-untold"; Rule = "the ports of a pipe that ended not told";
       Edits = @(, @("        (void)Lose(p, 0);$NL    return PipePorts(p);", "        (void)Lose(p, 0);$NL    return 0;")) },
    @{ File = "rdcumden"; Name = "dead-packets"; Rule = "what an output pipe that ended still held not counted";
       Edits = @(, @("        (void)Lose(p, 0);$NL    return PipePorts(p);", "        p->Packets = 0;$NL    return PipePorts(p);")) },
    @{ File = "rdcumden"; Name = "retry-early"; Rule = "Work tries again before the time";
       Edits = @(, @("            if (Reached(now, p->RetryAt)) {", "            if (1) {")) },
    @{ File = "rdcumden"; Name = "work-forgets"; Rule = "Work does not say when it owes";
       Edits = @(, @("    if (!owed)$NL        return RDCUCL_WORK_IDLE;", "    if (1)$NL        return RDCUCL_WORK_IDLE;")) },
    @{ File = "rdcumden"; Name = "clear-ignored"; Rule = "a clear that failed taken as done";
       Edits = @(, @("                if (st != RDCUCL_OK)$NL                    mask = Fail(p, st, TRUE);$NL", "")) },
    @{ File = "rdcumden"; Name = "cancel-ends-input"; Rule = "a cancel nobody asked for ends the input";
       Edits = @(, @("            if (!p->Halted)$NL                mask = Fail(p, st, FALSE);$NL", "")) },
    @{ File = "rdcumden"; Name = "refused-in"; Rule = "a refused input submit forgotten";
       Edits = @(, @("        if (!inst->Paused && !inst->Resetting)$NL            mask = Fail(p, st, FALSE);$NL", "")) },
    @{ File = "rdcumden"; Name = "refused-lost"; Rule = "a refused output submit loses its packets";
       Edits = @(, @("        else if (!inst->Paused)$NL            ended = Fail(p, st, FALSE);", "        else if (!inst->Paused) {$NL            p->Packets = 0;$NL            ended = Fail(p, st, FALSE);$NL        }")) },
    @{ File = "rdcumden"; Name = "out-stall-lost"; Rule = "the packets of a stalled output lost";
       Edits = @(, @(("    } else if (st == RDCUCL_E_STALL && sent == 0 && !inst->Stop &&",
                 "               !inst->Resetting) {",
                 "        /* a function that answers STALL has not taken the data (USB 2.0",
                 "           8.4.6.3): the packets are kept, and sent again once the halt is",
                 "           cleared */",
                 "        mask = Fail(p, st, TRUE);",
                 "        wake = TRUE;",
                 "" -join $NL), "")) },
    @{ File = "rdcumden"; Name = "out-io-twice"; Rule = "the packets of a bus error sent twice";
       Edits = @(, @("    } else if (st == RDCUCL_E_STALL && sent == 0 && !inst->Stop &&", "    } else if (st == RDCUCL_E_IO && sent == 0 && !inst->Stop &&")) },
    @{ File = "rdcumden"; Name = "out-lost-silent"; Rule = "a lost output event not counted on its port";
       Edits = @(, @("        inst->OutPort[p->Owner[first]].Lost++;", "        ;")) },
    @{ File = "rdcumden"; Name = "out-short"; Rule = "a short output taken as whole";
       Edits = @(, @("        mask = Lose(p, sent);$NL    } else if (st == RDCUCL_E_STALL", "        p->Packets = 0;$NL    } else if (st == RDCUCL_E_STALL")) },
    @{ File = "rdcumden"; Name = "out-no-timeout"; Rule = "an output transfer past its time left";
       Edits = @(, @("                act = ACT_CANCEL;$NL                p->Cancelling = TRUE;", "                act = ACT_NONE;")) },
    @{ File = "rdcumden"; Name = "out-timeout-early"; Rule = "an output transfer cancelled before its time";
       Edits = @(, @("            if (Reached(now, p->Deadline)) {$NL                act", "            if (1) {$NL                act")) },
    @{ File = "rdcumden"; Name = "out-timer-none"; Rule = "no timer for an output transfer";
       Edits = @(, @("    RdcuClTimerAt(inst->Host, RDCUMD_OUT_MS);$NL", "")) },
    @{ File = "rdcumden"; Name = "deferred-no-again"; Rule = "the deferred entry does not ask again";
       Edits = @(, @("    if (next != 0)$NL        RdcuClTimerAt(inst->Host, next);", "")) },
    @{ File = "rdcumden"; Name = "deferred-no-wake"; Rule = "the deferred entry does not wake Work";
       Edits = @(, @("            RdcuClWakeWork(inst->Host);$NL            continue;", "            continue;")) },
    @{ File = "rdcumden"; Name = "stop-no-wait"; Rule = "a stop does not wait for its transfer";
       Edits = @(@("        busy = (BOOLEAN)(p->Slot[0].Busy && !p->Kept && p->Seq == seq);$NL", "        busy = FALSE;$NL"),
                 @("    while (p->Slot[0].Busy && !p->Kept && p->Seq == seq) {$NL        RdcuClUnlock(inst->Host, tok);$NL        Pause(inst);$NL        tok = RdcuClLock(inst->Host);$NL    }$NL", "")) },
    @{ File = "rdcumden"; Name = "stop-any-transfer"; Rule = "a stop waits for a later transfer too";
       Edits = @(, @("        busy = (BOOLEAN)(p->Slot[0].Busy && !p->Kept && p->Seq == seq);", "        busy = p->Slot[0].Busy;")) },
    @{ File = "rdcumden"; Name = "stop-no-cancel"; Rule = "a stop that timed out leaves the transfer";
       Edits = @(@(("    if (busy && handle != NULL) {",
                   "        p->Cancelling = TRUE;",
                   "        RdcuClUnlock(inst->Host, tok);",
                   "        CancelOut(p, handle);",
                   "        tok = RdcuClLock(inst->Host);",
                   "    }",
                   "" -join $NL), ""),
                 @("    while (p->Slot[0].Busy && !p->Kept && p->Seq == seq) {$NL        RdcuClUnlock(inst->Host, tok);$NL        Pause(inst);$NL        tok = RdcuClLock(inst->Host);$NL    }$NL", "")) },
    @{ File = "rdcumden"; Name = "stop-keeps-ring"; Rule = "a stop keeps the ring";
       Edits = @(, @("            q->Head = 0;$NL            q->Count = 0;$NL", "")) },
    @{ File = "rdcumden"; Name = "stop-keeps-encoder"; Rule = "a stop keeps a message cut in two";
       Edits = @(, @("            if (!input)$NL                (void)RdcuMdEncoderInit(&q->Encoder, inst->Map.Out[port].Cable);$NL", "")) },
    @{ File = "rdcumden"; Name = "stop-keeps-kept"; Rule = "a stop leaves the packets to be sent again";
       Edits = @(@("    BOOLEAN busy;$NL$NL", "    BOOLEAN busy;$NL$NL    (void)DropKept;$NL"),
                 @("        dropped = DropKept(p, port);$NL", "        dropped = 0;$NL")) },
    @{ File = "rdcumden"; Name = "stop-drops-all"; Rule = "a stop drops the other ports' packets too";
       Edits = @(@("    ULONG k, n = 0, i, dropped;$NL$NL", "    ULONG k, n = 0, i, dropped;$NL$NL    (void)port;$NL"),
                 @("        if (p->Owner[k] == port)$NL            continue;$NL", "        continue;$NL")) },
    @{ File = "rdcumden"; Name = "pause-silent"; Rule = "packets a pause loses not told";
       Edits = @(, @("        inst->OutPort[port].Lost += dropped;", "        ;")) },
    @{ File = "rdcumden"; Name = "pause-drops"; Rule = "a pause drops the ring";
       Edits = @(, @("        if (state == RDCUMD_STOP) {", "        if (1) {")) },
    @{ File = "rdcumden"; Name = "run-no-revive"; Rule = "RUN does not try a pipe given up";
       Edits = @(, @("                p->Dead = FALSE;$NL                p->Errors = 0;", "                p->Errors = 0;")) },
    @{ File = "rdcumden"; Name = "revive-no-clear"; Rule = "a pipe tried again without clearing it";
       Edits = @(, @("                p->Halted = TRUE;$NL                p->RetryAt = RdcuClClockMs();", "                p->Halted = FALSE;$NL                p->RetryAt = RdcuClClockMs();")) },
    @{ File = "rdcumden"; Name = "write-dead"; Rule = "a write to a pipe that ended taken";
       Edits = @(, @("    if (inst->Stop || inst->Gone || p->Dead) {", "    if (inst->Stop) {")) },
    @{ File = "rdcumden"; Name = "run-gone"; Rule = "RUN of a device that left accepted";
       Edits = @(, @("        if (inst->Stop || inst->Gone) {", "        if (inst->Stop) {")) },
    @{ File = "rdcumden"; Name = "not-run-in"; Rule = "a port that does not run receives";
       Edits = @(, @("        if (!q->Run)$NL            continue;$NL        mask", "        mask")) },
    @{ File = "rdcumden"; Name = "kept-freed"; Rule = "memory a kept transfer is in freed";
       Edits = @(, @("    if (!inst->AnyKept)$NL        RdcuClMemFree(inst);", "    RdcuClMemFree(inst);")) },
    @{ File = "rdcumden"; Name = "kept-in-again"; Rule = "a pipe with a kept transfer tried again";
       Edits = @(, @("            if (p->Dead && !p->Kept &&", "            if (p->Dead &&")) },
    @{ File = "rdcumden"; Name = "detach-open"; Rule = "the pipes left open at the detach";
       Edits = @(, @("    inst->Stop = TRUE;$NL    RdcuClUnlock(inst->Host, tok);$NL    ClosePipes(inst);", "    inst->Stop = TRUE;$NL    RdcuClUnlock(inst->Host, tok);")) },
    @{ File = "rdcumden"; Name = "attach-open"; Rule = "the pipes left open when an open failed";
       Edits = @(, @("    if (st != RDCUCL_OK) {$NL        ClosePipes(inst);$NL        goto fail;", "    if (st != RDCUCL_OK) {$NL        goto fail;")) },
    @{ File = "rdcumden"; Name = "attach-text"; Rule = "memory left by an attach that failed";
       Edits = @(, @("fail:$NL    RdcuClMemFree(text);", "fail:")) },
    @{ File = "rdcumden"; Name = "alt-first"; Rule = "the first alternate taken or none";
       Edits = @(, @("    for (want = 0; want < 256; want = best + 1) {", "    for (want = 0; want < 1; want = best + 1) {")) },
    @{ File = "rdcumden"; Name = "alt-always-selected"; Rule = "SET_INTERFACE for alternate 0";
       Edits = @(, @("    if (inst->Info.Alternate != 0) {", "    if (1) {")) },
    @{ File = "rdcumden"; Name = "version"; Rule = "another major of the contract accepted";
       Edits = @(, @("    if ((RdcuClVersion() >> 16) != RDCUCL_CONTRACT_MAJOR)", "    if (0)")) },
    @{ File = "rdcumden"; Name = "packet-cut"; Rule = "an input packet larger than the buffer";
       Edits = @(, @("        if (p->Size > RDCUMD_PACKET_MAX)", "        if (0)")) },
    @{ File = "rdcumden"; Name = "names-keep-asking"; Rule = "a device that answers no string asked for each";
       Edits = @(, @("        *asking = FALSE;", "        ;")) },
    @{ File = "rdcumden"; Name = "reset-no-alt"; Rule = "the alternate not selected after a reset";
       Edits = @(, @("    return OpenPipes(inst);$NL}", "    inst->Info.Alternate = 0;$NL    return OpenPipes(inst);$NL}")) },
    @{ File = "rdcumden"; Name = "reset-fail-live"; Rule = "a failed reset leaves the pipes alive";
       Edits = @(, @("        p->Dead = (BOOLEAN)(result != RDCUCL_OK || p->Kept || inst->Gone);", "        p->Dead = FALSE;")) },
    @{ File = "rdcumden"; Name = "reset-halted"; Rule = "a reset leaves a pipe waiting to be cleared";
       Edits = @(, @("        p->Halted = FALSE;$NL        p->Retry = FALSE;$NL        p->Errors = 0;$NL        p->Dead = (", "        p->Dead = (")) },
    @{ File = "rdcumden"; Name = "reset-fail-open"; Rule = "a failed restore leaves pipes open";
       Edits = @(, @("    if (result != RDCUCL_OK)$NL        ClosePipes(inst);", "")) },
    @{ File = "rdcumden"; Name = "reset-begin-live"; Rule = "a pipe of a reset kept as open";
       Edits = @(, @("        PipeAt(inst, n)->Handle = NULL;     /* the layer below closes them */", "        ;")) },
    @{ File = "rdcumden"; Name = "suspend-live"; Rule = "submits while suspended";
       Edits = @(, @("    inst->Paused = TRUE;", "    inst->Paused = FALSE;")) },
    @{ File = "rdcumden"; Name = "suspend-no-cancel"; Rule = "transfers left in flight by a suspend";
       Edits = @(, @("        Settle(PipeAt(inst, n));$NL        if (handle != NULL && RdcuClPipeCancel(handle) == RDCUCL_E_KEPT)$NL            kept = TRUE;", "")) },
    @{ File = "rdcumden"; Name = "suspend-quiet-kept"; Rule = "a suspend answering QUIET with a transfer kept";
       Edits = @(, @("    return kept ? 0UL : RDCUCL_SUSPEND_QUIET;", "    return RDCUCL_SUSPEND_QUIET;")) },
    @{ File = "rdcumden"; Name = "resume-none"; Rule = "a resume does nothing";
       Edits = @(, @("    inst->Paused = FALSE;", "    ;")) },
    @{ File = "rdcumden"; Name = "notify-locked"; Rule = "a notification with the lock held";
       Edits = @(, @("        RdcuClUnlock(inst->Host, tok);$NL        if (fn == NULL)$NL            continue;$NL        fn(context);$NL        tok = RdcuClLock(inst->Host);", "        if (fn == NULL) {$NL            RdcuClUnlock(inst->Host, tok);$NL            continue;$NL        }$NL        fn(context);")) },
    @{ File = "rdcumden"; Name = "submit-locked"; Rule = "a submit with the lock held";
       Edits = @(, @("    RdcuClUnlock(inst->Host, tok);$NL    st = RdcuClXferSubmit(&s->X);$NL    if (st != RDCUCL_OK) {$NL        /* not sent", "    st = RdcuClXferSubmit(&s->X);$NL    RdcuClUnlock(inst->Host, tok);$NL    if (st != RDCUCL_OK) {$NL        /* not sent")) },
    @{ File = "rdcumden"; Name = "settle-suspend"; Rule = "a suspend does not wait for a submission on its way";
       Edits = @(, @("        Settle(PipeAt(inst, n));$NL        if (handle != NULL && RdcuClPipeCancel", "        if (handle != NULL && RdcuClPipeCancel")) },
    @{ File = "rdcumden"; Name = "settle-close"; Rule = "a close does not";
       Edits = @(, @("            Settle(p);$NL            (void)RdcuClPipeClose", "            (void)RdcuClPipeClose")) },
    @{ File = "rdcumden"; Name = "settle-cancel"; Rule = "a cancel does not";
       Edits = @(, @("    Settle(p);$NL    (void)RdcuClPipeCancel", "    (void)RdcuClPipeCancel")) },
    @{ File = "rdcumden"; Name = "settle-reset"; Rule = "a reset does not";
       Edits = @(, @("    for (n = 0; n < PipeCount(inst); n++)$NL        Settle(PipeAt(inst, n));", "")) },
    @{ File = "rdcumden"; Name = "starting-in"; Rule = "an input submission not counted";
       Edits = @(, @("    SubmitIn(p);$NL    tok = RdcuClLock(host);$NL    p->Starting--;", "    p->Starting--;$NL    SubmitIn(p);$NL    tok = RdcuClLock(host);")) },
    @{ File = "rdcumden"; Name = "starting-out"; Rule = "an output submission not counted";
       Edits = @(, @("    SubmitOut(p);$NL    tok = RdcuClLock(host);$NL    p->Starting--;", "    p->Starting--;$NL    SubmitOut(p);$NL    tok = RdcuClLock(host);")) },
    @{ File = "rdcumden"; Name = "stop-detach-busy"; Rule = "a stop of an instance being detached leaves the transfer";
       Edits = @(@("    if (busy && handle != NULL) {$NL", "    if (busy && waited == RDCUCL_WAIT_TIMED_OUT && handle != NULL) {$NL"),
                 @("    while (p->Slot[0].Busy && !p->Kept && p->Seq == seq) {$NL        RdcuClUnlock(inst->Host, tok);$NL        Pause(inst);$NL        tok = RdcuClLock(inst->Host);$NL    }$NL", "")) },
    @{ File = "rdcumden"; Name = "stop-reset-busy"; Rule = "a stop whose cancel a device reset refused leaves the transfer";
       Edits = @(, @("    while (p->Slot[0].Busy && !p->Kept && p->Seq == seq) {$NL        RdcuClUnlock(inst->Host, tok);$NL        Pause(inst);$NL        tok = RdcuClLock(inst->Host);$NL    }$NL", "")) },
    @{ File = "rdcumden"; Name = "open-interval"; Rule = "an interval stated at the open";
       Edits = @(, @("        caps.Interval = 0; ", "        caps.Interval = 1; ")) },
    @{ File = "rdcumden"; Name = "kept-drain"; Rule = "a stop waits for a kept output transfer";
       Edits = @(@("        busy = (BOOLEAN)(p->Slot[0].Busy && !p->Kept && p->Seq == seq);", "        busy = (BOOLEAN)(p->Slot[0].Busy && p->Seq == seq);"), @("    while (p->Slot[0].Busy && !p->Kept && p->Seq == seq) {", "    while (p->Slot[0].Busy && p->Seq == seq) {")) },
    @{ File = "rdcumden"; Name = "errors-eleven"; Rule = "a pipe given up at the eleventh failure";
       Edits = @(, @("p->Errors >= RDCUMD_ERRORS_MAX", "p->Errors > RDCUMD_ERRORS_MAX")) },
    @{ File = "rdcumdpk"; Name = "pk-data-no-status"; Rule = "a data byte with no status taken";
       Edits = @(, @("        if (!s->Running) return -1;", "        if (!s->Running) return 0;")) },
    @{ File = "rdcumdpk"; Name = "pk-undefined"; Rule = "an undefined status sent as one byte (WINUSB 1.4-pre)";
       Edits = @(, @("        if (!s->Need) return -1;", "        if (!s->Need) { s->Data[0]=b; return Emit(s,5,1,out); }")) },
    @{ File = "rdcumdpk"; Name = "pk-running"; Rule = "running status kept over a SysEx";
       Edits = @(, @("        s->Count=s->Need=s->Status=s->Running=0;", "        s->Count=s->Need=s->Status=0;")) },
    @{ File = "rdcumdpk"; Name = "pk-realtime"; Rule = "a real-time byte ends the message it is in";
       Edits = @(, @("    if (b>=0xf8) {", "    if (b>=0xf8) { s->Count=0;")) },
    @{ File = "rdcumdpk"; Name = "pk-sysex-end"; Rule = "a SysEx end with the wrong code index";
       Edits = @(, @("                cin=4+s->Count; s->Sysex=0;", "                cin=5; s->Sysex=0;")) },
    @{ File = "rdcumdpk"; Name = "pk-cable"; Rule = "the cable not in the packet";
       Edits = @(, @("    out[0]=(unsigned char)((s->Cable << 4) | cin);", "    out[0]=(unsigned char)cin;")) },
    @{ File = "rdcumdpk"; Name = "pk-dec-cable"; Rule = "a packet of any cable decoded";
       Edits = @(, @("    if (!p || !data || length!=4 || !(cables & (1u<<(p[0]>>4)))) return 0;$NL", "    (void)cables;$NL    if (!p || !data || length!=4 ) return 0;$NL")) },
    @{ File = "rdcumdpk"; Name = "pk-dec-size"; Rule = "a code index of the wrong size";
       Edits = @(, @("{0,0,2,3,3,1,2,3,3,3,3,3,2,2,3,1}", "{0,0,2,3,3,1,2,3,3,3,3,3,3,2,3,1}")) },
    @{ File = "rdcumdds"; Name = "ds-bounds"; Rule = "a descriptor past the end accepted";
       Edits = @(, @("(n = b[off]) < 2 || n > length - off) return 0;", "(n = b[off]) < 2) return 0;")) },
    @{ File = "rdcumdds"; Name = "ds-version"; Rule = "a MIDI 2.0 header accepted";
       Edits = @(, @("|| Word(p + 3) != 0x0100) return 0;", ") return 0;")) },
    @{ File = "rdcumdds"; Name = "ds-jack-duplicate"; Rule = "two jacks of one id accepted";
       Edits = @(, @("                if (kind[id]) return 0;", "                if (0) return 0;")) },
    @{ File = "rdcumdds"; Name = "ds-iso"; Rule = "an isochronous endpoint accepted";
       Edits = @(, @("((p[3] & 3) != 2 && (p[3] & 3) != 3) || mp < 4) continue;", "mp < 4) continue;")) },
    @{ File = "rdcumdds"; Name = "ds-names"; Rule = "the external jack's name not found";
       Edits = @(, @("                    for (s = 0; s < q[5]; s++) if (q[6 + 2 * s] == id) { name = str[k]; break; }$NL", "                    for (s = 0; s < q[5]; s++) ;$NL")) },
    @{ File = "rdcumdds"; Name = "ds-ports"; Rule = "a cable of an endpoint left without a port";
       Edits = @(, @("c < e->Cables && *ports < RDCUMD_MAX_PORTS; c++", "c + 1 < e->Cables && *ports < RDCUMD_MAX_PORTS; c++")) },
    @{ File = "rdcumdds"; Name = "ds-mark"; Rule = "the mark left off a name";
       Edits = @(, @("    for (i = 0; i < marks; i++) out[at++] = (unsigned short)(unsigned char)mark[i];", "")) },
    @{ File = "rdcumdds"; Name = "ds-maker"; Rule = "the maker's name left on a name too long";
       Edits = @(, @("            product += skip; pn -= skip;$NL            if (prefixed)", "            if (prefixed)")) }
)
# The copies above that rdcumdtu, on the captured set umtab over the fake
# lower edge, must catch as well (record 0020, section 5.1): the rules a
# device of one cable each way, bulk 64, reaches, and the lower edge's
# lock and context rules, which that fake checks.
$UmtabCatch = @(
    "w-stalled-in", "w-stalled-in-halt", "w-out-ring-drop", "out-ring-overrun", "cable-mask",
    "in-one-slot", "in-no-resubmit", "in-over-halt", "stall-slow", "out-stall-lost", "out-io-twice",
    "out-lost-silent", "out-no-timeout", "out-timeout-early", "write-dead", "run-gone", "detach-open",
    "attach-text", "alt-always-selected", "notify-locked", "submit-locked", "open-interval",
    "pk-sysex-end", "pk-dec-cable", "pk-dec-size", "ds-bounds", "ds-ports", "ds-mark"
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
        if ($C -ne "ow") {
            # The WDK /MD import library targets the OS CRT, which lacks _set_abort_behavior.
            $opts = @(if ($C -eq "msvc6") { "/Od" } elseif ($C -eq "msvc6o2") { "/O2" } else { "/O2", "/MD", "/DRDCU_TEST_LEGACY_CRT" })
            $i = @($inc | ForEach-Object { "-I$_" })
            $stamp = Get-TestStamp "cl.exe" (@($srcs) + $HostTestManifestInputs) $inc "-nologo -W3 /WX $($opts -join ' ') $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestCl $exe -nologo -W3 /WX @opts @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX @opts @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log }; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            $stamp = Get-TestStamp "wcl386.exe" (@($srcs) + $HostTestManifestInputs) $inc "-zq -w3 -we -bt=nt $($i -join ' ') -fe=$exe -fo=$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @i "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $built = $LASTEXITCODE }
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
$Source = @{}
foreach ($f in @("rdcumden", "rdcumdpk", "rdcumdds", "rdcumdum")) {
    $Source[$f] = [System.IO.File]::ReadAllText((Join-Path $Midi "$f.c"))
}
foreach ($c in $Compiler) {
    $dir = Join-Path $Out $c
    New-Item -ItemType Directory -Force -Path $dir | Out-Null
    $oldPath = $env:PATH
    $oldInc = $env:INCLUDE
    $oldLib = $env:LIB
    try {
        if ($c -eq "msvc6" -or $c -eq "msvc6o2") {
            if (-not $env:RDCU_MSVC6) { Write-Host "$c`: RDCU_MSVC6 not set"; $bad = $true; continue }
            $m = $env:RDCU_MSVC6
            $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$oldPath"
            $env:INCLUDE = "$m\VC98\INCLUDE"
            $env:LIB = "$m\VC98\LIB"
            $kitDirs = @("$m\VC98\BIN", "$m\Common\MSDev98\Bin")
        } elseif ($c -eq "wdk7") {
            if (-not $env:RDCU_WDK71) { Write-Host "$c`: RDCU_WDK71 not set"; $bad = $true; continue }
            $w = $env:RDCU_WDK71
            $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$oldPath"
            $env:INCLUDE = "$w\inc\api;$w\inc\crt"
            $env:LIB = "$w\lib\Crt\amd64;$w\lib\wnet\amd64"
            $kitDirs = @("$w\bin\x86\amd64", "$w\bin\x86")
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
            $targs = @(); if ($TestArgs.ContainsKey($t)) { $targs = $TestArgs[$t] }
            try { $outText = Invoke-SuiteTestImage $exe @targs 2>&1; $rc = $LASTEXITCODE } finally { Exit-TestLock $exe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $c, $t, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        if ($NoMutants) { continue }
        # Each copy's verdicts, M its own and U in rdcumdtu where it is run
        # there: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $text = $Source[$mu.File]
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in {2}.c" -f $c, $mu.Name, $mu.File)
                return @{ M = "not applied"; U = $null }
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            $mfile = Join-Path $mdir ($mu.File + ".c")
            [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
            # the pure part's copies against its own test, the engine's
            # against the engine's
            $mt = if ($mu.File -eq "rdcumden") { "rdcumdte" } elseif ($mu.File -eq "rdcumdum") { "rdcumdt2" } else { "rdcumdtp" }
            $msrc = @($Tests[$mt] | ForEach-Object { if ($_ -eq "$Midi\$($mu.File).c") { $mfile } else { $_ } })
            $mexe = Build-Test $c $mdir $mt $msrc
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return @{ M = "build failed"; U = $null }
            }
            # a broken copy may fault, and its runtime's report on standard
            # error must not stop this script
            $ErrorActionPreference = "Continue"
            try { $mout = @(Invoke-SuiteTestImage $mexe 2>&1 | ForEach-Object { "$_" }); $mrc = $LASTEXITCODE } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^(rdcumdte:|FAIL)" } | Select-Object -Last 1)
            if ($mrc -eq 0) {
                Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT" -f $c, $mu.Name, $mu.Rule)
                $m = "not caught"
            } else {
                $m = "caught"
                Write-Host ("{0} mutant {1}: caught, exit {2}, {3}" -f $c, $mu.Name, $mrc, $summary)
            }
            if (@("w-stalled-in", "w-stalled-in-halt", "w-out-ring-drop") -contains $mu.Name) {
                $tdir = Join-Path $mdir "ump"
                $tsrc = @($Tests["rdcumdt2"] | ForEach-Object { if ($_ -eq "$Midi\$($mu.File).c") { $mfile } else { $_ } })
                $texe = Build-Test $c $tdir "rdcumdt2" $tsrc
                if ($texe -eq "") { return @{ M = "UMP build failed"; U = $null } }
                try { Invoke-SuiteTestImage $texe | ForEach-Object { Write-Host "   $_" }; $trc = $LASTEXITCODE } finally { Exit-TestLock $texe }
                if ($trc -eq 0) { return @{ M = "not caught in UMP"; U = $null } }
                Write-Host ("{0} mutant {1}: caught in rdcumdt2" -f $c, $mu.Name)
            }
            if ($UmtabCatch -notcontains $mu.Name) { return @{ M = $m; U = $null } }
            # the same copy in the suite on the captured set
            $udir = Join-Path $mdir "umtab"
            $usrc = @($Tests["rdcumdtu"] | ForEach-Object { if ($_ -eq "$Midi\$($mu.File).c") { $mfile } else { $_ } })
            $uexe = Build-Test $c $udir "rdcumdtu" $usrc
            if ($uexe -eq "") {
                Write-Host ("{0} mutant {1} in rdcumdtu: BUILD FAILED" -f $c, $mu.Name)
                return @{ M = $m; U = "build failed" }
            }
            $uargs = $TestArgs["rdcumdtu"]
            $ErrorActionPreference = "Continue"
            try { $uout = @(Invoke-SuiteTestImage $uexe @uargs 2>&1 | ForEach-Object { "$_" }); $urc = $LASTEXITCODE } finally { Exit-TestLock $uexe }
            $ErrorActionPreference = "Stop"
            $usum = ($uout | Where-Object { $_ -match "^(rdcumdtu:|FAIL)" } | Select-Object -Last 1)
            if ($urc -eq 0) {
                Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT in rdcumdtu" -f $c, $mu.Name, $mu.Rule)
                return @{ M = $m; U = "not caught" }
            }
            Write-Host ("{0} mutant {1} in rdcumdtu: caught, exit {2}, {3}" -f $c, $mu.Name, $urc, $usum)
            return @{ M = $m; U = "caught" }
        }
        $caught = @($verdicts | Where-Object { $_.M -eq "caught" }).Count
        $ucaught = @($verdicts | Where-Object { $_.U -eq "caught" }).Count
        if ($caught -ne $Mutants.Count -or @($verdicts | Where-Object { $null -ne $_.U -and $_.U -ne "caught" }).Count -ne 0) { $bad = $true }
        Write-Host ("{0} mutants: {1} of {2} caught" -f $c, $caught, $Mutants.Count)
        Write-Host ("{0} mutants in rdcumdtu: {1} of {2} caught" -f $c, $ucaught, $UmtabCatch.Count)
    } finally {
        $env:PATH = $oldPath
        $env:INCLUDE = $oldInc
        $env:LIB = $oldLib
    }
}
if ($bad) { exit 1 }
exit 0
