# test-urbad.ps1 - the host test of the URB adapter's pure part (design
# record 0031, section 6): src\adapt\rdcuclau.c, what the adapter over the
# bus driver's URBs decides about a request and its answer, by
# tests\host\rdcuclwt.c. Built with MSVC 6.0 (x86: /W4 /WX, twice as C with
# /Za and once as C++), with Open Watcom 2's wcl386 and, where RDCU_WDK71
# (else tools\WinDDK71) holds the WDK 7.1, with its amd64 compiler; run on
# the build host; then
# the altered copies of rdcuclau.c and of rdcuclau.h's numbers, each of
# which must fail.
#
# Then the host test of the kernel part and the WDM host (record 0031,
# section 12): src\adapt\rdcuclaw.c, rdcuclwh.c and rdcuclau.c (with
# rdcuclwm.c, which rdcuclwh.c calls; record 0029, section 9.1) over the
# test's own small kernel (tests\host\urbwdm) and fake bus, by
# tests\host\rdcuclwx.c, with the same compilers (its cases of the WDM
# host's executor and of the front end's calls, record 0031, section 13,
# on threads of the build host that run one at a time); then the altered
# copies of rdcuclaw.c and rdcuclwh.c, each of which must fail. An x86 leg
# enables the audio completion trace with the test's log sink. The kernel part's WDM
# build, its number checks and its import check are scripts\build-urbad.ps1.
#
# Then the first proof of the class-driver contract, its WDM half (roadmap
# task 2.4): the storage unit core's Bulk-Only transport (src\basic\storage\
# rdcumsco.c, with src\common\rdcuclsx.c, rdcuclut.c and rdcuscmd.c and the
# medium change watch src\basic\storage\rdcumscw.c) over the same
# kernel part and WDM host services, on the same fake bus with a Bulk-Only
# device of the test's own, by tests\host\rdcumsbw.c, with the same
# compilers; then the altered copies of rdcuclaw.c, rdcuclwh.c, rdcuclau.c
# and the storage core's rdcumsco.c, each of which it must catch. Its
# executor case runs the WDM host's own executor and deferred thread on
# stacks of their own (tests\host\rdcuclfw.c, built apart from /Za).
#
# Then the MIDI WDM front end's glue (design record 0020, section 7.4;
# src\class\midi\rdcumdwg.c, with the MIDI engine rdcumden.c, rdcumdpk.c and
# rdcumdds.c) over the same kernel part and WDM host, the host's threads
# made, on the same fake bus with a USB MIDI device of the test's own, by
# tests\host\rdcumdwt.c, with the same compilers; then the altered copies of
# rdcumdwg.c, each of which the glue's own cases must catch.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-urbad.ps1
#       [-Compiler <leg>] [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# The base types are in src/include/rdcutypes.h. Every test is built at every run. Exit 0 when each test built
# with no warning and passed and every altered copy was caught; 1 otherwise.
# Without WATCOM, or without the WDK 7.1 at RDCU_WDK71 or tools\WinDDK71,
# that leg is not run and the run says so.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [string]$Out = "",
    [int]$AlterJobs = 0,
    [ValidateRange(1, 2000000)][int]$TimeoutSec = 300,
    [ValidateRange(0, 2000000)][int]$MutantTimeoutSec = 0,
    [ValidateSet("msvc6", "ow", "wdk71-amd64")]
    [string[]]$Compiler = @("msvc6", "ow", "wdk71-amd64")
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
# RDCU_WDK71 wins when set; else tools\WinDDK71, as build-msfe.ps1 finds it.
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\urbad-test" }
$Out = Resolve-HostTestOut $Out
$Adapt = Join-Path $Root "src\adapt"
$Inc = Join-Path $Root "src\include"
$Test = Join-Path $Root "tests\host\rdcuclwt.c"
$Unit = Join-Path $Adapt "rdcuclau.c"
$KTest = Join-Path $Root "tests\host\rdcuclwx.c"
$KFake = Join-Path $Root "tests\host\urbwdm"
$KUnits = @("rdcuclaw.c", "rdcuclwh.c", "rdcuclau.c", "rdcuclwm.c")
$UasDir = Join-Path $Root "src\basic\uas"
$CdromDir = Join-Path $Root "src\basic\cdrom"
$UasUnits = @("rdcuasxp.c", "rdcuasrp.c", "rdcuasdc.c", "rdcuasiu.c" | ForEach-Object { Join-Path $UasDir $_ })
$BTest = Join-Path $Root "tests\host\rdcumsbw.c"
$BExtra = @((Join-Path $Root "src\basic\storage\rdcumsco.c"), (Join-Path $Root "src\common\rdcuclsx.c"), (Join-Path $Root "src\common\rdcuclut.c"),
    (Join-Path $Root "src\common\rdcuscmd.c"), (Join-Path $Root "src\basic\storage\rdcumscw.c"))
$BInc = @((Join-Path $Root "src\basic\storage"), (Join-Path $Root "src\common"))
$MidiDir = Join-Path $Root "src\class\midi"
$WTest = Join-Path $Root "tests\host\rdcumdwt.c"
$WExtra = @((Join-Path $MidiDir "rdcumdwg.c"), (Join-Path $MidiDir "rdcumden.c"), (Join-Path $MidiDir "rdcumdpk.c"), (Join-Path $MidiDir "rdcumdds.c"), (Join-Path $MidiDir "rdcumdum.c"))
# The stacks of the WDM host's threads in the proof's executor case: built
# on its own, as it includes the build host's headers, which /Za refuses.
$BFw = Join-Path $Root "tests\host\rdcuclfw.c"

$m = $env:RDCU_MSVC6
if ($Compiler -contains "msvc6" -and -not $m) { Write-Host "test-urbad.ps1: RDCU_MSVC6 not set"; exit 1 }
if ($Compiler -contains "msvc6" -and -not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-urbad.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: a name, the fragment and its replacement.
$Mutants = @(
    @{ Name = "bulk-in-over-length-succeeds"; Old = "status = RDCUCL_E_BABBLE;"; New = "status = RDCUCL_OK;" },
    @{ Name = "iso-in-over-length-succeeds"; Old = "pkt->Status = RDCUCL_E_BABBLE;"; New = ";" },
    @{ Name = "iso-in-over-length-counted"; Old = "            pkt->Actual = 0;`r`n        } else {`r`n            pkt->Actual = length;"; New = "            pkt->Actual = pkt->Length;`r`n        } else {`r`n            pkt->Actual = length;" },
    @{ Name = "cancel98-one"; Old = "(usbd == RDCUCL_AU_US_CANCELED_98 || usbd == RDCUCL_AU_US_CANCELING_98)"; New = "(usbd == RDCUCL_AU_US_CANCELED_98)" },
    @{ Name = "timeout-ignored"; Old = "if (how == RDCUCL_AU_HOW_TIMEOUT) {"; New = "if (how == 99UL) {" },
    @{ Name = "code-is-value"; Old = "ULONG code = RDCUCL_AU_USBD_CODE(usbd);"; New = "ULONG code = usbd;" },
    @{ Name = "halted-state-only"; Old = "if (state >= 2) {"; New = "if (state == 3) {" },
    @{ Name = "nt-fallback-lost"; Old = "r = AuMapUsbdError(code);"; New = "r = AuMapUsbdError(code); nt = 0;" },
    @{ Name = "halted-lost"; Old = "case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_ENDPOINT_HALTED):"; New = "case 0x0FFFFFF0UL:" },
    @{ Name = "underrun-lost"; Old = "case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_DATA_UNDERRUN):"; New = "case 0x0FFFFFF1UL:" },
    @{ Name = "babble-lost"; Old = "case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_BABBLE_DETECTED):"; New = "case 0x0FFFFFF2UL:" },
    @{ Name = "nomem98-lost"; Old = "case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_NO_MEMORY):"; New = "case 0x0FFFFFF3UL:" },
    @{ Name = "urbfn-lost"; Old = "case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_INVALID_URB_FUNCTION):"; New = "case 0x0FFFFFF4UL:" },
    @{ Name = "nobw-lost"; Old = "case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_NO_BANDWIDTH):"; New = "case 0x0FFFFFF5UL:" },
    @{ Name = "gone-lost"; Old = "case RDCUCL_AU_USBD_CODE(RDCUCL_AU_US_DEVICE_GONE):"; New = "case 0x0FFFFFF6UL:" },
    @{ Name = "nt-removed-lost"; Old = "case RDCUCL_AU_NT_DEVICE_REMOVED:"; New = "case 0xC0FFFFF0UL:" },
    @{ Name = "nt-delete-lost"; Old = "case RDCUCL_AU_NT_DELETE_PENDING:"; New = "case 0xC0FFFFF1UL:" },
    @{ Name = "nt-cancel-lost"; Old = "case RDCUCL_AU_NT_CANCELLED:"; New = "case 0xC0FFFFF2UL:" },
    @{ Name = "set-interface-sent"; Old = "rq == AU_REQ_SET_INTERFACE)) {"; New = "rq == 0xEEU)) {" },
    @{ Name = "set-config-sent"; Old = "rq == AU_REQ_SET_CONFIGURATION ||"; New = "rq == 0xEDU ||" },
    @{ Name = "refuse-any-type"; Old = "    if (AU_RT_TYPE(bm) == 0 &&"; New = "    if (AU_RT_TYPE(bm) != 9U &&" },
    @{ Name = "in-not-short-ok"; Old = "out->TransferFlags = in ? (RDCUCL_AU_TF_IN | RDCUCL_AU_TF_SHORT_OK) : 0UL;"; New = "out->TransferFlags = in ? RDCUCL_AU_TF_IN : 0UL;" },
    @{ Name = "status-any-length"; Old = "if (in && wv == 0 && wl == 2) {"; New = "if (in && wv == 0) {" },
    @{ Name = "clear-as-set"; Old = "fn = AuClearFn[rcp];"; New = "fn = AuSetFeatFn[rcp];" },
    @{ Name = "vendor-other"; Old = "static const UCHAR AuVendorFn[4] = { 0x17, 0x18, 0x19, 0x20 };"; New = "static const UCHAR AuVendorFn[4] = { 0x17, 0x18, 0x19, 0x1F };" },
    @{ Name = "getconfig-loose"; Old = "if (in && rcp == 0 && wv == 0 && wi == 0 && wl == 1) {"; New = "if (in && wl == 1) {" },
    @{ Name = "language-from-value"; Old = "out->LanguageId = wi;"; New = "out->LanguageId = wv;" },
    @{ Name = "no-buffer-sent"; Old = "if ((ULONG)wl > length || (wl != 0 && !has_buffer)) {"; New = "if ((ULONG)wl > length || (wl != 0 && has_buffer == 2)) {" },
    @{ Name = "timeout-zero-sent"; Old = "if (setup == 0 || out == 0 || timeout_ms == 0) {"; New = "if (setup == 0 || out == 0 || timeout_ms == 0xFFFFFFFFUL) {" },
    @{ Name = "slots-unbounded"; Old = "caps->Transfers > max_slots ||"; New = "caps->Transfers > max_slots + 1UL ||" },
    @{ Name = "length-unbounded"; Old = "caps->MaxLength > RDCUCL_AU_MAX_TRANSFER) {"; New = "caps->MaxLength > RDCUCL_AU_MAX_TRANSFER + 1UL) {" },
    @{ Name = "interval-high"; Old = "speed >= RDCUCL_SPEED_HIGH ? caps->Interval > 16"; New = "speed >= RDCUCL_SPEED_SUPER ? caps->Interval > 16" },
    @{ Name = "packet-size-mask"; Old = "& 0x7FFUL;"; New = "& 0x1FFFUL;" },
    @{ Name = "shut-admitted"; Old = "pipe->State == RDCUCL_AU_P_HELD || pipe->State == RDCUCL_AU_P_SHUT) {"; New = "pipe->State == RDCUCL_AU_P_HELD) {" },
    @{ Name = "stream-zero"; Old = ": (xfer->StreamId == 0 || xfer->StreamId > pipe->Streams)) {"; New = ": (xfer->StreamId > pipe->Streams)) {" },
    @{ Name = "busy-late"; Old = "if (pipe->Inflight >= pipe->Transfers) {"; New = "if (pipe->Inflight > pipe->Transfers) {" },
    @{ Name = "retire-wraps"; Old = "if (pipe != 0 && pipe->Inflight != 0) {"; New = "if (pipe != 0) {" },
    @{ Name = "zlp-on-empty"; Old = "if ((xfer->Flags & RDCUCL_XF_ZERO_PACKET) != 0 && xfer->Length != 0 &&"; New = "if ((xfer->Flags & RDCUCL_XF_ZERO_PACKET) != 0 &&" },
    @{ Name = "zlp-any-length"; Old = "xfer->Length % pipe->MaxPacket == 0) {"; New = "xfer->Length % pipe->MaxPacket != 1UL) {" },
    @{ Name = "short-not-judged"; Old = "(xfer->Flags & RDCUCL_XF_SHORT_OK) == 0) {"; New = "(xfer->Flags & 0x80000000UL) != 0) {" },
    @{ Name = "actual-unbounded"; Old = "if (*actual > xfer->Length) {"; New = "if (*actual > xfer->Length + 1000UL) {" },
    @{ Name = "zlp-status-lost"; Old = "return zlp_status;"; New = "return RDCUCL_OK;" },
    @{ Name = "iso-gap"; Old = "if (p->Offset != at || p->Length == 0 || p->Length > xfer->Length - at) {"; New = "if (p->Length == 0 || p->Length > xfer->Length - at) {" },
    @{ Name = "iso-short-end"; Old = "return (BOOLEAN)(at == xfer->Length);"; New = "return (BOOLEAN)(at <= xfer->Length);" },
    @{ Name = "admit-iso-unchecked"; Old = "        if (!AuIsoLayout(pipe, xfer)) {"; New = "        if (xfer->PacketCount == 0) {" },
    @{ Name = "speed-early-super"; Old = "            super = 1;"; New = "            return RDCUCL_SPEED_SUPER;" },
    @{ Name = "companion-short"; Old = "(config[at + 1] == AU_DT_SS_COMPANION && b < 6)) {"; New = "(config[at + 1] == AU_DT_SS_COMPANION && b < 2)) {" },
    @{ Name = "iso-asap-lost"; Old = "*flags |= RDCUCL_AU_TF_ASAP;"; New = "*flags |= 0UL;" },
    @{ Name = "iso-wrap"; Old = "if (at >= xfer->Length) {"; New = "if (at > 0xFFFFFFF0UL) {" },
    @{ Name = "iso-in-unbounded"; Old = "if (length > pkt->Length) {"; New = "if (length > 0xFFFFFFFFUL - 1UL) {" },
    @{ Name = "iso-out-failed-counted"; Old = "pkt->Actual = pkt->Status == RDCUCL_OK ? pkt->Length : 0UL;"; New = "pkt->Actual = pkt->Length;" },
    # draft 0.3 (record 0031, section 15)
    @{ Name = "bad-frame-as-io"; Old = "        return RDCUCL_E_BAD_FRAME;"; New = "        return RDCUCL_E_IO;" },
    @{ Name = "iso-end-delivers"; Old = "            p->Actual = 0;`r`n        }`r`n        sum += p->Actual;"; New = "        }`r`n        sum += p->Actual;" },
    @{ Name = "iso-end-ok-packets"; Old = "            if (p->Status == RDCUCL_OK) {`r`n                p->Status = status;"; New = "            if (p->Status == 0x7FFFFFFFL) {`r`n                p->Status = status;" },
    @{ Name = "iso-end-frame-lost"; Old = "    xfer->StartFrame = start_frame;"; New = "    xfer->StartFrame = start_frame ^ 1UL;" },
    @{ Name = "walk-past-end"; Old = "if (b < 2 || b > length - at) {"; New = "if (b < 2 || b > length - at + 1UL) {" },
    @{ Name = "interface-short"; Old = "(config[at + 1] == AU_DT_INTERFACE && b < 9) ||"; New = "(config[at + 1] == AU_DT_INTERFACE && b < 8) ||" },
    @{ Name = "endpoint-short"; Old = "(config[at + 1] == AU_DT_ENDPOINT && b < 7) ||"; New = "(config[at + 1] == AU_DT_ENDPOINT && b < 6) ||" },
    @{ Name = "count-unchecked"; Old = "if (hit_seen < config[hit + 4]) {"; New = "if (hit_seen + 1UL < config[hit + 4]) {" },
    @{ Name = "place-past-count"; Old = "if (seen >= config[cur + 4]) {"; New = "if (seen > config[cur + 4]) {" },
    @{ Name = "walk-past-alternate"; Old = "if (hit >= 0 && endpoint == 0) {"; New = "if (hit >= 0 && endpoint == (const UCHAR *)1) {" },
    @{ Name = "companion-any"; Old = "config[at + 1] != AU_DT_SS_COMPANION) {"; New = "config[at + 1] == 0x99U) {" },
    @{ Name = "streams-reserved"; Old = "if (n > 16) {"; New = "if (n > 17) {" },
    @{ Name = "streams-any-type"; Old = "if ((endpoint[3] & 3U) != RDCUCL_AU_EP_BULK) {"; New = "if ((endpoint[3] & 3U) == 9U) {" },
    @{ Name = "speed-no-super"; Old = "return RDCUCL_SPEED_SUPER;"; New = "return RDCUCL_SPEED_HIGH;" },
    @{ Name = "speed-bulk-any"; Old = "if (type == RDCUCL_AU_EP_BULK && (raw & 0x7FFUL) == 512) {"; New = "if (type == RDCUCL_AU_EP_BULK && (raw & 0x7FFUL) >= 8) {" },
    @{ Name = "speed-interrupt-64"; Old = "((raw & 0x7FFUL) > 64 || (raw & 0x1800UL) != 0)) {"; New = "((raw & 0x7FFUL) >= 64 || (raw & 0x1800UL) != 0)) {" },
    @{ Name = "speed-iso-1024"; Old = "((raw & 0x7FFUL) > 1023 || (raw & 0x1800UL) != 0)) {"; New = "((raw & 0x7FFUL) > 1024 || (raw & 0x1800UL) != 0)) {" },
    @{ Name = "speed-iso-mult"; Old = "((raw & 0x7FFUL) > 1023 || (raw & 0x1800UL) != 0)) {"; New = "((raw & 0x7FFUL) > 1023)) {" },
    @{ Name = "limit-uncapped"; Old = "if (RDCUCL_AU_WS_MAX < n) {"; New = "if (64UL < n) {" },
    @{ Name = "limit-bus-ignored"; Old = "if (bus_streams < n) {"; New = "if (bus_streams > 0xFFFFFFFEUL) {" },
    @{ Name = "ack-from-flag"; Old = "return (windows_flags & RDCUCL_AU_WS_F_ACK_CONTRACT) != 0 ? 1UL : 0UL;"; New = "return (windows_flags & (RDCUCL_AU_WS_F_ACK_CONTRACT | RDCUCL_AU_WS_F_HC_FLAGGED)) != 0 ? 1UL : 0UL;" },
    @{ Name = "flag-passed-through"; Old = "? RDCUCL_STREAMS_HC_FLAGGED : 0UL;"; New = "? RDCUCL_AU_WS_F_HC_FLAGGED : 0UL;" },
    @{ Name = "already-open-lost"; Old = "case RDCUCL_AU_WS_ALREADY_OPEN:"; New = "case 99UL:" },
    # the header's numbers (File h): each changed in a copy of rdcuclau.h
    @{ Name = "h-vendor-other"; File = "h"; Old = "#define RDCUCL_AU_FN_VENDOR_OTHER               0x0020UL"; New = "#define RDCUCL_AU_FN_VENDOR_OTHER               0x0021UL" },
    @{ Name = "h-open-streams"; File = "h"; Old = "#define RDCUCL_AU_FN_OPEN_STATIC_STREAMS        0x0035UL"; New = "#define RDCUCL_AU_FN_OPEN_STATIC_STREAMS        0x0034UL" },
    @{ Name = "h-short-ok"; File = "h"; Old = "#define RDCUCL_AU_TF_SHORT_OK                   0x00000002UL"; New = "#define RDCUCL_AU_TF_SHORT_OK                   0x00000003UL" },
    @{ Name = "h-canceling-98"; File = "h"; Old = "#define RDCUCL_AU_US_CANCELING_98       0x00020000UL"; New = "#define RDCUCL_AU_US_CANCELING_98       0x00030000UL" },
    @{ Name = "h-nt-removed"; File = "h"; Old = "#define RDCUCL_AU_NT_DEVICE_REMOVED     0xC00002B6UL"; New = "#define RDCUCL_AU_NT_DEVICE_REMOVED     0xC00002B5UL" },
    @{ Name = "h-ws-ack"; File = "h"; Old = "#define RDCUCL_AU_WS_F_ACK_CONTRACT     0x00010000UL"; New = "#define RDCUCL_AU_WS_F_ACK_CONTRACT     0x00020000UL" },
    @{ Name = "h-max-transfer"; File = "h"; Old = "#define RDCUCL_AU_MAX_TRANSFER          0x200000UL"; New = "#define RDCUCL_AU_MAX_TRANSFER          0x10000UL" },
    # the streams through the bus (record 0031, section 16)
    @{ Name = "sext-fill-flags-always"; Old = "op == RDCUCL_AU_SEXT_OP_DECLARE ? RdcuClAuDeclToWin(contract_flags) : 0UL"; New = "RdcuClAuDeclToWin(contract_flags)" },
    @{ Name = "sext-fill-status"; Old = "AuPut32(buf + RDCUCL_AU_SEXT_AT_STATUS(pointer_bytes), RDCUCL_AU_SEXT_UNANSWERED);"; New = "AuPut32(buf + RDCUCL_AU_SEXT_AT_STATUS(pointer_bytes), 0UL);" },
    @{ Name = "sext-unanswered-present"; Old = "ntstatus == RDCUCL_AU_NT_INVALID_DEVICE_REQUEST ||`r`n        status == RDCUCL_AU_SEXT_UNANSWERED) {"; New = "ntstatus == RDCUCL_AU_NT_INVALID_DEVICE_REQUEST) {" },
    @{ Name = "sext-ack-on-any"; Old = "if (op == RDCUCL_AU_SEXT_OP_READ) {`r`n            answer->Acked"; New = "if (op != 99UL) {`r`n            answer->Acked" },
    @{ Name = "sext-flag-on-read"; Old = "if (op != RDCUCL_AU_SEXT_OP_READ) {`r`n        answer->HcFlags"; New = "if (op != 99UL) {`r`n        answer->HcFlags" },
    @{ Name = "sext-version-any"; Old = "(version >= 1 && version <= RDCUCL_AU_SEXT_VERSION) ? RDCUCL_OK : RDCUCL_E_FAILED"; New = "RDCUCL_OK" },
    @{ Name = "sext-gone-lost"; Old = "if (ntstatus == RDCUCL_AU_NT_NO_SUCH_DEVICE) {"; New = "if (ntstatus == 0xC0FFFFFFUL) {" },
    @{ Name = "sext-irp-ignored"; Old = "            /* Status says success where the IRP says not */`r`n            r = RDCUCL_E_FAILED;"; New = "            r = RDCUCL_OK;" },
    @{ Name = "cap-any-length"; Old = "!RDCUCL_AU_NT_SUCCESS(ntstatus) || result_length != 2 || out == 0"; New = "!RDCUCL_AU_NT_SUCCESS(ntstatus) || (result_length != 2 && result_length == 2) || out == 0" },
    @{ Name = "entry-order"; Old = "stream_id != index + 1UL ||"; New = "stream_id == 0 ||" },
    @{ Name = "entry-handle"; Old = "|| handle_present == 0) {"; New = "|| (handle_present == 0 && handle_present != 0)) {" },
    @{ Name = "h-sext-ioctl"; File = "h"; Old = "#define RDCUCL_AU_IOCTL_STREAMS_EXT     0x00223E77UL"; New = "#define RDCUCL_AU_IOCTL_STREAMS_EXT     0x00223E73UL" },
    @{ Name = "h-v1-busctx"; File = "h"; Old = "#define RDCUCL_AU_V1_AT_BUSCTX_32       0x14UL"; New = "#define RDCUCL_AU_V1_AT_BUSCTX_32       0x18UL" },
    @{ Name = "drop-bad-length-accepted"; Old = "        if (end == 0) {`r`n            return 0;"; New = "        if (end == 0) {`r`n            return length;" },
    @{ Name = "drop-total-length-stale"; Old = "    config[3] = (UCHAR)(kept >> 8);"; New = "    config[3] = (UCHAR)(length >> 8);" },
    @{ Name = "fit-high-none"; Old = "if ((raw & 0x7FFUL) > 512) {"; New = "if ((raw & 0x7FFUL) > 2048) {" },
    @{ Name = "fit-high-512-too"; Old = "if ((raw & 0x7FFUL) > 512) {"; New = "if ((raw & 0x7FFUL) >= 512) {" },
    @{ Name = "fit-high-any-type"; Old = "(config[at + 3] & 3U) == RDCUCL_AU_EP_BULK) {"; New = "(config[at + 3] & 3U) != 0U) {" },
    @{ Name = "fit-high-size"; Old = "config[at + 5] = 0x02;"; New = "config[at + 5] = 0x04;" },
    @{ Name = "fit-high-uncounted"; Old = "                changed++;"; New = "                ;" },
    @{ Name = "fit-high-past-fault"; Old = "        if (next == 0) {`r`n            break;`r`n        }`r`n        if (config[at + 1] == AU_DT_ENDPOINT &&"; New = "        if (next == 0) {`r`n            next = at + 7;`r`n        }`r`n        if (config[at + 1] == AU_DT_ENDPOINT &&" }
)

# The kernel part's and the WDM host's altered copies (record 0031,
# section 12): a name, the file, the fragment and its replacement.
$KMutants = @(
    @{ Name = "tick-factor-off"; File = "rdcuclck.h"; Tick = $true; Old = "(Increment / 10000UL) << 16"; New = "((Increment / 10000UL) << 16) + 1UL" },
    @{ Name = "tick-high-lost"; File = "rdcuclck.h"; Tick = $true; Old = "(High * Factor) << 16"; New = "(High & 0UL) << 16" },
    @{ Name = "tick-wrap-threshold-inverted"; File = "rdcuclck.h"; Tick = $true;
       Old = "last - sample <= 0x80000000UL"; New = "last - sample > 0x80000000UL";
       Expected = "tick carry: extends the low word" },
    @{ Name = "tick-wrap-plain-store"; File = "rdcuclck.h"; Tick = $true;
       Old = ('        if ((ULONG)InterlockedCompareExchange((LONG *)&State->Last,' + "`r`n" +
              '                                              (LONG)sample, (LONG)last) == last) {')
       New = '        if ((State->Last = sample) != last) {'
       Expected = "tick carry: interleaved readers count the wrap once" },
    @{ Name = "tick-fallback-uses-sample"; File = "rdcuclck.h"; Tick = $true;
       Old = '*Low = State->Last;'; New = '*Low = sample;';
       # The loop always samples. Initialize the local in the copy to
       # satisfy the compiler's definite-initialization check.
       Setup = @{ Old = 'ULONG last, high, sample;'; New = 'ULONG last, high, sample = 0;' };
       Expected = "tick carry: two lost exchanges return the published pair" },
    @{ Name = "tick-retry-skipped"; File = "rdcuclck.h"; Tick = $true;
       Old = "attempt < 2"; New = "attempt < 1";
       Expected = "tick carry: the other reader publishes on both samples" },
    @{ Name = "ntkern-executor-timed-wait"; File = "rdcuclwh.c"; Show = $true;
       Old = '        (void)RdcuClAwWaitMs(2, objs, ms);';
       New = '        { LARGE_INTEGER due = WhDue(ms); (void)KeWaitForMultipleObjects(2, objs, WaitAny, Executive, KernelMode, FALSE, &due, NULL); }' },
    @{ Name = "aw-event-wait-no-retry"; File = "rdcuclaw.c"; Show = $true;
       Old = 'while (KeWaitForSingleObject(object, Executive, KernelMode, FALSE, NULL) != STATUS_SUCCESS) {';
       New = 'while (KeWaitForSingleObject(object, Executive, KernelMode, FALSE, NULL) != STATUS_SUCCESS) { if (object != NULL) break;';
       Expected = "early wait: start waits for Attach" },
    @{ Name = "aw-due-accepts-unnamed-result"; File = "rdcuclaw.c"; Show = $true;
       Old = 'if ((ULONG)(r - STATUS_WAIT_0) <= n) {';
       New = 'if ((ULONG)(r - STATUS_WAIT_0) <= n || r == STATUS_UNSUCCESSFUL) {';
       Expected = "early wait: an unnamed result neither cancels nor shortens the finite wait" },
    @{ Name = "aw-idle-retry-timer"; File = "rdcuclaw.c"; Show = $true;
       Old = '/* Returned early, no object named. The timer keeps the bound. */' + "`r`n" + '        AwWaitRetry();';
       New = '{ LARGE_INTEGER pause; pause.QuadPart = -10000; (void)KeDelayExecutionThread(KernelMode, FALSE, &pause); }';
       Expected = "early idle wait: the retry needs no timer during removal" },
    @{ Name = "wh-call-retry-timer"; File = "rdcuclwh.c"; Show = $true;
       Old = 'RdcuClAwWaitSignal(&call.Done);';
       New = 'while (KeWaitForSingleObject(&call.Done, Executive, KernelMode, FALSE, NULL) != STATUS_SUCCESS) { LARGE_INTEGER pause; pause.QuadPart = -10000; (void)KeDelayExecutionThread(KernelMode, FALSE, &pause); }';
       Expected = "early call wait: the retry needs no timer during removal" },
    @{ Name = "aw-zero-returns-unnamed-result"; File = "rdcuclaw.c"; Show = $true;
       Old = 'return (ULONG)(r - STATUS_WAIT_0) < n ? r : STATUS_TIMEOUT;'; New = 'return r;';
       Expected = "zero-bound wait: an unnamed status is reported as timeout" },
    @{ Name = "aw-stall-accepts-unnamed-result"; File = "rdcuclaw.c"; Show = $true;
       Old = 'if ((ULONG)(status - STATUS_WAIT_0) < (other != NULL ? 2UL : 1UL)) return status;';
       New = 'if (status != STATUS_TIMEOUT) return status;';
       Expected = "single-object stall wait: an unnamed status leaves the full bound" },
    @{ Name = "wh-deferred-exits-on-early-wait"; File = "rdcuclwh.c"; Show = $true;
       Old = 'if (WhDetaching(host)) {' + "`r`n" + '                break;';
       New = 'if (r != STATUS_WAIT_0 + 1) {' + "`r`n" + '                break;';
       Expected = "early wait: the later timer still runs Deferred" },
    @{ Name = "wh-call-wait-no-retry"; File = "rdcuclwh.c"; Show = $true;
       Old = 'RdcuClAwWaitSignal(&call.Done);'; New = '(void)KeWaitForSingleObject(&call.Done, Executive, KernelMode, FALSE, NULL);';
       Expected = "early wait: call keeps its record until answered" },
    @{ Name = "wh-stop-wait-no-retry"; File = "rdcuclwh.c"; Show = $true;
       Old = 'RdcuClAwWaitSignal(&host->Exited);'; New = '(void)KeWaitForSingleObject(&host->Exited, Executive, KernelMode, FALSE, NULL);';
       Expected = "early wait: stop retries before joining the executor" },
    @{ Name = "relief-starts-on-95"; File = "rdcuclwh.c";
       Old = "version == 0x040AUL || version == 0x045AUL"; New = "version >= 0x0400UL";
       Expected = "join95: one executor and one deferred thread" },
    @{ Name = "relief-not-started"; File = "rdcuclwh.c";
       Old = "if (s == RDCUCL_OK && host->UseRelief &&"; New = "if (s == RDCUCL_OK && host->ExecThread == NULL && host->UseRelief &&";
       Expected = "borrow: nested request completed by relief" },
    @{ Name = "relief-no-nested-wake"; File = "rdcuclwh.c";
       Old = "    host->WorkWanted = TRUE;`r`n    WhWakeRelief(host);"; New = "    host->WorkWanted = TRUE;";
       Expected = "borrow: nested Work wake alerts relief immediately" },
    @{ Name = "relief-no-nested-call"; File = "rdcuclwh.c";
       Old = "    host->CallTail = call;`r`n    WhWakeRelief(host);"; New = "    host->CallTail = call;";
       Expected = "borrow: nested call alerts relief immediately" },
    @{ Name = "relief-no-nested-timer"; File = "rdcuclwh.c";
       Old = "        WhArm(host);`r`n        WhWakeRelief(host);"; New = "        WhArm(host);";
       Expected = "borrow: nested timer arm alerts relief immediately" },
    @{ Name = "relief-watchdog-late"; File = "rdcuclwh.c";
       Old = "#define WH_RELIEF_POLL_MS   250UL"; New = "#define WH_RELIEF_POLL_MS   3000UL";
       Expected = "borrow: watchdog serves due Work" },
    @{ Name = "relief-watchdog-early"; File = "rdcuclwh.c";
       Old = "#define WH_RELIEF_AFTER_MS  500UL"; New = "#define WH_RELIEF_AFTER_MS  1UL";
       Expected = "borrow: watchdog serves due Work" },
    @{ Name = "relief-no-token"; File = "rdcuclwh.c";
       Old = "    if (host->TurnOwner != NULL) {"; New = "    if (host->TurnOwner != NULL && host->ExecIdle) {";
       Expected = "borrow: Work never overlaps" },
    @{ Name = "relief-no-handback"; File = "rdcuclwh.c";
       Old = "        host->ExecIdle = FALSE;`r`n        host->ExecBorrowed = FALSE;"; New = "        host->WatchPending = FALSE;";
       Expected = "borrow: executor resumes after relief" },
    @{ Name = "relief-admits-after-handback"; File = "rdcuclwh.c"; Show = $true;
       Old = "    if (host->Detaching || (relief && (!host->ExecIdle || !host->ExecBorrowed))) {";
       New = "    if (host->Detaching) {";
       Expected = "borrow: executor resumes after relief" },
    @{ Name = "watchdog-ages-idle"; File = "rdcuclwh.c"; Show = $true;
       Old = "                    host->WatchSince = now;";
       New = "                    host->WatchSince = now - WH_RELIEF_AFTER_MS;";
       Expected = "borrow: watchdog ages pending work, not idle time" },
    @{ Name = "work-releases-turn-early"; File = "rdcuclwh.c"; Show = $true;
       Old = "        WhTakeTurn(host);`r`n        host->WorkWanted = FALSE;";
       New = "        WhTakeTurn(host);`r`n        WhReleaseTurn(host);`r`n        host->WorkWanted = FALSE;";
       Expected = "borrow: Work holds the turn through its return" },
    @{ Name = "detach-skips-deferred-end"; File = "rdcuclwh.c"; Show = $true;
       Old = "        /* the deferred thread ended before Detach is entered */`r`n        WhJoin(host, &host->Def, &host->DefExited);";
       New = "        (void)host->Def;";
       Setup = @{ Old = "        host->Cls->Detach(host->Inst);"; New = "        host->Cls->Detach(host->Inst);`r`n        if (host->DefThread) WhJoin(host, &host->Def, &host->DefExited);" };
       Expected = "borrow: both thread exit events are signalled before Detach" },
    @{ Name = "turn-makes-unbounded-wait"; File = "rdcuclwh.c"; Show = $true;
       Old = "        RdcuClAwWaitMs(1, &cancel, ms);";
       New = "        (ms == 40 ? KeWaitForSingleObject(cancel, Executive, KernelMode, FALSE, NULL) : RdcuClAwWaitMs(1, &cancel, ms));";
       Expected = "borrow: a turn uses only bounded waits" },
    @{ Name = "relief-token-wait-unmarked"; File = "rdcuclwh.c";
       Old = "            WhExecWait(host, objs, 0);"; New = "            (void)KeWaitForMultipleObjects(2, objs, WaitAny, Executive, KernelMode, FALSE, NULL, NULL);";
       Expected = "borrow: nested request completed by relief" },
    @{ Name = "relief-shares-executor-wake"; File = "rdcuclwh.c";
       Old = "    objs[1] = &host->Relief;"; New = "    objs[1] = &host->Wake;";
       Expected = "borrow: relief leaves the executor wake alone" },
    @{ Name = "relief-loses-serving-wake"; File = "rdcuclwh.c";
       Old = "        } else if (!host->WatchArmed) {";
       New = "        } else if (!host->WatchArmed && !host->ExecBorrowed) {";
       Expected = "borrow: external wake alerts the already serving relief" },
    @{ Name = "relief-ignores-timed-turn"; File = "rdcuclwh.c";
       Old = "        left = timed ? left : WH_TURN_IDLE;"; New = "        left = WH_TURN_IDLE;";
       Expected = "borrow: relief runs timed Work while executor stays borrowed" },
    @{ Name = "relief-polls-for-turn"; File = "rdcuclwh.c";
       Old = "            WhExecWait(host, objs, 0);"; New = "            WhExecWait(host, objs, 2);";
       Expected = "borrow: second request enters during an untimed token wait" },
    @{ Name = "relief-watchdog-always-polls"; File = "rdcuclwh.c";
       Old = "        left = WH_TURN_IDLE;"; New = "        left = WH_RELIEF_POLL_MS;";
       Expected = "borrow: watchdog is dormant without pending work" },
    @{ Name = "relief-watchdog-misses-pending-work"; File = "rdcuclwh.c";
       Old = "        } else if (!host->WatchArmed) {`r`n            (void)KeSetEvent(&host->Relief, IO_NO_INCREMENT, FALSE);";
       New = "";
       Expected = "borrow: external wake starts the dormant watchdog" },
    @{ Name = "watch-signals-while-armed"; File = "rdcuclwh.c"; Show = $true;
       Old = "        } else if (!host->WatchArmed) {"; New = "        } else {";
       Expected = "watch: external wakes served by executor signal relief at most once" },
    @{ Name = "watch-executor-signals-while-armed"; File = "rdcuclwh.c"; Show = $true;
       Old = "        if (!host->WatchArmed &&`r`n            (host->WorkWanted || host->WorkTimed || host->CallHead != NULL)) {";
       New = "        if (host->WorkWanted || host->WorkTimed || host->CallHead != NULL) {";
       Expected = "watch: external wakes served by executor signal relief at most once" },
    @{ Name = "watch-waits-past-poll"; File = "rdcuclwh.c"; Show = $true;
       Old = "                left = WH_RELIEF_POLL_MS;`r`n            }`r`n            host->WatchArmed = TRUE;";
       New = "                (void)0;`r`n            }`r`n            host->WatchArmed = TRUE;";
       Expected = "watch: relief caps the timed Work watch at one poll period" },
    @{ Name = "watch-armed-when-dormant"; File = "rdcuclwh.c"; Show = $true;
       Old = "        host->WatchArmed = FALSE;"; New = "";
       Expected = "watch: a wake signals relief after it goes dormant" },
    @{ Name = "post-no-memory-ok"; File = "rdcuclwh.c"; Show = $true;
       Old = "        return RDCUCL_E_NOMEM;`r`n    }`r`n    WhQueue(host, call);";
       New = "        return RDCUCL_OK;`r`n    }`r`n    WhQueue(host, call);";
       Expected = "post: no memory leaves nothing queued" },
    @{ Name = "post-corrupt-args"; File = "rdcuclwh.c"; Show = $true;
       Old = "        RdcuMemCopy(call->Context, args, size);";
       New = "        RdcuMemCopy(call->Context, args, size);`r`n        if (size > sizeof(PVOID)) ((UCHAR *)call->Context)[sizeof(PVOID)] = 0;";
       Expected = "post: copied arguments and FIFO order with a later call" },
    @{ Name = "stop-runs-post"; File = "rdcuclwh.c"; Show = $true;
       Old = "        WhAnswer(call, RDCUCL_E_CANCELLED);";
       New = "        if (call->Posted) call->Fn(host->Inst, call->Context);`r`n        WhAnswer(call, RDCUCL_E_CANCELLED);";
       Expected = "post: stop drops queued functions" },
    @{ Name = "stop-leaks-post"; File = "rdcuclwh.c"; Show = $true;
       Old = "        WhAnswer(call, RDCUCL_E_CANCELLED);";
       New = "        if (!call->Posted) WhAnswer(call, RDCUCL_E_CANCELLED);";
       Expected = "post: stop frees all queued records" },
    @{ Name = "wait-leaves-timer"; File = "rdcuclaw.c"; Show = $true;
       Old = "    (void)KeCancelTimer(&timer);"; New = "";
       Expected = "timer: an event-ended wait leaves no active timer" },
    @{ Name = "turn-owner-queues-call"; File = "rdcuclwh.c"; Show = $true;
       Old = "    if (host->TurnOwner != NULL && KeGetCurrentThread() == host->TurnOwner) {";
       New = "    if (host->ExecThread == NULL) {";
       Expected = "borrow: same-owner call refused before enqueue" },
    @{ Name = "null-turn-owner"; File = "rdcuclwh.c";
       Old = "host->TurnOwner != NULL && KeGetCurrentThread() == host->TurnOwner";
       New = "KeGetCurrentThread() == host->TurnOwner";
       Expected = "call: a null thread cannot own an unheld turn" },
    @{ Name = "relief-drains-before-turn"; File = "rdcuclwh.c";
       Old = "    if (!relief) {`r`n        WhLogDrain();`r`n    }";
       New = "    WhLogDrain();";
       Expected = "borrow: relief runs the turn before draining the log" },
    @{ Name = "relief-skips-log"; File = "rdcuclwh.c";
       Old = "                WhLogDrain();";
       New = "                (void)0;";
       Expected = "borrow: relief delivers the log before handback" },
    @{ Name = "stop-cancel-after-call-answers"; File = "rdcuclwh.c"; Show = $true;
       Old = "    (void)KeSetEvent(&host->Cancel, IO_NO_INCREMENT, FALSE);`r`n    KeReleaseSpinLock(&host->HostLock, irql);`r`n    /* A nested caller may be holding the executor's idle wait. */`r`n    WhCancelCalls(host);";
       New = "    KeReleaseSpinLock(&host->HostLock, irql);`r`n    WhCancelCalls(host);`r`n    (void)KeSetEvent(&host->Cancel, IO_NO_INCREMENT, FALSE);";
       Expected = "borrow: Cancel published with detach admission" },
    @{ Name = "stop-wait-returns-selected-transfer"; File = "rdcuclwh.c"; Show = $true;
       Old = "        RdcuClAwWaitMs(2, objs, ms);`r`n    if (WhDetaching(host)) {`r`n        if (r == STATUS_WAIT_0 + 1 && event->Synchronization) {`r`n            (void)KeSetEvent(&event->Event, IO_NO_INCREMENT, FALSE);`r`n        }`r`n        return RDCUCL_WAIT_CANCELLED;`r`n    }";
       New = "        RdcuClAwWaitMs(2, objs, ms);";
       Expected = "borrow: stop cancels the ready transfer wait" },
    @{ Name = "stop-wait-consumes-synchronization-event"; File = "rdcuclwh.c"; Show = $true;
       Old = "if (r == STATUS_WAIT_0 + 1 && event->Synchronization) {";
       New = "if (r == STATUS_WAIT_0 + 1 && !event->Synchronization) {";
       Expected = "borrow: a cancelled wait leaves the synchronization event set" },
    @{ Name = "relief-stop-answers-queued-call-ok"; File = "rdcuclwh.c"; Show = $true;
       Old = "        WhAnswer(call, RDCUCL_E_CANCELLED);";
       New = "        WhAnswer(call, host->UseRelief ? RDCUCL_OK : RDCUCL_E_CANCELLED);";
       Expected = "borrow: stop answers a queued nested call" },
    @{ Name = "relief-not-joined"; File = "rdcuclwh.c";
       Old = "    WhJoin(host, &host->ReliefRef, &host->ReliefExited);"; New = "    (void)host->ReliefRef;";
       Expected = "borrow: executor detaches once, all threads joined" },
    @{ Name = "relief-no-first-turn-log"; File = "rdcuclwh.c";
       Old = "    if (++host->ReliefTurns == 1) {"; New = "    if (++host->ReliefTurns == 2) {";
       Expected = "borrow: one takeover log with the first turn count" },
    @{ Name = "clock-x86-carry-lost"; File = "rdcuclwh.c"; Tick = $true;
       Old = "return RdcuClTickMs(low, high, f);"; New = "(void)high; return RdcuClTickMs(low, 0, f);";
       Expected = "host clock: continuous across low-word wrap" },
    @{ Name = "clock-x86-carry-twice"; File = "rdcuclwh.c"; Tick = $true;
       Old = "RdcuClTickMs(low, high, f)"; New = "RdcuClTickMs(low, high + high, f)";
       Expected = "host clock: continuous across low-word wrap" },
    @{ Name = "clock-x86-reads-high"; File = "rdcuclwh.c"; Tick = $true;
       Old = "RdcuClTickMs(low, high, f)"; New = "RdcuClTickMs(low, high + (ULONG)((volatile KSYSTEM_TIME *)*(volatile ULONG **)&KeTickCount)->High1Time, f)";
       Expected = "host clock: ignores poisoned high words" },
    @{ Name = "clock-x86-unmasked"; File = "rdcuclwh.c"; Source = $true;
       Old = "        cli`r`n        mov flags, eax"; New = "        mov flags, eax" },
    @{ Name = "clock-x86-restores-with-sti"; File = "rdcuclwh.c"; Source = $true;
       Old = "        push flags`r`n        popfd"; New = "        sti" },
    @{ Name = "clock-ignores-ticks"; File = "rdcuclwh.c"; Tick = $true; Old = "#include <rdcuclck.h>"; New = "#undef RDCU_CLOCK_TICKS" },
    @{ Name = "control-completion-loses-submission"; File = "rdcuclaw.c"; Old = '*submitted = TRUE;'; New = '*submitted = FALSE;' },
    @{ Name = "perf-counts-protocol-urbs"; File = "rdcuclaw.c"; Perf = $true; Old = "if (s->TraceData) {`r`n            s->TraceRoute->Urbs++;"; New = "if (s->TraceData || s->TraceSent != 0) {`r`n            s->TraceRoute->Urbs++;" },
    @{ Name = "perf-start-misses-cadence"; File = "rdcuipwd.h"; Perf = $true; Old = "WhPerfCadence.LastWrite = RdcuClClockMs();"; New = "WhPerfCadence.LastWrite = RdcuClClockMs() - 5000UL;" },
    @{ Name = "perf-writes-at-dpc"; File = "rdcuipwd.h"; Perf = $true; Old = "if (!WhPerfActive || KeGetCurrentIrql() != PASSIVE_LEVEL) {"; New = "if (!WhPerfActive) {" },
    @{ Name = "perf-no-final-snapshot"; File = "rdcuipwd.h"; Perf = $true; Old = "WhPerfStopping = TRUE;`r`n            WhPerfFlushing"; New = "WhPerfStopping = FALSE;`r`n            WhPerfFlushing" },
    @{ Name = "perf-absent-switch-enables"; File = "rdcuipwd.h"; Perf = $true; Old = "BOOLEAN on = FALSE;"; New = "BOOLEAN on = TRUE;" },
    @{ Name = "perf-disabled-iop-atomics"; File = "rdcuclwh.c"; Perf = $true; Old = "void RdcuIoTrIop(int change)`r`n{`r`n#ifdef RDCU_IOS_PERF`r`n    if (WhIoHz == 0) {`r`n        return;`r`n    }`r`n#endif"; New = "void RdcuIoTrIop(int change)`r`n{" },
    @{ Name = "perf-shutdown-finishes-before-drain"; File = "rdcuipwd.h"; Perf = $true; Old = "final = WhPerfStopping && WhPerfHosts == 0 && WhPerfCadence.Outstanding == 0;"; New = "final = WhPerfStopping;" },
    @{ Name = "perf-poweroff-no-settle"; File = "rdcuipwd.h"; Perf = $true; Old = "final || settle, WhPerfFlushing"; New = "final, WhPerfFlushing" },
    @{ Name = "perf-failed-final-finishes"; File = "rdcuipwd.h"; Perf = $true; Old = "if (final && ok) {"; New = "if (final) {" },
    @{ Name = "perf-route-send-unlocked"; File = "rdcuclaw.c"; Perf = $true; Old = "KeAcquireSpinLock(&dev->Lock, &irql);`r`n        if (s->TraceSent"; New = "irql = 0;`r`n        if (s->TraceSent"; Drop = "        KeReleaseSpinLock(&dev->Lock, irql);`r`n    }`r`n#endif`r`n    KeAcquireSpinLock(&dev->Lock, &irql);" },
    @{ Name = "perf-clock-calibration-ignores-reference"; File = "rdcuclwh.c"; Perf = $true;
       Old = "return ticks * referenceHz / reference;"; New = "return ticks * referenceHz / 1000UL;";
       Expected = "perf clock: calibration uses the reference ratio and rejects invalid counts" },
    @{ Name = "perf-urb-uses-dpc-entry-for-retire"; File = "rdcuclaw.c"; Perf = $true;
       Old = "RDCU_IOTICK retired = RdcuIoTrNow();"; New = "RDCU_IOTICK retired = at;";
       Expected = "perf URB: command and data keep distinct ordered stamp triples" },
    @{ Name = "perf-urb-retire-before-irp"; File = "rdcuiprf.h"; Perf = $true;
       Old = "if (sent == 0 || irp < sent || retired < irp) {"; New = "if (sent == 0 || irp < sent) {";
       Expected = "perf URB: command and data keep distinct ordered stamp triples" },
    @{ Name = "perf-urb-prints-wrong-absolute-stamp"; File = "rdcuiprf.h"; Perf = $true;
       Old = 'IpNumber(w, " irp=", u->Irp);'; New = 'IpNumber(w, " irp=", u->Sent);';
       Expected = "perf URB: command and data keep distinct ordered stamp triples" },
    @{ Name = "perf-preamble-swaps-turn-kinds"; File = "rdcuiprf.h"; Perf = $true;
       Old = "RDCU_IOT_ACC *a = c->Preamble[turn->Kind];";
       New = "RDCU_IOT_ACC *a = c->Preamble[turn->Kind == RDCU_IP_PRE_INLINE ? RDCU_IP_PRE_DPC : (turn->Kind == RDCU_IP_PRE_DPC ? RDCU_IP_PRE_INLINE : turn->Kind)];";
       Expected = "preamble: each turn kind has its own bucket" },
    @{ Name = "perf-preamble-drops-rest"; File = "rdcuiprf.h"; Perf = $true;
       Old = "(turn->End - turn->Stopped));"; New = "0);";
       Expected = "preamble: split ticks add up and invalid turns are dropped" },
    @{ Name = "perf-preamble-timer-mean-per-arm"; File = "rdcuiprf.h"; Perf = $true;
       Old = "turns != 0 ? a->Sum / turns : 0"; New = "turns != 0 && a->Count != 0 ? a->Sum / a->Count : 0";
       Expected = "preamble: timer-set mean uses all timed turns" },
    @{ Name = "perf-preamble-ratio-per-piece"; File = "rdcuiprf.h"; Perf = $true;
       Old = "commands != 0 ? turns * 1000UL / commands : 0";
       New = "c->Dir[0].Pieces != 0 ? turns * 1000UL / c->Dir[0].Pieces : 0";
       Expected = "preamble: turns per command use the command URB sample count" },
    @{ Name = "perf-next-includes-idle"; File = "rdcuipwd.h"; Perf = $true;
       Old = "sent - previous < (RDCU_IOTICK)WhIoHz * RDCU_IOT_GAP_MS / 1000UL)";
       New = "sent - previous <= (RDCU_IOTICK)WhIoHz * RDCU_IOT_GAP_MS / 1000UL)";
       Expected = "perf gap: use first send and reject idle and reversed spans" },
    @{ Name = "perf-route-retire-unlocked"; File = "rdcuclaw.c"; Perf = $true; Old = "KeAcquireSpinLock(&dev->Lock, &irql);`r`n        if (data) {"; New = "(void)dev; (void)irql;`r`n        if (data) {"; Drop = "        KeReleaseSpinLock(&dev->Lock, irql);`r`n    }`r`n    if (data) {" },
    @{ Name = "inline-no-if"; File = "rdcuclaw.c"; Old = 'interruptsEnabled && dev->InlineRun'; New = '(interruptsEnabled || !interruptsEnabled) && dev->InlineRun' },
    @{ Name = "inline-no-credit"; File = "rdcuclaw.c"; Old = 'dev->InlineRun < AW_DPC_LATE &&'; New = '' },
    @{ Name = "inline-ignores-cancelling"; File = "rdcuclaw.c"; Old = '&& s->Cancelling == 0 && !s->NotSent'; New = '&& !s->NotSent' },
    @{ Name = "inline-ignores-unbound"; File = "rdcuclaw.c"; Old = '!dev->Unbound && !dev->Dead && !dev->Handoff && dev->KeptSlots == 0 &&'; New = '!dev->Dead && !dev->Handoff && dev->KeptSlots == 0 &&' },
    @{ Name = "inline-ignores-dead"; File = "rdcuclaw.c"; Old = '!dev->Unbound && !dev->Dead && !dev->Handoff && dev->KeptSlots == 0 &&'; New = '!dev->Unbound &&  !dev->Handoff && dev->KeptSlots == 0 &&' },
    @{ Name = "inline-ignores-handoff"; File = "rdcuclaw.c"; Old = '!dev->Unbound && !dev->Dead && !dev->Handoff && dev->KeptSlots == 0 &&'; New = '!dev->Unbound && !dev->Dead &&  dev->KeptSlots == 0 &&' },
    @{ Name = "inline-ignores-kept"; File = "rdcuclaw.c"; Old = '!dev->Unbound && !dev->Dead && !dev->Handoff && dev->KeptSlots == 0 &&'; New = '!dev->Unbound && !dev->Dead && !dev->Handoff &&' },
    @{ Name = "inline-ignores-draining-pipe"; File = "rdcuclaw.c";
       Old = 's->Pipe->Au.State != RDCUCL_AU_P_DRAINING && '; New = '';
       Expected = "inline draining pipe: answer queued" },
    @{ Name = "inline-ignores-idle-wait"; File = "rdcuclaw.c";
       Old = ' && !s->Pipe->IdleWait'; New = '';
       Expected = "inline idle wait: answer queued" },
    @{ Name = "inline-ignores-driver-drain"; File = "rdcuclaw.c";
       Old = ' && AwDrainsActive == 0'; New = '';
       Expected = "inline cross-binding drain: answer queued during another binding's abort" },
    @{ Name = "inline-guard-not-released"; File = "rdcuclaw.c";
       Old = ('    (void)InterlockedDecrement((LONG *)&AwInlineActive);' + "`r`n" +
              '    KeAcquireSpinLock(&dev->Lock, &irql);')
       New = '    KeAcquireSpinLock(&dev->Lock, &irql);'
       Expected = "inline guard: released, next answer retires inline" },
    @{ Name = "drain-count-leaks"; File = "rdcuclaw.c";
       Old = '            (void)InterlockedDecrement((LONG *)&AwDrainsActive);'; New = '';
       Expected = "inline drain: count back to zero after the drain" },
    @{ Name = "inline-ignores-dpc-wait"; File = "rdcuclaw.c";
       Old = '!dev->DpcPaused && !dev->DpcWait &&'; New = '!dev->DpcPaused &&';
       Expected = "inline DPC wait: answer queued" },
    @{ Name = "inline-ignores-reset-entry"; File = "rdcuclaw.c";
       Old = '!dev->InEntry && AwInlineActive'; New = 'AwInlineActive';
       Expected = "inline reset entry: answer queued" },
    @{ Name = "inline-ignores-global-owner"; File = "rdcuclaw.c";
       Old = ('AwInlineActive == 0 && AwDrainsActive == 0 &&' + "`r`n" +
              '        s->State == AW_S_BUSY && !s->InSubmit && s->Cancelling == 0 && !s->NotSent) {' + "`r`n" +
              '        /* InterlockedIncrement returns the new count. */' + "`r`n" +
              '        if (InterlockedIncrement((LONG *)&AwInlineActive) != 1) {')
       New = ('AwInlineActive >= 0 && AwDrainsActive == 0 &&' + "`r`n" +
              '        s->State == AW_S_BUSY && !s->InSubmit && s->Cancelling == 0 && !s->NotSent) {' + "`r`n" +
              '        if (InterlockedIncrement((LONG *)&AwInlineActive) < 1) {')
       Expected = "inline cross-binding: nested answer queued on the second binding" },
    @{ Name = "inline-returns-success"; File = "rdcuclaw.c";
       Old = ('        return STATUS_MORE_PROCESSING_REQUIRED;' + "`r`n" + '    }' + "`r`n" + 'queue:')
       New = ('        return STATUS_SUCCESS;' + "`r`n" + '    }' + "`r`n" + 'queue:')
       Expected = "slot completion: leaves the IRP with the adapter" },
    @{ Name = "queued-slot-returns-success"; File = "rdcuclaw.c";
       Old = ("    /* the IRP stays the adapter's, reused for the slot's next transfer */" + "`r`n" +
              '    return STATUS_MORE_PROCESSING_REQUIRED;')
       New = '    return STATUS_SUCCESS;'
       Expected = "slot completion: leaves the IRP with the adapter" },
    @{ Name = "inline-no-busy-owner"; File = "rdcuclaw.c"; Old = ('        dev->DpcBusy = TRUE;' + "`r`n" + '        s->State = AW_S_QUEUED;'); New = '        s->State = AW_S_QUEUED;' },
    @{ Name = "inline-no-irql-check"; File = "rdcuclaw.c"; Old = 'dev->InlineRetire && irql == DISPATCH_LEVEL &&'; New = 'dev->InlineRetire &&' },
    @{ Name = "inline-ignores-sender"; File = "rdcuclaw.c"; Old = 's->State == AW_S_BUSY && !s->InSubmit && s->Cancelling == 0 && !s->NotSent'; New = 's->State == AW_S_BUSY && s->Cancelling == 0 && !s->NotSent' },
    @{ Name = "inline-ignores-done-list"; File = "rdcuclaw.c"; Old = '!dev->DpcPaused && !dev->DpcWait && dev->DoneHead == NULL &&'; New = '!dev->DpcPaused && !dev->DpcWait &&' },
    @{ Name = "inline-unbounded"; File = "rdcuclaw.c";
       Old = ('    if (dev->DoneHead != NULL) {' + "`r`n" + '        (void)KeInsertQueueDpc(&dev->Dpc, NULL, NULL);' + "`r`n" + '        KeReleaseSpinLock(&dev->Lock, irql);' + "`r`n" + '    } else {' + "`r`n" + '        AwDpcEnd(dev, irql);' + "`r`n" + '    }')
       New = ('    while ((s = dev->DoneHead) != NULL) {' + "`r`n" +
              '        dev->DoneHead = s->Next;' + "`r`n" +
              '        if (dev->DoneHead == NULL) dev->DoneTail = NULL;' + "`r`n" +
              '        dev->DoneCount--;' + "`r`n" +
              '        KeReleaseSpinLock(&dev->Lock, irql);' + "`r`n" +
              '        (void)AwFinish(s);' + "`r`n" +
              '        KeAcquireSpinLock(&dev->Lock, &irql);' + "`r`n" + '    }' + "`r`n" +
              '    AwDpcEnd(dev, irql);') },
    @{ Name = "inline-no-dpc-handoff"; File = "rdcuclaw.c";
       Old = ('    if (dev->DoneHead != NULL) {' + "`r`n" + '        (void)KeInsertQueueDpc(&dev->Dpc, NULL, NULL);')
       New = '    if (dev->DoneHead != NULL) {' },
    @{ Name = "inline-skips-tail"; File = "rdcuclaw.c";
       Old = ('    } else {' + "`r`n" + '        AwDpcEnd(dev, irql);' + "`r`n" + '    }')
       New = ('    } else {' + "`r`n" + '        dev->DpcBusy = FALSE;' + "`r`n" + '        KeReleaseSpinLock(&dev->Lock, irql);' + "`r`n" + '    }') },
    @{ Name = "inline-ignores-opt-in"; File = "rdcuclaw.c"; Old = 'dev->InlineRetire && irql == DISPATCH_LEVEL &&'; New = 'irql == DISPATCH_LEVEL &&' },
    @{ Name = "dpc-no-inline-credit-reset"; File = "rdcuclaw.c";
       Old = '    dev->InlineRun = 0;' + "`r`n" + '#endif' + "`r`n" + '    budget = dev->DoneCount + AW_DPC_LATE;'
       New = '#endif' + "`r`n" + '    budget = dev->DoneCount + AW_DPC_LATE;'
       Expected = "inline credit: renewed after the DPC" },
    @{ Name = "dpc-no-stack-end"; File = "rdcuclaw.c"; Perf = $true;
       Old = "            RdcuIoTrTurn(RDCU_IOT_URB, start, items, done, 0, 0);`r`n#endif`r`n#ifdef RDCU_IP_STACK`r`n            RdcuIoPerfStackEnd(&stack);`r`n#endif"
       New = "            RdcuIoTrTurn(RDCU_IOT_URB, start, items, done, 0, 0);`r`n#endif`r`n#ifdef RDCU_IP_STACK`r`n#endif"
       Expected = "perf stack: DPC return restores the enclosing scope" },
    @{ Name = "dpc-run-unbounded"; File = "rdcuclaw.c"; Old = "        if (s != NULL && budget == 0 && !dev->DpcWait) {"; New = "        if (s != NULL && budget == 0xFFFFFFFFUL && !dev->DpcWait) {" },
    @{ Name = "dpc-budget-drops-answered"; File = "rdcuclaw.c"; Old = "    budget = dev->DoneCount + AW_DPC_LATE;"; New = "    budget = AW_DPC_LATE;" },
    @{ Name = "dpc-pause-without-timer"; File = "rdcuclaw.c"; Old = "            (void)KeSetTimer(&dev->DpcTimer, due, &dev->Dpc);"; New = "            (void)due;" },
    @{ Name = "dpc-resume-not-queued"; File = "rdcuclaw.c"; Old = "        dev->DpcPaused = FALSE;`r`n        (void)KeInsertQueueDpc(&dev->Dpc, NULL, NULL);"; New = "        dev->DpcPaused = FALSE;" },
    @{ Name = "dpc-drain-no-resume"; File = "rdcuclaw.c"; Old = "        AwDpcResume(dev);`r`n        AwHeldEnd(p);"; New = "        AwHeldEnd(p);" },
    @{ Name = "dpc-unbind-no-resume"; File = "rdcuclaw.c"; Old = "        AwDpcResume(dev);`r`n        KeClearEvent(&dev->DpcIdle);"; New = "        KeClearEvent(&dev->DpcIdle);" },
    @{ Name = "perf-disabled-samples-leg"; File = "rdcuipwd.h"; Perf = $true; Old = "if (!WhPerfActive) {`r`n        return;`r`n    }`r`n    KeAcquireSpinLock(&WhIoLock, &irql);`r`n    IpLeg"; New = "KeAcquireSpinLock(&WhIoLock, &irql);`r`n    IpLeg" },
    @{ Name = "perf-gap-unbounded"; File = "rdcuclwh.c"; Perf = $true; Old = "    if (start != 0 && end >= start &&`r`n        end - start < (RDCU_IOTICK)WhIoHz * RDCU_IOT_GAP_MS / 1000UL) {"; New = "    if (start != 0 && end >= start) {" },
    @{ Name = "perf-off-counts-events"; File = "rdcuclwh.c"; Perf = $true; Old = "KeInitializeEvent(&WhPerfIdle, NotificationEvent, TRUE);"; New = "KeInitializeEvent(&WhPerfIdle, NotificationEvent, TRUE); WhPerfCountEvents = TRUE;" },
    @{ Name = "perf-stop-leaves-timing"; File = "rdcuclwh.c"; Perf = $true; Old = "WhPerfCountEvents = WhPerfActive = FALSE;`r`n    WhIoHz = 0;"; New = "WhPerfCountEvents = FALSE;" },
    @{ Name = "perf-restart-keeps-stop"; File = "rdcuclwh.c"; Perf = $true; Old = "WhPerfStopping = WhPerfWriting = WhPerfFlushing = FALSE;"; New = "WhPerfWriting = WhPerfFlushing = FALSE;" },
    @{ Name = "perf-readd-keeps-cadence"; File = "rdcuipwd.h"; Perf = $true; Old = "if (WhPerfHosts == 0) {"; New = "if (WhPerfHosts == 0 && WhPerfSeq == 0) {" },
    @{ Name = "wh-heartbeat-no-cancel"; File = "rdcuclwh.c"; Heartbeat = $true; Old = "(void)KeCancelTimer(&WhIoTimer);"; New = "(void)0;" },
    @{ Name = "wh-heartbeat-rearms-after-stop"; File = "rdcuclwh.c"; Heartbeat = $true; Old = "if (!WhIoStopped && !WhIoStopNoted) {`r`n        WhIoDue"; New = "if (WhIoHz != 0) {`r`n        WhIoDue" },
    @{ Name = "wh-heartbeat-ignores-stop"; File = "rdcuclwh.c"; Heartbeat = $true; Old = "if (WhIoStopped || WhIoStopNoted) {"; New = "if ((WhIoStopped && WhIoHz == 0) || WhIoStopNoted) {" },
    @{ Name = "wh-heartbeat-unlocked-sample"; File = "rdcuclwh.c"; Heartbeat = $true; Old = "hz = WhIoHz;`r`n    now = RdcuIoTrNow();"; New = "hz = WhIoHz;`r`n    KeReleaseSpinLock(&WhIoLock, irql);`r`n    now = RdcuIoTrNow();`r`n    KeAcquireSpinLock(&WhIoLock, &irql);" },
    @{ Name = "wh-heartbeat-leaves-dpc-queued"; File = "rdcuclwh.c"; Heartbeat = $true; Old = "(void)KeRemoveQueueDpc(&WhIoDpc);"; New = "(void)0;" },
    @{ Name = "control-in-short-over-length"; File = "rdcuclaw.c"; Show = $true; Old = "if (s == RDCUCL_OK || s == RDCUCL_E_SHORT) {"; New = "if (s == RDCUCL_OK) {" },
    @{ Name = "control-in-over-length-count"; File = "rdcuclaw.c"; Show = $true; Old = "moved = 0;`r`n            } else {`r`n                moved = plan.Length;"; New = "moved = plan.Length;`r`n            } else {`r`n                moved = plan.Length;" },
    @{ Name = "perf-stop-no-wake"; File = "rdcuipwd.h"; Perf = $true; Show = $true; Old = "WhPerfFlushing = TRUE;`r`n            WhPerfWakeExecutors();"; New = "WhPerfFlushing = TRUE;" },
    @{ Name = "perf-late-piece-no-wake"; File = "rdcuipwd.h"; Perf = $true; Show = $true; Old = "WhPerfSettle = TRUE;`r`n            WhPerfWakeExecutors();"; New = "WhPerfSettle = TRUE;" },
    @{ Name = "perf-settle-write-lost"; File = "rdcuipwd.h"; Perf = $true; Show = $true; Old = "        if (settle && !ok) {`r`n            WhPerfSettle = TRUE;`r`n        }`r`n"; New = "" },
    @{ Name = "perf-critical-note-takes-lock"; File = "rdcuclwh.c"; Perf = $true; Heartbeat = $true; Show = $true; Old = "    (void)InterlockedExchange((LONG *)&WhIoStopNoted, 1);"; New = "    RdcuIoPerfStopRequest();" },
    @{ Name = "perf-critical-note-misses-piece"; File = "rdcuipwd.h"; Perf = $true; Show = $true; Old = "        WhPerfPromoteStopNote();`r`n"; New = "" },
    @{ Name = "heartbeat-rearms-after-stop-note"; File = "rdcuclwh.c"; Heartbeat = $true; Show = $true; Old = "if (!WhIoStopped && !WhIoStopNoted) {"; New = "if (!WhIoStopped) {" },
    @{ Name = "perf-stop-flush-write-lost"; File = "rdcuipwd.h"; Perf = $true; Show = $true; Old = "        if (stopFlush && !ok && !final) {`r`n            WhPerfFlushing = TRUE;"; New = "        if (stopFlush && !ok && !final) {`r`n            (void)0;" },
    @{ Name = "perf-stop-write-retries-unbounded"; File = "rdcuipwd.h"; Perf = $true; Show = $true; Old = "++WhPerfStopFailures =="; New = "WhPerfStopFailures ==" },
    @{ Name = "perf-success-resets-stop-failures"; File = "rdcuipwd.h"; Perf = $true; Show = $true; Old = "    if (!ok && stopping && ++WhPerfStopFailures"; New = "    if (ok) WhPerfStopFailures = 0;`r`n    if (!ok && stopping && ++WhPerfStopFailures" },
    @{ Name = "perf-restart-keeps-stop-note"; File = "rdcuclwh.c"; Perf = $true; Show = $true; Old = "    WhIoStopNoted = 0;"; New = "    (void)0;" },
    @{ Name = "control-in-over-length-succeeds"; File = "rdcuclaw.c"; Old = "s = RDCUCL_E_BABBLE;"; New = ";" },
    @{ Name = "size-alt-default"; File = "rdcuclaw.c"; Old = "number, alt, count, dev->MaxTransfer);"; New = "number, alt, count, RDCUCL_AU_DEFAULT_TRANSFER);" },
    @{ Name = "size-config-default"; File = "rdcuclaw.c"; Old = "Number, 0, counts[i], dev->MaxTransfer);"; New = "Number, 0, counts[i], RDCUCL_AU_DEFAULT_TRANSFER);" },
    @{ Name = "size-query-default"; File = "rdcuclaw.c"; Old = "*value = dev->MaxTransfer;"; New = "*value = RDCUCL_AU_DEFAULT_TRANSFER;" },
    @{ Name = "size-no-pipe-bound"; File = "rdcuclaw.c"; Old = "        au.MaxLength > dev->MaxTransfer ||"; New = "        au.MaxLength > RDCUCL_AU_MAX_TRANSFER ||" },
    @{ Name = "size-no-clamp"; File = "rdcuclaw.c"; Old = "chosen <= RDCUCL_AU_MAX_TRANSFER ? chosen : RDCUCL_AU_MAX_TRANSFER"; New = "chosen" },
    @{ Name = "size-zero-kept"; File = "rdcuclaw.c"; Old = "if (chosen != 0) {"; New = "if (chosen <= RDCUCL_AU_MAX_TRANSFER) {" },
    @{ Name = "max-transfer"; File = "rdcuclaw.c"; Old = "info->Pipes[i].MaximumTransferSize = max_transfer;"; New = "info->Pipes[i].MaximumTransferSize = (max_transfer & 0UL) + 4096;" },
    @{ Name = "config-alt"; File = "rdcuclaw.c"; Old = "AwFillIfInfo((PUSBD_INTERFACE_INFORMATION)(PVOID)at, dev->If[i].Number, 0, counts[i], dev->MaxTransfer);"; New = "AwFillIfInfo((PUSBD_INTERFACE_INFORMATION)(PVOID)at, dev->If[i].Number, 1, counts[i], dev->MaxTransfer);" },
    @{ Name = "handle-by-index"; File = "rdcuclaw.c"; Old = "if (f->Address[i] == endpoint[2]) {"; New = "if (i == idx) {" },
    @{ Name = "bus-speed-ignored"; File = "rdcuclaw.c"; Old = "hs = AwBusHighSpeed(dev);"; New = "hs = AwBusHighSpeed(dev); hs = -1;" },
    @{ Name = "speed-trust-companions"; File = "rdcuclaw.c"; Old = "if (hs > 0) {"; New = "if (hs > 0 && speed != RDCUCL_SPEED_SUPER) {" },
    @{ Name = "keep-high-companions"; File = "rdcuclaw.c"; Old = "total = RdcuClAuDropSuperCompanions(dev->Config, dev->ConfigLength);"; New = "total = dev->ConfigLength;" },
    @{ Name = "fit-high-not-called"; File = "rdcuclaw.c"; Old = "(void)RdcuClAuFitHighBulk(dev->Config, dev->ConfigLength);"; New = ";" },
    @{ Name = "fit-high-any-speed"; File = "rdcuclaw.c"; Old = "if (speed == RDCUCL_SPEED_HIGH) {"; New = "if (speed != 99UL) {" },
    @{ Name = "interface-kept"; File = "rdcuclaw.c"; Old = "bi.InterfaceDereference(bi.BusContext);"; New = ";" },
    @{ Name = "flags-lost"; File = "rdcuclaw.c"; Old = "u->UrbBulkOrInterruptTransfer.TransferFlags = flags;"; New = "u->UrbBulkOrInterruptTransfer.TransferFlags = flags & 0x80000000UL;" },
    @{ Name = "zlp-after-cancel"; File = "rdcuclaw.c"; Old = "if (!s->CancelAsked && s->Cancelling == 0 && p->Au.State != RDCUCL_AU_P_DRAINING) {"; New = "if (s->Cancelling == 0 && p->Au.State != RDCUCL_AU_P_DRAINING) {" },
    @{ Name = "zlp-dropped-ok"; File = "rdcuclaw.c"; Old = "if (dropped) {"; New = "if (dropped && x->Length == 0x7FFFFFFFUL) {" },
    @{ Name = "zlp-status"; File = "rdcuclaw.c"; Old = "result = RdcuClAuBulkEnd(&p->Au, x, RDCUCL_OK, st, &actual);"; New = "result = RdcuClAuBulkEnd(&p->Au, x, RDCUCL_OK, RDCUCL_OK, &actual);" },
    @{ Name = "cancel-in-send"; File = "rdcuclaw.c"; Old = "if (s->State == AW_S_BUSY && !s->InSubmit && !s->Ended) {"; New = "if (s->State == AW_S_BUSY && !s->Ended) {" },
    @{ Name = "submit-hold-lost"; File = "rdcuclaw.c"; Old = "if (!s->Ended || s->InSubmit || s->Cancelling != 0) {"; New = "if (!s->Ended || s->Cancelling != 0) {" },
    @{ Name = "cancel-hold-lost"; File = "rdcuclaw.c"; Old = "if (!s->Ended || s->InSubmit || s->Cancelling != 0) {"; New = "if (!s->Ended || s->InSubmit) {" },
    @{ Name = "sender-no-cancel"; File = "rdcuclaw.c"; Old = "cancel = (BOOLEAN)(s->CancelAsked && !s->Ended);"; New = "cancel = FALSE;" },
    @{ Name = "sender-gap"; File = "rdcuclaw.c"; Old = "    if (!cancel) {`r`n        s->InSubmit = 0;`r`n        AwQueue(dev, s);`r`n        if (p->IdleWait == AW_IDLE_PROGRESS) AwIdleCheck(p);`r`n    }`r`n    KeReleaseSpinLock(&dev->Lock, irql);`r`n    if (!cancel) {`r`n        return;`r`n    }`r`n    /* CancelAsked is set: no later cancel is made, so this is the one */`r`n    (void)IoCancelIrp(s->Irp);"; New = "    KeReleaseSpinLock(&dev->Lock, irql);`r`n    if (cancel) {`r`n        (void)IoCancelIrp(s->Irp);`r`n    }" },
    @{ Name = "cancel-queued-lost"; File = "rdcuclaw.c"; Old = "(s->State == AW_S_BUSY || s->State == AW_S_QUEUED || s->State == AW_S_HELD) && !s->CancelAsked) {"; New = "(s->State == AW_S_BUSY || s->State == AW_S_HELD) && !s->CancelAsked) {" },
    @{ Name = "cancel-twice"; File = "rdcuclaw.c"; Old = "(s->State == AW_S_BUSY || s->State == AW_S_QUEUED || s->State == AW_S_HELD) && !s->CancelAsked) {"; New = "(s->State == AW_S_BUSY || s->State == AW_S_QUEUED || s->State == AW_S_HELD)) {" },
    @{ Name = "drain-no-slice"; File = "rdcuclaw.c"; Old = "(void)RdcuClAwWaitMs(1, &idle, AW_DRAIN_SLICE_MS);"; New = "(void)KeWaitForSingleObject(idle, Executive, KernelMode, FALSE, NULL);" },
    @{ Name = "abort-handle"; File = "rdcuclaw.c"; Old = "urb.UrbHeader.Function = (USHORT)URB_FUNCTION_ABORT_PIPE;`r`n            urb.UrbPipeRequest.PipeHandle = p->Handle;"; New = "urb.UrbHeader.Function = (USHORT)URB_FUNCTION_ABORT_PIPE;`r`n            urb.UrbPipeRequest.PipeHandle = NULL;" },
    @{ Name = "drain-refuses-not"; File = "rdcuclaw.c"; Old = "p->Au.State = RDCUCL_AU_P_DRAINING;`r`n    }`r`n    KeReleaseSpinLock(&dev->Lock, irql);`r`n    return st;"; New = "p->Au.State = RDCUCL_AU_P_OPEN;`r`n    }`r`n    KeReleaseSpinLock(&dev->Lock, irql);`r`n    return st;" },
    @{ Name = "reset-pipe-function"; File = "rdcuclaw.c"; Old = "urb.UrbHeader.Function = (USHORT)URB_FUNCTION_RESET_PIPE;"; New = "urb.UrbHeader.Function = (USHORT)URB_FUNCTION_ABORT_PIPE;" },
    @{ Name = "select-handles"; File = "rdcuclaw.c"; Old = "AwTakePipes(f, alt, &urb->UrbSelectInterface.Interface);"; New = "(void)f;" },
    @{ Name = "select-no-drain"; File = "rdcuclaw.c"; Old = "    if (AwCloseAll(dev, interface_number) == RDCUCL_E_KEPT) {`r`n        return RDCUCL_E_KEPT;`r`n    }"; New = "" },
    @{ Name = "control-default-pipe"; File = "rdcuclaw.c"; Old = "plan.TransferFlags | AW_TF_DEFAULT_PIPE;"; New = "plan.TransferFlags;" },
    @{ Name = "control-timeout-cancel"; File = "rdcuclaw.c"; Old = "(void)IoCancelIrp(r->Irp);"; New = ";" },
    @{ Name = "control-bytes-held"; File = "rdcuclaw.c"; Old = "if (moved > plan.Length) {"; New = "if (moved > plan.Length + 0x10000UL) {" },
    @{ Name = "reset-ungated"; File = "rdcuclaw.c"; Old = "dev->Phase = AW_RESET_BEGIN;"; New = "dev->Phase = AW_RESET_NONE;" },
    @{ Name = "reset-no-select"; File = "rdcuclaw.c"; Old = "result = AwSelectConfig(dev);"; New = "result = RDCUCL_OK;" },
    @{ Name = "restore-open"; File = "rdcuclaw.c"; Old = "p->Au.State = RDCUCL_AU_P_GATED;"; New = "p->Au.State = RDCUCL_AU_P_OPEN;" },
    @{ Name = "end-stays-gated"; File = "rdcuclaw.c"; Old = "if (p->Au.State == RDCUCL_AU_P_GATED) {"; New = "if (p->Au.State == 0x99UL) {" },
    @{ Name = "cycle-as-reset"; File = "rdcuclaw.c"; Old = "result = AwUrbRun(dev, IOCTL_INTERNAL_USB_CYCLE_PORT, NULL, NULL, 0, 0, FALSE, 0);"; New = "result = AwUrbRun(dev, IOCTL_INTERNAL_USB_RESET_PORT, NULL, NULL, 0, 0, FALSE, 0);" },
    @{ Name = "two-on-one-object"; File = "rdcuclaw.c"; Old = "for (f = AwDevs; f != NULL && f->Lower != lower; f = f->Next) {"; New = "for (f = NULL; f != NULL; ) {" },
    @{ Name = "iso-start-frame"; File = "rdcuclaw.c"; Old = "(flags & RDCUCL_AU_TF_ASAP) != 0 ? 0 : x->StartFrame;"; New = "x->StartFrame;" },
    @{ Name = "iso-end-urb-frame"; File = "rdcuclaw.c"; Old = "result = RdcuClAuIsoEnd(x, st, u->UrbIsochronousTransfer.StartFrame, &actual);"; New = "result = RdcuClAuIsoEnd(x, st, x->StartFrame, &actual);" },
    @{ Name = "frame-ungated"; File = "rdcuclaw.c"; Old = "    if (AwGate(dev, AW_G_OTHER, NULL) != RDCUCL_OK) {`r`n        return RDCUCL_E_BUSY;`r`n    }`r`n    AwZero(&urb, sizeof(urb));"; New = "    AwZero(&urb, sizeof(urb));" },
    @{ Name = "frame-not-read"; File = "rdcuclaw.c"; Old = "        *frame = urb.UrbGetCurrentFrameNumber.FrameNumber;"; New = "        *frame = 0;" },
    @{ Name = "frame-function"; File = "rdcuclaw.c"; Old = "urb.UrbHeader.Function = (USHORT)URB_FUNCTION_GET_CURRENT_FRAME_NUMBER;"; New = "urb.UrbHeader.Function = (USHORT)URB_FUNCTION_ABORT_PIPE;" },
    @{ Name = "iso-offset"; File = "rdcuclaw.c"; Old = "u->UrbIsochronousTransfer.IsoPacket[i].Offset = x->Packets[i].Offset;"; New = "u->UrbIsochronousTransfer.IsoPacket[i].Offset = 0;" },
    @{ Name = "unbind-leaves-pipes"; File = "rdcuclaw.c"; Old = "    (void)AwCloseAll(dev, 256);`r`n    /* the DPC's last run seen"; New = "    /* the DPC's last run seen" },
    @{ Name = "bind-mask-unchecked"; File = "rdcuclaw.c"; Old = "        } else if (mask != NULL && (mask[n >> 5] & (1UL << (n & 31))) != 0) {"; New = "        } else if (mask != NULL && n > 0x10000UL) {" },
    @{ Name = "wh-settings-clamp"; File = "rdcuclwh.c"; Old = "if (v < s->Min || v > s->Max) {"; New = "if (v > 0xFFFFFFF0UL) {" },
    @{ Name = "wh-values-copy"; File = "rdcuclwh.c"; Old = "host->Values[i] = values[i];"; New = "host->Values[i] = 0;" },
    @{ Name = "wh-signalled"; File = "rdcuclwh.c"; Old = "if (r == STATUS_WAIT_0 + 1) {"; New = "if (r == STATUS_WAIT_0) {" },
    @{ Name = "wh-dma-align"; File = "rdcuclwh.c"; Old = "(align & (align - 1)) != 0 || align > PAGE_SIZE) {"; New = "(align & (align - 1)) != 0) {" },
    @{ Name = "wh-start-unbind"; File = "rdcuclwh.c"; Old = "        if (host->Dev != NULL) {`r`n            RdcuClAwUnbind(host->Dev);`r`n        }`r`n        WhReset(host);`r`n        return RDCUCL_E_NOMEM;"; New = "        WhReset(host);`r`n        return RDCUCL_E_NOMEM;" },
    @{ Name = "wh-bare-bound"; File = "rdcuclwh.c"; Old = "    if (lower == NULL) {`r`n        /* an instance over no function"; New = "    if (lower == (struct _DEVICE_OBJECT *)1) {`r`n        /* an instance over no function" },
    @{ Name = "wh-bare-match"; File = "rdcuclwh.c"; Old = "        if (interface_number == RDCUCL_WH_IF_MATCH) {`r`n            return RDCUCL_E_PARAM;"; New = "        if (interface_number == 0xFFFFFFFEUL) {`r`n            return RDCUCL_E_PARAM;" },
    @{ Name = "wh-bare-reset"; File = "rdcuclwh.c"; Old = "        if (host->Dev != NULL) {`r`n            s = RdcuClAwSetReset("; New = "        if (host != NULL) {`r`n            s = RdcuClAwSetReset(" },
    @{ Name = "wh-clock"; File = "rdcuclwh.c"; Old = "return (ULONG)(KeQueryInterruptTime() / 10000);"; New = "return (ULONG)(KeQueryInterruptTime() / 1000);" },
    @{ Name = "wh-sleep"; File = "rdcuclwh.c"; Old = "        RDCUCL_WAIT_ELAPSED : RDCUCL_WAIT_CANCELLED;"; New = "        RDCUCL_WAIT_CANCELLED : RDCUCL_WAIT_CANCELLED;" },
    @{ Name = "wh-memory-zero"; File = "rdcuclwh.c"; Old = "        RdcuMemFill(p, 0, clear);"; New = "        RdcuMemFill(p, 0, clear > 4 ? 4 : clear);" },
    @{ Name = "wh-dma-devaddr"; File = "rdcuclwh.c"; Old = "*devaddr = at.LowPart;"; New = "*devaddr = 0;" },
    @{ Name = "wh-dma-pool"; File = "rdcuclwh.c"; Old = "p = MmAllocateContiguousMemory(size, highest);"; New = "p = ExAllocatePoolWithTag(NonPagedPool, size, WH_TAG); (void)highest;" },
    @{ Name = "wh-log-unbounded"; File = "rdcuclwh.c"; Old = "if (n < WH_LOG_SIZE - WhLogUsed) {"; New = "if (n < WH_LOG_SIZE - WhLogUsed + 0x10000UL) {" },
    # the front end's calls on the executor (record 0031, section 13; questions 775 and 776)
    @{ Name = "wh-call-beside"; File = "rdcuclwh.c"; Old = "    WhQueue(host, &call);`r`n    KeReleaseSpinLock(&host->HostLock, irql);"; New = "    KeReleaseSpinLock(&host->HostLock, irql);`r`n    fn(host->Inst, context);`r`n    WhAnswer(&call, RDCUCL_OK);" },
    @{ Name = "wh-call-in-detach"; File = "rdcuclwh.c"; Old = "    if (!host->Attached || host->Detaching) {`r`n        KeReleaseSpinLock(&host->HostLock, irql);`r`n        return RDCUCL_E_CANCELLED;"; New = "    if (!host->Attached) {`r`n        KeReleaseSpinLock(&host->HostLock, irql);`r`n        return RDCUCL_E_CANCELLED;" },
    @{ Name = "wh-call-before-attach"; File = "rdcuclwh.c"; Old = "    if (!host->Attached || host->Detaching) {`r`n        KeReleaseSpinLock(&host->HostLock, irql);`r`n        return RDCUCL_E_CANCELLED;"; New = "    if (host->Detaching) {`r`n        KeReleaseSpinLock(&host->HostLock, irql);`r`n        return RDCUCL_E_CANCELLED;" },
    @{ Name = "wh-call-unanswered"; File = "rdcuclwh.c"; Old = "        WhAnswer(call, RDCUCL_E_CANCELLED);"; New = "        (void)0;" },
    @{ Name = "wh-call-run-at-detach"; File = "rdcuclwh.c"; Old = "        WhAnswer(call, RDCUCL_E_CANCELLED);"; New = "        call->Fn(host->Inst, call->Context);`r`n        WhAnswer(call, RDCUCL_OK);" },
    @{ Name = "wh-clears-pool-tail"; File = "rdcuclwh.c"; Old = "RdcuMemFill(p, 0, clear);"; New = "RdcuMemFill(p, 0, size);" },
    @{ Name = "wh-call-result"; File = "rdcuclwh.c"; Old = "        WhAnswer(call, RDCUCL_OK);"; New = "        WhAnswer(call, RDCUCL_E_CANCELLED);" },
    @{ Name = "wh-call-lifo"; File = "rdcuclwh.c"; Show = $true;
       Old = "    if (host->CallTail != NULL) {`r`n        host->CallTail->Next = call;`r`n    } else {`r`n        host->CallHead = call;`r`n    }`r`n    host->CallTail = call;";
       New = "    call->Next = host->CallHead;`r`n    host->CallHead = call;`r`n    if (host->CallTail == NULL) host->CallTail = call;";
       Expected = "post: copied arguments and FIFO order with a later call" },
    @{ Name = "wh-suspend-direct"; File = "rdcuclwh.c"; Old = "        s = RdcuClWhCall(host, WhSuspendFn, &call);"; New = "        WhSuspendFn(host->Inst, &call);" },
    @{ Name = "wh-resume-direct"; File = "rdcuclwh.c"; Old = "    s = RdcuClWhCall(host, WhResumeFn, &call);"; New = "    WhResumeFn(host->Inst, &call);`r`n    s = RDCUCL_OK;" },
    @{ Name = "closed-handle-valid"; File = "rdcuclaw.c"; Old = "return (BOOLEAN)(q != NULL && q->Au.State != RDCUCL_AU_P_CLOSED);"; New = "return (BOOLEAN)(q != NULL && q->Au.State != 0x99UL);" },
    # record 0031, section 14: the bounded waits (questions 931 and 932) and the threads' ends on 98 (question 930)
    @{ Name = "aw-request-unbounded"; File = "rdcuclaw.c"; Old = "        timeout_ms = AW_REQ_MS;"; New = "        timeout_ms = 0x7FFFFFFFUL;" },
    @{ Name = "aw-cancel-unbounded"; File = "rdcuclaw.c"; Old = "RdcuClAwWaitMs(1, &done, AW_CANCEL_MS)"; New = "RdcuClAwWaitMs(1, &done, 0x7FFFFFFFUL)" },
    @{ Name = "aw-left-not-dead"; File = "rdcuclaw.c"; Old = "                dev->Dead = TRUE;`r`n                dev->Requests--;"; New = "                dev->Requests--;" },
    @{ Name = "aw-left-not-left"; File = "rdcuclaw.c"; Old = "                r->State = AW_RQ_LEFT;"; New = "                r->State = AW_RQ_WAITED;" },
    @{ Name = "aw-done-frees-not"; File = "rdcuclaw.c"; Old = "    if (left) {`r`n        ExFreePool(r);"; New = "    if (left && r == NULL) {`r`n        ExFreePool(r);" },
    @{ Name = "aw-data-not-bounced"; File = "rdcuclaw.c"; Old = "        AwCopy((PUCHAR)r->Urb + at, &r->Data, sizeof(PVOID));"; New = "        (void)0;" },
    @{ Name = "aw-data-not-back"; File = "rdcuclaw.c"; Old = "                AwCopy(data, r->Data, length);"; New = "                (void)0;" },
    @{ Name = "aw-dead-sends"; File = "rdcuclaw.c"; Old = "    if (AwDead(dev)) {`r`n        return RDCUCL_E_GONE;`r`n    }"; New = "    (void)AwDead;" },
    @{ Name = "aw-handoff-admits-bulk"; File = "rdcuclaw.c"; Old = "(dev->Dead || dev->Handoff) ? RDCUCL_E_REFUSED"; New = "dev->Dead ? RDCUCL_E_REFUSED" },
    @{ Name = "aw-handoff-admits-control"; File = "rdcuclaw.c"; Old = "    if (dev->Handoff) {"; New = "    if (dev->Handoff && dev->Dead) {" },
    @{ Name = "aw-handoff-admits-pending"; File = "rdcuclaw.c"; Old = "            if (p->Pending != 0 || p->Holds != 0 || p->Closing) {"; New = "            if (p->Holds != 0 || p->Closing) {" },
    @{ Name = "aw-dead-admits"; File = "rdcuclaw.c"; Old = "(dev->Dead || dev->Handoff) ? RDCUCL_E_REFUSED"; New = "dev->Handoff ? RDCUCL_E_REFUSED" },
    @{ Name = "aw-drain-unbounded"; File = "rdcuclaw.c"; Old = "        late = (BOOLEAN)(gone >= (ULONGLONG)AW_DRAIN_MS * 10000UL);"; New = "        late = (BOOLEAN)(gone == 0 && gone != 0);" },
    @{ Name = "aw-request-call-not-counted"; File = "rdcuclaw.c"; Old = "    due.QuadPart = took >= bound ? 0 : -(LONGLONG)(bound - took);"; New = "    due.QuadPart = -(LONGLONG)bound + (LONGLONG)(took - took);" },
    @{ Name = "aw-drain-abort-full"; File = "rdcuclaw.c"; Old = "&urb, NULL, 0, 0, FALSE, left);"; New = "&urb, NULL, 0, 0, FALSE, 0);" },
    @{ Name = "aw-kept-status"; File = "rdcuclaw.c"; Old = "            x->Status = dev->KeepRelease != NULL ? RDCUCL_E_KEPT_PENDING : RDCUCL_E_KEPT;"; New = "            x->Status = RDCUCL_E_CANCELLED;" },
    @{ Name = "aw-kept-iso-packet-status"; File = "rdcuclaw.c"; Old = "                    x->Packets[i].Status = x->Status;"; New = "                    ;" },
    @{ Name = "aw-kept-iso-packet-bytes"; File = "rdcuclaw.c"; Old = "                    x->Packets[i].Actual = 0;"; New = "                    ;" },
    @{ Name = "aw-kept-slots-freed"; File = "rdcuclaw.c"; Old = "    if (!kept) {`r`n        AwSlotsFree(slots, count);`r`n    }"; New = "    AwSlotsFree(slots, count);" },
    @{ Name = "aw-kept-function-freed"; File = "rdcuclaw.c"; Old = "    freeIt = (BOOLEAN)(dev->KeptSlots == 0 && !dev->DpcBusy);"; New = "    freeIt = (BOOLEAN)(!dev->DpcBusy);" },
    @{ Name = "aw-held-answer"; File = "rdcuclaw.c"; Old = "        /* a transfer of it was kept: nothing of it ends again */`r`n        return RDCUCL_E_KEPT;"; New = "        return RDCUCL_E_BUSY;" },
    @{ Name = "wh-join-object-98"; File = "rdcuclwh.c"; Old = "    if (host->JoinThread) {"; New = "    if (host != NULL) {" },
    @{ Name = "wh-join-version"; File = "rdcuclwh.c"; Old = "host->JoinThread = (BOOLEAN)(RdcuPlatIsNt() && IoIsWdmVersionAvailable(1, 0x10));"; New = "host->JoinThread = (BOOLEAN)(RdcuPlatIsNt() && IoIsWdmVersionAvailable(1, 0x00));" },
    @{ Name = "wh-def-exited-lost"; File = "rdcuclwh.c"; Old = "    (void)KeSetEvent(&host->DefExited, IO_NO_INCREMENT, FALSE);"; New = "    (void)0;" },
    @{ Name = "wh-join-no-pause"; File = "rdcuclwh.c"; Old = "        pause.QuadPart = -100000;   /* 10 ms, relative, in 100 ns */`r`n        (void)KeDelayExecutionThread(KernelMode, FALSE, &pause);"; New = "        pause.QuadPart = -100000;   /* 10 ms, relative, in 100 ns */`r`n        (void)pause;" },
    # record 0031, section 14, item 4: the image's hold (questions 930 and 933, maintainers: "hold images"; question 977)
    @{ Name = "aw-hold-not-taken"; File = "rdcuclaw.c"; Old = "    s = AwHold();`r`n    if (s != RDCUCL_OK) {`r`n        return s;`r`n    }`r`n    dev = (RDCUCL_DEV *)AwAlloc"; New = "    s = RDCUCL_OK;`r`n    (void)AwHold;`r`n    dev = (RDCUCL_DEV *)AwAlloc" },
    @{ Name = "aw-hold-failure-ignored"; File = "rdcuclaw.c"; Old = "    s = AwHold();`r`n    if (s != RDCUCL_OK) {`r`n        return s;`r`n    }`r`n    dev = (RDCUCL_DEV *)AwAlloc"; New = "    (void)AwHold();`r`n    dev = (RDCUCL_DEV *)AwAlloc" },
    @{ Name = "aw-hold-without-image"; File = "rdcuclaw.c"; Old = "    if (AwImage == NULL) {`r`n        return RDCUCL_E_PARAM;`r`n    }`r`n    RdcuClAwWaitSignal(&AwHoldGate"; New = "    RdcuClAwWaitSignal(&AwHoldGate" },
    @{ Name = "aw-hold-not-made-binds"; File = "rdcuclaw.c"; Old = "        } else {`r`n            s = RDCUCL_E_NOMEM;`r`n        }`r`n    }`r`n    (void)KeSetEvent(&AwHoldGate"; New = "        }`r`n    }`r`n    (void)KeSetEvent(&AwHoldGate" },
    @{ Name = "aw-hold-made-again"; File = "rdcuclaw.c"; Old = "    if (AwHoldDev == NULL) {`r`n        while"; New = "    if (AwHoldDev == NULL || AwHoldDev != NULL) {`r`n        while" },
    @{ Name = "aw-hold-one-name"; File = "rdcuclaw.c"; Old = "        AwHoldName[i++] = (WCHAR)hex[(v >> ((n - 1) * 4)) & 0xF];"; New = "        AwHoldName[i++] = (WCHAR)hex[v & 0];" },
    # the streams through the bus (record 0031, section 16)
    @{ Name = "aw-streams-asked-high"; File = "rdcuclaw.c"; Old = "if (speed == RDCUCL_SPEED_SUPER && AwStreamEndpoint(dev)) {"; New = "if (AwStreamEndpoint(dev) || speed != RDCUCL_SPEED_SUPER) {" },
    @{ Name = "aw-streams-no-ext-needed"; File = "rdcuclaw.c"; Old = "    st = AwSext(dev, RDCUCL_AU_SEXT_OP_QUERY, NULL, 0, &ext);"; New = "    dev->Streams = TRUE;`r`n    st = AwSext(dev, RDCUCL_AU_SEXT_OP_QUERY, NULL, 0, &ext);" },
    @{ Name = "aw-unregister-lost"; File = "rdcuclaw.c"; Old = "        unreg(bus);"; New = "        (void)bus;" },
    @{ Name = "aw-resume-no-irp-preset"; File = "rdcuclaw.c"; Old = 'if (ioctl == AW_IOCTL_RESUME_STATE) {'; New = 'if (ioctl == 0) {' },
    @{ Name = "aw-resume-invalid-parameter"; File = "rdcuclaw.c"; Old = 'nt == STATUS_INVALID_PARAMETER || (NT_SUCCESS(nt)'; New = 'nt == STATUS_UNSUCCESSFUL || (NT_SUCCESS(nt)' },
    @{ Name = "aw-resume-unanswered"; File = "rdcuclaw.c"; Old = 'NT_SUCCESS(nt) && rq.Status == AW_RESUME_UNANSWERED'; New = 'NT_SUCCESS(nt) && rq.Status == 0' },
    @{ Name = "wh-resume-ignore-failed-state"; File = "rdcuclwh.c"; Old = 'if (state != RDCUCL_AW_RESUME_PENDING) {'; New = 'if (state == RDCUCL_AW_RESUME_RUNNING) {' },
    @{ Name = "wh-resume-ignore-late-answer"; File = "rdcuclwh.c"; Old = 'KeQueryInterruptTime() - start >= WH_RESUME_BOUND'; New = 'KeQueryInterruptTime() - start > WH_RESUME_BOUND' },
    @{ Name = "wh-resume-drop-keep"; File = "rdcuclwh.c"; Old = "call->Flags = call->Host->Cls->Suspend(inst);"; New = "call->Flags = call->Host->Cls->Suspend(inst) & RDCUCL_SUSPEND_QUIET;" },
    @{ Name = "wh-resume-stale-epoch"; File = "rdcuclwh.c"; Old = "epoch == power->SleepEpoch ? RDCUCL_RESUME_SAME : RDCUCL_RESUME_KEPT"; New = "epoch == power->SleepEpoch ? RDCUCL_RESUME_SAME : RDCUCL_RESUME_SAME" },
    @{ Name = "wh-resume-drop-answer"; File = "rdcuclwh.c"; Old = "return s == RDCUCL_OK ? call.Result : s;"; New = "return s;" },
    @{ Name = "aw-v1-device"; File = "rdcuclaw.c"; Old = "v1.ClientDeviceObject = AwHoldDev;"; New = "v1.ClientDeviceObject = NULL;" },
    @{ Name = "aw-cap-count-ignored"; File = "rdcuclaw.c"; Old = "dev->BusStreams = RdcuClAuCapRead((ULONG)nt, cap.ResultLength, count);"; New = "dev->BusStreams = 31;" },
    @{ Name = "aw-stream-handle"; File = "rdcuclaw.c"; Old = "s->Xfer->StreamId != 0 ? p->Stream[s->Xfer->StreamId - 1] : p->Handle"; New = "p->Handle" },
    @{ Name = "aw-hold-not-set-cancel"; File = "rdcuclaw.c"; Old = "        if (p->Acked) {`r`n            p->AckHeld = 1;`r`n        }`r`n        if (s->State == AW_S_HELD) {"; New = "        if (s->State == AW_S_HELD) {" },
    @{ Name = "aw-hold-not-set-pipecancel"; File = "rdcuclaw.c"; Old = "    AwHoldAcked(pipe);`r`n    AwUnmark(pipe);"; New = "    (void)AwHoldAcked;`r`n    AwUnmark(pipe);" },
    @{ Name = "aw-hold-not-lifted"; File = "rdcuclaw.c"; Old = "            AwHoldLift(pipe);"; New = "            (void)AwHoldLift;" },
    @{ Name = "aw-held-sent"; File = "rdcuclaw.c"; Old = "    if (held) {`r`n        AwHoldSlot(s);"; New = "    if (held && s == NULL) {`r`n        AwHoldSlot(s);" },
    @{ Name = "aw-held-not-ended-by-drain"; File = "rdcuclaw.c"; Old = "        AwHeldEnd(p);`r`n        if (p->Pending == 0"; New = "        (void)AwHeldEnd;`r`n        if (p->Pending == 0" },
    @{ Name = "aw-declare-only-declared"; File = "rdcuclaw.c"; Old = "    s = AwSext(dev, RDCUCL_AU_SEXT_OP_DECLARE, p->Handle, flags, &ext);"; New = "    s = flags != 0 ? AwSext(dev, RDCUCL_AU_SEXT_OP_DECLARE, p->Handle, flags, &ext) : RDCUCL_OK;" },
    @{ Name = "aw-undo-not-closed"; File = "rdcuclaw.c"; Old = "            if (opened[i]) {`r`n                (void)AwStreamsCloseReq(pipes[i]);"; New = "            if (opened[i] && dead) {`r`n                (void)AwStreamsCloseReq(pipes[i]);" },
    @{ Name = "aw-undo-reopens"; File = "rdcuclaw.c"; Old = "        } else if (dead || opened[i]) {"; New = "        } else if (dead) {" },
    @{ Name = "aw-grant-not-checked"; File = "rdcuclaw.c"; Old = "        e = RdcuClAuOpenEntry(i, info[i].StreamID, info[i].PipeHandle != NULL);"; New = "        e = RDCUCL_OK;" },
    @{ Name = "aw-read-count-ignored"; File = "rdcuclaw.c"; Old = "    if (ext.Streams != want) {"; New = "    if (ext.Streams == 0xFFFFFFFFUL) {" },
    @{ Name = "aw-opened-by-answer"; File = "rdcuclaw.c"; Old = "    *opened = (BOOLEAN)(ended && NT_SUCCESS(nt) && os.Hdr.Status == (USBD_STATUS)RDCUCL_AU_US_SUCCESS);"; New = "    *opened = (BOOLEAN)(s == RDCUCL_OK && ended && os.Hdr.Status == (USBD_STATUS)RDCUCL_AU_US_SUCCESS && FALSE);" },
    @{ Name = "aw-close-not-sent-at-close"; File = "rdcuclaw.c"; Old = "    if (p->Au.Streams != 0 && !p->Kept) {`r`n        (void)AwStreamsCloseReq(p);"; New = "    if (p->Au.Streams != 0 && !p->Kept && p == NULL) {`r`n        (void)AwStreamsCloseReq(p);" },
    @{ Name = "aw-close-not-shut"; File = "rdcuclaw.c"; Old = "        p->Au.State = RDCUCL_AU_P_SHUT;`r`n        KeReleaseSpinLock(&dev->Lock, irql);`r`n    }`r`n    return kept"; New = "        p->Au.State = RDCUCL_AU_P_OPEN;`r`n        KeReleaseSpinLock(&dev->Lock, irql);`r`n    }`r`n    return kept" },
    @{ Name = "aw-open-gate"; File = "rdcuclaw.c"; Old = "    if (AwGate(dev, AW_G_RESTORE, NULL) != RDCUCL_OK) {`r`n        return RDCUCL_E_BUSY;`r`n    }`r`n    max = AwStreamsMax"; New = "    if (AwGate(dev, AW_G_OTHER, NULL) != RDCUCL_OK) {`r`n        return RDCUCL_E_BUSY;`r`n    }`r`n    max = AwStreamsMax" },
    @{ Name = "aw-zlp-not-held"; File = "rdcuclaw.c"; Old = "p->Au.State != RDCUCL_AU_P_DRAINING && p->AckHeld) {"; New = "p->Au.State != RDCUCL_AU_P_DRAINING && p->AckHeld && s == NULL) {" },
    @{ Name = "aw-held-zlp-bytes-lost"; File = "rdcuclaw.c"; Old = "actual = s->Phase == AW_PH_ZLP ? s->DataActual : 0UL;"; New = "actual = 0UL;" },
    @{ Name = "aw-open-ungates"; File = "rdcuclaw.c"; Old = "            p->Au.State = before[i];`r`n            if (p->Acked) {"; New = "            p->Au.State = RDCUCL_AU_P_OPEN;`r`n            if (p->Acked) {" }
)

# The Bulk-Only proof's altered copies of the kernel part: each rule the proof
# reads on a Bulk-Only command's way through the adapter.
$BMutants = @(
    @{ Name = "reset-pipe-function"; File = "rdcuclaw.c"; Old = "urb.UrbHeader.Function = (USHORT)URB_FUNCTION_RESET_PIPE;"; New = "urb.UrbHeader.Function = (USHORT)URB_FUNCTION_ABORT_PIPE;" },
    @{ Name = "flags-lost"; File = "rdcuclaw.c"; Old = "u->UrbBulkOrInterruptTransfer.TransferFlags = flags;"; New = "u->UrbBulkOrInterruptTransfer.TransferFlags = flags & 0x80000000UL;" },
    @{ Name = "class-index"; File = "rdcuclaw.c"; Old = "urb.UrbControlVendorClassRequest.Index = plan.Index;"; New = "urb.UrbControlVendorClassRequest.Index = plan.Index + 1;" },
    @{ Name = "class-request"; File = "rdcuclaw.c"; Old = "urb.UrbControlVendorClassRequest.Request = plan.Request;"; New = "urb.UrbControlVendorClassRequest.Request = plan.Request ^ 1;" },
    @{ Name = "class-length"; File = "rdcuclaw.c"; Old = "urb.UrbControlVendorClassRequest.TransferBufferLength = plan.Length;"; New = "urb.UrbControlVendorClassRequest.TransferBufferLength = 0;" },
    @{ Name = "wh-timeout-cancelled"; File = "rdcuclwh.c"; Old = "    if (r == STATUS_TIMEOUT) {`r`n        return RDCUCL_WAIT_TIMED_OUT;"; New = "    if (r == STATUS_TIMEOUT) {`r`n        return RDCUCL_WAIT_CANCELLED;" },
    @{ Name = "nt-gone-lost"; File = "rdcuclau.c"; Old = "case RDCUCL_AU_NT_DEVICE_NOT_CONNECTED:"; New = "case 0xC0FFFFF3UL:" },
    @{ Name = "short-data-dropped"; File = "rdcumsco.c"; Dir = "src\basic\storage"; Old = "if (r == RDCUCL_E_STALL && !MscResetting(m)) {"; New = "if (r == RDCUCL_E_STALL && !MscResetting(m)) { moved = 0;" },
    @{ Name = "legacy-command-cap-ignored"; File = "rdcumsco.c"; Dir = "src\basic\storage"; Old = "        limit = MSC_CMD_MAX;"; New = "        limit = m->MaxXfer;" },
    # the executor case: a submission with no wake, a wake that asks no
    # Work, a Work that completes nothing, the kept sense not cleared
    @{ Name = "submit-no-wake"; File = "rdcumsco.c"; Dir = "src\basic\storage"; Old = "        m->QTail = r;`r`n    }`r`n    RdcuClWakeWork(m->Host);"; New = "        m->QTail = r;`r`n    }" },
    @{ Name = "submit-continue-empty-no-tail"; File = "rdcumsco.c"; Dir = "src\basic\storage"; Old = "            m->QTail = r;"; New = "            ;" },
    @{ Name = "submit-does-not-continue"; File = "rdcumsco.c"; Dir = "src\basic\storage"; Old = "if ((r->Flags & RDCUMS_RQ_CONTINUE_IO) != 0) {"; New = "if ((r->Flags & RDCUMS_RQ_CONTINUE_IO) == 0xFF) {" },
    @{ Name = "wake-no-work"; File = "rdcuclwh.c"; Old = "    KeAcquireSpinLock(&host->HostLock, &irql);`r`n    host->WorkWanted = TRUE;`r`n    WhWakeRelief(host);`r`n    KeReleaseSpinLock(&host->HostLock, irql);`r`n    (void)KeSetEvent(&host->Wake, IO_NO_INCREMENT, FALSE);"; New = "    KeAcquireSpinLock(&host->HostLock, &irql);`r`n    KeReleaseSpinLock(&host->HostLock, irql);`r`n    (void)KeSetEvent(&host->Wake, IO_NO_INCREMENT, FALSE);" },
    @{ Name = "work-no-complete"; File = "rdcumsco.c"; Dir = "src\basic\storage"; Old = "        UnitRun(m, r);`r`n        r->Complete(r);"; New = "        UnitRun(m, r);" },
    @{ Name = "sense-kept"; File = "rdcumsco.c"; Dir = "src\basic\storage"; Old = "            UnitData(r, s->Sense, r->Cdb[4] < 18 ? r->Cdb[4] : 18);`r`n            s->SenseValid = 0;"; New = "            UnitData(r, s->Sense, r->Cdb[4] < 18 ? r->Cdb[4] : 18);" }
)

# The MIDI front end's glue's altered copies (record 0020, section 7.4), each
# caught by tests\host\rdcumdwt.c, and the URB adapter's re-select of an
# interface the select's answer left without pipe handles (record 0050,
# section 19; question 1171), which rdcumdwt.c's first-only shapes catch.
$WMutants = @(
    @{ Name = "resume-not-posted"; Old = "s = on ? RdcuClWhPostResume(w->Host, RDCUCL_RESUME_SAME) :";
       New = "s = on ? RDCUCL_OK :"; Expected = "MIDI power: posted Resume precedes RUN on another thread" },
    @{ Name = "suspend-not-posted"; Old = "                RdcuClWhPostSuspend(w->Host);";
       New = "                RDCUCL_OK;"; Expected = "MIDI power: posted Suspend runs before posted Resume" },
    @{ Name = "power-state-updated-with-no-memory"; Old = "        if (s == RDCUCL_OK) {";
       New = "        if (s == RDCUCL_OK || s == RDCUCL_E_NOMEM) {"; Expected = "MIDI power: failed Suspend post preserves state" },
    @{ Name = "state-run-posted"; Old = "    if (s == RDCUCL_E_BUSY && ks != RDCUMD_WG_KS_RUN) {";
       New = "    if (s == RDCUCL_E_BUSY) {"; Expected = "MIDI state: reentrant RUN reports busy" },
    @{ Name = "state-busy-wrong-status"; Old = "        return STATUS_DEVICE_BUSY;";
       New = "        return STATUS_INVALID_PARAMETER;"; Expected = "MIDI state: reentrant RUN reports busy" },
    @{ Name = "state-no-memory-wrong-status"; Old = "    if (s == RDCUCL_E_NOMEM) {`r`n        return STATUS_INSUFFICIENT_RESOURCES;";
       New = "    if (s == RDCUCL_E_NOMEM) {`r`n        return STATUS_INVALID_PARAMETER;"; Expected = "MIDI state: no memory leaves the old transfer in flight" },
    @{ Name = "state-not-posted"; Old = "        s = RdcuClWhPost(w->Host, WgSetState, &a, sizeof(a));";
       New = "        s = RDCUCL_OK;"; Expected = "MIDI state: posted drain runs before the next RUN" },
    @{ Name = "acquire-not-posted"; Old = "    if (s == RDCUCL_E_BUSY && ks != RDCUMD_WG_KS_RUN) {";
       New = "    if (s == RDCUCL_E_BUSY && ks != RDCUMD_WG_KS_RUN && ks != RDCUMD_WG_KS_ACQUIRE) {";
       Expected = "MIDI state: busy non-RUN state is accepted for posting" },
    @{ Name = "wg-stall-at-start"; Old = "    s = RdcuClWhStart(host, lower, NULL, RDCUCL_WH_IF_MATCH);"; New = "    if (vmm) RdcuClWhUseStallWaits(host);`r`n    s = RdcuClWhStart(host, lower, NULL, RDCUCL_WH_IF_MATCH);" },
    @{ Name = "wg-state-direct"; Old = "    s = RdcuClWhCall(w->Host, WgSetState, &a);"; New = "    WgSetState(w->Inst, &a);`r`n    s = RDCUCL_OK;" },
    @{ Name = "wg-stop-nowait"; Old = "    if (wait) {`r`n        RdcuClAwWaitSignal(&w->Idle);"; New = "    if (wait && w->Users == 0xFFFFFFFFUL) {`r`n        RdcuClAwWaitSignal(&w->Idle);" },
    @{ Name = "wg-gone-write-kept"; Old = "    if (s == RDCUCL_E_GONE) {`r`n        *used = size;"; New = "    if (s == RDCUCL_E_GONE) {`r`n        *used = 0;" },
    @{ Name = "wg-closed-write-kept"; Old = "        /* gone: the bytes dropped, so that a client can drain and close */`r`n        *used = size;"; New = "        /* gone: the bytes dropped, so that a client can drain and close */`r`n        *used = 0;" },
    @{ Name = "wg-acquire-as-stop"; Old = "ks == RDCUMD_WG_KS_STOP ? RDCUMD_STOP : RDCUMD_PAUSE;"; New = "ks == RDCUMD_WG_KS_PAUSE ? RDCUMD_PAUSE : RDCUMD_STOP;" },
    @{ Name = "wg-gone-run-taken"; Old = "    if (s == RDCUCL_E_GONE || s == RDCUCL_E_CANCELLED) {`r`n        return ks == RDCUMD_WG_KS_RUN ? STATUS_DEVICE_NOT_READY : STATUS_SUCCESS;"; New = "    if (s == RDCUCL_E_GONE || s == RDCUCL_E_CANCELLED) {`r`n        return STATUS_SUCCESS;" },
    @{ Name = "wg-closed-run-taken"; Old = "    if (!WgEnter(w)) {`r`n        return ks == RDCUMD_WG_KS_RUN ? STATUS_DEVICE_NOT_READY : STATUS_SUCCESS;"; New = "    if (!WgEnter(w)) {`r`n        return STATUS_SUCCESS;" },
    @{ Name = "wg-power-direct";
       Old = "            RdcuClWhSuspend(w->Host, NULL);";
       New = "            (RdcuMdClass.Suspend(w->Inst), RDCUCL_OK);";
       Expected = "D3: on the executor" },
    @{ Name = "wg-resume-lost";
       Old = "        s = on ? RdcuClWhResume(w->Host, RDCUCL_RESUME_SAME) :";
       New = "        s = on ? RDCUCL_OK :";
       Expected = "D0: the engine's Resume, the IN transfers kept again" },
    @{ Name = "wg-leave-silent"; Old = "        (void)KeSetEvent(&w->Idle, IO_NO_INCREMENT, FALSE);"; New = "        (void)0;" },
    @{ Name = "wg-read-closed"; Old = "        return STATUS_SUCCESS;`r`n    }`r`n    s = RdcuMdRead"; New = "        *used = 1;`r`n        return STATUS_SUCCESS;`r`n    }`r`n    s = RdcuMdRead" },
    @{ Name = "wg-name-unbounded"; Old = "    name[31] = 0;"; New = "    name[31] = 0x41;" },
    @{ Name = "wg-unbind-nowait"; Old = "        RdcuClAwWaitSignal(&w->Unbound);"; New = "        (void)0;" },
    @{ Name = "wg-stop-single-wait"; Old = "        RdcuClAwWaitSignal(&w->Idle);"; New = "        (void)KeWaitForSingleObject(&w->Idle, Executive, KernelMode, FALSE, NULL);"; Expected = "early MIDI gate wait: shutdown waits for the user to leave" },
    @{ Name = "wg-unbind-single-wait"; Old = "        RdcuClAwWaitSignal(&w->Unbound);"; New = "        (void)KeWaitForSingleObject(&w->Unbound, Executive, KernelMode, FALSE, NULL);"; Expected = "early MIDI gate wait: unbind waits for notifications to be removed" },
    @{ Name = "wg-interface-0"; Old = "    s = RdcuClWhStart(host, lower, NULL, RDCUCL_WH_IF_MATCH);"; New = "    s = RdcuClWhStart(host, lower, NULL, 0);" },
    @{ Name = "wg-interface-1"; Old = "    s = RdcuClWhStart(host, lower, NULL, RDCUCL_WH_IF_MATCH);"; New = "    s = RdcuClWhStart(host, lower, NULL, 1);" },
    @{ Name = "aw-unfilled-not-reselected"; File = "rdcuclaw.c"; Old = "if (counts[i] != 0 && AwUnfilled(&dev->If[i], counts[i])) {"; New = "if (counts[i] != 0 && AwUnfilled(&dev->If[i], counts[i]) && counts[i] == 0) {" }
)

function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # The test with the unit, or a copy of it in its place; the image or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$With = "", [string]$First = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcuclwt.exe"
    $log = Join-Path $Dir "rdcuclwt.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($Test)
    if ($With -ne "") { $srcs += $With } else { $srcs += $Unit }
    # a copy of the header in $First is found before the one in src\adapt
    $incs = @($Adapt, $Inc)
    if ($First -ne "") { $incs = @($First) + $incs }
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
    }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-One {
    param([string]$Exe)
    $text = @(Invoke-Quiet { Invoke-SuiteTestImage $Exe 2>&1 | ForEach-Object { "$_" } })
    return @{ Code = $LASTEXITCODE; Text = $text }
}

function Run-Leg {
    param([string]$Name, [string]$Tool, [string[]]$Opt)
    $exe = Build-One (Join-Path $Out $Name) $Tool $Opt
    if ($exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $r = Run-One $exe
    $fails = @($r.Text | Where-Object { $_ -match "^FAIL: " })
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($f in $fails) { Write-Host "   $f" }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match ", 0 failures$")
}

function Build-K {
    # The kernel part's test over the test's kernel, the units from src\adapt
    # or, where $From holds a copy of one, that copy; the image or "". With
    # -Bulk, the Bulk-Only proof (rdcumsbw.c, which includes rdcuclwx.c) with
    # the storage core's units beside them; with -Midi, the MIDI front end's
    # glue test (rdcumdwt.c, which includes rdcuclwx.c) with the glue and the
    # MIDI engine beside them.
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$From = "", [switch]$Bulk, [switch]$Midi, [switch]$IsoTrace, [switch]$Heartbeat, [switch]$Perf)
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $name = if ($Bulk) { "rdcumsbw" } elseif ($Midi) { "rdcumdwt" } else { "rdcuclwx" }
    $exe = Join-Path $Dir "$name.exe"
    $log = Join-Path $Dir "$name.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($KTest)
    if ($Bulk) { $srcs = @($BTest) }
    if ($Midi) { $srcs = @($WTest) }
    foreach ($u in $KUnits) {
        if (-not $Bulk -and -not $Midi -and $u -eq "rdcuclaw.c") { continue }
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $Adapt $u) }
    }
    if ($Bulk) {
        foreach ($x in $BExtra) {
            $leaf = Split-Path -Leaf $x
            if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $leaf))) { $srcs += (Join-Path $From $leaf) } else { $srcs += $x }
        }
    }
    if ($Midi) {
        foreach ($x in $WExtra) {
            $leaf = Split-Path -Leaf $x
            if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $leaf))) { $srcs += (Join-Path $From $leaf) } else { $srcs += $x }
        }
    }
    # the test's kernel before any kit's
    $incs = @($KFake, $Adapt, $Inc, (Join-Path $Root "src\common"))
    if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From "rdcuclck.h"))) { $incs = @($From) + $incs }
    if (-not $Bulk -and -not $Midi) {
        # Include the adapter in the fixture so it can isolate overlapping
        # guards. The altered copy still takes precedence in that include.
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From "rdcuclaw.c"))) {
            $incs = @($From) + $incs
        }
        $Opt += $(if ($Tool -eq "ow") { "-dRDCU_TEST_AW_INLINE" } else { "/DRDCU_TEST_AW_INLINE" })
        if (-not ($Opt -match "RDCU_AW_INLINE_RETIRE=")) {
            $Opt += $(if ($Tool -eq "ow") { "-dRDCU_AW_INLINE_RETIRE=1" } else { "/DRDCU_AW_INLINE_RETIRE=1" })
        }
        $srcs += $UasUnits + @(Join-Path $CdromDir "rdcuomc.c")
        $incs += @($UasDir, $CdromDir)
        $Opt += $(if ($Tool -eq "ow") { "-dRDCU_TEST_UAS" } else { "/DRDCU_TEST_UAS" })
    }
    if ($Bulk) { $incs += $BInc }
    if ($Midi) { $incs += $MidiDir }
    if ($Heartbeat) {
        $Opt += @("/DRDCU_IOS_INSTRUMENT", "/DRDCUCL_LOG_E9", "/DRDCU_IOTR_HOST_TEST")
    }
    if ($Perf) {
        $Opt += $(if ($Tool -eq "ow") { @("-dRDCU_IOS_INSTRUMENT", "-dRDCU_IOS_PERF", "-dRDCU_IOT_PERF_TEST") }
                  else { @("/DRDCU_IOS_PERF", "/DRDCU_IOT_PERF_TEST") })
        if ($Tool -ne "ow" -and -not $Heartbeat) { $Opt += "/DRDCU_IOS_INSTRUMENT" }
    }
    if ($Heartbeat -or $Perf) {
        $srcs += Join-Path $Root "src\common\rdcuclut.c"
    }
    # the storage core and the MIDI engine are held to /W3 /WX, as their images are built (build-msfe.ps1,
    # build-midi.ps1); the rest to /W4
    $warn = if ($Bulk -or $Midi) { "/W3" } else { "/W4" }
    if ($Bulk -and $Tool -eq "ow") {
        $srcs += $BFw
    } elseif ($Bulk) {
        $fwObj = Join-Path $Dir "rdcuclfw.obj"
        $fwOpt = @($Opt | Where-Object { $_ -ne "/Za" })
        $code = Invoke-Quiet { Invoke-HostBuildTool "cl.exe" (@("/nologo", "/W3", "/WX") + $fwOpt + @("/c", "/Fo$fwObj", $BFw)) (Join-Path $Dir "rdcuclfw.build.log") *> (Join-Path $Dir "rdcuclfw.build.log"); if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault (Join-Path $Dir "rdcuclfw.build.log"))) { Write-Host ("{0}: compiler fault ({1}), built once more" -f (Join-Path $Dir "rdcuclfw.build.log"), (Get-CompilerFault (Join-Path $Dir "rdcuclfw.build.log"))); Invoke-HostBuildTool "cl.exe" (@("/nologo", "/W3", "/WX") + $fwOpt + @("/c", "/Fo$fwObj", $BFw)) (Join-Path $Dir "rdcuclfw.build.log") *> (Join-Path $Dir "rdcuclfw.build.log") }; $LASTEXITCODE }
        if ($code -ne 0 -or -not (Test-Path -LiteralPath $fwObj) -or
            (Select-String -LiteralPath (Join-Path $Dir "rdcuclfw.build.log") -Pattern "warning|Warning!" -Quiet)) {
            Get-Content -LiteralPath (Join-Path $Dir "rdcuclfw.build.log") | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
            return ""
        }
        $srcs += $fwObj
    }
    if ($IsoTrace) {
        # Build the WDM host without its trace sink so calls from the
        # adapter resolve to the test's function.
        $hostSource = Join-Path $Adapt "rdcuclwh.c"
        $hostObj = Join-Path $Dir "rdcuclwh.obj"
        $hostLog = Join-Path $Dir "rdcuclwh.build.log"
        $hostArgs = @("/nologo", $warn, "/WX") + $Opt + @($incs | ForEach-Object { "/I$_" }) +
            @("/c", "/Fo$hostObj", $hostSource)
        $code = Invoke-Quiet { Invoke-HostTestCl $exe @hostArgs *> $hostLog; $LASTEXITCODE }
        if ($code -ne 0 -and (Test-CompilerFault $hostLog)) {
            $code = Invoke-Quiet { Invoke-HostTestCl $exe @hostArgs *> $hostLog; $LASTEXITCODE }
        }
        if ($code -ne 0 -or -not (Test-Path -LiteralPath $hostObj) -or
            (Select-String -LiteralPath $hostLog -Pattern "warning|Warning!" -Quiet)) {
            Get-Content -LiteralPath $hostLog | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
            return ""
        }
        $srcs = @($srcs | Where-Object { $_ -ne $hostSource }) + $hostObj
        $Opt += "/DRDCUAU_START_TRACE"
    }
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo $warn /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo $warn /WX @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
    }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-KLeg {
    param([string]$Name, [string]$Tool, [string[]]$Opt, [switch]$IsoTrace, [switch]$Heartbeat, [switch]$Perf)
    $exe = Build-K (Join-Path $Out $Name) $Tool $Opt -IsoTrace:$IsoTrace -Heartbeat:$Heartbeat -Perf:$Perf
    if ($exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $r = Run-One $exe
    $fails = @($r.Text | Where-Object { $_ -match "^(FAIL|FATAL)" })
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($f in $fails) { Write-Host "   $f" }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match "^rdcuclwx: \d+ checks, 0 failures$")
}

function Run-BLeg {
    param([string]$Name, [string]$Tool, [string[]]$Opt)
    $exe = Build-K (Join-Path $Out $Name) $Tool $Opt -Bulk
    if ($exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $r = Run-One $exe
    $fails = @($r.Text | Where-Object { $_ -match "^(FAIL|FATAL)" })
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($f in $fails) { Write-Host "   $f" }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match "^rdcumsbw: \d+ checks, 0 failures$")
}

function Run-WLeg {
    param([string]$Name, [string]$Tool, [string[]]$Opt)
    $exe = Build-K (Join-Path $Out $Name) $Tool $Opt -Midi
    if ($exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $r = Run-One $exe
    $fails = @($r.Text | Where-Object { $_ -match "^(FAIL|FATAL)" })
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($f in $fails) { Write-Host "   $f" }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match "^rdcumdwt: \d+ checks, 0 failures$")
}

function Test-TickClockMask {
    param([string]$Text)
    $body = [regex]::Match($Text, '(?s)\r\nULONG RdcuClClockMs\(void\)\r\n\{(.*?)\r\n\}')
    $code = [regex]::Replace($body.Groups[1].Value, '(?s)/\*.*?\*/', '')
    $save = '\s*#ifndef URBWDM_WDM_H\s+_asm \{\s*pushfd\s+pop eax\s+cli\s+mov flags, eax\s*\}\s*#endif'
    $sample = '\s*high = RdcuClTickHigh\(&tickState, &low\);'
    $lowOnly = '(?m)^#define RDCUCL_TICK_LOW\(\) \(\*\*\(volatile ULONG \*\*\)&KeTickCount\)\r?$'
    $restore = '\s*#ifndef URBWDM_WDM_H\s+_asm \{\s*push flags\s+popfd\s*\}\s*#endif'
    return ($body.Success -and $Text -cmatch $lowOnly -and $code -cmatch ('#if defined\(_M_IX86\)' + $save + $sample + $restore + '\s*return RdcuClTickMs\(low, high, f\);\s*#else'))
}

function Test-InlineRetireDefault {
    param([string]$Text)
    return ($Text -cmatch '(?m)^#ifndef RDCU_AW_INLINE_RETIRE\s+#define RDCU_AW_INLINE_RETIRE 0\s+#endif\r?$')
}

function Test-UasBuildOptIn {
    param([string]$Text)
    $tokens = $errors = $null
    $ast = [System.Management.Automation.Language.Parser]::ParseInput($Text, [ref]$tokens, [ref]$errors)
    if ($errors.Count -ne 0) { return $false }

    $switches = @{
        "RDCU_AW_INLINE_RETIRE=1" = 'InlineRetire'
        "RDCU_IV_DIRECT=1" = 'DirectRequest'
        "RDCU_IV_DIRECT=2" = 'DirectRaise'
    }
    $flags = $ast.FindAll({
        param($node)
        ($node -is [System.Management.Automation.Language.StringConstantExpressionAst] -or
         $node -is [System.Management.Automation.Language.ExpandableStringExpressionAst]) -and
            $node.Value -match 'RDCU_(AW_INLINE_RETIRE|IV_DIRECT)='
    }, $true)
    $seen = @{}
    foreach ($flag in $flags) {
        if ($flag.Value -cnotmatch '^/D(RDCU_AW_INLINE_RETIRE=1|RDCU_IV_DIRECT=[12])$') { return $false }
        $define = $Matches[1]
        $assignment = $flag.Parent.Parent
        if ($assignment -isnot [System.Management.Automation.Language.AssignmentStatementAst] -or
            $assignment.Operator -ne 'PlusEquals') { return $false }
        $block = $assignment.Parent
        $branch = $block.Parent
        if ($branch -isnot [System.Management.Automation.Language.IfStatementAst] -or
            $branch.Clauses[0].Item2 -ne $block -or
            $branch.Clauses[0].Item1.Extent.Text -cne ('$' + $switches[$define])) { return $false }
        $seen[$define] = $true
    }
    return ($seen.Count -eq $switches.Count)
}

$bad = $false
if ($Compiler -contains "msvc6") {
    $whText = [System.IO.File]::ReadAllText((Join-Path $Adapt "rdcuclwh.c"))
    if (Test-TickClockMask $whText) {
        Write-Host "x86 tick clock: interrupts masked during the sample and carry, flags restored"
    } else {
        Write-Host "x86 tick clock: SOURCE CHECK FAILED"
        $bad = $true
    }
    # The source annotation is part of the lock contract at both sites.
    $turnAnnotation = '(?m)^/\* At DISPATCH_LEVEL with HostLock held\. \*/\r?\nstatic void WhTakeTurn\('
    if ($whText -cnotmatch $turnAnnotation) {
        Write-Host "WhTakeTurn IRQL annotation: SOURCE CHECK FAILED"
        $bad = $true
    } else {
        Write-Host "WhTakeTurn IRQL annotation: source check passed"
    }
    $awHeader = [System.IO.File]::ReadAllText((Join-Path $Adapt "rdcuclaw.h"))
    $uasBuild = [System.IO.File]::ReadAllText((Join-Path $PSScriptRoot "build-uasfe.ps1"))
    if (-not (Test-InlineRetireDefault $awHeader) -or -not (Test-UasBuildOptIn $uasBuild)) {
        Write-Host "UAS build defaults: SOURCE CHECK FAILED"
        $bad = $true
    }
    if (-not $NoMutants -and -not $bad) {
        $altered = $awHeader.Replace("#define RDCU_AW_INLINE_RETIRE 0", "#define RDCU_AW_INLINE_RETIRE 1")
        if ($altered -ceq $awHeader -or (Test-InlineRetireDefault $altered)) {
            Write-Host "altered copy inline-retire-default-on: NOT CAUGHT"
            $bad = $true
        } else {
            Write-Host "altered copy inline-retire-default-on: caught"
        }
        foreach ($define in @("RDCU_AW_INLINE_RETIRE=1", "RDCU_IV_DIRECT=1", "RDCU_IV_DIRECT=2")) {
            $at = $uasBuild.IndexOf("/D$define", [System.StringComparison]::Ordinal)
            $after = $uasBuild.IndexOf("`n", $at) + 1
            $altered = $uasBuild.Insert($after, ('    $cf86 += "/D' + $define + '"' + "`r`n"))
            if (Test-UasBuildOptIn $altered) {
                Write-Host ("altered copy unconditional {0}: NOT CAUGHT" -f $define)
                $bad = $true
            } else {
                Write-Host ("altered copy unconditional {0}: caught" -f $define)
            }
        }
    }
    # PortCls is outside the fake kernel. Check the WDM calls into the tested
    # wait and glue-stop paths as well as running the host fixtures below.
    $MidiWdm = Get-Content -Raw -LiteralPath (Join-Path $MidiDir "rdcumdwd.cpp")
    $AudioWdm = Get-Content -Raw -LiteralPath (Join-Path $Root "src/class/audio/rdcuauwd.cpp")
    $MidiReopen = [regex]::Match($MidiWdm, '(?s)STDMETHODIMP NewStream\(.*?STATUS_DEVICE_BUSY;').Value
    if ($MidiReopen -notmatch 'if \(vmm && KeGetCurrentIrql\(\) == PASSIVE_LEVEL\)\s*\{[^}]*MdWaitClosing\(slot, Stream::Closing\);' -or
        $MidiReopen -match 'KeQueryInterruptTime|KeDelayExecutionThread' -or
        $MidiWdm -notmatch '(?s)NTSTATUS RdcuMdWdRemove9x\(.*?shutdown\(fdo\);\s*if \(!files\).*?PcRequestNewPowerState' -or
        $MidiWdm -notmatch 'ShutdownForRemove, FinishPortRemove\);' -or
        $AudioWdm -notmatch 'ShutdownForRemove, FinishPortRemove\);') {
        Write-Host "WDM VMM reopen or removal no longer uses the tested path"
        $bad = $true
    }
}
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    if ($Compiler -contains "msvc6") {
        $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
        $env:INCLUDE = "$m\VC98\INCLUDE"
        $env:LIB = "$m\VC98\LIB"
        $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") }, @{ Name = "msvc6-cpp"; Opt = @("/MD", "/TP", "/O2") })
        foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }
        $klegs = @(@{ Name = "k-msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "k-msvc6-o2"; Opt = @("/MD", "/Za", "/O2") })
        foreach ($l in $klegs) { if (-not (Run-KLeg $l.Name "cl" $l.Opt)) { $bad = $true } }
        if (-not (Run-KLeg "k-msvc6-inline-off" "cl" @("/MD", "/Za", "/Od", "/DRDCU_AW_INLINE_RETIRE=0"))) { $bad = $true }
        if (-not (Run-KLeg "k-msvc6-iso-trace" "cl" @("/MD", "/Za", "/Od") -IsoTrace)) { $bad = $true }
        if (-not (Run-KLeg "k-msvc6-heartbeat" "cl" @("/MD", "/Za", "/Od") -Heartbeat)) { $bad = $true }
        if (-not (Run-KLeg "k-msvc6-ticks" "cl" @("/MD", "/Za", "/Od", "/DRDCU_CLOCK_TICKS"))) { $bad = $true }
        if (-not (Run-KLeg "k-msvc6-perf" "cl" @("/MD", "/Za", "/Od") -Perf)) { $bad = $true }
        if (-not (Run-KLeg "k-msvc6-perf-inline-off" "cl" @("/MD", "/Za", "/Od", "/DRDCU_AW_INLINE_RETIRE=0") -Perf)) { $bad = $true }
        if (-not (Run-KLeg "k-msvc6-perf-loge9" "cl" @("/MD", "/Za", "/Od") -Perf -Heartbeat)) { $bad = $true }
        $blegs = @(@{ Name = "b-msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "b-msvc6-o2"; Opt = @("/MD", "/Za", "/O2") })
        foreach ($l in $blegs) { if (-not (Run-BLeg $l.Name "cl" $l.Opt)) { $bad = $true } }
        $wlegs = @(@{ Name = "w-msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "w-msvc6-o2"; Opt = @("/MD", "/Za", "/O2") })
        foreach ($l in $wlegs) { if (-not (Run-WLeg $l.Name "cl" $l.Opt)) { $bad = $true } }

        if (-not $NoMutants -and -not $bad) {
            $ctext = [System.IO.File]::ReadAllText($Unit)
            $htext = [System.IO.File]::ReadAllText((Join-Path $Adapt "rdcuclau.h"))
            # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
            $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
                param($mu)
                $isH = $mu.ContainsKey("File") -and $mu.File -eq "h"
                $text = if ($isH) { $htext } else { $ctext }
                $fname = if ($isH) { "rdcuclau.h" } else { "rdcuclau.c" }
                $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
                if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $fname"; return "not applied" }
                if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $fname more than once"; return "not applied" }
                $dir = Join-Path $Out ("mutant-" + $mu.Name)
                New-Item -ItemType Directory -Force -Path $dir | Out-Null
                $altered = $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length)
                $copy = Join-Path $dir "rdcuclau.c"
                $first = ""
                if ($isH) {
                    [System.IO.File]::WriteAllText((Join-Path $dir "rdcuclau.h"), $altered, (New-Object System.Text.ASCIIEncoding))
                    [System.IO.File]::WriteAllText($copy, $ctext, (New-Object System.Text.ASCIIEncoding))
                    $first = $dir
                } else {
                    [System.IO.File]::WriteAllText($copy, $altered, (New-Object System.Text.ASCIIEncoding))
                }
                $exe = Build-One $dir "cl" @("/MD", "/Za", "/Od") $copy $first
                if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
                $r = Run-One $exe
                # Caught by a failed check, or by a fault (an exit code below 0).
                $said = @($r.Text | Where-Object { $_ -match "^FAIL: " })
                if ($r.Code -ge 0 -and ($r.Code -eq 0 -or $said.Count -eq 0)) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
                return "caught"
            }
            $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
            if ($caught -ne $Mutants.Count) { $bad = $true }
            Write-Host "altered copies: $caught of $($Mutants.Count) caught"
            # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
            $verdicts = Invoke-AlteredCopies -Items $KMutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar-k") -Body {
                param($mu)
                $sourceDir = if ($mu.File -eq "rdcuiprf.h") { Join-Path $Root "src/common" } else { $Adapt }
                $text = [System.IO.File]::ReadAllText((Join-Path $sourceDir $mu.File))
                $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
                if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
                if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
                $dir = Join-Path $Out ("kmutant-" + $mu.Name)
                New-Item -ItemType Directory -Force -Path $dir | Out-Null
                $altered = $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length)
                if ($mu.ContainsKey("Drop")) {
                    $drop = $mu.Drop
                    $end = $altered.IndexOf($drop, $at, [System.StringComparison]::Ordinal)
                    if ($end -lt 0) { Write-Host "altered copy $($mu.Name): unlock not found"; return "not applied" }
                    $altered = $altered.Remove($end, $drop.IndexOf("`n") + 1)
                }
                if ($mu.ContainsKey("Setup")) {
                    $setup = $mu.Setup
                    $at = $altered.IndexOf($setup.Old, [System.StringComparison]::Ordinal)
                    if ($at -lt 0 -or $altered.IndexOf($setup.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) {
                        Write-Host "altered copy $($mu.Name): expected one setup fragment in $($mu.File)"
                        return "not applied"
                    }
                    $altered = $altered.Substring(0, $at) + $setup.New + $altered.Substring($at + $setup.Old.Length)
                }
                [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $altered, (New-Object System.Text.ASCIIEncoding))
                if ($mu.ContainsKey("Source")) {
                    if (Test-TickClockMask $altered) {
                        Write-Host "altered copy $($mu.Name): NOT CAUGHT by the source check"
                        return "not caught"
                    }
                    Write-Host "altered copy $($mu.Name): caught by the source check"
                    return "caught"
                }
                if ($mu.File -eq "rdcuipwd.h" -or $mu.File -eq "rdcuiprf.h") {
                    Copy-Item -LiteralPath (Join-Path $Adapt "rdcuclwh.c") -Destination $dir
                }
                if ($mu.File -eq "rdcuiprf.h") {
                    Copy-Item -LiteralPath (Join-Path $Adapt "rdcuipwd.h") -Destination $dir
                }
                $opts = @("/MD", "/Za", "/Od")
                if ($mu.ContainsKey("Tick")) { $opts += "/DRDCU_CLOCK_TICKS" }
                $exe = Build-K $dir "cl" $opts $dir -Heartbeat:($mu.ContainsKey("Heartbeat")) -Perf:($mu.ContainsKey("Perf"))
                if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
                $r = Run-One $exe
                if ($mu.ContainsKey("Expected")) {
                    $failed = $r.Text | Where-Object { $_ -clike "FAIL line *: $($mu.Expected)" } | Select-Object -First 1
                    if ($r.Code -eq 0 -or -not $failed) {
                        Write-Host "altered copy $($mu.Name): NOT CAUGHT BY THE EXPECTED CHECK"
                        return "not caught"
                    }
                    Write-Host "altered copy $($mu.Name): caught ($failed)"
                }
                # caught by a failed check, a fatal stop or a fault: any exit but 0
                if ($mu.ContainsKey("Show") -and $r.Code -ne 0) {
                    Write-Host "altered copy $($mu.Name): exit $($r.Code)"
                    $r.Text | Where-Object { $_ -match "^(FAIL|rdcuclwx:)" } | ForEach-Object { Write-Host $_ }
                }
                if ($r.Code -eq 0) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
                return "caught"
            }
            $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
            if ($caught -ne $KMutants.Count) { $bad = $true }
            Write-Host "kernel part's altered copies: $caught of $($KMutants.Count) caught"
            # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
            $verdicts = Invoke-AlteredCopies -Items $BMutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar-b") -Body {
                param($mu)
                $from = if ($mu.ContainsKey("Dir")) { Join-Path $Root $mu.Dir } else { $Adapt }
                $text = [System.IO.File]::ReadAllText((Join-Path $from $mu.File))
                $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
                if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
                if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
                $dir = Join-Path $Out ("bmutant-" + $mu.Name)
                New-Item -ItemType Directory -Force -Path $dir | Out-Null
                [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
                $exe = Build-K $dir "cl" @("/MD", "/Za", "/Od") $dir -Bulk
                if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
                $r = Run-One $exe
                # caught by the proof itself: a failed check or a fatal stop after the line it prints when
                # the adapter's own checks are over, or its part of the run begun and never ended
                $at2 = [Array]::IndexOf(@($r.Text), "-- the Bulk-Only proof --")
                $mine = if ($at2 -ge 0) { @($r.Text[($at2 + 1)..($r.Text.Count - 1)]) } else { @() }
                $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
                $ended = $last -match "^rdcumsbw: \d+ checks, \d+ failures$"
                $failed = @($mine | Where-Object { $_ -match "^(FAIL|FATAL)" }).Count -gt 0
                if ($at2 -ge 0 -and ($failed -or -not $ended)) { return "caught" }
                Write-Host "altered copy $($mu.Name): NOT CAUGHT BY THE PROOF"
                return "not caught"
            }
            $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
            if ($caught -ne $BMutants.Count) { $bad = $true }
            Write-Host "Bulk-Only proof's altered copies: $caught of $($BMutants.Count) caught"
            $wtext = [System.IO.File]::ReadAllText((Join-Path $MidiDir "rdcumdwg.c"))
            $watext = [System.IO.File]::ReadAllText((Join-Path $Adapt "rdcuclaw.c"))
            # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
            $verdicts = Invoke-AlteredCopies -Items $WMutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar-w") -Body {
                param($mu)
                $file = if ($mu.ContainsKey("File")) { $mu.File } else { "rdcumdwg.c" }
                $text = if ($file -eq "rdcumdwg.c") { $wtext } else { $watext }
                $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
                if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $file"; return "not applied" }
                if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $file more than once"; return "not applied" }
                $dir = Join-Path $Out ("wmutant-" + $mu.Name)
                New-Item -ItemType Directory -Force -Path $dir | Out-Null
                [System.IO.File]::WriteAllText((Join-Path $dir $file), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
                $exe = Build-K $dir "cl" @("/MD", "/Za", "/Od") $dir -Midi
                if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
                $r = Run-One $exe
                # caught by the glue's own cases: a failed check or a fatal stop after the line it prints
                # when the cases of rdcuclwx.c are over
                $at2 = [Array]::IndexOf(@($r.Text), "-- the MIDI front end's glue --")
                $mine = if ($at2 -ge 0) { @($r.Text[($at2 + 1)..($r.Text.Count - 1)]) } else { @() }
                if ($mu.ContainsKey("Expected")) {
                    $failed = $mine | Where-Object { $_ -clike "FAIL line *: $($mu.Expected)" } | Select-Object -First 1
                    if ($r.Code -ne 0 -and $failed) {
                        Write-Host "altered copy $($mu.Name): $failed"
                        return "caught"
                    }
                } elseif ($at2 -ge 0 -and $r.Code -ne 0 -and @($mine | Where-Object { $_ -match "^(FAIL|FATAL)" }).Count -gt 0) {
                    return "caught"
                }
                Write-Host "altered copy $($mu.Name): NOT CAUGHT BY THE GLUE'S CASES"
                return "not caught"
            }
            $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
            if ($caught -ne $WMutants.Count) { $bad = $true }
            Write-Host "MIDI front end glue's altered copies: $caught of $($WMutants.Count) caught"
        }
    }

    if ($Compiler -contains "ow") {
        if (-not $env:WATCOM) {
            Write-Host "ow: NOT RUN (WATCOM)"
        } else {
            $bin = Join-Path $env:WATCOM "binnt64"
            if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
            $env:PATH = "$bin;$($env:WATCOM)\binw;$($oldEnv['PATH'])"
            $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
            $env:LIB = $null
            if (-not (Run-Leg "ow" "ow" @("-ox"))) { $bad = $true }
            if (-not (Run-KLeg "k-ow" "ow" @("-ox"))) { $bad = $true }
            if (-not (Run-KLeg "k-ow-perf" "ow" @("-ox") -Perf)) { $bad = $true }
            if (-not (Run-BLeg "b-ow" "ow" @("-ox"))) { $bad = $true }
            if (-not (Run-WLeg "w-ow" "ow" @("-ox"))) { $bad = $true }
        }
    }

    if ($Compiler -contains "wdk71-amd64") {
        $w = $env:RDCU_WDK71
        if (-not (Test-Path -LiteralPath "$w\bin\x86\amd64\cl.exe")) {
            Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
        } else {
            $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
            $env:INCLUDE = "$w\inc\crt;$w\inc\api"
            $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
            if (-not (Run-Leg "wdk71-amd64" "cl" @("/MT", "/O2"))) { $bad = $true }
            if (-not (Run-KLeg "k-wdk71-amd64" "cl" @("/MT", "/O2"))) { $bad = $true }
            if (-not (Run-KLeg "k-wdk71-amd64-ticks" "cl" @("/MT", "/O2", "/DRDCU_CLOCK_TICKS"))) { $bad = $true }
            if (-not (Run-BLeg "b-wdk71-amd64" "cl" @("/MT", "/O2"))) { $bad = $true }
            if (-not (Run-WLeg "w-wdk71-amd64" "cl" @("/MT", "/O2"))) { $bad = $true }
        }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}

if ($bad) { exit 1 }
exit 0
