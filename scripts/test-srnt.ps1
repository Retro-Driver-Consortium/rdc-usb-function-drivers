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
# the build host; then the altered copies, each of which must fail. The
# registry publisher in rdcusrvx.c uses fake VMM services here. The driver
# build compiles the int 20h wrappers and checks the layouts against
# vcomm.h.
#
# The amd64 leg (wdk64; record 0038, section 13): rdcusrtn and rdcusrwt
# built with WDK 7.1's amd64 compiler (/W4 /WX, /O2) as the amd64 image is,
# with no VCOMM unit (rdcusrvw.c's VCOMM part, rdcusrvp.c, rdcusrpd.c and
# rdcusrvx.c are not in it) and no WDMHOST, the test's VCOMM and named-device
# checks left out with them and its request checks run on native Ports
# children, its pool, devices and requests above 4 GB; then its own altered
# copies ($Mutants64), each of which must fail on that leg.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-srnt.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>] [-Compiler msvc6,ow,wdk64]
#
# -Compiler picks the legs (all three when not given); the x86 altered copies run
# with msvc6, the amd64 ones with wdk64. Every test is built at every run.
# Exit 0 when each test built with no warning and passed and every altered
# copy was caught; 1 otherwise. Without WATCOM or RDCU_WDK71 (else
# tools\WinDDK71) that leg is not run and the run says so; it exits 1 when
# -Compiler named that leg. MSVC 6.0 is
# needed only by the msvc6 legs and the x86 altered copies: without it they
# are not run, the run says so and exits 1, and the ow and wdk64 legs still
# run. A leg left out by -Compiler is named as not run.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [string]$Out = "",
    [int]$AlterJobs = 0,
    [string[]]$Compiler = @("msvc6", "ow", "wdk64"),
    [hashtable[]]$MutantRecipes
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Named = $PSBoundParameters.ContainsKey("Compiler")   # a named leg must run
# -File gives "msvc6,ow" as one word: split it, then hold it to the three.
$Compiler = @($Compiler | ForEach-Object { $_ -split "," } | Where-Object { $_ -ne "" })
if ($Compiler.Count -eq 0) { Write-Host "test-srnt.ps1: -Compiler names no leg"; exit 1 }
foreach ($c in $Compiler) { if (@("msvc6", "ow", "wdk64") -notcontains $c) { Write-Host "test-srnt.ps1: -Compiler $c is not msvc6, ow or wdk64"; exit 1 } }
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# RDCU_WDK71 wins when set; else tools\WinDDK71.
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\srnt-test" }
$Out = Resolve-HostTestOut $Out
$Serial = Join-Path $Root "src\class\serial"
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Inc = Join-Path $Root "src\include"
$KFake = Join-Path $Root "tests\host\srntk"
$Units = @{ "rdcusrnp.c" = $Serial; "rdcusrac.c" = $Serial; "rdcusrwd.c" = $Serial; "rdcusrnt.c" = $Serial; "rdcusrid.c" = $Serial; "rdcuclut.c" = $Common;
           "rdcusrvx.c" = $Serial; "rdcusrvp.c" = $Serial; "rdcusrpd.c" = $Serial; "rdcusrvw.c" = $Serial }
$Tests = @(
    @{ Name = "rdcusrtn"; Src = (Join-Path $Root "tests\host\rdcusrtn.c"); Units = @("rdcusrnp.c", "rdcusrac.c") },
    @{ Name = "rdcusrvt"; Src = (Join-Path $Root "tests\host\rdcusrvt.c"); Units = @("rdcusrvp.c", "rdcusrac.c", "rdcusrpd.c") },
    @{ Name = "rdcusrwt"; Src = (Join-Path $Root "tests\host\rdcusrwt.c"); Units = @("rdcusrwd.c", "rdcusrnt.c", "rdcusrid.c", "rdcusrnp.c", "rdcusrac.c", "rdcuclut.c", "rdcusrvw.c", "rdcusrvp.c", "rdcusrpd.c", "rdcusrvx.c") }
)
# The amd64 image's units: the NT side and its children, no VCOMM unit.
$Tests64 = @(
    @{ Name = "rdcusrtn"; Src = (Join-Path $Root "tests\host\rdcusrtn.c"); Units = @("rdcusrnp.c", "rdcusrac.c") },
    @{ Name = "rdcusrwt"; Src = (Join-Path $Root "tests\host\rdcusrwt.c"); Units = @("rdcusrwd.c", "rdcusrnt.c", "rdcusrid.c", "rdcusrnp.c", "rdcusrac.c", "rdcuclut.c", "rdcusrvw.c") }
)
# The amd64 leg's altered copies: faults of the amd64 image alone, each of
# which the x86 legs would pass and the amd64 leg must catch by its check.
$Mutants64 = @(
    @{ Name = "amd64-nt-side-x86-only"; File = "rdcusrwd.c";
       Old = "#if RDCUSR_HAS_NT_SIDE`r`n    if (nt && !vmm) {"; New = "#if defined(_X86_)`r`n    if (nt && !vmm) {";
       Expected = "the NT side is chosen on NT" },
    @{ Name = "amd64-no-native-children"; File = "rdcusrwd.c";
       Old = "#define WdNativeNtPnp(path) ((void)(path), (BOOLEAN)TRUE)";
       New = "#define WdNativeNtPnp(path) ((void)(path), (BOOLEAN)FALSE)";
       Expected = "the amd64 image makes native Ports children" },
    @{ Name = "amd64-relations-truncated"; File = "rdcusrvw.c";
       Old = "    Irp->IoStatus.Information = (ULONG_PTR)rel;";
       New = "    Irp->IoStatus.Information = (ULONG)(ULONG_PTR)rel;";
       Expected = "the bus relations are the pool block the side made" },
    @{ Name = "amd64-asks-for-vcomm-switch"; File = "rdcusrwd.c";
       Old = "#if RDCUSR_HAS_VCOMM`r`n        /* the amd64 image has no VCOMM side";
       New = "#if 1`r`n        /* the amd64 image has no VCOMM side";
       Expected = "the amd64 image never asks for RdcUsbSerialVcomm" }
)

# MSVC 6.0 is needed by the msvc6 legs and the x86 altered copies only; the
# ow and wdk64 legs run without it.
$m = $env:RDCU_MSVC6
$NoMsvc6 = ""
if (-not $m) { $NoMsvc6 = "RDCU_MSVC6 not set" } elseif (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { $NoMsvc6 = "no MSVC 6.0 at $m" }

# Each altered copy: a name, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "nt-session-fallback-ignores-peer-open-error"; File = "rdcusrvw.c";
       Old = '        status = IoOpenDeviceRegistryKey(other->Self, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &key);';
       New = '        status = IoOpenDeviceRegistryKey(other->Self, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &key); if (!NT_SUCCESS(status)) continue;';
       Expected = "native fallback refuses a failed peer key open" },
    @{ Name = "nt-session-fallback-ignores-peer-query-error"; File = "rdcusrvw.c";
       Old = "        (void)ZwClose(key);`r`n        if (!NT_SUCCESS(status) && !VwMissingName(status))`r`n            return status;";
       New = '        (void)ZwClose(key);';
       Expected = "native fallback refuses a failed peer PortName query" },
    @{ Name = "nt-session-fallback-rejects-absent-peer-entry"; File = "rdcusrvw.c";
       Old = '    return status == STATUS_OBJECT_NAME_NOT_FOUND || status == STATUS_OBJECT_PATH_NOT_FOUND;';
       New = '    (void)status; return 0;';
       Expected = "native fallback starts with an absent peer key" },
    @{ Name = "vcomm-keeps-unterminated-port"; File = "rdcusrvw.c";
       Old = '    (void)VwReadPortNumber(key, 0, &number);';
       New = '    (void)VwReadPortNumber(key, 1, &number);';
       Expected = "VCOMM naming rejects an unterminated saved COM2" },
    @{ Name = "nt-session-fallback-reuses-rejected-port"; File = "rdcusrvw.c";
       Old = "        status = VwScanPorts(&choice, child);";
       New = "        status = VwScanPorts(&choice, child); if (installed) choice.Foreign[installed >> 3] &= (AC_U8)~(1u << (installed & 7));";
       Expected = "native fallback skips installer COM4 claimed in SERIALCOMM" },
    @{ Name = "nt-session-fallback-scans-only-installer-port"; File = "rdcusrvw.c";
       Old = "        status = VwScanPorts(&choice, child);";
       New = "        status = VwScanPorts(&choice, child); { ULONG n; for (n = 1; n <= AC_COM_MAX; n++) if (n != installed) choice.Foreign[n >> 3] &= (AC_U8)~(1u << (n & 7)); }";
       Expected = "native fallback skips COM5 held by an unstarted RDC child" },
    @{ Name = "nt-fallback-retries-dos-collision"; File = "rdcusrnt.c";
       Old = "        AcNotePortNumber(choice, m, 0);";
       New = "        if (!choice->Kept || p->Fdo == NULL) AcNotePortNumber(choice, m, 0);";
       Expected = "native fallback skips the rejected installer number after the DOS link disappears" },
    @{ Name = "nt-session-fallback-leaves-installer-names"; File = "rdcusrvw.c";
       Old = "        else if (child->RepairNames || (installed && number != installed)) {";
       New = "        else if (child->RepairNames || (installed && number == installed)) {";
       Expected = "native session fallback rewrites the installer names" },
    @{ Name = "nt-session-ignores-installer-port"; File = "rdcusrvw.c";
       Old = "    choice.Kept = installed;";
       New = "    choice.Kept = session ? 0 : installed;";
       Expected = "native session publishes the installer's COM4 assignment" },
    @{ Name = "nt-bridges-read-one-packet"; File = "rdcusrwd.c";
       Old = "    RdcuSrLongBridgeRx = (BOOLEAN)(RdcuPlatIsNt() != 0);";
       New = "    RdcuSrLongBridgeRx = FALSE;";
       Expected = "DriverEntry gives the bridges long reads on NT only" },
    @{ Name = "nt-shim-advertises-native-pnp"; File = "rdcusrwd.c";
       Old = "        WdNtPnp = WdNativeNtPnp(Path);";
       New = "        WdNtPnp = (BOOLEAN)(WdNativeNtPnp(Path) || IoIsWdmVersionAvailable(1, 0x10));";
       Expected = "the NT shim keeps its named COM objects at WDM 1.10" },
    @{ Name = "serial-pdo-failure-registers-vcomm"; File = "rdcusrvw.c";
       Old = "        if (!Nt)`r`n            RdcuClUtLog(RDCUCL_UT_ERR, ";
       New = '        if (!Nt) { (void)RdcuVxAddPort(0x0C, ""); } if (!Nt) RdcuClUtLog(RDCUCL_UT_ERR, ';
       Expected = "repeated PDO allocation failure makes no VCOMM registration attempt" },
    @{ Name = "serial-single-channel-mixes-vid-pid"; File = "rdcusrid.c";
       Old = "    if (!n || mosChannels)";
       New = "    if (info->Vendor || !n || mosChannels)";
       Expected = "single-channel child ID matches the pre-upgrade serial hash and interface" },
    @{ Name = "serial-child-reuses-session-identity"; File = "rdcusrid.c";
       Old = "        if (!source) {";
       New = "        if (!source && !first) {";
       Expected = "adapters without stable location never reuse a removed or live child identity" },
    @{ Name = "serial-session-uses-boot-time"; File = "rdcusrid.c";
       Old = "            clock = (ULONGLONG)now.QuadPart;";
       New = "            clock = KeQueryInterruptTime(); if (!now.QuadPart) clock = 0;";
       Expected = "absolute time distinguishes reboots with the same uptime and parent address" },
    @{ Name = "serial-session-ignores-persistent-key"; File = "rdcusrvw.c";
       Old = "        if (!other && session)";
       New = "        if (!other && session && suffix != 0)";
       Expected = "a matching persistent session key is never reused" },
    @{ Name = "serial-vcomm-leaves-session-number"; File = "rdcusrvw.c";
       Old = '        RdcuVxRegDeleteValue(key, "PortName");';
       New = '        (void)key;';
       Expected = "the session COM number is absent after final PDO removal" },
    @{ Name = "vcomm-serialcomm-no-retry-on-missing-path"; File = "rdcusrvw.c";
       Old = '    if (status != STATUS_OBJECT_NAME_NOT_FOUND && status != STATUS_OBJECT_PATH_NOT_FOUND)';
       New = '    if (status != STATUS_OBJECT_NAME_NOT_FOUND)';
       Expected = "a port is named at once after the missing SERIALCOMM levels are made" },
    @{ Name = "vcomm-serialcomm-key-volatile"; File = "rdcusrvw.c";
       Old = 'REG_OPTION_NON_VOLATILE, NULL);';
       New = 'REG_OPTION_VOLATILE, NULL);';
       Expected = "options == 0" },
    @{ Name = "vcomm-serialcomm-leaf-only"; File = "rdcusrvw.c";
       Old = '    static const WCHAR *const path[] = { hardware, deviceMap, serialComm };';
       New = '    static const WCHAR *const path[] = { serialComm };';
       Expected = "a port is named at once after the missing SERIALCOMM levels are made" },
    @{ Name = "vcomm-serialcomm-handle-leak"; File = "rdcusrvw.c";
       Old = '            (void)ZwClose(handle);';
       New = '            (void)handle;';
       Expected = "the keys asked for are as many as the missing levels and every handle is closed" },
    @{ Name = "vcomm-serialcomm-collision-fails"; File = "rdcusrvw.c";
       Old = '        else if (status != STATUS_OBJECT_NAME_COLLISION)';
       New = '        else if (status != 0)';
       Expected = "a port is named at once after the missing SERIALCOMM levels are made" },
    @{ Name = "serial-child-omits-silent-install"; File = "rdcusrvw.c";
       Old = "            caps->SilentInstall = TRUE;";
       New = "";
       Expected = "a serial child requests silent installation" },
    @{ Name = "nt-child-ignores-kept-number"; File = "rdcusrvw.c";
       Old = "    choice.Kept = installed;"; New = "    choice.Kept = session ? installed : 0;" },
    @{ Name = "nt-child-keeps-colliding-name"; File = "rdcusrnt.c";
       Old = "        if (st != STATUS_OBJECT_NAME_COLLISION)"; New = "        if (st != STATUS_OBJECT_NAME_COLLISION || m == choice->Kept)" },
    @{ Name = "nt-child-does-not-save-number"; File = "rdcusrvw.c";
       Old = "        if (!session)`r`n            status = " + 'VwWrite(key, L"PortName", com);';
       New = "        if (!session)`r`n            status = STATUS_SUCCESS;" },
    @{ Name = "nt-parent-retires-only-first-child"; File = "rdcusrvw.c";
       Old = "            changed = TRUE;"; New = "            changed = TRUE; if ((*link) && (*link)->Nt) break;" },
    @{ Name = "nt-child-stop-leaves-publication"; File = "rdcusrvw.c";
       Old = "        if (child->Named)`r`n            VwStopNt(child);";
       New = "        (void)child->Info.Port;" },
    @{ Name = "serial-child-channel-from-minimum"; File = "rdcusrvw.c";
       Old = "        Info->PortIndex : Info->Interface;";
       New = "        MinPort : Info->Interface;" },
    @{ Name = "serial-reads-adapter-identity-per-child"; File = "rdcusrwd.c";
       Old = "                if (d->PortCount == 1)";
       New = "                if (d->PortCount != 0)";
       Expected = "the USB serial string is read once per binding" },
    @{ Name = "serial-child-stops-sibling"; File = "rdcusrvw.c";
       Old = "            VwStopChild(child, 0);";
       New = "            { VwStopChild(child, 0); if (child->Next && child->Next->Parent == child->Parent) VwStopChild(child->Next, 0); }" },
    @{ Name = "modem-shadow-overwrites-event-mask"; File = "rdcusrvp.c";
       Old = '    *p->pMsr = p->Pd.bMSRShadow;';
       New = "    *p->pMsr = p->Pd.bMSRShadow;`r`n    p->Pd.dwClientEventMask = (AC_U32)(AC_UPTR)msr;";
       Expected = 'Pd(p)->dwClientEventMask == AC_EV_CTS' },
    @{ Name = "modem-shadow-no-upper-bound"; File = "rdcusrvp.c";
       Old = ' && address < VP_KERNEL_BASE'; New = '';
       Expected = '*systemShadow == 0xFF && (Pd(p)->bMSRShadow & AC_MSR_DCD)' },
    @{ Name = "modem-shadow-no-lower-bound"; File = "rdcusrvp.c";
       Old = 'address >= VP_SHARED_BASE && '; New = '';
       Expected = 'g_stubBelowShared == 0xFF && (Pd(p)->bMSRShadow & AC_MSR_DSR)' },
    @{ Name = "modem-shadow-no-page-check"; File = "rdcusrvp.c";
       Old = "address < VP_KERNEL_BASE &&`r`n        RdcuVxPagePresent((unsigned long)(address >> 12))";
       New = 'address < VP_KERNEL_BASE';
       Expected = 'Pd(p)->dwClientEventMask == AC_EV_CTS && *shadow == 0xFF' },
    @{ Name = "modem-shadow-page-check-locked"; File = "rdcusrvp.c";
       Old = "    if (address >= VP_SHARED_BASE && address < VP_KERNEL_BASE &&`r`n        RdcuVxPagePresent((unsigned long)(address >> 12)))`r`n        target = VP_BYTES((AC_U32)address);`r`n`r`n    VP_LOCK(f);";
       New = "    VP_LOCK(f);`r`n    if (address >= VP_SHARED_BASE && address < VP_KERNEL_BASE &&`r`n        RdcuVxPagePresent((unsigned long)(address >> 12)))`r`n        target = VP_BYTES((AC_U32)address);";
       Expected = 'g_irq == 0' },
    @{ Name = "modem-shadow-close-keeps-target"; File = "rdcusrvp.c";
       Old = "    p->Closing = 1;`r`n    p->pMsr = &p->Pd.bMSRShadow;";
       New = '    p->Closing = 1;';
       Expected = 'RdcuVpHostUsesOwnShadow(g_checkShadowOnClose)' },
    @{ Name = "vx-control-low"; File = "rdcusrvp.c";
       Old = "control < VP_KERNEL_BASE || control >"; New = "control >" },
    @{ Name = "vx-control-wrap"; File = "rdcusrvp.c";
       Old = " || control > 0xffffffffUL - (bytes - 1)"; New = "" },
    @{ Name = "vx-control-last-byte"; File = "rdcusrvp.c";
       Old = "control > 0xffffffffUL - (bytes - 1)"; New = "control >= 0xffffffffUL - (bytes - 1)" },
    @{ Name = "vx-identity-low"; File = "rdcusrvp.c";
       Old = "identity < VP_KERNEL_BASE || identity >"; New = "identity >" },
    @{ Name = "vx-identity-wrap"; File = "rdcusrvp.c";
       Old = " || identity > 0xffffffffUL - (VP_IDENTITY_BYTES - 1)"; New = "" },
    @{ Name = "vx-control-first-page-only"; File = "rdcusrvp.c";
       Old = "return VpPages(control, bytes, present, why)"; New = "return VpPages(control, 1, present, why)" },
    @{ Name = "vx-identity-first-page-only"; File = "rdcusrvp.c";
       Old = "VpPages(identity, VP_IDENTITY_BYTES, present, why)"; New = "VpPages(identity, 1, present, why)" },
    @{ Name = "vx-absent-page-accepted"; File = "rdcusrvp.c";
       Old = "        if (!present(page))"; New = "        if (!present(page) && page == 0)" },
    @{ Name = "vx-page-refusal-operand"; File = "rdcusrvp.c";
       Old = "RDCUSR_VP_PAGE, page, address, bytes"; New = "RDCUSR_VP_PAGE, last + 1, address, bytes" },
    @{ Name = "vx-identity-magic-unchecked"; File = "rdcusrvp.c";
       Old = "if (value != RDCUSR_VX_ENTRY_MAGIC)"; New = "if (value == 0xffffffffUL)" },
    @{ Name = "vx-identity-control-bit-ignored"; File = "rdcusrvp.c";
       Old = "if (value != entry->DriverControl)"; New = "if ((value & ~1UL) != (entry->DriverControl & ~1UL))" },
    @{ Name = "vx-probe-last-byte-unchecked"; File = "rdcusrvp.c";
       Old = "i < sizeof(entry->CodeProbe); i++) {"; New = "i < sizeof(entry->CodeProbe) - 1; i++) {" },
    @{ Name = "vx-publisher-skips-validation"; File = "rdcusrvp.c";
       Old = "return RdcuVpCheckEntry(entry, sizeof(*entry), tag, present, why);"; New = "return 1;" },
    @{ Name = "vx-stub-accepts-previous-tag"; File = "rdcusrpd.c";
       Old = "RdcuVpCheckEntry(&entry, bytes, tag, VxPagePresent, &why)";
       New = "RdcuVpCheckEntry(&entry, bytes, tag - 1, VxPagePresent, &why)" },
    @{ Name = "stub-does-not-report-refusal"; File = "rdcusrpd.c";
       Old = "        RdcuPdLogRefusal(&why);";
       New = "        (void)why;";
       Expected = "RdcuPdLoadEntry() == 0 && g_stubWhy.Reason == RDCUSR_VP_PAGE" },
    @{ Name = "serial-child-retired-instance-stays-reserved"; File = "rdcusrvw.c";
       Old = '            if (*a == *b)';
       New = '            if (*a == *b && other->Parent)';
       Expected = "a retired PDO waiting for REMOVE reserves the instance" },
    @{ Name = "serial-child-uses-legacy-bus-in-hash"; File = "rdcusrid.c";
       Old = '        if (!source) {';
       New = '        if (!source && NT_SUCCESS(IoGetDeviceProperty(parent, DevicePropertyLegacyBusType, sizeof(data), &data, &n))) { IdHash(&first, &second, &data, n); source = "legacy"; } if (!source) {';
       Expected = "legacy bus type alone uses distinct session identities" },
    @{ Name = "serial-child-reuses-retired-instance"; File = "rdcusrvw.c";
       Old = '            if (*a == *b)';
       New = '            if (*a == *b && !other->Removed && other->Parent)';
       Expected = "a retired PDO waiting for REMOVE reserves the instance" },
    @{ Name = "serial-child-restart-rejects-retired-file"; File = "rdcusrnt.c";
       Old = 'p->Admit != NT_ADMIT_NONE || p->Core != NULL';
       New = 'p->Admit != NT_ADMIT_NONE || p->Core != NULL || p->Open' },
    @{ Name = "serial-child-drains-under-number-lock"; File = "rdcusrvw.c";
       Old = "    VwUnlock();`r`n    RdcuSrNtChildStop(child->Info.Port);`r`n    VwLock();";
       New = "    RdcuSrNtChildStop(child->Info.Port);";
       Expected = 'g_numberLock && g_numberLock->Signalled' },
    @{ Name = "serial-child-query-keeps-admission-open"; File = "rdcusrnt.c";
       Old = 'p->Admit != NT_ADMIT_OPEN || p->Queries';
       New = 'p->Admit != NT_ADMIT_OPEN' },
    @{ Name = "serial-child-identity-skips-retry"; File = "rdcusrid.c";
       Old = "    if (!bytes)`r`n        bytes = IdString(dev, index, data);";
       New = "";
       Expected = 'the USB serial string is read once per binding' },
    @{ Name = "serial-child-unreadable-identity"; File = "rdcusrid.c";
       Old = '    locationFallback = (BOOLEAN)(info->SerialIndex && !n);';
       New = '    locationFallback = (BOOLEAN)(info->SerialIndex && !n); if (locationFallback) return;';
       Expected = 'an unreadable USB serial string allows parent START' },
    @{ Name = "nt-parent-query-stop-ignores-child"; File = "rdcusrwd.c";
       Old = "        if (d->ChildPorts && d->Side == &RdcuSrNtSide && RdcuSrVwNtChildStarted(d)) {`r`n            (void)WdComplete(Irp, STATUS_DEVICE_BUSY);`r`n            WdRelease(d);`r`n            return STATUS_DEVICE_BUSY;`r`n        }`r`n        /* fall through */`r`n";
       New = "";
       Expected = 'native NT vetoes parent query-stop with a started child' },
    @{ Name = "mos-vcomm-ignores-live-com"; File = "rdcusrvp.c";
       Old = '            available.Foreign[n >> 3] |= (AC_U8)(1u << (n & 7));';
       New = '            if (n < available.Minimum) available.Foreign[n >> 3] |= (AC_U8)(1u << (n & 7));';
       Expected = "VCOMM publication honors the live COM reservation" },
    @{ Name = "serial-child-admits-create-before-persistence"; File = "rdcusrnt.c";
       Old = "        if (Fdo == NULL)`r`n"; New = ""; Expected = "CREATE is closed during the PortName write" },
    @{ Name = "serial-child-replaces-saved-com-on-link-error"; File = "rdcusrnt.c";
       Old = "        if (st != STATUS_OBJECT_NAME_COLLISION)`r`n            break;`r`n";
       New = ""; Expected = "a link allocation error preserves the saved COM number" },
    @{ Name = "serial-child-publishes-new-pdo-early"; File = "rdcusrvw.c";
       Old = '    child->Published = (BOOLEAN)!Nt;'; New = '    child->Published = TRUE;';
       Expected = "BusRelations hides serial children during parent START" },
    @{ Name = "serial-child-publishes-reclaimed-pdo-early"; File = "rdcusrvw.c";
       Old = '            other->Published = (BOOLEAN)!Nt;'; New = '            other->Published = TRUE;';
       Expected = "BusRelations hides serial children during parent START" },
    @{ Name = "mos-nt-accepts-live-com-link"; File = "rdcusrnt.c";
       Old = '        st = IoCreateSymbolicLink(&link, &dev);';
       New = '        st = IoCreateSymbolicLink(&link, &dev); if (p->PortIndex && st == STATUS_OBJECT_NAME_COLLISION) st = STATUS_SUCCESS;';
       Expected = "NT publication honors the live COM link" },
    @{ Name = "serial-create-retries-after-restart"; File = "rdcusrnt.c";
       Old = ' || gen != p->Gen) {';
       New = ' || (gen != p->Gen && p->Fdo == NULL)) {';
       Expected = "old CREATE retry cannot open the restarted child" },
    @{ Name = "serial-child-ignores-pdo-allocation-failure"; File = "rdcusrvw.c";
       Old = '        return Nt ? status : STATUS_SUCCESS;';
       New = '        return STATUS_SUCCESS;';
       Expected = "PDO allocation failure fails parent START" },
    @{ Name = "serial-child-uses-legacy-bus-as-location"; File = "rdcusrid.c";
       Old = "        if (!source) {";
       New = "        if (!source && !NT_SUCCESS(IoGetDeviceProperty(parent, DevicePropertyLegacyBusType, sizeof(data), &data, &n))) {";
       Expected = "legacy bus type alone uses distinct session identities" },
    @{ Name = "serial-child-forgets-early-remove"; File = "rdcusrvw.c";
       Old = "            child->Removed = TRUE;";
       New = "            child->Removed = FALSE;";
       Expected = "final parent REMOVE deletes the already removed child" },
    @{ Name = "serial-child-initialises-during-query-remove"; File = "rdcusrvp.c";
       Old = "s && s->Admit == VP_ADMIT_OPEN && !s->QueryRemove &&";
       New = "s && s->Admit == VP_ADMIT_OPEN &&";
       Expected = "VCOMM cannot initialise during query-remove" },
    @{ Name = "serial-child-renames-open-session"; File = "rdcusrvp.c";
       Old = "if (rename && (s->Session || s->Opening))";
       New = "if (rename && s->Opening)";
       Expected = "VCOMM cannot rename an open port" },
    @{ Name = "serial-startup-clears-short-map-name"; File = "rdcusrvw.c";
       Old = "return (BOOLEAN)(*name == 0 && (i == base || i == base + VW_COLLISION_DIGITS));";
       New = "return (BOOLEAN)(*name == 0 && i <= base + VW_COLLISION_DIGITS);";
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
       Old = "        status = !child->Parent || RdcuSrVpQueryPnp(child->Info.Port, 1,`r`n                  sl->MinorFunction == IRP_MN_QUERY_STOP_DEVICE) ?";
       New = "        status = !child->Parent || RdcuSrVpQueryPnp(child->Info.Port, 1,`r`n                  sl->MinorFunction == IRP_MN_CANCEL_STOP_DEVICE) ?";
       Expected = "an open port vetoes child query-stop" },
    @{ Name = "serial-child-stop-allows-open"; File = "rdcusrvw.c";
       Old = "            VwStopChild(child, 0);";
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
    @{ Name = "serial-child-not-invalidated"; File = "rdcusrvw.c";
       Old = "    if (!Nt)`r`n        IoInvalidateDeviceRelations(Pdo, BusRelations);`r`n    return STATUS_SUCCESS;";
       New = '    return STATUS_SUCCESS;';
       Expected = "VCOMM start creates a child before BusRelations" },
    @{ Name = "serial-child-shared-id"; File = "rdcusrvw.c";
       Old = "caps->UniqueID = TRUE;"; New = "caps->UniqueID = FALSE;";
       Expected = "a serial child qualifies its own instance id" },
    @{ Name = "serial-place-takes-any-devnode"; File = "rdcusrid.c";
       Old = "        if (chars && IdOwnDevnode(w)) {"; New = "        if (chars && (IdOwnDevnode(w) || chars)) {";
       Expected = "equal bus ids in different sockets need no suffix" },
    @{ Name = "serial-place-hashes-bus-number"; File = "rdcusrid.c";
       Old = "        source = ID_SOURCE_DEVNODE;";
       New = "        source = 0; (void)IoGetDeviceProperty(parent, DevicePropertyBusNumber, sizeof(source), &source, &chars); IdHash(first, second, &source, sizeof(source)); source = ID_SOURCE_DEVNODE;";
       Expected = "a bus number that changes at each arrival does not change the identity" },
    @{ Name = "serial-place-hashes-location-text"; File = "rdcusrid.c";
       Old = "        source = ID_SOURCE_DEVNODE;";
       New = "        if (NT_SUCCESS(IoGetDeviceProperty(parent, DevicePropertyLocationInformation, sizeof(w->Driver), w->Driver, &source))) IdHash(first, second, w->Driver, source); source = ID_SOURCE_DEVNODE;";
       Expected = "a location text stored after the first start does not change the identity" },
    @{ Name = "serial-place-hashes-raw-instance"; File = "rdcusrid.c";
       Old = "        if (chars) {`r`n            IdHash(first, second, &source, sizeof(source));";
       New = "        if (!chars) for (; instance[chars]; chars++) { }`r`n        if (chars) {`r`n            IdHash(first, second, &source, sizeof(source));";
       Expected = "an id that is no qualified route is not hashed" },
    @{ Name = "serial-place-keeps-route-sequence"; File = "rdcusrid.c";
       Old = "            return tail - 1;"; New = "            return chars;";
       Expected = "a qualified route alone is hashed, without its sequence" },
    @{ Name = "serial-place-takes-serial-for-route"; File = "rdcusrid.c";
       Old = "WCHAR *instance = serial ? NULL : IdParentId("; New = "WCHAR *instance = serial && !serial ? NULL : IdParentId(";
       Expected = "the bus's id of an adapter with a serial string is not a route" },
    @{ Name = "serial-place-changes-tag"; File = "rdcusrid.c";
       Old = "#define ID_SOURCE_DEVNODE 5"; New = "#define ID_SOURCE_DEVNODE 6";
       Expected = "the devnode identity keeps its released form" },
    @{ Name = "serial-place-keeps-case"; File = "rdcusrid.c";
       Old = "w->Path[i] = (WCHAR)IdUpper(w->Path[base + i]);"; New = "w->Path[i] = w->Path[base + i];";
       Expected = "the case of the devnode's name does not change the identity" },
    @{ Name = "serial-place-accepts-any-value-type"; File = "rdcusrid.c";
       Old = "if (!NT_SUCCESS(status) || w->Data.Value.Type != REG_SZ)`r`n        return FALSE;"; New = "if (!NT_SUCCESS(status))`r`n        return FALSE;";
       Expected = "an adapter whose devnode is not read gets a session identity" },
    @{ Name = "serial-place-reads-nt-path-on-9x"; File = "rdcusrid.c";
       Old = "nt ? prefixNt : prefix9x;"; New = "nt || !nt ? prefixNt : prefix9x;";
       Expected = "equal bus ids in different sockets need no suffix" },
    @{ Name = "serial-place-searches-without-bound"; File = "rdcusrid.c";
       Old = "        if (index == ID_DEVNODE_SEARCH) {"; New = "        if (index == ID_DEVNODE_SEARCH && !index) {";
       Expected = "the devnode search ends within its bound" },
    @{ Name = "serial-place-hashes-pdo-name"; File = "rdcusrid.c";
       Old = "        source = ID_SOURCE_DEVNODE;";
       New = "        if (NT_SUCCESS(IoGetDeviceProperty(parent, DevicePropertyPhysicalDeviceObjectName, sizeof(w->Driver), w->Driver, &source))) IdHash(first, second, w->Driver, source); source = ID_SOURCE_DEVNODE;";
       Expected = "a property the driver does not use, such as the PDO name, changes at each arrival and does not change the identity" },
    @{ Name = "serial-child-reuses-instance"; File = "rdcusrvw.c";
       Old = "            if (*a == *b)"; New = "            if (*a == *b && suffix != 0)";
       Expected = "duplicate identity receives an instance suffix" },
    @{ Name = "serial-child-deleted-on-disable"; File = "rdcusrvw.c";
       Old = "            VwStopChild(child, 1);"; New = "            *remove = TRUE; VwStopChild(child, 1);";
       Expected = "remove retains the child while its parent reports it" },
    @{ Name = "serial-child-accepts-wait-wake"; File = "rdcusrvw.c";
       Old = "                 STATUS_NOT_SUPPORTED : STATUS_SUCCESS;"; New = "                 STATUS_SUCCESS : STATUS_SUCCESS;";
       Expected = "serial child refuses WAIT_WAKE" },
    @{ Name = "serial-child-rename-leaves-old-label"; File = "rdcusrvw.c";
       Old = '        status = VwWrite(hardware, L"FriendlyName", friendly);'; New = '        status = VwWrite(hardware, L"FriendlyName", child->Friendly);';
       Expected = "an edited number updates SERIALCOMM and FriendlyName" },
    @{ Name = "serial-child-shares-interface-index"; File = "rdcusrvw.c";
       Old = "        Info->PortIndex : Info->Interface;"; New = "        Info->PortIndex : 0;";
       Expected = "functions of the same adapter keep distinct port indices" },
    @{ Name = "serial-child-shares-adapter-index"; File = "rdcusrvw.c";
       Old = "        Info->PortIndex : Info->Interface;"; New = "        (Info->PortIndex & 0) + Info->Interface : Info->Interface;";
       Expected = "MosChip siblings use distinct channel suffixes" },
    @{ Name = "serial-child-forgets-number"; File = "rdcusrvw.c";
       Old = "    if (child->Instance[0] != RDCUSR_WD_SESSION_ID)`r`n        choice.Kept = VwKept(hardware);"; New = "    if (child->Instance[0] != RDCUSR_WD_SESSION_ID)`r`n        choice.Kept = VwKept(hardware) & 0;";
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
    @{ Name = "stub-opens-wrong-root"; File = "rdcusrpd.c";
       Old = "key = RdcuPdRegOpen(RDCUSR_VX_HKLM, RDCUSR_VX_ENTRY_KEY);";
       New = "key = RdcuPdRegOpen(0x80000006UL, RDCUSR_VX_ENTRY_KEY);";
       Expected = "RdcuPdLoadEntry() == control" },
    @{ Name = "stub-trusts-only-registry-tag"; File = "rdcusrvp.c";
       Old = "    if (tag != value)"; New = "    if (tag != value && !tag)";
       Expected = "RdcuPdLoadEntry() == 0 && g_stubWhy.Reason == RDCUSR_VP_TAG" },
    @{ Name = "serial-begin-leaves-stale-entry"; File = "rdcusrvx.c";
       Old = "        result = VxDeleteEntry(key);`r`n        if (result != ERROR_SUCCESS) {";
       New = "        result = ERROR_SUCCESS;`r`n        if (result != ERROR_SUCCESS) {";
       Expected = "Begin clears both stale values before publication" },
    @{ Name = "serial-publish-leaves-partial-tag"; File = "rdcusrvx.c";
       Old = "cleanup = VxDeleteEntry(key);"; New = "cleanup = ERROR_SUCCESS;";
       Expected = "Failed callback write removes the partial tag" },
    @{ Name = "serial-unload-leaves-entry"; File = "rdcusrwd.c";
       Old = "        RdcuVxClearEntry();"; New = "        (void)Driver;";
       Expected = "Unload removes both hand-over values" },
    @{ Name = "cleanup-admits-requests"; File = "rdcusrnt.c";
       Old = "p->Cleaned = TRUE;"; New = "p->Cleaned = FALSE;" },
    @{ Name = "xoff-shares-write-pull"; File = "rdcusrnt.c";
       Old = "if (p->XoffIrp != NULL)`r`n            break;";
       New = "if (p->XoffIrp != NULL && sl->MajorFunction != IRP_MJ_WRITE)`r`n            break;" },
    @{ Name = "ftdi-drops-synthetic-overrun"; File = "rdcusrnt.c";
       Old = "if (!p->PacketStatus || (state & UCIF_SS_RX_LOST))";
       New = "if (!p->PacketStatus)" },
    @{ Name = "break-quotes-nonzero-tail"; File = "rdcusrnt.c";
       Old = "if (!p->CharacterStatus && (n + 1 != len || data[n] != 0))"; New = "if (!p->CharacterStatus && n + 1 != len)" },
    @{ Name = "purge-leaves-xoff"; File = "rdcusrnt.c";
       Old = "            NtEndXoff(p, STATUS_CANCELLED, &done);`r`n"; New = "" },
    @{ Name = "chars-accept-escape"; File = "rdcusrnt.c";
       Old = "if (escape && (escape == cand.XonChar || escape == cand.XoffChar))";
       New = "if (escape && escape == cand.XonChar && escape == cand.XoffChar)" },
    @{ Name = "xoff-counts-flow"; File = "rdcusrnt.c";
       Old = "    /* An errored byte will be quoted as data, even if it equals XON or XOFF. */`r`n    if (p->Escape == 0 || !(state & (AC_SS_PARITY | AC_SS_FRAMING |`r`n                                    (p->CharacterStatus ? AC_SS_BREAK : 0))))`r`n        len = AcRxFilter(&p->Dcb, &p->Flow, data, len, &actions);`r`n    NtXoffReceive(p, len);";
       New = "    NtXoffReceive(p, len);`r`n    /* An errored byte will be quoted as data, even if it equals XON or XOFF. */`r`n    if (p->Escape == 0 || !(state & (AC_SS_PARITY | AC_SS_FRAMING |`r`n                                    (p->CharacterStatus ? AC_SS_BREAK : 0))))`r`n        len = AcRxFilter(&p->Dcb, &p->Flow, data, len, &actions);" },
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
    @{ Name = "read-no-kick-rx"; File = "rdcusrnt.c"; Old = "        p->Kicks |= UCK_RX;`r`n        NT_DONE(irp)"; New = "        NT_DONE(irp)" },
    @{ Name = "settings-kept-on-refusal"; File = "rdcusrnt.c"; Old = "    if (NT_SUCCESS(s)) {`r`n        KeAcquireSpinLock(&p->Lock, &irql);`r`n        p->Dcb = cand;"; New = "    KeAcquireSpinLock(&p->Lock, &irql);`r`n    p->Dcb = cand;`r`n    KeReleaseSpinLock(&p->Lock, irql);`r`n    if (NT_SUCCESS(s)) {`r`n        KeAcquireSpinLock(&p->Lock, &irql);`r`n        p->Dcb = cand;" },
    @{ Name = "control-no-retry"; File = "rdcusrnt.c"; Old = "        if (rc != RDCUSR_E_FULL) {`r`n            break;`r`n        }`r`n        NtSleep(NT_STEP_MS);"; New = "        break;" },
    @{ Name = "close-not-held"; File = "rdcusrnt.c"; Old = "        if (a != NT_ADMIT_SHUT) {`r`n            break;`r`n        }"; New = "        if (a != NT_ADMIT_SHUT || a == NT_ADMIT_SHUT) {`r`n            break;`r`n        }" },
    @{ Name = "leaving-admits"; File = "rdcusrnt.c"; Old = "    p->Admit = NT_ADMIT_SHUT;"; New = "    p->Admit = NT_ADMIT_OPEN;" },
    @{ Name = "gone-not-ended"; File = "rdcusrnt.c"; Old = "    NtEndAll(p, STATUS_NO_SUCH_DEVICE, &done);"; New = "    ;" },
    @{ Name = "names-kept"; File = "rdcusrnt.c"; Old = "    if (!p->Linked) {`r`n"; New = "    if (p->Linked || !p->Linked) {`r`n" },
    @{ Name = "nt-ignores-kept-number"; File = "rdcusrnt.c";
       Old = "    scan->DeviceName = p->DevName;"; New = "    scan->Choice.Kept = 0; scan->DeviceName = p->DevName;";
       Expected = "NT replug keeps its higher free COM number" },
    @{ Name = "nt-ignores-absent-reservations"; File = "rdcusrnt.c";
       Old = "    else`r`n        AcNotePortName(&scan->Choice, com, chars, 0);";
       New = "    else if (scan->DeviceName != NULL)`r`n        AcNotePortName(&scan->Choice, com, chars, 0);";
       Expected = "an absent NT adapter reserves its COM number" },
    @{ Name = "nt-own-stale-name-is-foreign"; File = "rdcusrnt.c";
       Old = "scan->DeviceName != NULL && NtSameName(scan->DeviceName, name)";
       New = "scan->DeviceName == NULL && scan->DeviceName != NULL";
       Expected = "NT open-handle replug reclaims its own stale SERIALCOMM value" },
    @{ Name = "nt-empty-scan"; File = "rdcusrnt.c";
       Old = "    if (name == NULL || type != REG_SZ)" + [Environment]::NewLine + "        return STATUS_SUCCESS;";
       New = '    (void)type;';
       Expected = "NT empty SERIALCOMM callback does not fault" },
    @{ Name = "nt-read-always-pending"; File = "rdcusrnt.c";
       Old = 'if (RdcuSrNtReadDone(&plan, len, ring, now, now, now) == RDCUSR_NT_DONE &&';
       New = 'if (!rd && RdcuSrNtReadDone(&plan, len, ring, now, now, now) == RDCUSR_NT_DONE &&';
       Expected = "NT empty immediate read completes inline" },
    @{ Name = "nt-read-bypasses-queue"; File = "rdcusrnt.c";
       Old = 'if (rd && IsListEmpty(&p->ReadQ) && !Irp->Cancel)';
       New = 'if (rd && !Irp->Cancel)';
       Expected = "NT immediate read waits behind a queued read" },
    @{ Name = "nt-inline-read-ring-count"; File = "rdcusrnt.c";
       Old = '            (void)NtServeRead(p, Irp, &plan, len, now, now, &last);';
       New = '            (void)NtServeRead(p, Irp, &plan, len, now, now, &last); p->RxCount = ring;';
       Expected = "NT inline read accounts for bytes taken from the ring" },
    @{ Name = "nt-empty-inline-pokes"; File = "rdcusrnt.c";
       Old = "            if (kick)" + [Environment]::NewLine + "                NtPoke(p);";
       New = '            (void)kick; NtPoke(p);';
       Expected = "NT empty inline read does not queue a DPC" },
    @{ Name = "nt-inline-cancelled"; File = "rdcusrnt.c";
       Old = 'if (rd && IsListEmpty(&p->ReadQ) && !Irp->Cancel)';
       New = 'if (rd && IsListEmpty(&p->ReadQ))';
       Expected = "NT already cancelled immediate read completes as cancelled" },
    @{ Name = "nt-inline-ignores-queued-counter"; File = "rdcusrnt.c";
       Old = "for (e = p->WriteQ.Flink; e != &p->WriteQ; e = e->Flink) {" + [Environment]::NewLine + "        PIRP irp";
       New = "for (e = p->WriteQ.Flink; p->XoffIrp != NULL && e != &p->WriteQ; e = e->Flink) {" + [Environment]::NewLine + "        PIRP irp";
       Expected = "NT immediate read queues behind a queued XOFF counter" },
    @{ Name = "nt-inline-ignores-active-counter"; File = "rdcusrnt.c";
       Old = "    if (p->XoffIrp != NULL)" + [Environment]::NewLine + "        return TRUE;";
       New = '    (void)p->XoffIrp;';
       Expected = "NT immediate read queues while an XOFF counter is active" },
    @{ Name = "nt-log-loses-original-kept"; File = "rdcusrnt.c";
       Old = "        if (p->Fdo != NULL)" + [Environment]::NewLine + "            choice->Kept = 0;";
       New = "        choice->Kept = 0;";
       Expected = "NT link collision logs the original kept number" },
    @{ Name = "nt-keeps-after-failed-map"; File = "rdcusrnt.c";
       Old = "scan.Mapped && scan.Identity[0] != 0";
       New = "scan.Identity[0] != 0";
       Expected = "NT failed SERIALCOMM write prevents a kept write" },
    @{ Name = "nt-ignores-serialcomm"; File = "rdcusrnt.c";
       Old = "    scan->LiveScan = NtScanTable(RTL_REGISTRY_DEVICEMAP, L`"SERIALCOMM`", query, scan);";
       New = "    scan->LiveScan = TRUE;"; Expected = "another SERIALCOMM value blocks an NT kept number" },
    @{ Name = "nt-does-not-rewrite-number"; File = "rdcusrnt.c";
       Old = "scan.Identity[0] != 0 && scan.KeepScan && scan.LiveScan) {";
       New = "scan.Identity[0] != 0 && scan.KeepScan && scan.LiveScan && scan.Choice.Kept == 0) {";
       Expected = "NT writes back the replacement number" },
    @{ Name = "nt-no-number-lock"; File = "rdcusrnt.c";
       Old = "#define NtAcquireNumber() RdcuClAwWaitSignal(&NtNumberLock)`r`n#define NtReleaseNumber() ((void)KeSetEvent(&NtNumberLock, IO_NO_INCREMENT, FALSE))";
       New = "#define NtAcquireNumber() ((void)0)`r`n#define NtReleaseNumber() ((void)0)"; Expected = "second NT arrival waits through the first link publication" },
    @{ Name = "nt-ignores-kept-scan-status"; File = "rdcusrnt.c";
       Old = "scan.Identity[0] != 0 && scan.KeepScan && scan.LiveScan";
       New = "scan.Identity[0] != 0 && (scan.KeepScan || !scan.KeepScan) && scan.LiveScan";
       Expected = "partial NT kept-number scan does not write kept numbers" },
    @{ Name = "nt-ignores-live-scan-status"; File = "rdcusrnt.c";
       Old = "scan.Identity[0] != 0 && scan.KeepScan && scan.LiveScan";
       New = "scan.Identity[0] != 0 && scan.KeepScan && (scan.LiveScan || !scan.LiveScan)";
       Expected = "partial NT SERIALCOMM scan does not write kept numbers" },
    @{ Name = "nt-accepts-junk-number"; File = "rdcusrnt.c";
       Old = "if (name == NULL || type != REG_SZ)";
       New = "if (name == NULL || (type != REG_SZ && type != REG_DWORD))";
       Expected = "NT ignores junk kept COM values" },
    @{ Name = "nt-keeps-arrival-sequence"; File = "rdcusrid.c";
       Old = "            return tail - 1;"; New = "            return chars;";
       Expected = "NT arrival sequence does not change the kept number" },
    @{ Name = "nt-shares-identity"; File = "rdcusrnt.c";
       Old = "if (other != p && NtSameName(p->Identity, other->Identity)) {";
       New = "if (other == p && other != p && NtSameName(p->Identity, other->Identity)) {";
       Expected = "identical present NT adapters have separate kept entries" },
    @{ Name = "nt-ignores-location"; File = "rdcusrid.c";
       Old = "        if (located && !qualified) {";
       New = "        if (located && !qualified && bytes == 0) {";
       Expected = "a moved serial-less NT adapter has a different identity" },
    @{ Name = "nt-hashes-location-with-route"; File = "rdcusrid.c";
       Old = "        if (located && !qualified) {"; New = "        if (located) {";
       Expected = "NT qualified route keeps its number when location changes" },
    @{ Name = "names-at-left"; File = "rdcusrnt.c"; Old = "    NtUnpublish(p);`r`n"; New = "    (void)NtUnpublish;`r`n" },
    @{ Name = "not-exclusive"; File = "rdcusrnt.c"; Old = "    if (p->Open) {`r`n        KeReleaseSpinLock(&p->Lock, irql);"; New = "    if (p->Open && p->Open == 2) {`r`n        KeReleaseSpinLock(&p->Lock, irql);" },
    @{ Name = "open-no-wait"; File = "rdcusrnt.c"; Old = "        if (rc != RDCUSR_E_BUSY) {`r`n            break;`r`n        }`r`n        NtSleep(NT_STEP_MS);"; New = "        break;" },
    @{ Name = "free-list-unused"; File = "rdcusrnt.c"; Old = "        if (!p->InUse && !p->Open && (p->Self == NULL) == native) {"; New = "        if (!p->InUse && !p->Open && (p->Self == NULL) == native && native) {" },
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
    @{ Name = "event-no-gate"; File = "rdcusrvp.c"; Old = "    if (VpEnter(p)) {`r`n        for (;;) {"; New = "    if (VpEnter(p) || !p->Closing) {`r`n        for (;;) {" },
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
    @{ Name = "serial-child-own-enum-name"; File = "rdcusrvw.c";
       Old = "AcNotePortName(&scan->Choice, scan->Data, bytes, own);";
       New = "AcNotePortName(&scan->Choice, scan->Data, bytes, own && depth != 0);";
       Expected = "a serial-less replug keeps its hardware key and COM number" },
    @{ Name = "serial-child-binds-other-devnode"; File = "rdcusrvp.c";
       Old = "        owner = UvSlotOf(number);";
       New = "        owner = UvSlotOf(number); if (s && !s->Devnode) s = owner;";
       Expected = "swapped first name cannot bind a different child" },
    @{ Name = "vx-entry-tag-unchecked"; File = "rdcusrvp.c"; Old = "    if (entry->BootTag != tag)"; New = "    tag = entry->BootTag;`r`n    if (entry->BootTag != tag)" },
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
    @{ Name = "gone-open"; File = "rdcusrvp.c"; Old = "    } else if (s->Admit != VP_ADMIT_OPEN || s->Core == 0 || s->QueryRemove || s->NeverStarted || s->QueryStop || s->Stopped || s->Renaming) {"; New = "    } else if (s->Core == 0 || s->QueryRemove || s->NeverStarted || s->QueryStop || s->Stopped || s->Renaming) {" },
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
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt -d_X86_=1 -dRDCUSR_VX_HOST @Opt @($incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$Dir\" @srcs *> $log; $LASTEXITCODE }
    } elseif ($Tool -eq "wdk64") {
        # The amd64 image's form: _AMD64_ in place of _X86_ (rdcusrwd.h); the
        # WDK's DLL CRT is the older system one (tests\host\rdcunopt.h).
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX /D_AMD64_=1 /DRDCUSR_VX_HOST /DRDCU_TEST_LEGACY_CRT @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX /D_AMD64_=1 /DRDCUSR_VX_HOST /DRDCU_TEST_LEGACY_CRT @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX /D_X86_=1 /DRDCUSR_VX_HOST @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX /D_X86_=1 /DRDCUSR_VX_HOST @Opt @($incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$Dir\" @srcs *> $log }; $LASTEXITCODE }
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
    param([string]$Name, [string]$Tool, [string[]]$Opt, [object[]]$List = $Tests)
    $ok = $true
    foreach ($t in $List) {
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
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") })
    if ($recipesOnly) { $legs = @($legs[0]) }
    $runMsvc6 = $recipesOnly -or $Compiler -contains "msvc6"
    if (-not $runMsvc6) {
        Write-Host "msvc6: NOT RUN (not in -Compiler), nor the x86 altered copies"
    } elseif ($NoMsvc6 -ne "") {
        Write-Host "msvc6: NOT RUN ($NoMsvc6), nor the x86 altered copies"
        $bad = $true
        $runMsvc6 = $false
    } else {
        $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
        $env:INCLUDE = "$m\VC98\INCLUDE"
        $env:LIB = "$m\VC98\LIB"
        foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }
    }

    # The altered copies' build, read by the body: the x86 ones first.
    $MuTests = $Tests
    $MuTool = "cl"
    $MuOpt = @("/MD", "/Za", "/Od")
    # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
    $MutantBody = {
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
            foreach ($t in $MuTests) {
                if ($t.Units -notcontains $mu.File) { continue }
                $exe = Build-One $t $dir $MuTool $MuOpt $dir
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
    if (-not $NoMutants -and -not $bad -and $runMsvc6) {
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body $MutantBody
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host "altered copies: $caught of $($Mutants.Count) caught"
    }

    if ($recipesOnly) {
    } elseif ($Compiler -notcontains "ow") {
        Write-Host "ow: NOT RUN (not in -Compiler)"
    } elseif (-not $env:WATCOM) {
        Write-Host "ow: NOT RUN (WATCOM)"
        if ($Named) { $bad = $true }
    } else {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$($env:WATCOM)\binw;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        $env:LIB = $null
        if (-not (Run-Leg "ow" "ow" @("-ox"))) { $bad = $true }
    }

    # The amd64 leg and its altered copies (record 0038, section 13).
    if ($recipesOnly) {
    } elseif ($Compiler -notcontains "wdk64") {
        Write-Host "wdk64: NOT RUN (not in -Compiler), nor the amd64 altered copies"
    } elseif (-not $env:RDCU_WDK71) {
        Write-Host "wdk64: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
        if ($Named) { $bad = $true }
    } else {
        $w = $env:RDCU_WDK71
        $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
        $env:INCLUDE = "$w\inc\crt;$w\inc\api"
        $env:LIB = "$w\lib\crt\amd64;$w\lib\wnet\amd64"
        $leg64 = Run-Leg "wdk64" "wdk64" @("/MD", "/O2") $Tests64
        if (-not $leg64) { $bad = $true }
        if (-not $NoMutants -and $leg64) {
            $MuTests = $Tests64
            $MuTool = "wdk64"
            $MuOpt = @("/MD", "/Od")
            $verdicts = Invoke-AlteredCopies -Items $Mutants64 -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar64") -Body $MutantBody
            $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
            if ($caught -ne $Mutants64.Count) { $bad = $true }
            Write-Host "wdk64 altered copies: $caught of $($Mutants64.Count) caught"
        }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}

if ($bad) { exit 1 }
exit 0
