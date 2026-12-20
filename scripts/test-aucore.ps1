# test-aucore.ps1 - the host test of the audio core's class table
# (src\class\audio\rdcuaucl.c; design record 0043, section 11; roadmap task
# 7.10, its second step), built and run with the project's compilers on the
# build host (Windows), as console programs with each compiler's own C
# library (a host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-aucore.ps1
#       [-Compiler msvc6,ow] [-Out <dir>] [-Rebuild]
#       [-NoMutants] [-AlterJobs <n>]
#
# The test: tests\host\rdcuautt.c, the class table with the stream engine
# under it on the fake lower edge (tests\host\rdcuclfl.c, its class requests
# answered by the test's device model) bound to the fake host
# (tests\host\rdcuclfh.c by rdcuclfb.c, with its stacks rdcuclfw.c). The
# DOS host's audio and MIDI bridges (record 0105) use the same fake lower
# edge. rdcuaubq.c supplies a stand-in producer for the sound bridge.
# Each altered copy runs its corresponding test with one rule broken.
# The sound bridge copies must fail their expected check. The missing
# peer callback is exercised in a separate process. Exit 0
# when the test built without a warning and passed, and every mutant was
# caught; 1 otherwise.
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
if ($Out -eq "") { $Out = Join-Path $Root "out\aucore-test" }
$Out = Resolve-HostTestOut $Out
$MissingPeerMarker = "rdcuaubq: polling without a peer callback"

$Audio = "$Root\src\class\audio"
$H = "$Root\tests\host"
$WatchRefs = Join-Path $H "rdcuauwk.h"
$Core = @("$Audio\rdcuaucl.c", "$Audio\rdcuaues.c", "$Audio\rdcuaupl.c", "$Audio\rdcuaura.c",
          "$Audio\rdcuaufb.c", "$Audio\rdcuaupc.c", "$Audio\rdcuaucv.c", "$Audio\rdcuauck.c",
          "$Audio\rdcuaudv.c", "$Audio\rdcuaudd.c", "$Audio\rdcuaud1.c", "$Audio\rdcuaum1.c",
          "$Audio\rdcuaufm.c", "$Audio\rdcuaud3.c", "$Audio\rdcuaulv.c", "$Audio\rdcuaucp.c", "$Audio\rdcuauca.c", "$Audio\rdcuauvo.c", "$Audio\rdcuauct.c")
$Midi = "$Root\src\class\midi"
$Fake = @("$H\rdcuclfl.c", "$H\rdcuclfb.c", "$H\rdcuclfh.c", "$H\rdcuclfw.c")
$Sound = @("$Audio\rdcuauen.c", "$Audio\rdcuausy.c")
$MidiCore = @("$Midi\rdcumden.c", "$Midi\rdcumdpk.c", "$Midi\rdcumdds.c", "$Midi\rdcumdum.c")
$Tests = [ordered]@{
    "rdcuautt" = @("$H\rdcuautt.c") + $Fake + $Core
    "rdcuautb" = @("$H\rdcuautb.c", "$Audio\rdcuaubr.c", "$Audio\rdcuaugl.c", "$Audio\rdcuaufe.c") + $Fake + $Core + $Sound
    "rdcuaubq" = @("$H\rdcuaubq.c") + $Sound
    "rdcuautm" = @("$H\rdcuautm.c", "$Audio\rdcuaumb.c") + $Fake + $MidiCore + $Sound
}
$Inc = @("$Audio", "$Midi", "$Root\src\include", "$H")

$NL = "`r`n"
# Each mutant: a name, the rule it breaks, the file it alters (rdcuaucl.c
# unless File gives another), and its edits (fragment, replacement).
$Mutants = @(
    @{ Name = "start-ignores-device-failure"; Rule = "START succeeds when the device refuses"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "failed START returns busy";
       Edits = @(, @("        if (hw_start(a, s->dir) != 0) {$NL            s->running = 0;$NL            return WINE_BUSY;$NL        }", "        (void)hw_start(a, s->dir);")) },
    @{ Name = "start-leaves-stream-running"; Rule = "START failure keeps the stream running"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "failed START delivers no audio after hardware recovers";
       Edits = @(, @("        if (hw_start(a, s->dir) != 0) {$NL            s->running = 0;", "        if (hw_start(a, s->dir) != 0) {")) },
    @{ Name = "open-ignores-device-failure"; Rule = "OPEN succeeds when the device refuses"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "failed OPEN returns busy";
       Edits = @(, @("        s->used = 0;$NL        return WINE_BUSY;", "        s->used = 0;$NL        return WINE_OK;")) },
    @{ Name = "open-leaks-stream-number"; Rule = "OPEN failure consumes a stream number"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "failed OPEN releases the first stream number";
       Edits = @(, @("        s->used = 0;$NL        return WINE_BUSY;", "        return WINE_BUSY;")) },
    @{ Name = "playback-running-offset"; Rule = "a running offset disagrees with the shared counter at rollover"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "playback preserves exact PCM through counter wrap";
       Edits = @( @("avail, i, bs", "avail, i, running, bs"),
                  @("    for (i = 0; i < (u32)n; i++) {", "    running = rd % size;$NL    for (i = 0; i < (u32)n; i++) {"),
                  @("u32 off = rd % size, tail = size - off;", "u32 off = running, tail = size - off;"),
                  @("        rd += s->fsz;", "        running = (running + s->fsz) % size;") ) },
    @{ Name = "playback-no-split"; Rule = "a frame is read past the physical ring end"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "playback preserves exact PCM through counter wrap";
       Edits = @(, @("u32 off = rd % size, tail = size - off;", "u32 off = rd % size, tail = s->fsz;")) },
    @{ Name = "capture-no-split"; Rule = "a frame is written past the physical ring end"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Wave.After[i] == 0xA5";
       Edits = @(, @("u32 off = wr % size, tail = size - off;", "u32 off = wr % size, tail = s->fsz;")) },
    @{ Name = "padding-no-split"; Rule = "a silence frame is written past the physical ring end"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Wave.After[i] == 0xA5";
       Edits = @(, @("u32 off = wr % r->size, tail = r->size - off;", "u32 off = wr % r->size, tail = s->fsz;")) },
    @{ Name = "open-leaves-gone"; Rule = "a reopened ring stays marked gone"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Producer.Ring.flags == RF_OVERRUN";
       Edits = @(, @("    r->flags &= ~RF_GONE;", "")) },
    @{ Name = "start-ignores-gone-device"; Rule = "start accepts a device marked gone"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "start refuses a removed device with playback capability";
       Edits = @(, @("if (s->removed || !a || a->gone || !AE_HAS(a, s->dir) ||", "if (s->removed || !a || !AE_HAS(a, s->dir) ||")) },
    @{ Name = "start-ignores-gone-ring"; Rule = "start accepts a ring marked gone"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "start refuses a ring marked gone";
       Edits = @(, @(" ||${NL}            (r && (r->flags & RF_GONE))", "")) },
    @{ Name = "start-revives-stale-handle"; Rule = "re-registration revives an old stream"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "start refuses a stale handle after re-registration";
       Edits = @(, @("if (s->removed || !a || a->gone", "if (!a || a->gone")) },
    @{ Name = "sound-no-peer-check"; Rule = "a peer with the wrong magic is accepted"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "!aeng_busy(&Output[0], 0) && !Published.state && Published.beat == 2";
       Edits = @(, @("p && p->magic == WINBR_MAGIC", "p != NULL")) },
    @{ Name = "sound-no-size-check"; Rule = "a mismatched ring size is accepted"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "mismatched ring size";
       Edits = @(, @(" || r->size != size", "")) },
    @{ Name = "sound-tick-bad-size"; Rule = "timer service reads a ring whose size changed"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Producer.Ring.rd == 0";
       Edits = @(, @("r->size == s->bridge_size ? r : NULL", "r->size ? r : NULL")) },
    @{ Name = "sound-no-ring-magic"; Rule = "a ring with the wrong magic is accepted"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "wrong ring magic";
       Edits = @(, @("r->magic != WINRING_MAGIC || ", "")) },
    @{ Name = "sound-no-direct-ring"; Rule = "playback does not use the producer ring"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Producer.Ring.rd == Producer.Ring.wr";
       Edits = @(, @("        s->direct = r;${NL}        s->bridge_size = size;", "        s->bridge_size = size;")) },
    @{ Name = "sound-no-rate-conversion"; Rule = "the device rate replaces the producer rate"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "count >= 4797 && count <= 4815";
       Edits = @(, @("rs_init(&s->rs, p->rate, adevs[d]->out.rate);", "rs_init(&s->rs, adevs[d]->out.rate, adevs[d]->out.rate);")) },
    @{ Name = "sound-no-seq-restart"; Rule = "a changed producer sequence keeps the old stream"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Producer.Ring.rd == 512 * 4";
       Edits = @(, @("p != brc_peer || p->seq != brc_seq ||", "p != brc_peer ||")) },
    @{ Name = "sound-no-state-check"; Rule = "a stopped producer keeps playing"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "!aeng_busy(&Output[0], 0) && !Published.state && Published.beat == 1";
       Edits = @(, @(" || p->state != 1", "")) },
    @{ Name = "sound-no-close"; Rule = "the stream remains after the peer or output disappears"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "!aeng_busy(&Output[0], 0) && !Published.state && Published.beat == 3";
       Edits = @(, @("        brc_close();${NL}        return;${NL}    }${NL}    if (brc_sid", "        return;${NL}    }${NL}    if (brc_sid")) },
    @{ Name = "sound-no-beat"; Rule = "the consumer heartbeat never advances"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Published.beat == 21";
       Edits = @(, @("    brc_own.beat++;", "")) },
    @{ Name = "sound-no-output-count"; Rule = "the consumer omits its output count"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Published.outs == (2 | WINBR_HASMIDI)";
       Edits = @(, @("MIN(n, 0x7F) | (mo ? WINBR_HASMIDI : 0)", "(n & 0x80) | (mo ? WINBR_HASMIDI : 0)")) },
    @{ Name = "sound-no-midi-bit"; Rule = "the consumer omits MIDI from outs"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Published.outs == WINBR_HASMIDI";
       Edits = @(, @("(mo ? WINBR_HASMIDI : 0)", "0")) },
    @{ Name = "sound-last-midi-out"; Rule = "the last MIDI output gets the bytes"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "a == &Midi[0]";
       Edits = @(, @("if (!mo && adevs[i]->midiout", "if (adevs[i]->midiout")) },
    @{ Name = "sound-midi-reordered"; Rule = "MIDI output bytes are taken in reverse within each chunk"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Sent[i] == (u8)i";
       Edits = @(, @("(q->rd + n) % WINBR_MQ", "(q->rd + chunk - 1 - n) % WINBR_MQ")) },
    @{ Name = "sound-midi-stall-on-gone"; Rule = "a gone MIDI output stalls the producer's queue"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "a MIDI output that answers gone does not stall the queue";
       Edits = @(, @("if (a && a->ops->midi(a, b, (int)chunk) == 1) break;", "if (a && a->ops->midi(a, b, (int)chunk) != 0) break;")) },
    @{ Name = "sound-midi-drop-busy"; Rule = "busy MIDI output loses the queued bytes"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "!SentCount && Producer.Midi.rd == WINBR_MQ - 4";
       Edits = @(, @("if (a && a->ops->midi(a, b, (int)chunk) == 1) break;", "if (a) a->ops->midi(a, b, (int)chunk);")) },
    @{ Name = "sound-midi-unrequested"; Rule = "MIDI input is opened without a MIDN request"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "MIDI input without MIDN stays closed";
       Edits = @(, @(" || q->rsv != WINBR_MIDIIN", "")) },
    @{ Name = "sound-midi-overrun"; Rule = "a full input queue requests a byte from the device"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "full MIDI input queue does not read the device";
       Edits = @(, @("    pending = iq->wr - iq->rd;", "    pending = iq->wr - iq->rd;$NL    if (pending == WINBR_MQ) mi->ops->midiin(mi, b, 1, 0);")) },
    @{ Name = "sound-no-missing-peer-call-guard"; Rule = "a missing peer callback is called"; File = "rdcuauen.c"; Test = "rdcuaubq"; MissingPeer = $true;
       Edits = @(, @("return host.bridge_peer && host.bridge_ring && host.bridge_publish;", "return host.bridge_ring && host.bridge_publish;")) },
    @{ Name = "sound-no-shutdown-report"; Rule = "shutdown leaves the last consumer report visible"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "!Published.state && !Published.outs";
       Edits = @(, @("if (brc_enabled()) host.bridge_publish(&brc_own);", "")) },
    @{ Name = "sound-zero-pcm"; Rule = "a zero PCM size is accepted"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "zero PCM size";
       Edits = @(, @("if (size >= 4 &&", "if ((!size || size >= 4) &&")) },
    @{ Name = "sound-non-power-of-two-pcm"; Rule = "a non-power-of-two PCM size is accepted"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "PCM size is not a power of two";
       Edits = @(, @("!(size & (size - 1))", "!(size & 3)")) },
    @{ Name = "sound-exclusive-pcm-bound"; Rule = "exactly 1 MiB of PCM is rejected"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "exactly 1 MiB of mapped PCM is accepted";
       Edits = @(, @("size <= WINBR_PCM_MAX", "size < WINBR_PCM_MAX")) },
    @{ Name = "sound-no-pcm-bound"; Rule = "a mapped PCM ring beyond the supported size is accepted"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "PCM exceeds the supported bound";
       Edits = @(, @(" && size <= WINBR_PCM_MAX", "")) },
    @{ Name = "sound-short-header"; Rule = "a partial ring header is accepted"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "truncated ring header";
       Edits = @(, @("mapped < sizeof(*r) || ", "")) },
    @{ Name = "sound-short-pcm"; Rule = "equal PCM sizes are accepted despite a short mapping"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "equal claims exceed the mapping";
       Edits = @(, @(" || size > mapped - sizeof(*r)", "")) },
    @{ Name = "sound-short-midi-out"; Rule = "a partial output queue is read"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "aeng_busy(&Output[0], 0) && !SentCount && !Opens";
       Edits = @(, @(" || tail < sizeof(*q)", "")) },
    @{ Name = "sound-short-midi-in"; Rule = "a partial input queue is filled"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "SentCount == 1 && !Opens && !InputRead";
       Edits = @(, @("tail - sizeof(*q) < sizeof(*iq) || ", "")) },
    @{ Name = "sound-unaligned-pcm"; Rule = "a misaligned cursor is decoded"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Producer.Ring.rd == RING_SIZE - 1";
       Edits = @(, @("    if (s->bridge_size && (rd & 3)) return 0;", "")) },
    @{ Name = "sound-excess-pcm"; Rule = "overwritten PCM remains in the reported backlog"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Producer.Ring.wr - Producer.Ring.rd <= RING_SIZE";
       Edits = @(, @("    if (pending > size) {", "    if (!pending) {")) },
    @{ Name = "sound-pcm-recovery-rounds-down"; Rule = "recovery plays a partially overwritten frame"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "first decoded frame survives the one-byte overwrite";
       Edits = @(, @("skip += (s->fsz - skip % s->fsz) % s->fsz;", "skip -= skip % s->fsz;")) },
    @{ Name = "sound-midi-out-wide-counter"; Rule = "output slot arithmetic fails at 32-bit rollover"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Sent[i] == 0x70 + i";
       Edits = @(, @("(q->rd + n) % WINBR_MQ", "((u64)q->rd + n) % WINBR_MQ")) },
    @{ Name = "sound-midi-in-wide-counter"; Rule = "input slot arithmetic fails at 32-bit rollover"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Producer.Input.q[(start + i) % WINBR_MQ] == 0x80 + i";
       Edits = @(, @("(iq->wr + n) % WINBR_MQ", "((u64)iq->wr + n) % WINBR_MQ")) },
    @{ Name = "sound-midi-out-bad-occupancy"; Rule = "invalid output queue occupancy is drained"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "!SentCount && Producer.Midi.rd == start";
       Edits = @(, @("pending <= WINBR_MQ", "pending <= WINBR_MQ + 1")) },
    @{ Name = "sound-midi-in-bad-occupancy"; Rule = "invalid input queue occupancy is filled"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "!InputRead && Producer.Input.wr == start + WINBR_MQ + 1";
       Edits = @(, @("while (pending < WINBR_MQ)", "while (pending != WINBR_MQ)")) },
    @{ Name = "sound-shutdown-input"; Rule = "shutdown leaves the MIDI input open"; File = "rdcuauen.c"; Test = "rdcuaubq";
       Assertion = "Closes == Opens && Opens == 1";
       Edits = @(, @("    brc_in_close();${NL}    brc_own.outs = 0;", "    brc_own.outs = 0;")) },
    @{ Name = "bridge-no-retry-hold"; Rule = "a failed stream can be restarted immediately"; File = "rdcuaubr.c"; Test = "rdcuautb";
       Edits = @(, @("            if (elapsed < RDCU_AUBR_RETRY_MS) {", "            if (elapsed == RDCU_AUBR_RETRY_MS) {")) },
    @{ Name = "bridge-no-auto-restart"; Rule = "a held stream is never restarted by work"; File = "rdcuaubr.c"; Test = "rdcuautb";
       Edits = @(, @("        st = RdcuAuClStart(br->Audio, &d->Start, &d->Stream);", "        if (d->Held) continue;${NL}        st = RdcuAuClStart(br->Audio, &d->Start, &d->Stream);")) },
    @{ Name = "bridge-retry-gone"; Rule = "a gone device is retried after a failed start"; File = "rdcuaubr.c"; Test = "rdcuautb";
       Edits = @(, @("        if (st == RDCUCL_E_GONE || br->Gone || RdcuAuClGone(br->Audio)) {", "        if (st == RDCUCL_E_CANCELLED) {")) },
    @{ Name = "bridge-ended-clears-running"; Rule = "an ended stream bypasses the engine's idle stop"; File = "rdcuaubr.c"; Test = "rdcuautb";
       Edits = @(, @("    d->FailedAt = aeng_ms();${NL}}", "    d->FailedAt = aeng_ms();${NL}    if (d->Start.Capture) d->Bridge->Glue.Dev.in.running = 0;${NL}    else d->Bridge->Glue.Dev.out.running = 0;${NL}}")) },
    @{ Name = "bridge-no-mixer-gone-stop"; Rule = "removal during a mixer write waits for another work pass"; File = "rdcuaubr.c"; Test = "rdcuautb";
       Edits = @(, @("    if (br->Gone || RdcuAuClGone(br->Audio))${NL}        goto stops;${NL}", "")) },
    @{ Name = "stream-stop-ignores-gone"; Rule = "a stopping stream misses device removal"; File = "rdcuaues.c"; Test = "rdcuautb";
       Edits = @(@("    if (st == RDCUCL_E_GONE)${NL}        es->Gone = TRUE;${NL}    if (es->Feedforward)", "    if (!stop && st == RDCUCL_E_GONE)${NL}        es->Gone = TRUE;${NL}    if (es->Feedforward)"),
                 @("    if (st == RDCUCL_E_GONE)${NL}        es->Gone = TRUE;${NL}    es->Stats.DataXfers++;", "    if (!stop && st == RDCUCL_E_GONE)${NL}        es->Gone = TRUE;${NL}    es->Stats.DataXfers++;")) },
    @{ Name = "bridge-midi-publish-before-run"; Rule = "a failed reattach exposes the new MIDI instance"; File = "rdcuaumb.c"; Test = "rdcuautm";
       Edits = @(@("        p->Output = output;${NL}        if", "        p->Output = output;${NL}        a->gone = 0;${NL}        p->Ops.midi = output ? MbMidi : NULL;${NL}        p->Ops.midiin = input ? MbMidiIn : NULL;${NL}        a->ops = &p->Ops;${NL}        a->priv = p;${NL}        if"),
                   @("                p->Midi = NULL;${NL}                RdcuAuMbDetach", "                RdcuAuMbDetach")) },
    @{ Name = "bridge-midi-unprobed-revive"; Rule = "RUN clears the retry without checking the pipe"; File = "rdcuaumb.c"; Test = "rdcuautm";
       Edits = @(, @("            if (st == RDCUCL_OK)${NL}                st = RdcuMdWrite(p->Midi, p->Index, p->Queue, 0, &used);${NL}", "")) },
    @{ Name = "admission-keeps-clock"; Rule = "a refused admission keeps the clock claim"; Test = "rdcuautb";
       Edits = @(, @("fail:${NL}    if (st == RDCUCL_E_GONE)${NL}        inst->Gone = TRUE;${NL}    if (slot->Claimed)", "fail:${NL}    if (st == RDCUCL_E_GONE)${NL}        inst->Gone = TRUE;${NL}    if (slot->Claimed && cfg.Admit == NULL)")) },
    @{ Name = "bridge-midi-busy-loop"; Rule = "a full core ring asks for immediate work"; File = "rdcuaumb.c"; Test = "rdcuautm";
       Edits = @(, @("            wait = RDCU_AUMB_POLL_MS;", "            wait = 0;")) },
    @{ Name = "bridge-midi-latch-write-gone"; Rule = "a write marks the device gone"; File = "rdcuaumb.c"; Test = "rdcuautm";
       Edits = @(, @("        p->ReviveOwed = TRUE;", "        p->Gone = TRUE;")) },
    @{ Name = "bridge-midi-no-revive-hold"; Rule = "a port is revived before the retry deadline"; File = "rdcuaumb.c"; Test = "rdcuautm";
       Edits = @(, @("        if (p->ReviveOwed && aeng_ms() - p->FailedAt >= MB_RETRY_MS) {", "        if (p->ReviveOwed) {")) },
    @{ Name = "bridge-midi-prefix"; Rule = "bytes already accepted stay at the head"; File = "rdcuaumb.c"; Test = "rdcuautm";
       Edits = @(, @("p->Queue[i] = p->Queue[i + used];", "p->Queue[i] = p->Queue[i + 0];")) },
    @{ Name = "bridge-midi-open"; Rule = "MIDI input reads before the deferred open"; File = "rdcuaumb.c"; Test = "rdcuautm";
       Edits = @(, @(" || !p->InRunning || max < 0", " || max < 0")) },
    @{ Name = "bridge-midi-ump-directions"; Rule = "UMP input-only blocks are given outputs"; File = "rdcuaumb.c"; Test = "rdcuautm";
       Edits = @(, @("info.Ump ? (info.OutputMask & (1UL << i)) != 0 : i < info.Outputs", "i < info.Outputs")) },
    @{ Name = "v1-version-not-passed"; Rule = "Audio 1.0 version not passed to engine";
       Edits = @(, @("    cfg.Version = inst->Info.Version;", "    cfg.Version = 0;")) },
    @{ Name = "v1-d7-not-passed"; Rule = "MPO control not passed to engine";
       Edits = @(, @("    cfg.EpControls = alt->EpControls;", "    cfg.EpControls = 0;")) },
    @{ Name = "v1-tag-not-passed"; Rule = "MPO IN wire tag not passed to engine";
       Edits = @(, @("    cfg.FormatTag = alt->FormatTag;", "    cfg.FormatTag = 0;")) },
    @{ Name = "v1-synch-not-passed"; Rule = "adaptive source synch endpoint not passed";
       Edits = @(, @("(cfg.Version == 1 && RdcuUacPlanSync(alt) == 2)))", "(0)))")) },
    @{ Name = "mixer-capture-unasked"; Rule = "partial capture SET rewrites unasked hardware channels";
       Edits = @(, @("l->Range, l->Have & l->OwnedVolume, l->Level,", "l->Range, l->Have, l->Level,")) },
    @{ Name = "mixer-channel-zero"; Rule = "Feature Unit channel lost from wValue";
       Edits = @(@(("                     UAC_BYTE selector, unsigned char *bytes, unsigned int *length, UCHAR channel)",
                   "{",
                   "    RDCUCL_INST *inst = (RDCUCL_INST *)context;",
                   "    UCHAR setup[8];",
                   "    ULONG moved = 0;",
                   "    RDCUCL_STATUS st;",
                   "",
                   "" -join $NL), ("                     UAC_BYTE selector, unsigned char *bytes, unsigned int *length, UCHAR channel)",
                   "{",
                   "    RDCUCL_INST *inst = (RDCUCL_INST *)context;",
                   "    UCHAR setup[8];",
                   "    ULONG moved = 0;",
                   "    RDCUCL_STATUS st;",
                   "",
                   "    (void)channel;",
                   "" -join $NL)),
                 @("    setup[2] = channel;$NL", "    setup[2] = 0;$NL")) },
    @{ Name = "mixer-uac1-selector"; Rule = "1.0 selector sent with 2.0's control selector";
       Edits = @(, @("        if (is_selector) sel = 0;", "        if (is_selector) sel = 1;")) },
    @{ Name = "mixer-reset-known"; Rule = "levels not invalidated by an ended reset";
       Edits = @(, @("    AuMixerInvalidate(inst);$NL    inst->AltSeq = ended;", "    inst->AltSeq = ended;")) },
    @{ Name = "mixer-cap-master"; Rule = "a capture master changes only one cached channel";
       Edits = @(, @("        if (volume && l->Map.VolumeMode == UAC_VOL_MASTER) {$NL            first = 0; last = (unsigned int)m->Caps.Channels[1];$NL        }$NL", "")) },
    @{ Name = "mixer-no-source-restore"; Rule = "owned selector not restored";
       Edits = @(, @("    m->RestoreSource = m->OwnedSource;", "    m->RestoreSource = 0;")) },
    @{ Name = "mixer-software-gain"; Rule = "software gains not passed upward";
       Edits = @(@("void RdcuAuClGains(RDCUCL_INST *inst, unsigned long *gain)$NL{$NL    ULONG n;$NL", "void RdcuAuClGains(RDCUCL_INST *inst, unsigned long *gain)$NL{$NL    ULONG n;$NL    (void)inst;$NL"),
                 @("        gain[n] = inst->Mixer != NULL ? (unsigned long)inst->Mixer->Render.Gain[n] : UAC_VOL_UNITY;$NL", "        gain[n] = UAC_VOL_UNITY;$NL")) },
    @{ Name = "ring-not-passed"; Rule = "the host's ring not given to the engine";
       Edits = @(, @("    cfg.RingBytes = start->RingBytes;", "    cfg.RingBytes = 0;")) },
    @{ Name = "ring-checked-late"; Rule = "a ring under three transfers found only after the clock and the alternate";
       Edits = @(, @("    st = RdcuAuEsCheck(&cfg);$NL    if (st != RDCUCL_OK)$NL        return st;", "    st = RDCUCL_OK;")) },
    @{ Name = "clock-not-set"; Rule = "a 2.0 start sets no clock";
       Edits = @(, @("        rc = RdcuUacClockSet(&inst->Clocks, &inst->Walk, alt->Terminal, (unsigned int)start->Rate,$NL                             &slot->Path);",
                     "        (void)alt; rc = UAC_OK;")) },
    @{ Name = "clock-not-released"; Rule = "a stop keeps the clock's claim";
       Edits = @(, @("    if (slot->Claimed) {$NL        RdcuUacClockRelease(&inst->Clocks, &slot->Path, (unsigned int)slot->Rate);$NL        slot->Claimed = FALSE;$NL    }$NL    AuHold(inst, slot);$NL    return st;", "    AuHold(inst, slot);$NL    return st;")) },
    @{ Name = "release-never"; Rule = "the alternate never put back to 0";
       Edits = @(, @("            st = RdcuAuEsRelease(slot->Es, &wait);", "            st = RDCUCL_OK;")) },
    @{ Name = "release-while-suspended"; Rule = "a release sent to a suspended device";
       Edits = @(, @("        if (!slot->Running && !inst->Suspended && slot->Es != NULL &&", "        if (!slot->Running && slot->Es != NULL &&")) },
    @{ Name = "suspend-no-stop"; Rule = "a suspend leaves the streams running";
       Edits = @(, @("        if (AuStopSlot(inst, slot, FALSE) == RDCUCL_E_KEPT)$NL            quiet = FALSE;$NL", "")) },
    @{ Name = "suspend-quiet-kept"; Rule = "QUIET answered while a kept transfer is held";
       Edits = @(, @("    if (inst->Held != 0)$NL        quiet = FALSE;$NL", "")) },
    @{ Name = "suspend-not-told"; Rule = "a stream the suspend ended not told";
       Edits = @(, @("        AuTell(slot, told, RDCUCL_E_CANCELLED);$NL    }$NL    if (inst->Held", "    }$NL    if (inst->Held")) },
    @{ Name = "start-while-suspended"; Rule = "a start taken between Suspend and Resume";
       Edits = @(, @("    if (inst->Suspended)$NL        return RDCUCL_E_REFUSED;$NL    if (RdcuUacPlanPick", "    if (RdcuUacPlanPick")) },
    @{ Name = "resume-lost-kept"; Rule = "the alternates kept after a resume from a re-initialization";
       Edits = @(@("static RDCUCL_STATUS AuResume(RDCUCL_INST *inst, ULONG hint)$NL{$NL    ULONG i;$NL", "static RDCUCL_STATUS AuResume(RDCUCL_INST *inst, ULONG hint)$NL{$NL"),
                 @("$NL    inst->Suspended = FALSE;$NL", "$NL    (void)hint;$NL    inst->Suspended = FALSE;$NL"),
                 @("    if (hint != RDCUCL_RESUME_SAME)$NL        for (i = 0; i < inst->Slots; i++)$NL            RdcuUacPaceAltInit(&inst->Slot[i].Alt);$NL", "")) },
    @{ Name = "resume-same-forgets"; Rule = "the alternates forgotten after a resume SAME";
       Edits = @(@("static RDCUCL_STATUS AuResume(RDCUCL_INST *inst, ULONG hint)$NL{$NL    ULONG i;$NL$NL", "static RDCUCL_STATUS AuResume(RDCUCL_INST *inst, ULONG hint)$NL{$NL    ULONG i;$NL$NL    (void)hint;$NL"),
                 @("    if (hint != RDCUCL_RESUME_SAME)$NL        for (i = 0; i < inst->Slots; i++)$NL", "    for (i = 0; i < inst->Slots; i++)$NL")) },
    @{ Name = "reset-closes-stale"; Rule = "a stream's pipes closed again after a reset closed them";
       Edits = @(@("    RDCUCL_TOKEN tok;$NL$NL", "    RDCUCL_TOKEN tok;$NL$NL    (void)gone;$NL"),
                 @("        if (gone)$NL            RdcuAuEsForget(slot->Es);$NL", "")) },
    @{ Name = "reset-no-wait"; Rule = "a reset does not wait for a section running";
       Edits = @(, @("        busy = inst->Section;", "        busy = FALSE;")) },
    @{ Name = "section-beside-reset"; Rule = "a section begun while a reset runs";
       Edits = @(, @("        resetting = inst->Resetting;", "        resetting = FALSE;")) },
    @{ Name = "reset-not-halted"; Rule = "a running stream not marked halted by a reset";
       Edits = @(, @("                inst->Slot[i].Halted = inst->Slot[i].Running;", "                inst->Slot[i].Halted = FALSE;")) },
    @{ Name = "reset-end-not-counted"; Rule = "a reset's end never taken";
       Edits = @(, @("    inst->Ended++;", "    ;")) },
    @{ Name = "detach-under-reset"; Rule = "a detach beside a reset closes and frees";
       Edits = @(, @("    if (reset)$NL        return;$NL    AuAfterReset(inst);", "    AuAfterReset(inst);")) },
    @{ Name = "reset-alt-kept"; Rule = "the alternates kept across a reset";
       Edits = @(, @("        RdcuUacPaceAltInit(&slot->Alt);$NL    }$NL    AuMixerInvalidate(inst);$NL    inst->AltSeq = ended;", "    }$NL    AuMixerInvalidate(inst);$NL    inst->AltSeq = ended;")) },
    @{ Name = "reset-not-told"; Rule = "a stream a reset ended not told";
       Edits = @(, @("            AuTell(slot, told, RDCUCL_E_CANCELLED);$NL        }$NL        RdcuUacPaceAltInit", "        }$NL        RdcuUacPaceAltInit")) },
    @{ Name = "uac1-no-preselect"; Rule = "a 1.0 endpoint's rate set before its alternate";
       Edits = @(, @("        st = AuPreSelect(inst, slot, alt->Interface, alt->Alternate);", "        (void)AuPreSelect; st = RDCUCL_OK;")) },
    @{ Name = "uac1-no-rate"; Rule = "a 1.0 endpoint's rate never set";
       Edits = @(, @("            rc = RdcuUacEndpointRate(AuRequest, inst, alt, (unsigned int)start->Rate, &actual);", "            (void)&actual; rc = UAC_OK;")) },
    @{ Name = "request-recipient"; Rule = "an endpoint's request sent to the interface";
       Edits = @(, @("0x20 | (inst->CtlEndpoint ? 0x02 : 0x01));", "0x20 | 0x01);")) },
    @{ Name = "request-index"; Rule = "an entity's request with the interface and entity swapped";
       Edits = @(, @("        setup[4] = (UCHAR)inst->Info.Control;$NL        setup[5] = entity;", "        setup[4] = entity;$NL        setup[5] = (UCHAR)inst->Info.Control;")) },
    @{ Name = "gone-not-kept"; Rule = "a start taken after the device left";
       Edits = @(, @("        st = RdcuAuEsStop(slot->Es);$NL        if (st == RDCUCL_E_GONE)$NL            inst->Gone = TRUE;", "        st = RdcuAuEsStop(slot->Es);")) },
    @{ Name = "busy-not-refused"; Rule = "a start of a running stream taken";
       Edits = @(, @("        if (slot->Es->State != RDCUAU_ES_S_ENDED)$NL            return RDCUCL_E_BUSY;", "        if (0)$NL            return RDCUCL_E_BUSY;")) },
    @{ Name = "queue-ignored"; Rule = "RdcUsbAudioQueueMs not given to the engine";
       Edits = @(, @("    cfg.QueueMs = inst->QueueMs;", "    cfg.QueueMs = UAC_QUEUE_NONE;")) },
    @{ Name = "grow-ignored"; Rule = "RdcUsbAudioQueueGrow not given to the engine";
       Edits = @(, @("    cfg.Grow = inst->Grow;", "    cfg.Grow = 0;")) },
    @{ Name = "loss-ignored"; Rule = "RdcUsbAudioFeedbackLoss not given to the engine";
       Edits = @(, @("    cfg.LossPolicy = inst->Loss;", "    cfg.LossPolicy = UAC_LOSS_END;")) },
    @{ Name = "release-ms-ignored"; Rule = "RdcUsbAudioAltReleaseMs not given to the pacing";
       Edits = @(, @("    pace.ReleaseMs = raw;", "    pace.ReleaseMs = UAC_PACE_NONE;")) },
    @{ Name = "hold-ms-ignored"; Rule = "RdcUsbAudioAltHoldMs not given to the pacing";
       Edits = @(, @("    pace.HoldMs = raw;", "    pace.HoldMs = UAC_PACE_NONE;")) },
    @{ Name = "ended-not-stopped"; Rule = "a stream that ended by itself left open by Work";
       Edits = @(, @("                (void)AuStopSlot(inst, slot, FALSE);$NL            } else if (r < next) {", "                ;$NL            } else if (r < next) {")) },
    @{ Name = "failed-start-alt-held"; Rule = "a 1.0 alternate a failed start selected never put back";
       Edits = @(, @("            slot->Es->Alt = &slot->Alt;", "            ;")) },
    @{ Name = "detach-leaves-running"; Rule = "a detach leaves streams running";
       Edits = @(, @("            (void)AuStopSlot(inst, &inst->Slot[i], FALSE);", "            ;")) },
    @{ Name = "uac3-taken"; Rule = "a 3.0 function opened while RdcUsbAudioUac3 is 0";
       Edits = @(, @("        if (!uac3)$NL            return RDCUCL_E_NOT_SUPPLIED;", "        if (0)$NL            return RDCUCL_E_NOT_SUPPLIED;")) },
    @{ Name = "uac3-storage-freed"; Rule = "the translated descriptor storage freed at attach";
       Edits = @(, @("        inst->Uac3 = w3;", "        RdcuClMemFree(w3);")) },
    @{ Name = "uac3-power-not-set"; Rule = "a 3.0 start sets no power domain";
       Edits = @(, @("        (void)RdcuUac3Power(inst->Uac3, AuRequest, inst);", "        ;")) },
    @{ Name = "not-given-taken"; Rule = "an interface the host did not give started";
       Edits = @(, @("n >= inst->Slots || !inst->Slot[n].Given)", "n >= inst->Slots)")) },
    @{ Name = "feedback-dropped"; Rule = "an asynchronous OUT started with no feedback endpoint";
       Edits = @(, @(("    if (alt->FeedbackEndpoint != 0 && (!start->Capture ||",
                 "        (cfg.Version == 1 && RdcuUacPlanSync(alt) == 2))) {",
                 "        cfg.FbEp = AuEndpoint(inst->Config, inst->ConfigLength, alt->Interface, alt->Alternate,",
                 "                              alt->FeedbackEndpoint);",
                 "        if (cfg.FbEp == NULL)",
                 "            return RDCUCL_E_PARAM;",
                 "    }",
                 "" -join $NL), "")) },
    @{ Name = "engine-forget-keeps"; Rule = "the engine's forget keeps the pipes' handles"; File = "rdcuaues.c";
       Edits = @(, @("    es->DataPipe = NULL;$NL    es->FbPipe = NULL;$NL}", "    ;$NL}")) }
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
$Sources = @{
    "rdcuauen.c" = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuauen.c"))
    "rdcuaucl.c" = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuaucl.c"))
    "rdcuaubr.c" = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuaubr.c"))
    "rdcuaumb.c" = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuaumb.c"))
    "rdcuaues.c" = [System.IO.File]::ReadAllText((Join-Path $Audio "rdcuaues.c"))
}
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
            try {
                $outText = Invoke-SuiteTestImage $exe 2>&1
                $rc = $LASTEXITCODE
                if ($t -eq "rdcuaubq") {
                    $peerText = @(Invoke-SuiteTestImage $exe -RdcuTimeoutSec 10 missing-peer 2>&1)
                    $peerCode = $LASTEXITCODE
                    $peerText | ForEach-Object { Write-Host "   $_" }
                    Write-Host "$c ${t} missing-peer: exit $peerCode"
                    if ($peerCode -ne 0 -or $peerText.Count -ne 1 -or
                        $peerText[0] -cne $MissingPeerMarker) { $bad = $true }
                }
            } finally { Exit-TestLock $exe }
            $outText | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $c, $t, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $script:Warn.Count -ne 0) { $bad = $true }
        }
        if ($NoMutants) { continue }
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $file = "rdcuaucl.c"
            if ($mu.ContainsKey("File")) { $file = $mu.File }
            $text = $Sources[$file]
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0) { $applies = $false; break }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment is not in {2}" -f $c, $mu.Name, $file)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            $mfile = Join-Path $mdir $file
            [System.IO.File]::WriteAllText($mfile, $text, (New-Object System.Text.ASCIIEncoding))
            $test = "rdcuautt"
            if ($mu.ContainsKey("Test")) { $test = $mu.Test }
            $msrc = @($Tests[$test] | ForEach-Object { if ($_ -eq "$Audio\$file") { $mfile } else { $_ } })
            $mexe = Build-Test $c $mdir $test $msrc
            if ($mexe -eq "") {
                Write-Host ("{0} mutant {1}: BUILD FAILED" -f $c, $mu.Name)
                return "build failed"
            }
            # a broken copy may fault, and its runtime's report on standard
            # error must not stop this script
            $ErrorActionPreference = "Continue"
            try {
                $runArgs = @("-RdcuTimeoutSec", 10)
                if ($mu.ContainsKey("MissingPeer")) { $runArgs += "missing-peer" }
                $mout = @(Invoke-SuiteTestImage $mexe @runArgs 2>&1 | ForEach-Object { "$_" })
                $mrc = $LASTEXITCODE
            } finally { Exit-TestLock $mexe }
            $ErrorActionPreference = "Stop"
            $summary = ($mout | Where-Object { $_ -match "^(${test}:|FAIL)" } | Select-Object -Last 1)
            $caught = $mrc -ne 0
            if ($mu.ContainsKey("MissingPeer")) {
                # The isolated poll's SIGSEGV handler exits with code 3.
                $caught = $mrc -eq 3 -and $mout.Count -eq 1 -and $mout[0] -ceq $MissingPeerMarker
            } elseif ($mu.ContainsKey("Assertion")) {
                $expected = "^FAIL line [0-9]+: " + [regex]::Escape($mu.Assertion) + "$"
                $assertion = $mout | Where-Object { $_ -cmatch $expected } | Select-Object -First 1
                $caught = $mrc -eq 1 -and $null -ne $assertion
                if ($caught) { $summary = $assertion }
            }
            if (-not $caught) {
                Write-Host ("{0} mutant {1} ({2}): NOT CAUGHT, exit {3}, {4}" -f $c, $mu.Name, $mu.Rule, $mrc, $summary)
                if ($mu.ContainsKey("Assertion")) { Write-Host "   Expected assertion: $($mu.Assertion)" }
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
