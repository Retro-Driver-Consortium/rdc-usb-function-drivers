# test-serial.ps1 - the host tests of the serial core's pure part and of the
# bridges' modules (src\class\serial, src\manufacturer\serial; design record
# 0013, sections 11 and 15) built and run with the project's compilers on the
# build host (Windows), as console programs with each compiler's own C library
# (a host test is not driver code):
#
#   msvc6     MSVC 6.0 (RDCU_MSVC6), x86
#   ow        Open Watcom 2's wcl386 -we (WATCOM), x86
#   wdk64     WDK 7.1's amd64 compiler (RDCU_WDK71, else tools\WinDDK71)
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-serial.ps1
#       [-Compiler msvc6,ow[,wdk64]] [-Out <dir>]
#       [-Rebuild] [-NoMutants] [-AlterJobs <n>]
#
# First the core and the modules compiled alone with the most warnings of each
# compiler (cl /W4 /WX, wcc386 -wx -we). Then the tests:
#   rdcusrtv  tests\host\rdcusrtv.c, usb-wdm-free's acmhost.c less the vectors
#             of the trace formatter, with the list of the four modules,
#             tests\host\rdcusrtm.c, linked with the core and the modules;
#   rdcusrth  tests\host\rdcusrth.c, the hook, with modules of its own, linked
#             with the core alone;
#   rdcusrtn  the same file with RDCUSRTH_NONE: no module built in;
#   rdcusrto  the same file with RDCUSRTH_FTDI: the FTDI module alone.
# Open Watcom builds the host tests with -we. The engine's:
#   rdcusrte  tests\host\rdcusrte.c, the engine (rdcusrpt.c, rdcusrcl.c) on the
#             fake serial devices of rdcusrfd.c, the fake lower edge and the fake
#             host, linked with the core and the modules.
# The fake lower edge it uses is a copy of tests\host\rdcuclfl.c and .h made
# under -Out with the six fragments of $Derive replaced (design record 0013,
# section 16.4; roadmap question 374): the device, the configuration and the
# control answers are rdcusrfd.c's, every rule of the contract the shared fake's.
# A fragment that is not found once fails the run.
#
# Then the deliberately broken copies: each mutant below is one file with one
# rule broken, written under -Out, and the tests built with it in the file's
# place. Each must build and at least one test must fail. Each fragment must
# occur exactly once. The MSVC 6.0 leg also runs the upper-side recipes using
# the test-srnt.ps1 harness. -NoMutants skips the altered copies.
#
# Exit 0 when each compile and test had no warning and passed, and every mutant
# was caught, every way asked for; 1 otherwise.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [ValidateSet("msvc6", "ow", "wdk64")]
    [string[]]$Compiler = @("msvc6", "ow", "wdk64"),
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
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
. (Join-Path $PSScriptRoot "testcache.ps1")
if ($Out -eq "") { $Out = Join-Path $Root "out\serial-test" }
$Out = Resolve-HostTestOut $Out

$Core = "$Root\src\class\serial"
$Mod = "$Root\src\manufacturer\serial"
# The core's files and the modules', each by its name.
$Files = [ordered]@{
    "rdcusrac.c" = "$Core\rdcusrac.c"
    "rdcusrch.c" = "$Core\rdcusrch.c"
    "rdcusrpt.c" = "$Core\rdcusrpt.c"
    "rdcusrcl.c" = "$Core\rdcusrcl.c"
    "rdcusrft.c" = "$Mod\ftdi\rdcusrft.c"
    "rdcusrfb.c" = "$Mod\ftdi\rdcusrfb.c"
    "rdcusrpl.c" = "$Mod\pl2303\rdcusrpl.c"
    "rdcusrcp.c" = "$Mod\cp210x\rdcusrcp.c"
    "rdcusrcx.c" = "$Mod\ch34x\rdcusrcx.c"
    "rdcusrmt.c" = "$Mod\mct_u232\rdcusrmt.c"
    "rdcusrbs.c" = "$Mod\belkin_sa\rdcusrbs.c"
    "rdcusrar.c" = "$Mod\ark3116\rdcusrar.c"
    "rdcusrot.c" = "$Mod\oti6858\rdcusrot.c"
    "rdcusrfn.c" = "$Mod\f81232\rdcusrfn.c"
    "rdcusrmc.c" = "$Mod\moschip\rdcusrmc.c"
    "rdcusrxr.c" = "$Mod\xr_serial\rdcusrxr.c"
}
$CoreFiles = @("rdcusrac.c", "rdcusrch.c")
$EngineFiles = @("rdcusrpt.c", "rdcusrcl.c")

# The copy of the fake lower edge: file, fragment, replacement.
$NL = "`r`n"
$Derive = @(
    @("rdcuclfl.h", "#define FAKE_IFS                3", "#define FAKE_IFS                8"),
    @("rdcuclfl.c", "#include `"rdcuclfl.h`"$NL", "#include `"rdcuclfl.h`"$NL#include `"rdcusrfd.h`"$NL"),
    @("rdcuclfl.c", "const UCHAR FakeLeConfig[] = {", "const UCHAR FakeLeConfigOwn[] = {"),
    @("rdcuclfl.c", "const ULONG FakeLeConfigLength = sizeof(FakeLeConfig);", "#define FakeLeConfig FakeSrConfig$NL#define FakeLeConfigLength FakeSrConfigLength"),
    @("rdcuclfl.c", "memcpy(info->Device, FakeLeDevice, sizeof(FakeLeDevice));", "memcpy(info->Device, FakeSrDevice, sizeof(FakeLeDevice));"),
    @("rdcuclfl.c", "    FakeLe.Controls++;$NL", "    FakeLe.Controls++;$NL    FakeSrControl(setup, buffer, want);$NL")
)
$Fake = Join-Path $Out "fake"
New-Item -ItemType Directory -Force -Path $Fake | Out-Null
foreach ($name in @("rdcuclfl.h", "rdcuclfl.c")) {
    $text = [System.IO.File]::ReadAllText((Join-Path $Root "tests\host\$name"))
    foreach ($d in $Derive) {
        if ($d[0] -ne $name) { continue }
        $at = $text.IndexOf($d[1], [System.StringComparison]::Ordinal)
        if ($at -lt 0 -or $text.IndexOf($d[1], $at + 1, [System.StringComparison]::Ordinal) -ge 0) {
            Write-Host "test-serial.ps1: a fragment of the fake lower edge is not found once in ${name}: $($d[1])"
            exit 1
        }
        $text = $text.Substring(0, $at) + $d[2] + $text.Substring($at + $d[1].Length)
    }
    [System.IO.File]::WriteAllText((Join-Path $Fake $name), $text, (New-Object System.Text.ASCIIEncoding))
}
# Beside the copies, what includes them, so that a quoted include finds them.
foreach ($name in @("rdcusrte.c", "rdcusrfd.c", "rdcusrfd.h", "rdcuclfb.c", "rdcuclfb.h", "rdcuclfh.c", "rdcuclfh.h", "rdcuclfw.c", "rdcuclfw.h")) {
    Copy-Item -LiteralPath (Join-Path $Root "tests\host\$name") -Destination $Fake -Force
}
$FakeFiles = @("rdcusrte.c", "rdcusrfd.c", "rdcuclfl.c", "rdcuclfb.c", "rdcuclfh.c", "rdcuclfw.c") | ForEach-Object { Join-Path $Fake $_ }
$EngineInc = @($Fake, "$Root\tests\host", $Core, "$Root\src\include")

# Each mutant: a name, the file, the rule it breaks, and its edits (fragment, replacement).
$NL = "`r`n"
$UpperMutants = @(
    @{ Name = "vcomm-initialize-ignores-query-stop"; File = "rdcusrvp.c";
       Old = "        if (s && s->NeverStarted && !s->QueryRemove && !s->QueryStop && !s->Stopped)$NL" +
             "            s->NeverStarted = 0;$NL        owner = UvSlotOf(number);$NL" +
             "        allowed = s && s->Admit == VP_ADMIT_OPEN && !s->QueryRemove && !s->NeverStarted && !s->QueryStop && !s->Stopped &&";
       New = "        if (s && s->NeverStarted && !s->QueryRemove && !s->Stopped)$NL" +
             "            s->NeverStarted = 0;$NL        owner = UvSlotOf(number);$NL" +
             "        allowed = s && s->Admit == VP_ADMIT_OPEN && !s->QueryRemove && !s->NeverStarted && !s->Stopped &&";
       Expected = "INITIALIZE before START with QUERY_STOP pending is refused" },
    @{ Name = "vcomm-initialize-leaves-start-gate-closed"; File = "rdcusrvp.c";
       Old = "            s->NeverStarted = 0;$NL        owner = UvSlotOf(number);";
       New = "            s->NeverStarted = 1;$NL        owner = UvSlotOf(number);";
       Expected = "INITIALIZE before START adds the reserved port" },
    @{ Name = "vcomm-query-stop-loses-first-initialize"; File = "rdcusrvp.c";
       Old = "            if (stop)$NL                s->QueryStop = query;";
       New = "            if (stop && query)$NL                s->QueryRemove = 1;$NL            if (stop)$NL                s->QueryStop = query;";
       Expected = "INITIALIZE after CANCEL_STOP adds the reserved port" },
    @{ Name = "gone-before-write-lock"; File = "rdcusrvp.c";
       Old = "    if (p->SysGone) {$NL        VP_UNLOCK(f);$NL        return UvFail(p, RDCUSR_VX_IE_HARDWARE);$NL    }$NL    w = AcTxPut";
       New = "    w = AcTxPut" },
    @{ Name = "gone-before-immediate-lock"; File = "rdcusrvp.c";
       Old = "    if (p->SysGone) {$NL        VP_UNLOCK(f);$NL        return UvFail(p, RDCUSR_VX_IE_HARDWARE);$NL    }$NL    if (p->Flow.Status & AC_fTximmed)";
       New = "    if (p->Flow.Status & AC_fTximmed)" },
    @{ Name = "parity-printer-event"; File = "rdcusrnt.c";
       Old = "    /* The Win16 modem level bits overlap unrelated NT events. */$NL    ev &= NT_COMMON_EVENTS;";
       New = "    ev &= NT_COMMON_EVENTS;$NL    if (ce & AC_CE_RXPARITY)$NL        ev |= RDCUSR_NT_EV_PERR;" },
    @{ Name = "receive-count-at-read"; File = "rdcusrnt.c";
       Old = "        p->RxStat += p->RxCount - before;$NL"; New = "        (void)before;$NL" }
)

$Mutants = @(
    @{ Name = "moschip-index-from-interface"; File = "rdcusrcl.c"; Rule = "the common interface is reported as each channel's index";
       Edits = @(, @("info->PortIndex = (p->Func.Flags & AC_F_SHARED_NOTIFY) ? p->Func.PortIndex : n;",
                     "info->PortIndex = (p->Func.Flags & AC_F_SHARED_NOTIFY) ? p->Func.CommIf : n;")) },
    @{ Name = "moschip-channel-loses-serial-index"; File = "rdcusrcl.c"; Rule = "only the first UART reports the adapter's serial descriptor index";
       Edits = @(, @("info->SerialIndex = d[16];", "info->SerialIndex = n == 0 ? d[16] : 0;")) },
    @{ Name = "cdc-rx-unlimited"; File = "rdcusrpt.c"; Rule = "CDC on NT waits for a short packet after a full packet";
       Edits = @(, @("return (BOOLEAN)(family == AC_FAM_CDC ||", "return (BOOLEAN)(FALSE ||")) },
    @{ Name = "bridge-rx-unlimited"; File = "rdcusrpt.c"; Rule = "a bridge on 95, 98 or ME waits for a short packet after a full packet";
       Edits = @(, @("(family != AC_FAM_FTDI && !RdcuSrLongBridgeRx)", "(FALSE)")) },
    @{ Name = "ftdi-rx-limited"; File = "rdcusrpt.c"; Rule = "FTDI requests on 95, 98 or ME are limited to one packet";
       Edits = @(, @("(family != AC_FAM_FTDI && !RdcuSrLongBridgeRx)", "(!RdcuSrLongBridgeRx)")) },
    @{ Name = "nt-bridge-rx-limited"; File = "rdcusrpt.c"; Rule = "a bridge on NT reads one packet a request";
       Edits = @(, @("(family != AC_FAM_FTDI && !RdcuSrLongBridgeRx)", "(family != AC_FAM_FTDI)")) },
    @{ Name = "cdc-rx-slots-long"; File = "rdcusrpt.c"; Rule = "CDC receive buffers are RdcUsbSerialRxSize";
       Edits = @(, @("} else if (UcRxOnePacket(inst->Family)) {", "} else if (UcRxOnePacket(inst->Family) && inst->Family != AC_FAM_CDC) {")) },
    @{ Name = "bridge-rx-slots-long"; File = "rdcusrpt.c"; Rule = "a bridge's receive buffers on 95, 98 or ME are RdcUsbSerialRxSize";
       Edits = @(, @("} else if (UcRxOnePacket(inst->Family)) {", "} else if (UcRxOnePacket(inst->Family) && inst->Family == AC_FAM_CDC) {")) },
    @{ Name = "ftdi-rx-slots-short"; File = "rdcusrpt.c"; Rule = "FTDI receive buffers are one packet";
       Edits = @(, @("} else if (UcRxOnePacket(inst->Family)) {", "} else if (UcRxOnePacket(inst->Family) || inst->Family == AC_FAM_FTDI) {")) },
    @{ Name = "nt-bridge-rx-slots-short"; File = "rdcusrpt.c"; Rule = "a bridge's receive buffers on NT are one packet";
       Edits = @(, @("} else if (UcRxOnePacket(inst->Family)) {", "} else if (UcRxOnePacket(inst->Family) || (RdcuSrLongBridgeRx && inst->Family != AC_FAM_FTDI)) {")) },
    @{ Name = "pump-two-submitters"; File = "rdcusrpt.c"; Rule = "two contexts submit receive requests at once";
       Edits = @(, @("    if (p->Pumping) {", "    if (p->Pumping && p->Closing) {")) },
    @{ Name = "fintek-short-clock"; File = "rdcusrfn.c"; Rule = "a short clock read succeeds";
       Edits = @(, @("return FinWrite(s, 0x106, (AC_U8)((in[0] & 0xFC) | clock));${NL}        return AC_STEP_FAIL;",
                     "return FinWrite(s, 0x106, (AC_U8)((in[0] & 0xFC) | clock));${NL}        return AC_STEP_DONE;")) },
    @{ Name = "fintek-error-priority"; File = "rdcusrfn.c"; Rule = "one character reports all asserted error bits";
       Edits = @(, @("    if (errors & 0x10)$NL        errors &= (AC_U8)~0x0C;$NL    else if (errors & 4)$NL        errors &= (AC_U8)~8;$NL", "")) },
    @{ Name = "fintek-clock"; File = "rdcusrfn.c"; Rule = "the 24 MHz baud clock selects the wrong source";
       Edits = @(, @("{ 0, 3, 1, 2 }", "{ 0, 3, 1, 0 }")) },
    @{ Name = "fintek-rx"; File = "rdcusrfn.c"; Rule = "status bytes are delivered instead of received data";
       Edits = @(, @("buf[count++] = buf[off + i + 1];", "buf[count++] = buf[off + i];")) },
    @{ Name = "fintek-deferred-status"; File = "rdcusrpt.c"; Rule = "a notification cannot schedule a status read";
       Edits = @(, @("if (result == AC_NOTIFY_POLL) {$NL                if (UcLive(p)) {$NL                    p->PollDue = TRUE;", "if (result == AC_NOTIFY_POLL) {$NL                if (UcLive(p)) {$NL                    p->PollDue = FALSE;")) },
    @{ Name = "fintek-status-interrupt"; File = "rdcusrfn.c"; Rule = "a modem status interrupt does not request a poll";
       Edits = @(, @("return AC_NOTIFY_POLL;", "return 0;")) },
    @{ Name = "moschip-open-reset"; File = "rdcusrmc.c"; Rule = "MCS78 opens without resetting the bulk pipes";
       Edits = @(, @("(void)c;$NL    return 1;$NL}", "return c->Channel == 2;$NL}")) },
    @{ Name = "flow-pull-purge"; File = "rdcusrpt.c"; Rule = "purge loses a flow byte pulled before staging";
       Edits = @(, @("p->FlowRequeue(cb.Context, run, byte);", "(void)byte;")) },
    @{ Name = "moschip-clock"; File = "rdcusrmc.c"; Rule = "the selected baud clock is dropped";
       Edits = @(, @("(clk << 4)", "(clk << 3)")) },
    @{ Name = "mos7843-four-ports"; File = "rdcusrmc.c"; Rule = "a supported model loses its layout or binding";
       Edits = @(, @("case 0x7843: count = 3; break;", "case 0x7843: count = 4; break;")) },
    @{ Name = "aten-uc2324-unsupported"; File = "rdcusrmc.c"; Rule = "a supported model loses its layout or binding";
       Edits = @(, @("    case 0x2011:", "    case 0x2012:")) },
    @{ Name = "aten-uc2322-unbound"; File = "rdcusrmc.c"; Rule = "a supported model loses its layout or binding";
       Edits = @(, @("{ 0x0557, 0x7820, AC_FAM_MCS78 }", "{ 0x0557, 0x7821, AC_FAM_MCS78 }")) },
    @{ Name = "moxa-uport-2210-no-remap"; File = "rdcusrmc.c"; Rule = "a supported model loses its layout or binding";
       Edits = @(, @("case 0x2210: pid = 0x7820; /* fall through */", "case 0x2210: count = 2; break;")) },
    @{ Name = "mos7820-second-uart"; File = "rdcusrmc.c"; Rule = "the second MCS7820 channel uses UART 2";
       Edits = @(, @("pid == 0x7820 && i == 1 ? 3", "pid == 0x7820 && i == 1 ? 2")) },
    @{ Name = "mos78-lead-clock-only"; File = "rdcusrmc.c"; Rule = "the MCS78 clock is selected only on UART 1";
       Edits = @(, @("if (c->Family == AC_FAM_MCS78) {$NL        if (at == 0)", "if (ch == 1) {$NL        if (at == 0)")) },
    @{ Name = "mos77-clear-sibling-sp"; File = "rdcusrmc.c"; Rule = "the shared SP update erases the peer's bits";
       Edits = @(, @("(AC_U8)(in[0] | (ch - 1))", "(AC_U8)(ch - 1)")) },
    @{ Name = "mos-notify-per-port"; File = "rdcusrpt.c"; Rule = "each port tries to open its own status reader";
       Edits = @(@(" && !(f->Flags & AC_F_SHARED_NOTIFY)", ""),
                 @("if (!(f->Flags & AC_F_SHARED_NOTIFY))$NL        return RDCUCL_OK;", "if (f->Flags & AC_F_SHARED_NOTIFY)$NL        return RDCUCL_OK;")) },
    @{ Name = "mos7720-idle-suppresses-peer"; File = "rdcusrmc.c"; Rule = "an idle lead channel suppresses its peer";
       Edits = @(, @("    switch (iir & 0x0F)", "    if (c->Family == AC_FAM_MCS77 && (buf[3] & 1)) return 0;$NL    switch (iir & 0x0F)")) },
    @{ Name = "mos-status-to-lead"; File = "rdcusrpt.c"; Rule = "status hints are only sent to the lead UART";
       Edits = @(, @("if ((inst->SharedReaders & (1UL << i)) && UcLive(p)", "if (i == 0 && (inst->SharedReaders & (1UL << i)) && UcLive(p)")) },
    @{ Name = "mos-control-release-between-requests"; File = "rdcusrpt.c"; Rule = "the instance worker switches UARTs mid-operation";
       Edits = @(, @("&& p->OpStep == 0) {$NL            RdcuClWakeWork", ") {$NL            RdcuClWakeWork")) },
    @{ Name = "mos-close-splits-control"; File = "rdcusrpt.c"; Rule = "a close drain interrupts the active shared control sequence";
       Edits = @(, @("    if (p->DrainingOut && (p->OpStep == 0 || !(p->Func.Flags & AC_F_SHARED_NOTIFY))) {",
                     "    if (p->DrainingOut) {")) },
    @{ Name = "mos7820-zlp-uses-logical-port"; File = "rdcusrmc.c"; Rule = "the second MCS7820 ZLP register uses UART 2";
       Edits = @(, @("(AC_U8)(0x3A + uart)", "(AC_U8)(0x3A + (c->Pid == 0x7820 && uart == 2 ? 1 : uart))")) },
    @{ Name = "mos-lost-state-skips-shared-init"; File = "rdcusrcl.c"; Rule = "lost state is replayed without shared initialization";
       Edits = @(, @("if (hint == RDCUCL_RESUME_LOST && inst->SharedPipe != NULL) {$NL        st = UcPortInit(inst->Ports[0], AC_OP_INIT_SHARED);",
                     "if (hint == RDCUCL_RESUME_LOST && inst->SharedPipe != NULL) {$NL        st = RDCUCL_OK;")) },
    @{ Name = "mos-lost-state-skips-peer-replay"; File = "rdcusrcl.c"; Rule = "only the first UART is resumed after lost state";
       Edits = @(, @("        UcPortResume(inst->Ports[i]);", "        if (hint != RDCUCL_RESUME_LOST || i == 0) UcPortResume(inst->Ports[i]);")) },
    @{ Name = "mos-close-cancels-peer"; File = "rdcusrpt.c"; Rule = "closing a sibling retires the shared reader";
       Edits = @(, @("if (i == inst->NumPorts) {$NL            inst->SharedGeneration++;", "if (i <= inst->NumPorts) {$NL            inst->SharedGeneration++;")) },
    @{ Name = "mos-notify-old-generation"; File = "rdcusrpt.c"; Rule = "the completion updates a retired generation";
       Edits = @(, @("inst->SharedSubmitted == inst->SharedGeneration && !inst->SharedKept", "!inst->SharedKept")) },
    @{ Name = "mos-notify-old-uart-session"; File = "rdcusrpt.c"; Rule = "a packet reaches a UART that reopened after submit";
       Edits = @(, @("p->OpenGen == inst->SharedSessions[i] && ", "")) },
    @{ Name = "mos-shared-discards-handback"; File = "rdcusrpt.c"; Rule = "handback leaves the detached shared storage allocated";
       Edits = @(, @("            release = inst->SharedDetached;", "            release = FALSE;")) },
    @{ Name = "mos-first-channel-only"; File = "rdcusrmc.c"; Rule = "only one UART is reported";
       Edits = @(, @("case 0x7840: count = 4; break;", "case 0x7840: count = 1; break;")) },
    @{ Name = "mos7820-unremapped-pair"; File = "rdcusrmc.c"; Rule = "the second MCS7820 pair is not remapped";
       Edits = @(, @("eps[i].Address == eps[1].Address + 2", "eps[i].Address == eps[1].Address")) },
    @{ Name = "mos7715-parallel-pair"; File = "rdcusrmc.c"; Rule = "the MCS7715 selects the parallel endpoint pair";
       Edits = @(, @("int pair = pid == 0x7715 ? 1 : i;", "int pair = i;")) },
    @{ Name = "moschip-parallel-pair"; File = "rdcusrmc.c"; Rule = "the MCS7715 selects the parallel endpoint pair";
       Edits = @(, @("int pair = pid == 0x7715 ? 1 : i;", "int pair = pid == 0x7715 ? 0 : i;")) },
    @{ Name = "moschip-handshake"; File = "rdcusrmc.c"; Rule = "the lead UART does not receive its handshake select";
       Edits = @(, @("(AC_U8)(in[0] | (ch == 3 ? 1 : 2))", "(AC_U8)(in[0] | 1)")) },
    @{ Name = "mos7720-flow-selects-other-channel"; File = "rdcusrmc.c"; Rule = "the second UART enables the first UART's SP flow bit";
       Edits = @(, @("(AC_U8)(in[0] | (ch == 3 ? 1 : 2))", "(AC_U8)(in[0] | 2)")) },
    @{ Name = "mos7820-accepts-missing-remap"; File = "rdcusrmc.c"; Rule = "the missing remap target falls back to the raw pair";
       Edits = @(, @("    return -1;$NL}$NL$NL/* Linux 6.12 mos7840_calc_num_ports", "    return 1;$NL}$NL$NL/* Linux 6.12 mos7840_calc_num_ports")) },
    @{ Name = "mos-shared-kept-reports-quiet"; File = "rdcusrcl.c"; Rule = "suspend reports quiet with the shared transfer still owned below";
       Edits = @(, @("(kept || inst->SharedKept)", "(kept)")) },
    @{ Name = "mos-shared-kept-frees-owner"; File = "rdcusrcl.c"; Rule = "detach frees the shared transfer and buffer while retained below";
       Edits = @(, @("    UcStopPorts(inst);$NL    UcReleaseInst(inst);", "    UcStopPorts(inst);$NL    RdcuClMemFree(inst);")) },
    @{ Name = "mos-divisor-failure-skips-dlab-restore"; File = "rdcusrmc.c"; Rule = "a failed divisor write leaves DLAB set";
       Edits = @(, @("    if (c->UartDlab && *step && !ok) {$NL        *step = 8;$NL        return MosWrite(s, ch, 3, c->UartLcr);$NL    }",
                     "    if (c->UartDlab && *step && !ok)$NL        return AC_STEP_FAIL;")) },
    @{ Name = "exar-fraction"; File = "rdcusrxr.c"; Rule = "the divisor loses its fractional clock mask";
       Edits = @(, @("(1536000000UL / lc.Rate) & 31", "(1536000000UL / lc.Rate) & 0")) },
    @{ Name = "exar-modem-polarity"; File = "rdcusrxr.c"; Rule = "active-low DCD is interpreted backwards";
       Edits = @(, @("((in[0] & 2) ? 0 : AC_SS_DCD)", "((in[0] & 2) ? AC_SS_DCD : 0)")) },
    @{ Name = "exar-union"; File = "rdcusrxr.c"; Rule = "the Exar module skips CDC pairing";
       Edits = @(, @("0, 1, AC_PORT_CDC_UNION, g_Ids", "0, 1, 0, g_Ids")) },
    @{ Name = "mct-out-limit"; File = "rdcusrmt.c"; Rule = "the U232-P25 is sent more than 16 bytes";
       Edits = @(, @("c->Pid == 0x0230 ? 16 : 0", "c->Pid == 0x0230 ? 32 : 0")) },
    @{ Name = "mct-rts-throttle"; File = "rdcusrmt.c"; Rule = "a full receive queue leaves RTS asserted";
       Edits = @(, @("lines &= (AC_U16)~2;", "lines |= 2;")) },
    @{ Name = "mct-cts-gate"; File = "rdcusrmt.c"; Rule = "the CTS request ignores flow settings";
       Edits = @(, @("(AC_U8)((c->Flags & AC_CF_CTSFLOW) != 0)", "(AC_U8)0")) },
    @{ Name = "belkin-old-rts"; File = "rdcusrbs.c"; Rule = "early firmware is given RTS handshaking";
       Edits = @(, @("!c->Part && (value & UCIF_FLOW_RTS)", "value & UCIF_FLOW_RTS")) },
    @{ Name = "ark-irda"; File = "rdcusrar.c"; Rule = "the infrared adapter starts in RS232 mode";
       Edits = @(, @("c->Pid == 0x3118", "c->Pid == 0x3128")) },
    @{ Name = "ark-high-rate"; File = "rdcusrar.c"; Rule = "the 921600 baud register extension is dropped";
       Edits = @(, @("rate == 921600 ? 2", "rate == 921600 ? 0")) },
    @{ Name = "ark-failed-latch"; File = "rdcusrar.c"; Rule = "a failed latch write lets a divisor byte reach TX";
       Edits = @(, @("*step >= 2 && *step <= 5", "*step >= 3 && *step <= 5")) },
    @{ Name = "mct-endpoint-order"; File = "rdcusrac.c"; Rule = "status and receive endpoints are reversed";
       Edits = @(, @("bi = ni < 0 ? -1 : AcFindEpAfter(a, 3, 1, ni);", "bi = ni; ni = AcFindEpAfter(a, 3, 1, bi);")) },
    @{ Name = "ark-dma-disable"; File = "rdcusrar.c"; Rule = "the divisor bank is selected after DMA disable failed";
       Edits = @(, @("!ok && *step == 1", "!ok && *step == 0")) },
    @{ Name = "ark-normal-restore"; File = "rdcusrar.c"; Rule = "normal LCR failure skips recovery";
       Edits = @(, @("*step >= 2 && *step <= 5", "*step >= 2 && *step <= 4")) },
    @{ Name = "ark-recovery-restore"; File = "rdcusrar.c"; Rule = "recovery LCR failure leaves the port live";
       Edits = @(, @("case 9:$NL        if (!ok)$NL            return AC_STEP_FAIL;", "case 9:$NL        if (!ok)$NL            return AC_STEP_DONE;")) },
    @{ Name = "ark-stop-port"; File = "rdcusrpt.c"; Rule = "failed LCR recovery leaves the session running";
       Edits = @(, @("p->Gone = p->GoneOwed = TRUE;", "p->GoneOwed = TRUE;")) },
    @{ Name = "mct-rts-retry"; File = "rdcusrpt.c"; Rule = "failed RTS is treated as confirmed";
       Edits = @(, @("p->RxFlowRetry = (BOOLEAN)!p->CtlOk;", "p->RxFlowRetry = FALSE;")) },
    @{ Name = "uart-stop-width"; File = "rdcusrac.c"; Rule = "the shared selector accepts either stop count at every width";
       Edits = @(, @("(stop == 1 && bits != 5) || (stop == 2 && bits == 5)", "(stop == 1 && bits == 0) || (stop == 2 && bits == 0)")) },
    @{ Name = "belkin-rts-cap"; File = "rdcusrbs.c"; Rule = "early firmware accepts receive RTS handshake";
       Edits = @(, @("(c->Part ? UCIF_CAP_NORTS : 0)", "(c->Part ? 0 : UCIF_CAP_NORTS)")) },
    @{ Name = "oti-rts-cap"; File = "rdcusrot.c"; Rule = "manual RTS is advertised as receive handshake";
       Edits = @(, @("UCIF_CAP_CTSNOW | UCIF_CAP_NORTS", "UCIF_CAP_CTSNOW")) },
    @{ Name = "fintek-rts-cap"; File = "rdcusrfn.c"; Rule = "manual RTS is advertised as receive handshake";
       Edits = @(, @("return UCIF_CAP_NORTS;", "return 0;")) },
    @{ Name = "paired-rts-alone"; File = "rdcusrac.c"; Rule = "paired hardware accepts receive RTS alone";
       Edits = @(, @("(flow & UCIF_FLOW_CTS)))", "(flow & UCIF_FLOW_RTS)))")) },
    @{ Name = "oti-poll-revokes-grant"; File = "rdcusrpt.c"; Rule = "status from a newer poll cannot revoke a transmit grant";
       Edits = @(, @("p->DrivenIo && ro.Op == AC_OP_POLL && step == 1", "p->DrivenIo && ro.Op == AC_OP_POLL && step == 2")) },
    @{ Name = "oti-xoff-staged"; File = "rdcusrpt.c"; Rule = "XOFF leaves a staged packet eligible to send";
       Edits = @(, @("p->TxHeld = TRUE;$NL        if (p->IoGrant < 0 && !p->TxFlow)", "p->TxHeld = FALSE;$NL        if (p->IoGrant > 0 && !p->TxFlow)")) },
    @{ Name = "oti-hold-priority"; File = "rdcusrpt.c"; Rule = "an inbound XOFF also holds outgoing flow bytes";
       Edits = @(, @("p->TxFlow || (p->TxStaged && !p->TxHeld)", "(p->TxFlow || p->TxStaged) && !p->TxHeld")) },
    @{ Name = "ark-460800"; File = "rdcusrar.c"; Rule = "the 460800 baud extension is dropped";
       Edits = @(, @("rate == 460800 ? 1 : 0", "rate == 460800 ? 0 : 0")) },
    @{ Name = "ark-rlsi-msr"; File = "rdcusrar.c"; Rule = "a line interrupt loses the preceding modem bits";
       Edits = @(, @("AcChipUartState(c->UartMsr, (AC_U8)(id == 6 ? buf[2] : 0))", "AcChipUartState(buf[3], (AC_U8)(id == 6 ? buf[2] : 0))")) },
    @{ Name = "ark-open-msr"; File = "rdcusrar.c"; Rule = "opening uses the RX register as the modem status";
       Edits = @(, @("*step == 2 && ok && inLen == 1", "*step == 1 && ok && inLen == 1")) },
    @{ Name = "oti-echo"; File = "rdcusrot.c"; Rule = "an interrupt with old coding admits output";
       Edits = @(, @("(c->LinePending & 1) && (buf[0]", "(c->LinePending & 4) && (buf[0]")) },
    @{ Name = "oti-check-short"; File = "rdcusrot.c"; Rule = "an empty transmit check reply is accepted";
       Edits = @(, @("return len == 1 && in[0] == 0;", "return len == 0 || (len == 1 && in[0] == 0);")) },
    @{ Name = "oti-check-failed"; File = "rdcusrpt.c"; Rule = "a failed transmit check admits output";
       Edits = @(, @("st == RDCUCL_OK && m->TxCheck(&s, count, reply, bytes)", "(st != RDCUCL_OK || m->TxCheck(&s, count, reply, bytes))")) },
    @{ Name = "oti-purge-staged"; File = "rdcusrpt.c"; Rule = "purge leaves an old pull staged";
       Edits = @(, @("if (flags & UCK_PURGE_TX) {$NL        if (p->TxStaged)$NL            p->DoneCount++;$NL        p->TxStaged = 0;", "if (flags & UCK_PURGE_TX) {$NL        if (p->TxStaged)$NL            p->DoneCount++;")) },
    @{ Name = "oti-reset-staged"; File = "rdcusrpt.c"; Rule = "reset leaves an old pull staged";
       Edits = @(, @("if (p->TxStaged)$NL        p->DoneCount++;$NL    p->TxStaged = 0;", "if (p->TxStaged)$NL        p->DoneCount++;")) },
    @{ Name = "oti-close-staged"; File = "rdcusrpt.c"; Rule = "close and open leave a prior pull staged";
       Edits = @(, @("p->DoneCount = p->DoneSent = 0;$NL    p->TxStaged = 0;", "p->DoneCount = p->DoneSent = 0;")) },
    @{ Name = "oti-pin-dsr"; File = "rdcusrot.c"; Rule = "one modem input is mapped to the wrong signal";
       Edits = @(, @("((pins & 0x08) ? AC_SS_DSR : 0)", "((pins & 0x08) ? 0 : AC_SS_DSR)")) },
    @{ Name = "oti-pin-ri"; File = "rdcusrot.c"; Rule = "one modem input is mapped to the wrong signal";
       Edits = @(, @("((pins & 0x02) ? AC_SS_RING : 0)", "((pins & 0x02) ? 0 : AC_SS_RING)")) },
    @{ Name = "oti-pin-dcd"; File = "rdcusrot.c"; Rule = "one modem input is mapped to the wrong signal";
       Edits = @(, @("((pins & 0x01) ? AC_SS_DCD : 0)", "((pins & 0x01) ? 0 : AC_SS_DCD)")) },
    @{ Name = "oti-pin-cts"; File = "rdcusrot.c"; Rule = "CTS has inverted polarity";
       Edits = @(, @("((pins & 0x10) ? 0 : AC_SS_NOCTS)", "((pins & 0x10) ? AC_SS_NOCTS : 0)")) },
    @{ Name = "mct-open-state"; File = "rdcusrmt.c"; Rule = "the initial modem status is dropped";
       Edits = @(, @("*state = AcChipUartState(in[0], 0);", "*state = AcChipUartState(in[0] & 0, 0);")) },
    @{ Name = "oti-open-state"; File = "rdcusrot.c"; Rule = "open ignores modem pins";
       Edits = @(, @("*state = OtiState(in[6]);$NL        return AC_STEP_STATE;$NL    }$NL    if (c->LinePending", "*state = 0;$NL        return AC_STEP_STATE;$NL    }$NL    if (c->LinePending")) },
    @{ Name = "mct-coded-rates"; File = "rdcusrmt.c"; Rule = "coded 300 and 4800 have wrong divisors";
       Edits = @(, @("{ 1, 2, 3, 4, 6, 8, 9, 10, 11, 12 }", "{ 0, 2, 3, 4, 5, 7, 9, 10, 11, 12 }")) },
    @{ Name = "mct-standard-divisor"; File = "rdcusrmt.c"; Rule = "standard 115200 has the wrong divisor";
       Edits = @(, @("return 115200 / rate;", "return 115199 / rate;")) },
    @{ Name = "oti-staged-cts"; File = "rdcusrot.c"; Rule = "staged output ignores CTS going inactive";
       Edits = @(, @("!(buf[6] & 0x10)", "(buf[6] & 0x10)")) },
    @{ Name = "oti-denied-tx"; File = "rdcusrot.c"; Rule = "a full transmit buffer is treated as available";
       Edits = @(, @("len == 1 && in[0] == 0", "len == 1 && in[0] <= 1")) },
    @{ Name = "oti-rx-grant"; File = "rdcusrpt.c"; Rule = "a read goes ahead without a status grant";
       Edits = @(, @("(!p->DrivenIo || p->IoGrant > 0)", "(!p->DrivenIo || p->IoGrant >= 0)")) },
    @{ Name = "ftdi-filter-keeps-tail"; File = "rdcusrpt.c"; Rule = "filtered FTDI packets keep stale bytes";
       Edits = @(, @("packet->Bytes = (AC_U16)n;", "(void)n;")) },
    @{ Name = "break-during-pull"; File = "rdcusrpt.c"; Rule = "simulated break starts before the current pull returns";
       Edits = @(, @("UcXferBusy(&p->Out) || p->Pulling))", "UcXferBusy(&p->Out)))")) },
    @{ Name = "owed-raw-rate"; File = "rdcusrpt.c"; Rule = "a raw line rate is interpreted as an encoded baud constant";
       Edits = @(, @("        if (p->RawBaud)$NL            line.Rate = p->Dcb.BaudRate;$NL", "")) },
    @{ Name = "resume-timed-break"; File = "rdcusrpt.c"; Rule = "a timed CDC break is replayed after resume";
       Edits = @(, @("                    p->SentBreak.Value = 0;$NL", "                    p->SentBreak.Value = 0xFFFF;$NL")) },
    @{ Name = "no-restore-on-failed-break-write"; File = "rdcusrcx.c"; Rule = "a failed NUL write skips restoring the line";
       Edits = @(, @("            if (*step < 3)$NL                *step = 3;", "            if (*step == 2 && !ok)$NL                return AC_STEP_DONE;$NL            if (*step < 3)$NL                *step = 3;")) },
    @{ Name = "cp210x-queue-overrun-lost"; File = "rdcusrcp.c"; Rule = "the queue overrun flag is ignored";
       Edits = @(, @("(errors & 0x0C)", "(errors & 0x04)")) },
    @{ Name = "ftdi-unmarked-overrun"; File = "rdcusrpt.c"; Rule = "a synthetic receive overrun looks like packet status";
       Edits = @(, @("state |= UCIF_SS_RX_LOST;", "state |= 0;")) },
    @{ Name = "com-leading-zero"; File = "rdcusrac.c"; Rule = "a COM name with a leading zero discarded";
       Edits = @(, @("    if (len < 5)$NL        return 0;$NL    if ((s[0]", "    if (len < 5 || s[3] == '0')$NL        return 0;$NL    if ((s[0]")) },
    @{ Name = "com-kept-own-collision"; File = "rdcusrac.c"; Rule = "the child's own registry value blocks its kept number";
       Edits = @(, @("!(choice->Foreign[n >> 3] & (1u << (n & 7)))", "!((choice->Foreign[n >> 3] | choice->Own[n >> 3]) & (1u << (n & 7)))")) },
    @{ Name = "com-kept-foreign-collision"; File = "rdcusrac.c"; Rule = "the kept number overrides a foreign claim";
       Edits = @(, @("n <= AC_COM_MAX && !(choice->Foreign[n >> 3] & (1u << (n & 7)))", "n <= AC_COM_MAX")) },
    @{ Name = "com-255-excluded"; File = "rdcusrac.c"; Rule = "COM255 cannot be newly allocated";
       Edits = @(, @("choice->Minimum; n <= AC_COM_MAX;", "choice->Minimum; n < AC_COM_MAX;")) },

    @{ Name = "flow-hidden-behind-full-head"; File = "rdcusrpt.c"; Rule = "later flow spans blocked by a full head";
       Edits = @(, @("            if (pos == p->RxCount)$NL", "            if (pos == p->RxCount || pos != 0)$NL")) },
    @{ Name = "flow-left-in-span"; File = "rdcusrac.c"; Rule = "flow bytes retained after being applied";
       Edits = @(, @("    return to;$NL}$NL", "    return len;$NL}$NL")) },
    @{ Name = "break-late-success-no-timer"; File = "rdcusrpt.c"; Rule = "a successful OUT that wins cancellation never restores coding";
       Edits = @(, @("    if (p->PulseWaiting && (!p->PulseCancelling || !p->Out.Busy)) {", "    if (p->PulseWaiting && !p->PulseCancelling) {")) },
    @{ Name = "break-restore-before-cancel"; File = "rdcusrpt.c"; Rule = "line coding restored before the OUT cancels";
       Edits = @(, @("            p->PulseCancelling = TRUE;$NL", "            p->PulseCancelling = TRUE;$NL            p->PulseWaiting = FALSE;$NL")) },
    @{ Name = "walk-past-end"; File = "rdcusrac.c"; Rule = "a descriptor longer than what is left walked";
       Edits = @(, @("if (dlen < 2 || dlen > *total - off)", "if (dlen < 2)")) },
    @{ Name = "rndis-as-acm"; File = "rdcusrac.c"; Rule = "an RNDIS control interface, protocol FF in an RNDIS association, taken as a port";
       Edits = @(, @("        if (c->If.Protocol == 0xFF && AcRndisIad(cfg, c->If.Number))$NL            continue;$NL", "        (void)AcRndisIad;$NL")) },
    @{ Name = "iad-short-taken"; File = "rdcusrac.c"; Rule = "an association shorter than 8 bytes taken for RNDIS";
       Edits = @(, @("if (d[1] != 0x0B || d[0] != 8 || d[3] == 0 ||", "if (d[1] != 0x0B || d[0] < 7 || d[3] == 0 ||")) },
    @{ Name = "iad-members-unchecked"; File = "rdcusrac.c"; Rule = "an association naming an interface the configuration lacks taken for RNDIS";
       Edits = @(, @("        if (k == (AC_U32)d[2] + d[3])$NL            return 1;", "        (void)k;$NL            return 1;")) },
    @{ Name = "iad-end-255-refused"; File = "rdcusrac.c"; Rule = "an association ending at interface 255 not taken";
       Edits = @(, @("(AC_U32)d[2] + d[3] > 256)", "(AC_U32)d[2] + d[3] >= 256)")) },
    @{ Name = "rndis-iad-ignored"; File = "rdcusrac.c"; Rule = "an association of RNDIS over Ethernet, EF/04/01, not taken for RNDIS";
       Edits = @(, @("(d[4] == 0xEF && d[5] == 0x04 && d[6] == 0x01)", "0")) },
    @{ Name = "ff-refused-whole"; File = "rdcusrac.c"; Rule = "every interface of protocol FF refused, a vendor's ACM port with it";
       Edits = @(, @("        if (c->If.Protocol == 0xFF && AcRndisIad(cfg, c->If.Number))", "        if (c->If.Protocol == 0xFF || AcRndisIad(cfg, c->If.Number))")) },
    @{ Name = "union-swapped"; File = "rdcusrac.c"; Rule = "a Union that names the pair the wrong way round not followed";
       Edits = @(, @("dataNum = uCtl; haveData = 1;", "haveData = 0;")) },
    @{ Name = "call-mgmt"; File = "rdcusrac.c"; Rule = "Call Management's data interface not followed";
       Edits = @(, @("        if (!haveData && haveCm && cmData != c->If.Number) {$NL            dataNum = cmData; haveData = 1; f.Flags |= AC_F_CALLMGMT;$NL        }$NL", "")) },
    @{ Name = "vendor-notify"; File = "rdcusrac.c"; Rule = "the first interface's interrupt endpoint not taken for the PL2303";
       Edits = @(@("    AC_U8 firstIntrIf = 0;$NL$NL", "    AC_U8 firstIntrIf = 0;$NL$NL    (void)notifyFromFirst;$NL"),
                 @(("        } else if (notifyFromFirst && firstIntr >= 0) {",
                   "            f->NotifyEp = alts[firstIntr].EpAddr[firstIntrIf];",
                   "            f->NotifyInterval = alts[firstIntr].EpInterval[firstIntrIf];",
                   "            f->NotifyMax = alts[firstIntr].EpMax[firstIntrIf];",
                   "" -join $NL), "")) },
    @{ Name = "notify-truncated"; File = "rdcusrac.c"; Rule = "a notification cut short read";
       Edits = @(, @("if (h[0] != 0xA1 || wlen > len - *off - 8) {", "if (h[0] != 0xA1) {")) },
    @{ Name = "notify-foreign"; File = "rdcusrac.c"; Rule = "another interface's notification taken";
       Edits = @(@("                 AC_U16 *state)$NL{$NL", "                 AC_U16 *state)$NL{$NL    (void)commIf;$NL"),
                 @("        if (h[1] == 0x20 && AcLe16(h + 4) == commIf && wlen >= 2) {$NL", "        if (h[1] == 0x20 && wlen >= 2) {$NL")) },
    @{ Name = "dcb-half-applied"; File = "rdcusrac.c"; Rule = "a refused setting leaving another applied";
       Edits = @(, @("    if ((mask & AC_mParity) && req->Parity > 4)", "    if (mask & AC_mBaudRate) cur->BaudRate = req->BaudRate;`r`n    if ((mask & AC_mParity) && req->Parity > 4)")) },
    @{ Name = "rx-overrun"; File = "rdcusrac.c"; Rule = "a byte stored in a full receive queue";
       Edits = @(, @("        if (*q->Count >= *q->Size)$NL            break;                          /* full: the rest stays queued */$NL", "                                  /* full: the rest stays queued */$NL")) },
    @{ Name = "tx-xoff"; File = "rdcusrac.c"; Rule = "bytes sent while XOFF holds";
       Edits = @(, @("if (!(flow->Status & (AC_fXoffHold | AC_fCtsHold)) && AcQueueOk(q)) {", "if (AcQueueOk(q)) {")) },
    @{ Name = "hook-first-only"; File = "rdcusrch.c"; Rule = "only the first module's rows looked at";
       Edits = @(, @("    for (n = 0; RdcuSrModules[n] != 0; n++) {", "    for (n = 0; n < 1 && RdcuSrModules[n] != 0; n++) {")) },
    @{ Name = "hook-module"; File = "rdcusrch.c"; Rule = "the family's module taken from the list's head";
       Edits = @(, @("        if (RdcuSrModules[i]->Family == family)", "        if (family != 0)")) },
    @{ Name = "hook-data-null"; File = "rdcusrch.c"; Rule = "a step given no data";
       Edits = @(@("    static const AC_U8 zero[8] = { 0 };$NL", ""),
                 @("        data = zero;$NL", "        data = 0;$NL")) },
    @{ Name = "hook-rate-unclamped"; File = "rdcusrch.c"; Rule = "a module's rate asked with a rate outside the limits";
       Edits = @(, @("    if (rate > c->Limits.MaxBaud) rate = c->Limits.MaxBaud;", "")) },
    @{ Name = "hook-states-stale"; File = "rdcusrch.c"; Rule = "the states' count not cleared for a module with no framing";
       Edits = @(, @("    *nstates = 0;", "")) },
    @{ Name = "hook-notify-cdc"; File = "rdcusrch.c"; Rule = "a module with no notification read as CDC-ACM";
       Edits = @(@("    if (m != 0)`r`n        return m->Notify != 0 ? m->Notify(c, buf, len, off, state) : 0;", "    if (m != 0 && m->Notify != 0)`r`n        return m->Notify(c, buf, len, off, state);"),
                 @("    if (c->Family != AC_FAM_CDC)`r`n        return 0;", "")) },
    @{ Name = "hook-break-no"; File = "rdcusrch.c"; Rule = "a module with no break function taken for a port with no break";
       Edits = @(, @("m->Break != 0 ? m->Break(c) : 1;", "m->Break != 0 ? m->Break(c) : 0;")) },
    @{ Name = "hook-ports-flag"; File = "rdcusrch.c"; Rule = "every bridge's interrupt endpoint taken from the first interface";
       Edits = @(, @("m != 0 && m->NotifyFromFirst,", "m != 0,")) },
    @{ Name = "cdc-state-bits"; File = "rdcusrch.c"; Rule = "a device's bit 15 taken for CTS off";
       Edits = @(, @("    *state &= 0x007F;", "")) },
    @{ Name = "ftdi-channel"; File = "rdcusrft.c"; Rule = "a multi-port part's channel not sent";
       Edits = @(, @("? 0 : 1 + c->Iface);", "? 0 : 0);")) },
    @{ Name = "ftdi-error-no-data"; File = "rdcusrft.c"; Rule = "a line error read from a packet with no data";
       Edits = @(, @("if (n > 2) {", "if (n >= 2) {")) },
    @{ Name = "ftdi-no-room"; File = "rdcusrft.c"; Rule = "with no room for a state, the one before the first written";
       Edits = @(, @("else if (max > 0)", "else")) },
    @{ Name = "ftdi-divisor"; File = "rdcusrfb.c"; Rule = "the BM's highest rate's special divisor not given";
       Edits = @(, @("    if (divisor == 1)               /* 1.0 */$NL        divisor = 0;$NL    else if (divisor == 0x4001)     /* 1.5 */$NL        divisor = 1;$NL    return divisor;", "    if (divisor == 1)$NL        divisor = 1;$NL    else if (divisor == 0x4001)     /* 1.5 */$NL        divisor = 1;$NL    return divisor;")) },
    @{ Name = "pl2303-rewrite"; File = "rdcusrpl.c"; Rule = "an unchanged line coding written again";
       Edits = @(, @("        if (i == 7)`r`n            return AC_STEP_DONE;", "")) },
    @{ Name = "pl2303-cts"; File = "rdcusrpl.c"; Rule = "CTS read inverted";
       Edits = @(, @("((b & 0x80) ? 0 : AC_SS_NOCTS)", "((b & 0x80) ? AC_SS_NOCTS : 0)")) },
    @{ Name = "cp210x-poll-same"; File = "rdcusrcp.c"; Rule = "an unchanged modem status reported again";
       Edits = @(, @("                c->Tries = (AC_U8)(!(c->Flags & AC_CF_STATE) || st != c->LastState);", "                c->Tries = 1;")) },
    @{ Name = "cp210x-sci-break"; File = "rdcusrcp.c"; Rule = "the CP2105's second interface given a break";
       Edits = @(, @("    return !(c->Part == AC_CP_2105 && c->Iface == 1);$NL", "    (void)c;$NL    return 1;$NL")) },
    @{ Name = "ch341-round"; File = "rdcusrcx.c"; Rule = "the nearer of the two divisors not taken";
       Edits = @(, @("    if (16 * CH341_CLKRATE / (clk_div * div) - 16 * rate >=", "    if (16 * CH341_CLKRATE / (clk_div * div) - 16 * rate <")) },
    @{ Name = "ch341-prescaler"; File = "rdcusrcx.c"; Rule = "the clock divider not taken from the prescaler";
       Edits = @(, @("    clk_div = 1UL << (12 - 3 * ps - 1);", "    clk_div = 1UL << (12 - 3 * ps);")) },
    @{ Name = "ch341-even"; File = "rdcusrcx.c"; Rule = "bit 2 left set with an even divisor";
       Edits = @(, @("    if (fact == 1 && div % 2 == 0) {$NL        div /= 2;$NL        fact = 0;$NL    }$NL", "")) },
    @{ Name = "ch341-version-bit"; File = "rdcusrcx.c"; Rule = "the no-buffering bit a version above 0x27 needs not set";
       Edits = @(, @("    if (c->Part > CH341_VER_NO_BUFFER)$NL        v |= 0x80;                     /* no buffered mode after 0x27 */$NL", "                         /* no buffered mode after 0x27 */$NL")) },
    @{ Name = "ch341-old-lcr"; File = "rdcusrcx.c"; Rule = "the line control sent to a version before 0x30";
       Edits = @(, @("    if (c->Part < CH341_VER_LCR)$NL        return AC_STEP_DONE;$NL", "    (void)c;$NL")) },
    @{ Name = "ch341-data-bits"; File = "rdcusrcx.c"; Rule = "eight data bits not given their LCR value";
       Edits = @(, @("    else if (bits != 5) lcr |= 0x03;", "    else if (bits != 9) lcr |= 0x03;")) },
    @{ Name = "ch341-parity"; File = "rdcusrcx.c"; Rule = "space parity given mark alone";
       Edits = @(, @("        if (par == 2 || par == 4) lcr |= CH341_LCR_PAR_EVEN;", "        if (par == 2) lcr |= CH341_LCR_PAR_EVEN;")) },
    @{ Name = "ch341-break"; File = "rdcusrcx.c"; Rule = "the BREAK bit set for a break on";
       Edits = @(, @("                b0 &= (AC_U8)~CH341_NBREAK_BITS;", "                b0 |= CH341_NBREAK_BITS;")) },
    @{ Name = "ch341-modem"; File = "rdcusrcx.c"; Rule = "DTR not driven low-active";
       Edits = @(, @("((c->Flags & AC_CF_DTR) ? 0x20 : 0)", "((c->Flags & AC_CF_DTR) ? 0x00 : 0)")) },
    @{ Name = "ch341-status"; File = "rdcusrcx.c"; Rule = "the modem lines not inverted";
       Edits = @(, @("    AC_U8 s = (AC_U8)(~b & 0x0F);", "    AC_U8 s = (AC_U8)(b & 0x0F);")) },
    @{ Name = "ch341-open-status"; File = "rdcusrcx.c"; Rule = "the modem lines not read at an open";
       Edits = @(, @("            return AC_STEP_DONE | AC_STEP_STATE;", "            return AC_STEP_DONE;")) },
    @{ Name = "ch341-version-zero"; File = "rdcusrcx.c"; Rule = "a failed version read taken as version 0";
       Edits = @(, @("        if (*step == 1 && ok && inLen >= 2) {`r`n            c->Part = in[0];", "        if (*step == 1) {`r`n            c->Part = (AC_U8)((ok && inLen >= 2) ? in[0] : 0);")) },
    @{ Name = "ch341-init-once"; File = "rdcusrcx.c"; Rule = "a failed set-up transfer not sent again";
       Edits = @(, @("            if (!CxAgain(c, step))$NL                return AC_STEP_DONE | AC_STEP_FAIL;$NL            return CxInitX(c, *step, s);$NL", "            return AC_STEP_DONE | AC_STEP_FAIL;$NL")) },
    @{ Name = "ch341-init-nofail"; File = "rdcusrcx.c"; Rule = "a set-up that still fails taken as done, the port started";
       Edits = @(, @("                return AC_STEP_DONE | AC_STEP_FAIL;", "                return AC_STEP_DONE;")) },
    @{ Name = "ch341-tries-bound"; File = "rdcusrcx.c"; Rule = "a failed transfer sent again more than three times";
       Edits = @(, @("    if (c->Tries + 1 >= CH341_TRIES) {", "    if (c->Tries + 1 >= 9) {")) },
    @{ Name = "ch341-coding-once"; File = "rdcusrcx.c"; Rule = "a failed divisor write not sent again";
       Edits = @(, @("        Lc(data, &lc);$NL        if (*step > 0 && !ok) {$NL            if (!CxAgain(c, step))$NL                return AC_STEP_DONE;$NL        } else {$NL", "        Lc(data, &lc);$NL        {$NL")) },
    @{ Name = "ch341-coding-on"; File = "rdcusrcx.c"; Rule = "the line control sent after a divisor that still failed";
       Edits = @(, @("                return AC_STEP_DONE;`r`n        } else {`r`n            c->Tries = 0;`r`n        }`r`n        return CxCodingX", "                c->Tries = 0;`r`n        } else {`r`n            c->Tries = 0;`r`n        }`r`n        return CxCodingX")) },
    @{ Name = "ch341-open-once"; File = "rdcusrcx.c"; Rule = "a failed write of an open not sent again";
       Edits = @(, @("        }$NL        if (*step > 0 && !ok) {$NL            if (!CxAgain(c, step))$NL                return AC_STEP_DONE;$NL", "        }$NL        if (*step > 0 && !ok) {$NL            return AC_STEP_DONE;$NL")) },
    @{ Name = "ch341-limited-factor"; File = "rdcusrcx.c"; Rule = "a restricted part given the factor below prescaler 3";
       Edits = @(@("    int ps;$NL$NL", "    int ps;$NL$NL    (void)limited;$NL"),
                 @("    if (div < 9 || div > 255 || (limited && ps < 3)) {$NL", "    if (div < 9 || div > 255) {$NL")) },
    @{ Name = "ch341-limited-break"; File = "rdcusrcx.c"; Rule = "a restricted part denied BREAK";
       Edits = @(@("const RDCUSR_MODULE RdcuSrCh34x = {$NL", "static int CxBreak(const AC_CHIP *c)$NL{$NL    return !(c->Flags & AC_CF_CHLIMIT);$NL}$NL${NL}const RDCUSR_MODULE RdcuSrCh34x = {$NL"),
                 @("    CxSetup, CxStep, 0, 0, CxNotify, 0, 0, 0, 0, 0", "    CxSetup, CxStep, 0, 0, CxNotify, 0, 0, CxBreak, 0, 0")) },
    @{ Name = "ch341-probe-ignored"; File = "rdcusrcx.c"; Rule = "the BREAK register's stalled read not taken as a restricted part";
       Edits = @(, @("            c->Flags |= AC_CF_CHLIMIT;", "            c->Flags &= (AC_U8)~AC_CF_CHLIMIT;")) },
    @{ Name = "ch341-probe-anyfail"; File = "rdcusrcx.c"; Rule = "a BREAK probe that timed out taken as a restricted part";
       Edits = @(, @("        } else if (*step == 2 && !ok && c->Stalled) {", "        } else if (*step == 2 && !ok) {")) },
    @{ Name = "ch341-probe-short"; File = "rdcusrcx.c"; Rule = "a short BREAK probe taken as a full answer";
       Edits = @(, @("        } else if (*step == 2 && ok && inLen >= 2) {", "        } else if (*step == 2 && ok) {")) },
    @{ Name = "ch341-probe-stall-lost"; File = "rdcusrpt.c"; Rule = "the set-up's STALL not told to the module";
       Edits = @(, @("p->Chip.Stalled = (AC_U8)(step != 0 && st == RDCUCL_E_STALL);", "p->Chip.Stalled = 0;")) },
    @{ Name = "ch341-close-absent"; File = "rdcusrcx.c"; Rule = "the reserved close not handled, a BREAK left on";
       Edits = @(, @("    case AC_OP_CLOSE:", "    case 0x7FFF:")) },
    @{ Name = "ch341-close-break"; File = "rdcusrcx.c"; Rule = "the close's write leaving the BREAK bit as read";
       Edits = @(, @("            b0 = (AC_U8)(in[0] | CH341_NBREAK_BITS);", "            b0 = in[0];")) },
    @{ Name = "ch341-close-tx"; File = "rdcusrcx.c"; Rule = "the close's write leaving the transmitter off";
       Edits = @(, @("            b1 = (AC_U8)(in[1] | CH341_LCR_ENABLE_TX);", "            b1 = in[1];")) },
    @{ Name = "ch341-close-short"; File = "rdcusrcx.c"; Rule = "a short read written back";
       Edits = @(, @("        if (*step == 2 && ok && inLen >= 2) {", "        if (*step == 2 && ok) {")) },
    @{ Name = "xon-zero"; File = "rdcusrac.c"; Rule = "an XON limit of 0 that never owes the XON";
       Edits = @(, @(" || *q->Count == 0)) {", ")) {")) },
    @{ Name = "walk-table-first"; File = "rdcusrac.c"; Rule = "a full table's useless alternates kept";
       Edits = @(, @("if (AcUseful(&alts[i]) ||", "if (AcUseful(&alts[i]) || !AcUseful(&alts[i]) ||")) },
    @{ Name = "walk-iso-endpoints"; File = "rdcusrac.c"; Rule = "isochronous endpoints taking a bulk pair's places";
       Edits = @(, @("            if (type >= 2 && mp != 0 && a->NumEps < AC_MAX_EPS &&$NL                (first < 0 || (second && a->EpAddr[first] != cfg[off + 2] &&$NL                 AcFindEpAfter(a, type, in, first) < 0))) {$NL", "            (void)first;$NL            (void)second;$NL            if (a->NumEps < AC_MAX_EPS) {$NL")) },
    @{ Name = "run-not-rechecked"; File = "rdcusrpt.c"; Rule = "a run that makes what was owed after its session closed";
       Edits = @(@("        if (p->Closing)`r`n            break;                      /* what was owed is dropped */", ""), @("    UcForget(p);`r`n    n = UcCollectBusy(p, list, (BOOLEAN)(!p->DrainingOut && !p->PulseWaiting));`r`n    if (!p->RunActive)", "    n = UcCollectBusy(p, list, (BOOLEAN)(!p->DrainingOut && !p->PulseWaiting));`r`n    if (!p->RunActive)")) },
    @{ Name = "run-beside-run"; File = "rdcusrpt.c"; Rule = "a run begun beside another";
       Edits = @(, @("if (!p->Open || p->Closing || p->RunActive) {", "if (!p->Open || p->Closing) {")) },
    @{ Name = "token-ignored"; File = "rdcusrpt.c"; Rule = "a stale token taken for the run in progress";
       Edits = @(, @("p->RunActive && run == p->Run);", "p->RunActive);")) },
    @{ Name = "close-no-wait"; File = "rdcusrpt.c"; Rule = "a close from work that does not wait for a run";
       Edits = @(, @(("    while (!mine && p->Closing && p->RunActive) {",
                 "        RdcuClUnlock(p->Host, t);",
                 "        if (RdcuClSleep(p->Host, 1) == RDCUCL_WAIT_CANCELLED)",
                 "            RdcuClStall(50);            /* the instance is being detached: its waits are over */",
                 "        t = RdcuClLock(p->Host);",
                 "    }",
                 "" -join $NL), "")) },
    @{ Name = "close-waits-once"; File = "rdcusrpt.c"; Rule = "a close that looks at the run in progress no more than once";
       Edits = @(, @("    while (!mine && p->Closing && p->RunActive) {", "    if (!mine && p->Closing && p->RunActive) {")) },
    @{ Name = "detach-no-going-wait"; File = "rdcusrpt.c"; Rule = "Detach not waiting for a submit on its way";
       Edits = @(, @("        busy = (BOOLEAN)(p->RunActive || p->Goings != 0);", "        busy = (BOOLEAN)(p->RunActive);")) },
    @{ Name = "detach-no-pipes"; File = "rdcusrpt.c"; Rule = "a port's pipes left open by Detach";
       Edits = @(, @("    UcRun(p);                           /* a Gone owed while a run was ending */$NL    (void)UcPortClosePipes(p);", "    UcRun(p);                           /* a Gone owed while a run was ending */$NL    (void)0;")) },
    @{ Name = "gone-to-closing"; File = "rdcusrpt.c"; Rule = "a Gone made though the session closed first";
       Edits = @(@("    p->GoneOwed = FALSE;                /* a close wins", "    /* a close wins"), @("        if (p->Closing)`r`n            break;                      /* what was owed is dropped */`r`n        if (p->GoneOwed) {", "        if (p->GoneOwed) {")) },
    @{ Name = "gone-twice"; File = "rdcusrpt.c"; Rule = "Gone made more than once";
       Edits = @(, @("            p->GoneOwed = FALSE;`r`n            RdcuClUnlock(p->Host, t);`r`n            cb.Gone", "            p->GoneOwed = (BOOLEAN)(p->StatusTicks++ < 1);`r`n            RdcuClUnlock(p->Host, t);`r`n            cb.Gone")) },
    @{ Name = "free-with-session"; File = "rdcusrpt.c"; Rule = "a port's block freed with a session open";
       Edits = @(, @("    last = (BOOLEAN)(--p->Refs == 0);`r`n    p->Dead = TRUE;", "    last = TRUE;`r`n    p->Dead = TRUE;")) },
    @{ Name = "kept-freed"; File = "rdcusrpt.c"; Rule = "a kept transfer's memory given back";
       Edits = @(, @("    if (!p->KeepMem)`r`n        RdcuClMemFree(p);", "    RdcuClMemFree(p);")) },
    @{ Name = "held-resubmitted"; File = "rdcusrpt.c"; Rule = "a read whose bytes the session has not taken submitted again";
       Edits = @(, @("if (x->Busy || x->Going || x->Held || x->Kept)", "if (x->Busy || x->Going || x->Kept)")) },
    @{ Name = "rx-no-kick"; File = "rdcusrpt.c"; Rule = "a full session offered its bytes again unasked";
       Edits = @(, @("                    p->RxFull = TRUE;   /*", "                    p->RxFull = FALSE;   /*")) },
    @{ Name = "purge-in-use"; File = "rdcusrpt.c"; Rule = "a purge during a delivery that does not drop the rest";
       Edits = @(, @("            if (&p->In[i] == p->RxInUse)`r`n                p->In[i].Drop = 1;`r`n            else", "            if (&p->In[i] == p->RxInUse)`r`n                continue;`r`n            else")) },
    @{ Name = "op-coalesced"; File = "rdcusrpt.c"; Rule = "a control operation taken into the one before it";
       Edits = @(, @("    if (p->OpCount >= limit)`r`n        return FALSE;", "    if (p->OpCount >= limit)`r`n        return FALSE;`r`n    if (p->OpCount > 1 && op == UCOP_CONTROL && p->Ops[(p->OpHead + p->OpCount - 1) % UC_OPS].Op == op) {`r`n        p->Ops[(p->OpHead + p->OpCount - 1) % UC_OPS].Value = value;`r`n        return TRUE;`r`n    }")) },
    @{ Name = "op-before-owed"; File = "rdcusrpt.c"; Rule = "an operation queued ahead of a setting held back";
       Edits = @(@("    long rc = RDCUSR_E_FULL;$NL$NL", "    long rc = RDCUSR_E_FULL;$NL$NL    (void)UcSettingsOwed;$NL"),
                 @("    } else if (!UcSettingsOwed(p) && UcAddOp(p, op->Op, op->Value, op->Data, limit)) {$NL", "    } else if (UcAddOp(p, op->Op, op->Value, op->Data, limit)) {$NL")) },
    @{ Name = "setting-lost"; File = "rdcusrpt.c"; Rule = "a setting a full queue held back never queued";
       Edits = @(, @("            UcOweSettings(p, UC_OPS - UC_OPS_RESERVED);`r`n    }`r`n    p->OpStep = 0;", "            ;`r`n    }`r`n    p->OpStep = 0;")) },
    @{ Name = "close-loses-line"; File = "rdcusrpt.c"; Rule = "a close that drops the line a full queue held back";
       Edits = @(, @("        UcOweSettings(p, UC_OPS - 3);`r`n", "")) },
    @{ Name = "out-before-config"; File = "rdcusrpt.c"; Rule = "a chip's bytes sent ahead of its settings";
       Edits = @(, @("!UcXferBusy(&p->Out) && !p->Out.Kept && !UcConfigPending(p) &&$NL            !p->TxChecking && !p->TxStaged && !p->TxFlow", "!UcXferBusy(&p->Out) && !p->Out.Kept &&$NL            !p->TxChecking && !p->TxStaged && !p->TxFlow")) },
    @{ Name = "in-before-open"; File = "rdcusrpt.c"; Rule = "a chip read before its open has run";
       Edits = @(, @("!p->RxHalted && !p->OpenPending && p->InPipe != NULL", "!p->RxHalted && p->InPipe != NULL")) },
    @{ Name = "poll-after-close"; File = "rdcusrpt.c"; Rule = "a status poll that outlives its session";
       Edits = @(@("    p->PollDue = FALSE;$NL    p->PollArmed = FALSE;$NL    p->PollReasons = 0;$NL", "(void)p;$NL"),
                 @("    if ((p->PollDue || p->PollReasons) && p->OpCount == 0 && UcLive(p)) {$NL", "    if ((p->PollDue || p->PollReasons) && p->OpCount == 0) {$NL"),
                 @("        (ro.Value != p->OpenGen || (p->OpStep == 0 && (!p->Open || p->Closing))))$NL", "        0)$NL"),
                 @("        p->PollArmed = FALSE;$NL        if (UcLive(p)) {$NL", "        p->PollArmed = FALSE;$NL        if (!p->Gone) {$NL")) },
    @{ Name = "reset-forever"; File = "rdcusrpt.c"; Rule = "a halted pipe reset without end";
       Edits = @(, @("if (p->RxHalted && p->RxResets < UC_RESET_TRIES) rx", "if (p->RxHalted) rx")) },
    @{ Name = "reset-old-generation"; File = "rdcusrpt.c"; Rule = "an old reset result counted in a new session";
       Edits = @(, @("p->Closing || gen != p->OpenGen)", "p->Closing || (gen != p->OpenGen && 0))")) },
    @{ Name = "rx-halt-repeated"; File = "rdcusrpt.c"; Rule = "each outstanding IN error reported after the last reset";
       Edits = @(, @("!p->RxHalted && p->RxResets >= UC_RESET_TRIES", "p->RxResets >= UC_RESET_TRIES")) },
    @{ Name = "note-fragment-survives-halt"; File = "rdcusrpt.c"; Rule = "a partial notification kept across reset";
       Edits = @(, @("    p->NoteLen = 0;`r`n    p->NotifyHalted = TRUE;", "    p->NotifyHalted = TRUE;")) },
    @{ Name = "last-lines-survive-close"; File = "rdcusrpt.c"; Rule = "modem lines carried into a fresh session";
       Edits = @(, @("    p->LastLines = 0;", "")) },
    @{ Name = "notify-kept-retried"; File = "rdcusrpt.c"; Rule = "a kept notification pipe reset again";
       Edits = @(, @("        if (ns == RDCUCL_E_KEPT) p->NotifyResets = UC_RESET_TRIES;", "")) },
    @{ Name = "notify-success-keeps-retries"; File = "rdcusrpt.c"; Rule = "successful notification leaves the previous failure count";
       Edits = @(, @("        if (ok) {`r`n            p->NotifyResets = 0;`r`n            UcNotifyJoin", "        if (ok) {`r`n            UcNotifyJoin")) },
    @{ Name = "com-name-without-nul"; File = "rdcusrac.c"; Rule = "a COM name is accepted without a terminator";
       Edits = @(, @("    return 0;`r`n}`r`n`r`nAC_U32 AcFormatPortName", "    return n;`r`n}`r`n`r`nAC_U32 AcFormatPortName")) },
    @{ Name = "com-name-unbounded"; File = "rdcusrac.c"; Rule = "a COM name is accepted past its length bound";
       Edits = @(, @("    if (len > AC_COM_NAME_BYTES)`r`n        len = AC_COM_NAME_BYTES;", "")) },
    @{ Name = "notify-halt-loses-lines"; File = "rdcusrpt.c"; Rule = "notifications exhausted by stalls lose the last modem lines";
       Edits = @(, @("    if (p->NotifyResets >= UC_RESET_TRIES)`r`n        UcOweOverrun(p);", "    if (p->NotifyResets >= UC_RESET_TRIES)`r`n        UcOweState(p, AC_SS_OVERRUN);")) },
    @{ Name = "last-lines-drop-ring"; File = "rdcusrpt.c"; Rule = "the last modem lines lose ring";
       Edits = @(, @("AC_SS_DCD | AC_SS_DSR | AC_SS_RING | AC_SS_NOCTS", "AC_SS_DCD | AC_SS_DSR | AC_SS_NOCTS")) },
    @{ Name = "pl2303-tb-probe-as-hx"; File = "rdcusrpl.c"; Rule = "a successful TB probe selects the HX part";
       Edits = @(, @("            else if (c->BcdDevice == 0x0500)`r`n                c->Part = AC_PL_TB;`r`n", "")) },
    @{ Name = "cdc-break-failure-recorded"; File = "rdcusrch.c"; Rule = "a failed CDC break-on is recorded as on";
       Edits = @(, @("if (*step == 1 && op == UCOP_BREAK && ok)", "if (*step == 1 && op == UCOP_BREAK)")) },
    @{ Name = "interval-asked"; File = "rdcusrpt.c"; Rule = "an interval asked other than the descriptor's";
       Edits = @(, @("    caps.Interval = 0;", "    caps.Interval = transfers == 1 && length <= UC_NOTIFY_SIZE ? 1 : 0;")) },
    @{ Name = "attach-timer"; File = "rdcusrcl.c"; Rule = "a deferred run asked inside an attach";
       Edits = @(, @("    *out = NULL;`r`n    if ((RdcuClVersion()", "    *out = NULL;`r`n    RdcuClTimerAt(host, 0);`r`n    if ((RdcuClVersion()")) },
    @{ Name = "suspend-not-settled"; File = "rdcusrcl.c"; Rule = "a suspend that cancels the pipes with a submit still on its way";
       Edits = @(, @("        UcPortSettle(inst->Ports[i]);`r`n    UcSharedDrain(inst, FALSE);`r`n    for (i = 0; i < inst->NumPorts; i++)`r`n        UcPortQuiet", "        (void)0;`r`n    UcSharedDrain(inst, FALSE);`r`n    for (i = 0; i < inst->NumPorts; i++)`r`n        UcPortQuiet")) },
    @{ Name = "reset-not-settled"; File = "rdcusrcl.c"; Rule = "a device reset begun with a submit still on its way";
       Edits = @(, @("        UcPortSettle(inst->Ports[i]);`r`n    UcSharedDrain(inst, FALSE);`r`n}", "        (void)0;`r`n    UcSharedDrain(inst, FALSE);`r`n}")) },
    @{ Name = "note-64"; File = "rdcusrpt.c"; Rule = "a notification read with more than one packet (S3)";
       Edits = @(, @("    p->NotifySize = (f->NotifyMax && f->NotifyMax <= UC_NOTIFY_SIZE) ? f->NotifyMax : UC_NOTIFY_SIZE;", "    p->NotifySize = UC_NOTIFY_SIZE;")) },
    @{ Name = "note-not-joined"; File = "rdcusrpt.c"; Rule = "a notification split over two packets lost (S3)";
       Edits = @(, @("        if (p->NoteLen < need)`r`n            break;", "        if (p->NoteLen < need) {`r`n            p->NoteLen = 0;`r`n            break;`r`n        }")) },
    @{ Name = "note-short-kept"; File = "rdcusrpt.c"; Rule = "a notification cut short joined to the next";
       Edits = @(@("    ULONG off, i;$NL$NL", "    ULONG off, i;$NL$NL    (void)short_packet;$NL"),
                 @("    if (short_packet)$NL        p->NoteLen = 0;                 /* cut short by the device */$NL", "                     /* cut short by the device */$NL")) },
    @{ Name = "resume-no-restore"; File = "rdcusrpt.c"; Rule = "a resume that does not send the line state again";
       Edits = @(, @("            p->ResendPending = TRUE;", "")) },
    @{ Name = "asleep-sends"; File = "rdcusrpt.c"; Rule = "operations sent while asleep";
       Edits = @(, @("    if (p->Suspended || p->Gone)`r`n        goto none;", "    if (p->Gone)`r`n        goto none;")) },
    @{ Name = "open-while-closing"; File = "rdcusrpt.c"; Rule = "a session opened while the last one's close still runs";
       Edits = @(@("    long rc = RDCUSR_E_BUSY;$NL$NL", "    long rc = RDCUSR_E_BUSY;$NL$NL    (void)UcDataBusy;$NL"),
                 @("    } else if (!p->Open && !p->RunActive && p->ClosesLeft == 0 && !UcDataBusy(p) &&$NL", "    } else if (!p->Open && !p->RunActive &&$NL")) },
    @{ Name = "attach-leaks"; File = "rdcusrcl.c"; Rule = "a failed attach that leaves a port";
       Edits = @(, @("        UcStopPorts(inst);`r`n        goto fail;", "        goto fail;")) },
    @{ Name = "attach-foreign"; File = "rdcusrcl.c"; Rule = "a function taken whose interfaces are not all the core's";
       Edits = @(, @("|| !UcMember(&inst->Info, funcs[k].DataIf))", ")")) },
    @{ Name = "suspend-quiet-kept"; File = "rdcusrcl.c"; Rule = "a suspend answering QUIET with a transfer kept";
       Edits = @(, @("    return kept ? 0UL : RDCUCL_SUSPEND_QUIET;", "    return RDCUCL_SUSPEND_QUIET;")) }
)

function Build-Test {
    # Builds test $Name from $Srcs with the include path $Inc. Returns the
    # exe path, or "" when the build failed; $script:Warn gets the warnings.
    param([string]$C, [string]$Dir, [string]$Name, [string[]]$Srcs, [string[]]$Inc, [string]$Def = "")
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
        if ($C -ne "ow") {
            $i = @($inc | ForEach-Object { "-I$_" })
            if ($Def -ne "") { $i += "-D$Def" }
            $stamp = Get-TestStamp "cl.exe" (@($srcs) + $HostTestManifestInputs) $inc "-nologo -W3 /WX $($i -join ' ') -Fe$exe -Fo$Dir\" -ToolDirs $kitDirs
            $reuse = Test-TestReuse $exe $stamp $log -Rebuild:$Rebuild -Hold
            if (-not $reuse) { Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe -nologo -W3 /WX @i "-Fe$exe" "-Fo$Dir\" @srcs *> $log }; $built = $LASTEXITCODE }
        } else {
            $i = @($inc | ForEach-Object { "-i=$_" })
            if ($Def -ne "") { $i += "-d$Def" }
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

# The five tests of the files named by $Use (a name to a path): 0 all passed,
# 1 a test failed, 2 a build failed or warned. A quiet run stops at the first
# test that fails and says which in $script:How.
function Invoke-Tests {
    param([string]$C, [string]$Dir, $Use, [switch]$Quiet)
    $all = @($Use.Keys | Where-Object { $EngineFiles -notcontains $_ } | ForEach-Object { $Use[$_] })
    $pure = @($CoreFiles | ForEach-Object { $Use[$_] })
    $tests = @(
        @{ Name = "rdcusrtv"; Srcs = @("$Root\tests\host\rdcusrtv.c", "$Root\tests\host\rdcusrtm.c") + $all; Def = "" },
        @{ Name = "rdcusrth"; Srcs = @("$Root\tests\host\rdcusrth.c") + $pure; Def = "" },
        @{ Name = "rdcusrtn"; Srcs = @("$Root\tests\host\rdcusrth.c") + $pure; Def = "RDCUSRTH_NONE" },
        @{ Name = "rdcusrto"; Srcs = @("$Root\tests\host\rdcusrth.c") + $pure + @($Use["rdcusrft.c"], $Use["rdcusrfb.c"]); Def = "RDCUSRTH_FTDI" },
        @{ Name = "rdcusrte"; Srcs = $FakeFiles + @("$Root\tests\host\rdcusrtm.c") + @($Use.Keys | ForEach-Object { $Use[$_] }); Def = "" }
    )
    $result = 0
    foreach ($t in $tests) {
        $exe = Build-Test $C (Join-Path $Dir $t.Name) $t.Name $t.Srcs $(if ($t.Name -eq "rdcusrte") { $EngineInc } else { @($Core) }) $t.Def
        if ($exe -eq "") { Write-Host "$C $($t.Name): BUILD FAILED"; return 2 }
        # a broken copy may fault, and its runtime's report on standard error
        # must not stop this script
        $ErrorActionPreference = "Continue"
        $timedOut = $false
        try {
            if ($Quiet -and $script:RunLimit -gt 0) {
                # A broken copy may also loop: its run is bounded, and one that
                # outlives the bound is a difference detected. The unaltered
                # run is never bounded.
                $so = "$exe.out"; $se = "$exe.err"
                Assert-HostTestManifest $exe
                $pr = Start-AltParProgram $exe $so $se
                if (-not $pr.WaitForExit($script:RunLimit * 1000)) {
                    $timedOut = $true
                    try { Stop-HostTestTree $pr } catch { }
                    try { $pr.Kill() } catch { }
                    $pr.WaitForExit(10000) | Out-Null
                    $rc = -1
                } else { $pr.WaitForExit(); $rc = $pr.ExitCode }
                Complete-AltParProgram $pr
                $o = @(Get-Content -LiteralPath $so, $se -ErrorAction SilentlyContinue | ForEach-Object { "$_" })
            } else {
                $o = @(Invoke-HostTestImage $exe 2>&1 | ForEach-Object { "$_" }); $rc = $LASTEXITCODE
            }
        } finally { Exit-TestLock $exe }
        if ($timedOut) { $script:How = "caught (timed out after $($script:RunLimit) s)"; return 1 }
        $ErrorActionPreference = "Stop"
        if (-not $Quiet) {
            $o | ForEach-Object { Write-Host "   $_" }
            Write-Host ("{0} {1}: exit {2}, {3} build warnings" -f $C, $t.Name, $rc, $script:Warn.Count)
            $script:Warn | ForEach-Object { Write-Host "   $_" }
            if ($script:Warn.Count -ne 0) { $result = 2 }
        }
        if ($rc -ne 0) {
            if ($Quiet) { $script:How = "$($t.Name) exit $rc, " + ($o | Select-Object -Last 1); return 1 }
            if ($result -eq 0) { $result = 1 }
        }
    }
    return $result
}

$bad = $false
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
        } elseif ($c -eq "wdk64") {
            if (-not $env:RDCU_WDK71) { Write-Host "$c`: NOT RUN (RDCU_WDK71, tools\WinDDK71)"; continue }
            $w = $env:RDCU_WDK71
            $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$oldPath"
            $env:INCLUDE = "$w\inc\crt;$w\inc\api"
            $env:LIB = "$w\lib\crt\amd64;$w\lib\wnet\amd64"
            $kitDirs = @("$w\bin\x86\amd64")
        } else {
            if (-not $env:WATCOM) { Write-Host "$c`: WATCOM not set"; $bad = $true; continue }
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$oldPath"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
            $env:LIB = ""
            $kitDirs = @($bin)
        }
        # The core and the modules alone, most warnings.
        $strict = Join-Path $dir "strict"
        New-Item -ItemType Directory -Force -Path $strict | Out-Null
        foreach ($f in @($Files.Keys)) {
            $obj = Join-Path $strict ($f -replace "\.c$", ".obj")
            if (Test-Path -LiteralPath $obj) { Remove-Item -LiteralPath $obj }
            $ErrorActionPreference = "Continue"
            if ($c -eq "ow") { $o = @(& wcc386.exe -zq -wx -we -bt=nt "-i=$Core" "-i=$Root\src\include" "-fo=$obj" $Files[$f] 2>&1 | ForEach-Object { "$_" }) }
            else { & cl.exe -nologo -c -W4 /WX "-I$Core" "-I$Root\src\include" "-Fo$obj" $Files[$f] *> "$obj.log"; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault "$obj.log")) { Write-Host ("{0}: compiler fault ({1}), built once more" -f "$obj.log", (Get-CompilerFault "$obj.log")); & cl.exe -nologo -c -W4 /WX "-I$Core" "-I$Root\src\include" "-Fo$obj" $Files[$f] *> "$obj.log" }; $o = @(Get-Content -LiteralPath "$obj.log") }
            $rc = $LASTEXITCODE
            $ErrorActionPreference = "Stop"
            $said = @($o | Where-Object { $_ -match "warning|Warning!|error|Error!" })
            Write-Host ("{0} {1} alone: exit {2}, {3} warnings" -f $c, $f, $rc, $said.Count)
            $said | ForEach-Object { Write-Host "   $_" }
            if ($rc -ne 0 -or $said.Count -ne 0 -or -not (Test-Path -LiteralPath $obj)) { $bad = $true }
        }
        $script:RunLimit = 0
        $clock = [System.Diagnostics.Stopwatch]::StartNew()
        if ((Invoke-Tests $c $dir $Files) -ne 0) { $bad = $true }
        # Each broken copy's run is bounded: 60 s or ten times the unaltered
        # run with its build, whichever is longer.
        $script:RunLimit = [Math]::Max(60, [int](10 * $clock.Elapsed.TotalSeconds))
        if ($NoMutants) { continue }
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $dir "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText($Files[$mu.File])
            $applies = $true
            foreach ($e in $mu.Edits) {
                $at = $text.IndexOf($e[0], [System.StringComparison]::Ordinal)
                if ($at -lt 0 -or $text.IndexOf($e[0], $at + 1, [System.StringComparison]::Ordinal) -ge 0) {
                    $applies = $false
                    break
                }
                $text = $text.Substring(0, $at) + $e[1] + $text.Substring($at + $e[0].Length)
            }
            if (-not $applies) {
                Write-Host ("{0} mutant {1}: its fragment does not occur exactly once in {2}" -f $c, $mu.Name, $mu.File)
                return "not applied"
            }
            $mdir = Join-Path $dir ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $mdir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $mdir $mu.File), $text, (New-Object System.Text.ASCIIEncoding))
            $use = [ordered]@{}
            foreach ($f in @($Files.Keys)) { $use[$f] = $(if ($f -eq $mu.File) { Join-Path $mdir $f } else { $Files[$f] }) }
            $script:How = ""
            $r = Invoke-Tests $c $mdir $use -Quiet
            if ($r -eq 1) {
                Write-Host ("{0} mutant {1}: caught, {2}" -f $c, $mu.Name, $script:How)
                return "caught"
            }
            Write-Host ("{0} mutant {1} ({2}): {3}" -f $c, $mu.Name, $mu.Rule, $(if ($r -eq 2) { "BUILD FAILED" } else { "NOT CAUGHT" }))
            return "not caught"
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
if (-not $NoMutants -and $Compiler -contains "msvc6") {
    & (Join-Path $PSScriptRoot "test-srnt.ps1") -MutantRecipes $UpperMutants -AlterJobs $AltJobs -Out (Join-Path $Out "upper")
    if ($LASTEXITCODE -ne 0) { $bad = $true }
}
if ($bad) { exit 1 }
exit 0
