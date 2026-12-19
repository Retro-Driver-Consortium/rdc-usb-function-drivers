# test-srnt.ps1 - the host tests of the serial front end and its upper sides
# on Windows NT 3.1 to 4.0 and on Windows 95, 98 and ME (design record 0038,
# sections 7 and 10; questions 716 and 734): tests\host\rdcusrtn.c, the NT
# side's part with no system header (src\class\serial\rdcusrnp.c) with the
# core's pure part (rdcusrac.c); tests\host\rdcusrvt.c, the VCOMM side's
# part with no system header (rdcusrvp.c) with rdcusrac.c, over a VMM,
# VCOMM and serial core of the test's; and tests\host\rdcusrwt.c, the front
# end (rdcusrwd.c), the NT side's WDM part (rdcusrnt.c) and the VCOMM
# side's (rdcusrvw.c) with those parts, and src\common\rdcuclut.c, over the
# test's small kernel (tests\host\srntk) with a WDM host, a platform answer
# and a serial core of the test's. Built with MSVC 6.0 (x86: /W4 /WX, as C
# with /Za, unoptimized and with /O2) and with Open Watcom 2's wcl386; run on
# the build host; then the altered copies, each of which must fail. No
# amd64 leg: both sides are x86 alone (questions 708 and 728). The VCOMM
# side's int 20h part (rdcusrvx.c) is not built here: scripts\build-srfe.ps1
# compiles it with its checks against vcomm.h.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-srnt.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# Every test is built at every run. Exit 0 when each test built with no warning
# and passed and every altered copy was caught; 1 otherwise. Without WATCOM
# that leg is not run and the run says so.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [string]$Out = "",
    [int]$AlterJobs = 0,
    [hashtable[]]$MutantRecipes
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
if ($Out -eq "") { $Out = Join-Path $Root "out\srnt-test" }
$Out = Resolve-HostTestOut $Out
$Serial = Join-Path $Root "src\class\serial"
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Inc = Join-Path $Root "src\include"
$KFake = Join-Path $Root "tests\host\srntk"
$Units = @{ "rdcusrnp.c" = $Serial; "rdcusrac.c" = $Serial; "rdcusrwd.c" = $Serial; "rdcusrnt.c" = $Serial; "rdcuclut.c" = $Common;
           "rdcusrvp.c" = $Serial; "rdcusrpd.c" = $Serial; "rdcusrvw.c" = $Serial }
$Tests = @(
    @{ Name = "rdcusrtn"; Src = (Join-Path $Root "tests\host\rdcusrtn.c"); Units = @("rdcusrnp.c", "rdcusrac.c") },
    @{ Name = "rdcusrvt"; Src = (Join-Path $Root "tests\host\rdcusrvt.c"); Units = @("rdcusrvp.c", "rdcusrac.c", "rdcusrpd.c") },
    @{ Name = "rdcusrwt"; Src = (Join-Path $Root "tests\host\rdcusrwt.c"); Units = @("rdcusrwd.c", "rdcusrnt.c", "rdcusrnp.c", "rdcusrac.c", "rdcuclut.c", "rdcusrvw.c", "rdcusrvp.c") }
)

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-srnt.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-srnt.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: a name, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "image-scan-bypassed"; File = "rdcusrvp.c";
       Old = "for (; page && first - page < VP_IMAGE_SCAN_PAGES; page--)";
       New = "for (; page == first; page--)";
       Expected = "zero loader fields find the page-aligned image" },
    @{ Name = "image-hint-ignored"; File = "rdcusrvp.c";
       Old = "&& size == hintLength) {";
       New = "&& size == 0 && hintLength == 0) {";
       Expected = "valid loader fields are preferred over a nearer header" },
    @{ Name = "image-hint-length-unchecked"; File = "rdcusrvp.c";
       Old = "&& size == hintLength) {";
       New = "&& size != 0) {";
       Expected = "loader size disagreeing with the header falls back to the walk" },
    @{ Name = "image-scan-crosses-gap"; File = "rdcusrvp.c";
       Old = "        if (!present(page))`r`n            break;";
       New = "        if (!present(page))`r`n            continue;";
       Expected = "walk stops at an absent page above a valid header" },
    @{ Name = "image-scan-end-inclusive"; File = "rdcusrvp.c";
       Old = "if (control - candidate < size &&";
       New = "if (control - candidate <= size &&";
       Expected = "walk skips a decoy whose image ends at the callback" },
    @{ Name = "image-scan-limit-extended"; File = "rdcusrvp.c";
       Old = "#define VP_IMAGE_SCAN_PAGES 4096UL";
       New = "#define VP_IMAGE_SCAN_PAGES 4097UL";
       Expected = "walk ends at the 16 MB limit without a header" },
    @{ Name = "image-scan-signature-unchecked"; File = "rdcusrvp.c";
       Old = "if (!p || VpPeDword(p) != 0x4550 || VpPeWord(p + 4) != 0x14c ||";
       New = "if (!p || VpPeWord(p + 4) != 0x14c ||";
       Expected = "walk requires a PE signature" },
    @{ Name = "image-scan-machine-unchecked"; File = "rdcusrvp.c";
       Old = "if (!p || VpPeDword(p) != 0x4550 || VpPeWord(p + 4) != 0x14c ||";
       New = "if (!p || VpPeDword(p) != 0x4550 ||";
       Expected = "walk requires an x86 machine" },
    @{ Name = "image-scan-magic-unchecked"; File = "rdcusrvp.c";
       Old = "        VpPeWord(p + 24) != 0x10b)`r`n        return 0;";
       New = "        VpPeWord(p + 24) == 0)`r`n        return 0;";
       Expected = "walk requires PE32 optional magic" },
    @{ Name = "image-scan-optional-short"; File = "rdcusrvp.c";
       Old = "if (optional < 64 || optional > probe.ImageLength - pe - 24)";
       New = "if (optional > probe.ImageLength - pe - 24)";
       Expected = "walk rejects a short optional header" },
    @{ Name = "image-scan-range-reason"; File = "rdcusrvp.c";
       Old = "VpRefuse(why, RDCUSR_VP_FIND_RANGE, shortBase, shortSize, control)";
       New = "VpRefuse(why, RDCUSR_VP_FIND_HEADER, shortBase, shortSize, control)";
       Expected = "why->Reason == reason" },
    @{ Name = "image-refusal-wrong-reason"; File = "rdcusrvp.c";
       Old = "VpRefuse(why, RDCUSR_VP_MZ, VpPeWord(p), 0x5a4d, 0)";
       New = "VpRefuse(why, RDCUSR_VP_PE, VpPeWord(p), 0x5a4d, 0)";
       Expected = "why->Reason == reason" },
    @{ Name = "image-refusal-wrong-page"; File = "rdcusrvp.c";
       Old = "VpRefuse(why, RDCUSR_VP_PAGE, page, offset, length)";
       New = "VpRefuse(why, RDCUSR_VP_PAGE, last + 1, offset, length)";
       Expected = "why->A == a && why->B == b && why->C == c" },
    @{ Name = "stub-does-not-report-refusal"; File = "rdcusrpd.c";
       Old = "        RdcuPdLogRefusal(&why);";
       New = "        (void)why;";
       Expected = "why->Reason == reason" },
    @{ Name = "serial-child-retired-instance-stays-reserved"; File = "rdcusrvw.c";
       Old = "        if (other->Removed || !other->Parent) {";
       New = "        if (other->Removed) {";
       Expected = "a retired PDO waiting for REMOVE does not reserve the instance" },
    @{ Name = "serial-child-ignores-legacy-bus"; File = "rdcusrvw.c";
       Old = "        if (!located &&";
       New = "        if (located &&";
       Expected = "legacy bus identity distinguishes adapters without location" },
    @{ Name = "serial-child-forgets-early-remove"; File = "rdcusrvw.c";
       Old = "            child->Removed = TRUE;";
       New = "            child->Removed = FALSE;";
       Expected = "final parent REMOVE deletes the already removed child" },
    @{ Name = "stub-accepts-nonexecutable-code"; File = "rdcusrvp.c";
       Old = "            if ((flags & 0x20000020UL) != 0x20000020UL)";
       New = "            if ((flags & 0x20UL) == 0)";
       Expected = "code section must be executable" },
    @{ Name = "stub-ignores-published-code-range"; File = "rdcusrvp.c";
       Old = "    if (entry->CodeRva != rva)";
       New = "    if (rva == 0)";
       Expected = "published code RVA must match" },
    @{ Name = "stub-ignores-low-identity-bit"; File = "rdcusrvp.c";
       Old = "VpPeDword(identity + 4) != entry->DriverControl";
       New = "(VpPeDword(identity + 4) & ~1UL) != (entry->DriverControl & ~1UL)";
       Expected = "image identity must match the entire callback" },
    @{ Name = "serial-child-initialises-during-query-remove"; File = "rdcusrvp.c";
       Old = "s && s->Admit == VP_ADMIT_OPEN && !s->QueryRemove &&";
       New = "s && s->Admit == VP_ADMIT_OPEN &&";
       Expected = "VCOMM cannot initialise during query-remove" },
    @{ Name = "serial-child-renames-open-session"; File = "rdcusrvp.c";
       Old = "if (rename && (s->Session || s->Opening))";
       New = "if (rename && s->Opening)";
       Expected = "VCOMM cannot rename an open port" },
    @{ Name = "serial-startup-clears-short-map-name"; File = "rdcusrvw.c";
       Old = "return (BOOLEAN)(*name == 0 && (i == VW_ID_BASE || i == VW_ID_CHARS - 1));";
       New = "return (BOOLEAN)(*name == 0);";
       Expected = "Begin preserves a foreign value with a short hex name" },
    @{ Name = "serial-child-owns-other-enumerator"; File = "rdcusrvw.c";
       Old = "VwEqual(scan->Name, branch[depth - 2]));";
       New = "(VwEqual(scan->Name, branch[depth - 2]) || depth > 1));";
       Expected = "the same instance name under another enumerator owns its PortName" },
    @{ Name = "serial-child-rename-ignores-kept-number"; File = "rdcusrvw.c";
       Old = "    if (choice.Kept == number && AcChoosePort(&choice) == number) {";
       New = "    if (AcChoosePort(&choice) != 0) {";
       Expected = "VCOMM rename must match the hardware key's PortName" },
    @{ Name = "serial-child-remove-leaves-admission"; File = "rdcusrvp.c";
       Old = "        if (removing)`r`n            s->Admit = VP_ADMIT_SHUT;";
       New = "        (void)removing;";
       Expected = "a reported child REMOVE defers PortClose" },
    @{ Name = "serial-child-open-stops"; File = "rdcusrvw.c";
       Old = "                  sl->MinorFunction == IRP_MN_QUERY_STOP_DEVICE) ?";
       New = "                  sl->MinorFunction == IRP_MN_CANCEL_STOP_DEVICE) ?";
       Expected = "an open port vetoes child query-stop" },
    @{ Name = "serial-child-stop-allows-open"; File = "rdcusrvw.c";
       Old = "            RdcuSrVpChildStopped(child->Info.Port, 0);";
       New = "            (void)child->Info.Port;";
       Expected = "child stop prevents opens until start" },
    @{ Name = "serial-parent-restart-makes-new-child"; File = "rdcusrvw.c";
       Old = "        if (other->RestartParent != Fe)";
       New = "        if (other->RestartParent != Fe || !other->Parent)";
       Expected = "parent restart reclaims its reported child before final REMOVE" },
    @{ Name = "serial-child-rename-skips-system-claims"; File = "rdcusrvw.c";
       Old = "    if (choice.Kept == number && AcChoosePort(&choice) == number) {";
       New = "    if (choice.Kept == number) {";
       Expected = "an edit cannot take a modem's PortName" },
    @{ Name = "serial-startup-cleanup-reads-map-data"; File = "rdcusrvw.c";
       Old = "        bytes = 0;`r`n        result = RdcuVxRegEnumValue(key, i, name, NULL, &bytes);";
       New = "        char data[RDCUSR_VX_KEY_BYTES];`r`n        bytes = sizeof(data);`r`n        result = RdcuVxRegEnumValue(key, i, name, data, &bytes);";
       Expected = "Begin clears a stale child mapping with oversized data" },
    @{ Name = "stub-accepts-absent-callback"; File = "rdcusrvp.c";
       Old = "    if (!VpImageBytes(entry, present, control, 1, why) ||";
       New = "    if (";
       Expected = "absent callback page" },
    @{ Name = "stub-accepts-image-data"; File = "rdcusrvp.c";
       Old = "            if ((flags & 0x20000020UL) != 0x20000020UL)";
       New = "            if (flags == 0)";
       Expected = "executable data is not a code section" },
    @{ Name = "stub-accepts-bad-mz"; File = "rdcusrvp.c";
       Old = "    if (VpPeWord(p) != 0x5a4d)";
       New = "    if (VpPeWord(p) == 0xffff)";
       Expected = "bad MZ" },
    @{ Name = "stub-accepts-bad-pe"; File = "rdcusrvp.c";
       Old = "    if (VpPeDword(p) != 0x4550)";
       New = "    if (VpPeDword(p) == 0xffffffffUL)";
       Expected = "bad PE signature" },
    @{ Name = "stub-accepts-wrong-image"; File = "rdcusrvp.c";
       Old = "    if (VpPeDword(identity) != RDCUSR_VX_ENTRY_MAGIC)";
       New = "    if (VpPeDword(identity) == 0xffffffffUL)";
       Expected = "bad image identification" },
    @{ Name = "serial-child-not-invalidated"; File = "rdcusrvw.c";
       Old = "    VwUnlock();`r`n    IoInvalidateDeviceRelations(Pdo, BusRelations);"; New = "    VwUnlock();`r`n    (void)Pdo;";
       Expected = "VCOMM start creates a child before BusRelations" },
    @{ Name = "serial-child-shared-id"; File = "rdcusrvw.c";
       Old = "caps->UniqueID = TRUE;"; New = "caps->UniqueID = FALSE;";
       Expected = "a serial child qualifies its own instance id" },
    @{ Name = "serial-child-ignores-bus"; File = "rdcusrvw.c";
       Old = "            if (i < 2) {"; New = "            if (properties[i] == DevicePropertyBusNumber) continue; if (i < 2) {";
       Expected = "equal location text on different buses needs no suffix" },
    @{ Name = "serial-child-reuses-instance"; File = "rdcusrvw.c";
       Old = "        if (*a == *b) {"; New = "        if (*a == *b && suffix != 0) {";
       Expected = "duplicate identity receives an instance suffix" },
    @{ Name = "serial-child-deleted-on-disable"; File = "rdcusrvw.c";
       Old = "            RdcuSrVpChildStopped(child->Info.Port, 1);"; New = "            *remove = TRUE; RdcuSrVpChildStopped(child->Info.Port, 1);";
       Expected = "remove retains the child while its parent reports it" },
    @{ Name = "serial-child-accepts-wait-wake"; File = "rdcusrvw.c";
       Old = "                 STATUS_NOT_SUPPORTED : STATUS_SUCCESS;"; New = "                 STATUS_SUCCESS : STATUS_SUCCESS;";
       Expected = "serial child refuses WAIT_WAKE" },
    @{ Name = "serial-child-rename-leaves-old-label"; File = "rdcusrvw.c";
       Old = '        status = VwWrite(hardware, L"FriendlyName", friendly);'; New = '        status = VwWrite(hardware, L"FriendlyName", child->Friendly);';
       Expected = "an edited number updates SERIALCOMM and FriendlyName" },
    @{ Name = "serial-child-shares-adapter-index"; File = "rdcusrvw.c";
       Old = "id[17] = hex[info->Interface & 15];"; New = "id[17] = hex[0];";
       Expected = "functions of the same adapter keep distinct port indices" },
    @{ Name = "serial-child-forgets-number"; File = "rdcusrvw.c";
       Old = "    choice.Minimum = child->MinPort;`r`n    choice.Kept = VwKept(hardware);"; New = "    choice.Minimum = child->MinPort;`r`n    choice.Kept = VwKept(hardware) & 0;";
       Expected = "a serial-less replug keeps its hardware key and COM number" },
    @{ Name = "serial-child-names-at-start"; File = "rdcusrvw.c";
       Old = "        named = VwNameChild(child);";
       New = "        named = sl->MinorFunction == IRP_MN_START_DEVICE ? VwNameChild(child) : STATUS_NOT_SUPPORTED;";
       Expected = "enumeration writes the child's names before START" },
    @{ Name = "serial-child-open-removes"; File = "rdcusrvp.c";
       Old = "allowed = !query || (!s->Session && !s->Opening);"; New = "allowed = 1;";
       Expected = "an open port vetoes child query-remove" },
    @{ Name = "serial-child-close-before-detach"; File = "rdcusrvw.c";
       Old = "RdcuSrVpChildGone(child->Info.Port);"; New = "(void)child->Info.Port;";
       Expected = "child removal defers close until the core detaches" },
    @{ Name = "serial-child-map-left-live"; File = "rdcusrvw.c";
       Old = "(void)RtlDeleteRegistryValue(RTL_REGISTRY_DEVICEMAP, L`"SERIALCOMM`", child->MapName);";
       New = "(void)child->MapName;";
       Expected = "child removal unpublishes SERIALCOMM while the core session lives" },
    @{ Name = "serial-child-map-stale"; File = "rdcusrvw.c";
       Old = "if (result == 0 && VwOwnMap(name)) {"; New = "if (result == 0 && VwOwnMap(name) && i == 0) {";
       Expected = "Begin clears stale serial child values and preserves foreign entries" },
    @{ Name = "stub-accepts-persistent-entry"; File = "rdcusrpd.c";
       Old = "    RdcuPdRegClose(key);";
       New = "    RdcuPdRegClose(key); if (!have) { key = RdcuPdRegOpen(RDCUSR_VX_HKLM, RDCUSR_VX_ENTRY_BACKUP); if (key) { have = PdRead(key, RDCUSR_VX_ENTRY_VALUE, RDCUSR_PD_BINARY, &entry, sizeof(entry)); RdcuPdRegClose(key); } }";
       Expected = "a missing volatile entry never reads the persistent key" },
    @{ Name = "stub-persistent-overrides-primary"; File = "rdcusrpd.c";
       Old = "    RdcuPdRegClose(key);";
       New = "    RdcuPdRegClose(key); if (have) { key = RdcuPdRegOpen(RDCUSR_VX_HKLM, RDCUSR_VX_ENTRY_BACKUP); if (key) { have = PdRead(key, RDCUSR_VX_ENTRY_VALUE, RDCUSR_PD_BINARY, &entry, sizeof(entry)); RdcuPdRegClose(key); } }";
       Expected = "a valid volatile entry never reads the persistent key" },
    @{ Name = "stub-accepts-previous-tag"; File = "rdcusrpd.c";
       Old = "    if (!RdcuVpCheckEntry(&entry, sizeof(entry), tag, &why) ||";
       New = "    if ((!RdcuVpCheckEntry(&entry, sizeof(entry), tag, &why) && !RdcuVpCheckEntry(&entry, sizeof(entry), tag - 1, &why)) ||";
       Expected = "mismatched tag" },
    @{ Name = "serial-begin-leaves-legacy-entry"; File = "rdcusrvw.c";
       Old = "    RdcuVxClearEntryBackup();"; New = "";
       Expected = "Begin removes the legacy callback before volatile publication" },
    @{ Name = "cleanup-admits-requests"; File = "rdcusrnt.c";
       Old = "p->Cleaned = TRUE;"; New = "p->Cleaned = FALSE;" },
    @{ Name = "xoff-shares-write-pull"; File = "rdcusrnt.c";
       Old = "if (p->XoffIrp != NULL)`r`n            break;";
       New = "if (p->XoffIrp != NULL && sl->MajorFunction != IRP_MJ_WRITE)`r`n            break;" },
    @{ Name = "ftdi-drops-synthetic-overrun"; File = "rdcusrnt.c";
       Old = "if (!p->PacketStatus || (state & UCIF_SS_RX_LOST))";
       New = "if (!p->PacketStatus)" },
    @{ Name = "break-quotes-nonzero-tail"; File = "rdcusrnt.c";
       Old = "if (n + 1 != len || data[n] != 0)"; New = "if (n + 1 != len)" },
    @{ Name = "purge-leaves-xoff"; File = "rdcusrnt.c";
       Old = "            NtEndXoff(p, STATUS_CANCELLED, &done);`r`n"; New = "" },
    @{ Name = "chars-accept-escape"; File = "rdcusrnt.c";
       Old = "if (escape && (escape == cand.XonChar || escape == cand.XoffChar))";
       New = "if (escape && escape == cand.XonChar && escape == cand.XoffChar)" },
    @{ Name = "xoff-counts-flow"; File = "rdcusrnt.c";
       Old = "    if (p->Escape == 0 || !(state & (AC_SS_PARITY | AC_SS_FRAMING)))`r`n        len = AcRxFilter(&p->Dcb, &p->Flow, data, len, &actions);`r`n    NtXoffReceive(p, len);";
       New = "    NtXoffReceive(p, len);`r`n    if (p->Escape == 0 || !(state & (AC_SS_PARITY | AC_SS_FRAMING)))`r`n        len = AcRxFilter(&p->Dcb, &p->Flow, data, len, &actions);" },
    @{ Name = "xoff-ignores-insert"; File = "rdcusrnt.c";
       Old = "        NtXoffReceive(p, n - (len && lsr != 0));`r`n"; New = "" },
    @{ Name = "rx80-level"; File = "rdcusrnt.c";
       Old = "if (before <= threshold && p->RxCount > threshold)";
       New = "if ((void)before, p->RxCount > threshold)" },
    @{ Name = "early-noholds-wait"; File = "rdcusrwd.c"; Old = 'RdcuClAwWaitSignal(&d->NoHolds);';
       New = '(void)KeWaitForSingleObject(&d->NoHolds, Executive, KernelMode, FALSE, NULL);';
       Expected = "early serial removal wait: wait for the last hold before deleting the device" },
    @{ Name = "early-start-wait"; File = "rdcusrwd.c";
       Old = 'RdcuClAwWaitSignal(&done);'; New = '(void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);';
       Expected = "early start wait: the serial driver waits for the lower completion" },
    @{ Name = "total-wraps"; File = "rdcusrnp.c"; Old = "    if (m != 0 && n > RDCUSR_NT_TOTAL_MAX / m) {`r`n        return RDCUSR_NT_TOTAL_MAX;`r`n    }`r`n"; New = "" },
    @{ Name = "first-byte-any-constant"; File = "rdcusrnp.c"; Old = "c != 0 && c != RDCUSR_NT_MAXULONG) {"; New = "c != 0) {" },
    @{ Name = "interval-from-start"; File = "rdcusrnp.c"; Old = "NP_SINCE(now, last) >= plan->Interval"; New = "NP_SINCE(now, start + 0 * last) >= plan->Interval" },
    @{ Name = "now-waits"; File = "rdcusrnp.c"; Old = "    if (plan->Mode == RDCUSR_NT_RD_NOW) {`r`n        return RDCUSR_NT_DONE;"; New = "    if (plan->Mode == 77) {`r`n        return RDCUSR_NT_DONE;" },
    @{ Name = "dtr-mode0-kept"; File = "rdcusrnp.c"; Old = "        bits |= AC_fDTRDisable;"; New = "        ;" },
    @{ Name = "rts-mode0-kept"; File = "rdcusrnp.c"; Old = "        bits |= AC_fRTSDisable;"; New = "        ;" },
    @{ Name = "both-dtr-taken"; File = "rdcusrnp.c"; Old = "        (ctl & RDCUSR_NT_DTR_MASK) == RDCUSR_NT_DTR_MASK ||`r`n"; New = "" },
    @{ Name = "xon-equals-xoff"; File = "rdcusrnp.c"; Old = "if (chars->XonChar == chars->XoffChar) {"; New = "if (chars->XonChar != chars->XonChar) {" },
    @{ Name = "credit-prefix-ignored"; File = "rdcusrnp.c"; Old = "    if (sent <= prefix) {`r`n        return 0;`r`n    }`r`n    sent -= prefix;`r`n"; New = "    (void)prefix;`r`n" },
    @{ Name = "cts-pairflow"; File = "rdcusrnp.c"; Old = "((caps & UCIF_CAP_PAIRFLOW) && (bitMask & AC_fRTSFlow))"; New = "((caps & UCIF_CAP_PAIRFLOW) && (bitMask & AC_fRTSFlow) && (caps & 0x80000000UL))" },
    @{ Name = "cts-not-reported"; File = "rdcusrnp.c"; Old = " || ((caps & UCIF_CAP_CTSNOW) && !ctsKnown)"; New = " || ((caps & UCIF_CAP_CTSNOW) && !ctsKnown && (caps & 0x80000000UL))" },
    @{ Name = "errors-overrun"; File = "rdcusrnp.c"; Old = "        e |= RDCUSR_NT_ERROR_OVERRUN;"; New = "        e |= 0;" },
    @{ Name = "props-rates"; File = "rdcusrnp.c"; Old = "NpRates[i][0] >= l->MinBaud && "; New = "" },
    @{ Name = "take-always"; File = "rdcusrnt.c"; Old = "    return (BOOLEAN)(IoSetCancelRoutine(Irp, NULL) != NULL);"; New = "    (void)IoSetCancelRoutine(Irp, NULL);`r`n    return TRUE;" },
    @{ Name = "queue-cancel-ignored"; File = "rdcusrnt.c"; Old = "    if (Irp->Cancel && IoSetCancelRoutine(Irp, NULL) != NULL) {`r`n        return FALSE;`r`n    }`r`n"; New = "" },
    @{ Name = "write-done-at-pull"; File = "rdcusrnt.c"; Old = "        if (sent >= len) {"; New = "        if (NT_ULONG(NT_PULLED(irp)) >= len) {" },
    @{ Name = "purge-not-kicked"; File = "rdcusrnt.c"; Old = "        p->Kicks |= UCK_PURGE_TX;`r`n    }`r`n    if (p->WrHead == Irp) {"; New = "    }`r`n    if (p->WrHead == Irp) {" },
    @{ Name = "read-no-kick-rx"; File = "rdcusrnt.c"; Old = "            p->Kicks |= UCK_RX;`r`n            NT_DONE(irp)"; New = "            NT_DONE(irp)" },
    @{ Name = "settings-kept-on-refusal"; File = "rdcusrnt.c"; Old = "    if (NT_SUCCESS(s)) {`r`n        KeAcquireSpinLock(&p->Lock, &irql);`r`n        p->Dcb = cand;"; New = "    KeAcquireSpinLock(&p->Lock, &irql);`r`n    p->Dcb = cand;`r`n    KeReleaseSpinLock(&p->Lock, irql);`r`n    if (NT_SUCCESS(s)) {`r`n        KeAcquireSpinLock(&p->Lock, &irql);`r`n        p->Dcb = cand;" },
    @{ Name = "control-no-retry"; File = "rdcusrnt.c"; Old = "        if (rc != RDCUSR_E_FULL) {`r`n            break;`r`n        }`r`n        NtSleep(NT_STEP_MS);"; New = "        break;" },
    @{ Name = "close-not-held"; File = "rdcusrnt.c"; Old = "        if (a != NT_ADMIT_SHUT) {`r`n            break;`r`n        }"; New = "        if (a != NT_ADMIT_SHUT || a == NT_ADMIT_SHUT) {`r`n            break;`r`n        }" },
    @{ Name = "leaving-admits"; File = "rdcusrnt.c"; Old = "    p->Admit = NT_ADMIT_SHUT;"; New = "    p->Admit = NT_ADMIT_OPEN;" },
    @{ Name = "gone-not-ended"; File = "rdcusrnt.c"; Old = "    NtEndAll(p, STATUS_NO_SUCH_DEVICE, &done);"; New = "    ;" },
    @{ Name = "names-kept"; File = "rdcusrnt.c"; Old = "    if (!p->Linked) {`r`n"; New = "    if (p->Linked || !p->Linked) {`r`n" },
    @{ Name = "names-at-left"; File = "rdcusrnt.c"; Old = "    NtUnpublish(p);`r`n"; New = "    (void)NtUnpublish;`r`n" },
    @{ Name = "not-exclusive"; File = "rdcusrnt.c"; Old = "    if (p->Open) {`r`n        KeReleaseSpinLock(&p->Lock, irql);"; New = "    if (p->Open && p->Open == 2) {`r`n        KeReleaseSpinLock(&p->Lock, irql);" },
    @{ Name = "open-no-wait"; File = "rdcusrnt.c"; Old = "        if (rc != RDCUSR_E_BUSY) {`r`n            break;`r`n        }`r`n        NtSleep(NT_STEP_MS);"; New = "        break;" },
    @{ Name = "free-list-unused"; File = "rdcusrnt.c"; Old = "        if (!p->InUse && !p->Open) {"; New = "        if (!p->InUse && !p->Open && p->Self == NULL) {" },
    @{ Name = "cts-hold-unset"; File = "rdcusrnt.c"; Old = "        p->Flow.Status |= AC_fCtsHold;"; New = "        ;" },
    @{ Name = "cts-off-before-state"; File = "rdcusrnt.c"; Old = "    p->Msr = (UCHAR)(AcStateToMsr(0, 0, &ev, &ce) & 0xF0);"; New = "    p->Msr = (UCHAR)(ev & ce);" },
    @{ Name = "gone-settings-taken"; File = "rdcusrnt.c"; Old = "    if (p->Gone && !NtReads(code)) {"; New = "    if (p->Gone && !NtReads(code) && p->Open == 2) {" },
    @{ Name = "lines-from-caller"; File = "rdcusrnt.c"; Old = "            value |= RdcuSrNtLines(&p->Dcb) & ~manualLine;"; New = "            value |= 3 & ~manualLine;" },
    @{ Name = "xoff-status-counts-data-twice"; File = "rdcusrnt.c"; Old = "NtXoffReceive(p, n - (len && lsr != 0));"; New = "NtXoffReceive(p, n);"; Expected = "XOFF counter waits after one errored byte and three inserted status bytes" },
    @{ Name = "xoff-counts-after-timeout"; File = "rdcusrnt.c"; Old = "    if (p->XoffPhase == NT_XOFF_COUNTING &&`r`n        (p->XoffTimeout == 0 ||`r`n         ((RdcuClClockMs() - p->XoffStart) & 0xFFFFFFFFUL) < p->XoffTimeout)) {"; New = "    if (p->XoffPhase == NT_XOFF_COUNTING) {"; Expected = "XOFF counter times out despite bytes received before the timeout DPC" },
    @{ Name = "timeout-not-armed"; File = "rdcusrnt.c"; Old = "        (void)KeSetTimer(&p->Timer, t, &p->Dpc);"; New = "        (void)t;" },
    @{ Name = "txempty-lost"; File = "rdcusrnt.c"; Old = "            p->Events |= AC_EV_TXEMPTY & p->WaitMask;"; New = "            ;" },
    @{ Name = "match-kept"; File = "rdcusrwd.c"; Old = "    WdClass.MatchCount = 0;"; New = "    ;" },
    @{ Name = "image-not-given"; File = "rdcusrwd.c"; Old = "    RdcuClAwImage(Driver);"; New = "    ;" },
    @{ Name = "nt-side-under-vmm"; File = "rdcusrwd.c"; Old = "    if (nt && !vmm) {"; New = "    if (nt) {" },
    @{ Name = "not-pinned"; File = "rdcusrwd.c"; Old = "            Driver->DriverUnload = NULL;"; New = "            ;" },
    @{ Name = "minport-ignored"; File = "rdcusrwd.c"; Old = "        d->MinPort = v[WD_SET_MINPORT];"; New = "        ;" },
    @{ Name = "no-leaving"; File = "rdcusrwd.c"; Old = "        d->Side->Leaving(d, d->Ports[i]);"; New = "        ;" },
    @{ Name = "vx-leaving-admits"; File = "rdcusrvp.c"; Old = "    VP_LOCK(f);`r`n    s->Admit = VP_ADMIT_SHUT;"; New = "    VP_LOCK(f);`r`n    s->Admit = VP_ADMIT_OPEN;" },
    @{ Name = "event-no-gate"; File = "rdcusrvp.c"; Old = "    if (VpEnter(p)) {"; New = "    if (VpEnter(p) || !p->Closing) {" },
    @{ Name = "vx-ignore-repeated-add"; File = "rdcusrvp.c"; Old = "if (name && RdcuVxAddPort(ref, name))"; New = "if (name && number > VpMaxAdded && RdcuVxAddPort(ref, name))" },
    @{ Name = "vx-add-holds-lock"; File = "rdcusrvp.c";
       Old = "    if (name && RdcuVxAddPort(ref, name)) {`r`n        VP_LOCK(f);`r`n        if (number > VpMaxAdded)`r`n            VpMaxAdded = number;`r`n        VP_UNLOCK(f);`r`n    }";
       New = "    if (name) {`r`n        VP_LOCK(f);`r`n        if (RdcuVxAddPort(ref, name) && number > VpMaxAdded)`r`n            VpMaxAdded = number;`r`n        VP_UNLOCK(f);`r`n    }" },
    @{ Name = "vx-init-zero-devnode"; File = "rdcusrvp.c"; Old = "fn != RDCUSR_VX_DC_INITIALIZE || devnode == 0"; New = "fn != RDCUSR_VX_DC_INITIALIZE" },
    @{ Name = "vx-init-wrong-function"; File = "rdcusrvp.c"; Old = "fn != RDCUSR_VX_DC_INITIALIZE || devnode == 0"; New = "(void)fn, devnode == 0" },
    @{ Name = "vcomm-unchecked-name-page"; File = "rdcusrvp.c";
       Old = "if (address < 0x10000UL || !RdcuVxPagePresent(page))";
       New = "if (address < 0x10000UL)" },
    @{ Name = "vx-init-one-order"; File = "rdcusrvp.c"; Old = "    if (!number)`r`n        number = VpControlNumber(c);"; New = "    if (!number && c == 0x10000UL)`r`n        number = VpControlNumber(c);" },
    @{ Name = "vx-edited-name-ignored"; File = "rdcusrvp.c"; Old = "            s->Number = number;"; New = "            number = s->Number;" },
    @{ Name = "vx-session-number-reused"; File = "rdcusrvp.c"; Old = "if (s->Core == 0 && s->Session == 0 && !s->Opening"; New = "if (s->Core == 0 && !s->Opening" },
    @{ Name = "vx-entry-magic-unchecked"; File = "rdcusrvp.c"; Old = "if (entry->Magic != RDCUSR_VX_ENTRY_MAGIC)"; New = "if (entry->Magic == 0xffffffffUL)" },
    @{ Name = "vx-entry-version-unchecked"; File = "rdcusrvp.c"; Old = "if (entry->Version != RDCUSR_VX_ENTRY_VERSION)"; New = "if (entry->Version == 0xffffffffUL)" },
    @{ Name = "vx-entry-length-unchecked"; File = "rdcusrvp.c"; Old = "if (entry->Size != sizeof(*entry))"; New = "if (entry->Size == 0xffffffffUL)" },
    @{ Name = "vx-entry-bytes-unchecked"; File = "rdcusrvp.c"; Old = "    if (bytes != sizeof(*entry))"; New = "    if (bytes == 0)" },
    @{ Name = "v-owner"; File = "rdcusrvp.c"; Old = " && (owner == 0 || owner == s)"; New = ""; Expected = "an occupied number cannot be adopted" },
    @{ Name = "v-boottag"; File = "rdcusrvp.c"; Old = "entry->BootTag != tag"; New = "entry->BootTag != (tag | entry->BootTag)"; Expected = "!RdcuVpCheckEntry(&entry, sizeof(entry), 122, 0)" },
    @{ Name = "serial-child-own-enum-name"; File = "rdcusrvw.c";
       Old = "AcNotePortName(&scan->Choice, scan->Data, bytes, own);";
       New = "AcNotePortName(&scan->Choice, scan->Data, bytes, own && depth != 0);";
       Expected = "a serial-less replug keeps its hardware key and COM number" },
    @{ Name = "serial-child-binds-other-devnode"; File = "rdcusrvp.c";
       Old = "        owner = UvSlotOf(number);";
       New = "        owner = UvSlotOf(number); if (s && !s->Devnode) s = owner;";
       Expected = "swapped first name cannot bind a different child" },
    @{ Name = "vx-entry-tag-unchecked"; File = "rdcusrvp.c"; Old = "    if (entry->BootTag != tag)"; New = "    tag = entry->BootTag;`r`n    if (entry->BootTag != tag)" },
    @{ Name = "vx-entry-end-inclusive"; File = "rdcusrvp.c"; Old = "entry->DriverControl - entry->ImageBase >= entry->ImageLength"; New = "entry->DriverControl - entry->ImageBase > entry->ImageLength" },
    @{ Name = "vx-entry-base-unchecked"; File = "rdcusrvp.c"; Old = "entry->DriverControl < entry->ImageBase ||"; New = "entry->DriverControl > entry->ImageBase ||" },
    @{ Name = "vx-entry-range-wrap"; File = "rdcusrvp.c"; Old = "entry->ImageLength - 1 > 0xffffffffUL - entry->ImageBase"; New = "entry->ImageLength == 0" },
    @{ Name = "vx-enum-skipped"; File = "rdcusrvw.c"; Old = "VwEnumPorts(&scan, key, 3, 1);"; New = "VwEnumPorts(&scan, key, 0, 0);" },
    @{ Name = "vx-serialcomm-skipped"; File = "rdcusrvw.c"; Old = "if (bytes <= sizeof(scan.Data))"; New = "if (bytes == 0)" },
    @{ Name = "owed-overtaken"; File = "rdcusrvp.c"; Old = "if (p->OpCount < RDCUSR_VX_OPS && !p->SetOwed && !p->CtlOwed) {"; New = "if (p->OpCount < RDCUSR_VX_OPS) {" },
    @{ Name = "close-not-flagged"; File = "rdcusrvp.c"; Old = "UvHand(p, &op, UCOP_F_CLOSING)"; New = "UvHand(p, &op, 0)" },
    @{ Name = "vx-open-no-wait"; File = "rdcusrvp.c"; Old = "for (i = 0; i < RDCUSR_VX_OPEN_STEPS; i++) {"; New = "for (i = 0; i < 1; i++) {" },
    @{ Name = "tx-not-held"; File = "rdcusrvp.c"; Old = "n = ((p->Caps & UCIF_CAP_FLOW) && (p->OpCount || p->SetOwed || p->CtlOwed)) ? 0"; New = "n = 0 ? 0" },
    @{ Name = "vx-cts-hold-unset"; File = "rdcusrvp.c"; Old = "        p->Flow.Status |= AC_fCtsHold;"; New = "        ;" },
    @{ Name = "gone-not-marked"; File = "rdcusrvp.c"; Old = "    p->SysGone = 1;"; New = "    p->SysGone = 0;" },
    @{ Name = "gone-read-not-woken"; File = "rdcusrvp.c"; Old = "        rxFn((AC_U32)(AC_UPTR)p, rxRef, RDCUSR_VX_CN_RECEIVE, 0);"; New = "        ;" },
    @{ Name = "gone-read-succeeds"; File = "rdcusrvp.c"; Old = "    if (p->SysGone && p->Pd.QInCount == 0) {"; New = "    if (p->SysGone && p->Pd.QInCount == 0xFFFFFFFFUL) {" },
    @{ Name = "gone-read-drops-left"; File = "rdcusrvp.c"; Old = "    if (p->SysGone && p->Pd.QInCount == 0) {"; New = "    if (p->SysGone) {" },
    @{ Name = "gone-note-when-not-empty"; File = "rdcusrvp.c"; Old = "    if (p->RxNotify && p->RxTrigger != RDCUSR_VX_NOTIFY_OFF) {"; New = "    if (p->RxNotify && p->RxTrigger != RDCUSR_VX_NOTIFY_OFF && p->Pd.QInCount != 0) {" },
    @{ Name = "gone-after-comm-error"; File = "rdcusrvp.c"; Old = "    VP_LOCK(f);`r`n    if (p->SysGone && p->Pd.QInCount == 0) {"; New = "    if (p->Pd.dwCommError && !p->IgnoreErrors) {`r`n        return UvOk(p);`r`n    }`r`n    VP_LOCK(f);`r`n    if (p->SysGone && p->Pd.QInCount == 0) {" },
    @{ Name = "decide-any-value"; File = "rdcusrvp.c"; Old = "return value == 1 ? RDCUSR_VX_ON : RDCUSR_VX_OFF_VALUE;"; New = "(void)value; return RDCUSR_VX_ON;" },
    @{ Name = "decide-unsure"; File = "rdcusrvp.c"; Old = "    if (!vmm || nt) {"; New = "    if (!vmm) {" },
    @{ Name = "settings-unchecked"; File = "rdcusrvp.c"; Old = "    rc = AcCheckLine(&p->Lim, line.Rate, line.DataBits, line.Parity, line.StopBits);"; New = "    rc = 0;" },
    @{ Name = "no-retry"; File = "rdcusrvp.c"; Old = "            UvRetry(p);"; New = "            (void)UvRetry;" },
    @{ Name = "close-skips-core"; File = "rdcusrvp.c"; Old = "    (void)RdcuSrClose(p->Core, RDCUSR_RUN_NONE);`r`n    VP_LOCK(f);"; New = "    VP_LOCK(f);" },
    @{ Name = "vx-close-waits-again"; File = "rdcusrvp.c"; Old = "    if (a == VP_ADMIT_SHUT) {"; New = "    while (s->Admit == VP_ADMIT_SHUT) {`r`n        VP_UNLOCK(f);`r`n        RdcuSrVwSleep(RDCUSR_VX_STEP_MS);`r`n        VP_LOCK(f);`r`n    }`r`n    if (a == VP_ADMIT_SHUT) {" },
    @{ Name = "left-skips-core"; File = "rdcusrvp.c"; Old = "        (void)RdcuSrClose(p->Core, RDCUSR_RUN_NONE);`r`n        UvFree(p);"; New = "        UvFree(p);" },
    @{ Name = "left-skips-free"; File = "rdcusrvp.c"; Old = "        UvFree(p);`r`n        VP_LOCK(f);"; New = "        VP_LOCK(f);" },
    @{ Name = "txempty-in-flight"; File = "rdcusrvp.c"; Old = "    empty = idle && p->Pd.QOutCount == 0 &&"; New = "    empty = (idle || !idle) && p->Pd.QOutCount == 0 &&" },
    @{ Name = "raise-unmasked"; File = "rdcusrvp.c"; Old = "    hit = ev & p->Pd.dwClientEventMask;"; New = "    hit = ev;" },
    @{ Name = "stall-no-kick"; File = "rdcusrvp.c"; Old = "    resume = r && p->RxStalled;"; New = "    resume = 0;" },
    @{ Name = "open-refused-busy"; File = "rdcusrvp.c"; Old = "    } else if (s->Session || s->Opening) {"; New = "    } else if (s->Opening) {" },
    @{ Name = "gone-open"; File = "rdcusrvp.c"; Old = "    } else if (s->Admit != VP_ADMIT_OPEN || s->Core == 0 || s->QueryRemove || s->QueryStop || s->Stopped || s->Renaming) {"; New = "    } else if (s->Core == 0 || s->QueryRemove || s->QueryStop || s->Stopped || s->Renaming) {" },
    @{ Name = "defaults-not-sent"; File = "rdcusrvp.c"; Old = "            (void)RdcuSrSetState(p->Core, &p->Dcb, RDCUSR_VX_SET_ALL);"; New = "            ;" },
    @{ Name = "ctl-owed-lost"; File = "rdcusrvp.c"; Old = "        p->CtlOwed = p->CtlOwed == 0xFFFFFFFFUL ? 1UL : p->CtlOwed + 1;"; New = "        ;" },
    @{ Name = "newer-ctl-cleared"; File = "rdcusrvp.c"; Old = "        if (p->CtlOwed == ctl) {"; New = "        if (ctl != 0) {" },
    @{ Name = "owed-no-kick"; File = "rdcusrvp.c"; Old = "if ((handed || owed) && empty"; New = "if (handed && empty" },
    @{ Name = "line-queued-apart"; File = "rdcusrvp.c"; Old = "        (void)UvQueueOp(p, UCOP_CONTROL, value);`r`n        VP_UNLOCK(f);"; New = "        VP_UNLOCK(f);`r`n        VP_LOCK(f);`r`n        (void)UvQueueOp(p, UCOP_CONTROL, value);`r`n        VP_UNLOCK(f);" },
    @{ Name = "set-owed-lost"; File = "rdcusrvp.c"; Old = "        p->SetOwed |= value;"; New = "        ;" },
    @{ Name = "vx-side-not-chosen"; File = "rdcusrwd.c"; Old = "        return &RdcuSrVxSide;"; New = "        return &WdLogSide;" },
    @{ Name = "vx-without-switch"; File = "rdcusrwd.c"; Old = "    if (d->Side == &RdcuSrVxSide && k != RDCUSR_VX_ON) {"; New = "    if (d->Side == &RdcuSrVxSide && k == 99) {" },
    @{ Name = "switch-not-read"; File = "rdcusrwd.c"; Old = "        d->VcommRead = WdReadOne(key, WD_VCOMM, &d->Vcomm);"; New = "        ;" },
    @{ Name = "keep-device-not-made"; File = "rdcusrvw.c"; Old = "    VwKeep->Flags &= ~DO_DEVICE_INITIALIZING;"; New = "    ;" },
    @{ Name = "vx-not-pinned"; File = "rdcusrvw.c"; Old = "VwLeaving, VwLeft, 1 };"; New = "VwLeaving, VwLeft, 0 };" }
)

function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # One test with the units of the tree, or, where $From holds a copy of
    # one, that copy in its place; the image or "".
    param($T, [string]$Dir, [string]$Tool, [string[]]$Opt, [string]$From = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir ($T.Name + ".exe")
    $log = Join-Path $Dir ($T.Name + ".build.log")
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($T.Src)
    foreach ($u in $T.Units) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $Units[$u] $u) }
    }
    # the test's kernel before any kit's
    $incs = @($KFake, $Serial, $Adapt, $Common, $Inc)
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt -d_X86_=1 @Opt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX /D_X86_=1 @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX /D_X86_=1 @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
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
    $text = @(Invoke-Quiet { Invoke-HostTestImage $Exe 2>&1 | ForEach-Object { "$_" } })
    return @{ Code = $LASTEXITCODE; Text = $text }
}

function Run-Leg {
    param([string]$Name, [string]$Tool, [string[]]$Opt)
    $ok = $true
    foreach ($t in $Tests) {
        $exe = Build-One $t (Join-Path $Out $Name) $Tool $Opt
        if ($exe -eq "") { Write-Host "$Name $($t.Name): BUILD FAILED"; $ok = $false; continue }
        $r = Run-One $exe
        $fails = @($r.Text | Where-Object { $_ -match "^FAIL: " })
        $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
        foreach ($f in $fails) { Write-Host "   $f" }
        Write-Host "$Name $($t.Name): exit $($r.Code), $last"
        if (-not ($r.Code -eq 0 -and $last -match "^$($t.Name): \d+ checks, 0 failures$")) { $ok = $false }
    }
    return $ok
}

# test-serial supplies the upper-side recipes for its MSVC 6.0 leg.
$recipesOnly = $PSBoundParameters.ContainsKey("MutantRecipes")
if ($recipesOnly) { $Mutants = $MutantRecipes }

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") })
    if ($recipesOnly) { $legs = @($legs[0]) }
    foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }

    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $text = [System.IO.File]::ReadAllText((Join-Path $Units[$mu.File] $mu.File))
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            # Caught by a failed check, or by a fault (an exit code below 0),
            # in either test that builds the file.
            $hit = $false
            $built = $true
            foreach ($t in $Tests) {
                if ($t.Units -notcontains $mu.File) { continue }
                $exe = Build-One $t $dir "cl" @("/MD", "/Za", "/Od") $dir
                if ($exe -eq "") { $built = $false; continue }
                $r = Run-One $exe
                $said = @($r.Text | Where-Object { $_ -match "^FAIL: " })
                if ($mu.ContainsKey("Expected")) {
                    $failed = $said | Where-Object { $_ -clike "*: $($mu.Expected)" } | Select-Object -First 1
                    if ($r.Code -ne 0 -and $failed) {
                        Write-Host "altered copy $($mu.Name): exit $($r.Code), $failed"
                        $hit = $true
                    }
                } elseif ($r.Code -lt 0 -or ($r.Code -ne 0 -and $said.Count -gt 0)) { $hit = $true }
            }
            if (-not $built) { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            if (-not $hit) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host "altered copies: $caught of $($Mutants.Count) caught"
    }

    if (-not $recipesOnly -and -not $env:WATCOM) {
        Write-Host "ow: NOT RUN (WATCOM)"
    } elseif (-not $recipesOnly) {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$($env:WATCOM)\binw;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        $env:LIB = $null
        if (-not (Run-Leg "ow" "ow" @("-ox"))) { $bad = $true }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}

if ($bad) { exit 1 }
exit 0
