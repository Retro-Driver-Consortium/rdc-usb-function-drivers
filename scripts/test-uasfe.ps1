# test-uasfe.ps1 - the host tests of the UAS WDM front end (design record
# 0037, section 11; question 705): tests\host\rdcuastf.c, the field map
# src\basic\uas\rdcuasfm.c over the storage front end's SRB part
# (src\basic\storage\rdcumsfs.c) and the UAS core's direction table
# (rdcuasiu.c); and tests\host\rdcuaswt.c, the front end's rdcuasfd.c and
# rdcuaspd.c over the test's small kernel (tests\host\uaswdm) with a WDM
# host, a UAS engine and a platform helper of the test's, linked with the
# field map, the SRB part, the pure part (rdcuaswp.c: the ids, pass-through
# and SMART), the decisions (rdcuasdc.c, for uasBytes and uasClear),
# rdcuasiu.c and src\common\rdcuclut.c, the two arrived units at /W3 as
# their own suite builds them. Built with MSVC 6.0 (x86: /W4 /WX, as C with /Za,
# unoptimized and with /O2), with Open Watcom 2's wcl386 and, where
# RDCU_WDK71 (else tools\WinDDK71) holds the WDK 7.1, with its amd64 compiler; run on the build
# host; then the altered copies of rdcuasfm.c, rdcuasfd.c and rdcuaspd.c,
# each built into both tests, of which at least one must fail; and
# tests\host\rdcuastb.c, the bus's records (src\basic\uas\rdcuasbr.c, record
# 0037, section 17.5) with UasFailPack (rdcuasdc.c) and rdcuasiu.c, the
# altered copies of rdcuasbr.c built into it and into rdcuaswt.c's test.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-uasfe.ps1
#       [-NoMutants] [-AlterJobs <n>] [-MutantSeconds <n>] [-Rebuild] [-Out <dir>]
#
# Every test is built at every run. Exit 0 when each test built with no warning
# and passed and every altered copy was caught; 1 otherwise. Without WATCOM
# or the WDK 7.1 (RDCU_WDK71, else tools\WinDDK71) that leg is not run and the run says so.
#
# Each altered copy's test runs for at most -MutantSeconds (default 60; the
# real tests take a few seconds). A copy whose test is still running then is
# stopped and counted as TIMED OUT, a class of its own: the record asks that
# each altered copy fail a check, and a run that never ends has failed none,
# so a copy with a test that timed out is not counted as caught (even where
# its other test failed a check), is named in the output with the count, and
# the run ends with 1.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
    [switch]$MapperOnly,
    [ValidateRange(1, 2147483)][int]$MutantSeconds = 60,
    [string]$Out = "",
    [int]$AlterJobs = 0
)

$ErrorActionPreference = "Stop"
Set-StrictMode -Version 2.0
$Root = (Resolve-Path -LiteralPath (Join-Path $PSScriptRoot "..")).Path
. (Join-Path $PSScriptRoot "host-test-manifest.ps1")
# The altered copies run on -AlterJobs workers (altpar.ps1): half the processors, at most 4, when not given; 1 runs them one after another.
. (Join-Path $PSScriptRoot "altpar.ps1")
$AltJobs = Get-AlterJobs $AlterJobs
# RDCU_WDK71 wins when set; else tools\WinDDK71, as test-mswd.ps1 finds it.
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
# RDCU_WDK71 wins when set; else tools\WinDDK71 (the amd64 legs run without an environment variable).
if (-not $env:RDCU_WDK71) { $kitDir = Join-Path $Root "tools\WinDDK71"; if (Test-Path -LiteralPath (Join-Path $kitDir "bin\x86\amd64\cl.exe")) { $env:RDCU_WDK71 = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\uasfe-test" }
$Out = Resolve-HostTestOut $Out
$Uas = Join-Path $Root "src\basic\uas"
$Cdrom = Join-Path $Root "src\basic\cdrom"
$Storage = Join-Path $Root "src\basic\storage"
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Inc = Join-Path $Root "src\include"
$Host_ = Join-Path $Root "tests\host"
$KFake = Join-Path $Root "tests\host\uaswdm"
# Each test: its name, its own file, the units it links (file -> folder) and its include folders.
$Tests = @(
    @{ Name = "rdcuomct"; Main = "$Host_\rdcuomct.c";
       Units = [ordered]@{ "rdcuomc.c" = $Cdrom };
       Incs = @($Cdrom, $Inc, $Host_) },
    # Arrived policy vectors also exercise altered copies of rdcuaswp.c.
    @{ Name = "rdcuastw"; Main = "$Host_\rdcuastw.c";
       Units = [ordered]@{ "rdcuaswp.c" = $Uas; "rdcuomc.c" = $Cdrom; "rdcuasdc.c" = $Uas; "rdcuasiu.c" = $Uas };
       Lax = @("rdcuaswp.c", "rdcuasdc.c");
       Incs = @($Uas, $Cdrom, $Inc, $Host_) },
    @{ Name = "rdcuastf"; Main = "$Host_\rdcuastf.c";
       Units = [ordered]@{ "rdcuasfm.c" = $Uas; "rdcumsfs.c" = $Storage; "rdcuasiu.c" = $Uas };
       Incs = @($Uas, $Storage, $Inc, $Host_) },
    @{ Name = "rdcuaswt"; Main = "$Host_\rdcuaswt.c";
       Units = [ordered]@{ "rdcuasfd.c" = $Uas; "rdcuasbw.c" = $Uas; "rdcuaspd.c" = $Uas; "rdcuasfv.c" = $Uas; "rdcuasfm.c" = $Uas; "rdcumsfs.c" = $Storage;
                           "rdcumsip.c" = $Storage; "rdcuscmd.c" = $Common;
                           "rdcuaswp.c" = $Uas; "rdcuomc.c" = $Cdrom; "rdcuasdc.c" = $Uas; "rdcuasiu.c" = $Uas; "rdcuclut.c" = $Common; "rdcuasbr.c" = $Uas };
       # arrived token for token from xHCI98 (record 0046, section 6.1): built at the level its own suite
       # (test-uas.ps1) and the image (build-uasfe.ps1) build it, /W3, its implicit narrowing and the SMART
       # plan's variable set in each case that reads it being xHCI98's text, which /W4 names
       Lax = @("rdcuaswp.c", "rdcuasdc.c");
       Incs = @($KFake, $Uas, $Cdrom, $Storage, $Adapt, $Common, $Inc, $Host_) },
    # the bus's records (record 0037, section 17.5), UasFailPack's arrived file at /W3 as above
    @{ Name = "rdcuastb"; Main = "$Host_\rdcuastb.c";
       Units = [ordered]@{ "rdcuasbr.c" = $Uas; "rdcuasdc.c" = $Uas; "rdcuasiu.c" = $Uas };
       Lax = @("rdcuasdc.c");
       Incs = @($Uas, $Inc, $Host_) }
)

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-uasfe.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-uasfe.ps1: no MSVC 6.0 at $m"; exit 1 }

$NL = "`r`n"
# Each altered copy: a name, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "ios-bridge-header-not-published"; File = "rdcuasfv.c"; Old = "fdo->Xport.IosBridgeHeader = RdcuUasMuBridgeHeader();"; New = "fdo->Xport.IosBridgeHeader = 0;" },
    @{ Name = "invalid-request-kb-is-accepted"; File = "rdcuaswp.c"; Old = "value == 128 || value == 256 || value == 512 || value == 1024"; New = "value >= 128 && value <= 1024" },
    @{ Name = "large-ios-ignores-hardware-setting"; File = "rdcuasfd.c"; Old = 'UasReadFieldSetting(open ? key : NULL, "RdcUsbUasMaxRequestKB", requestKB)'; New = 'UasReadFieldSetting(NULL, "RdcUsbUasMaxRequestKB", requestKB)' },
    @{ Name = "large-ios-without-bus-grant"; File = "rdcuasbw.c"; Old = "(policy->Mapper || request > 64) && bytes > busBytes"; New = "policy->Mapper && bytes > busBytes" },
    @{ Name = "pdo-rundown-parent-cleared-early"; File = "rdcuaspd.c"; Old = '    (void)InterlockedCompareExchange(&pdo->Unlinking, 1, 0);'; New = '    pdo->Fdo = NULL; (void)InterlockedCompareExchange(&pdo->Unlinking, 1, 0);' },
    @{ Name = "optical-stop-no-rundown"; File = "rdcuasfd.c"; Old = '        FdOpticalRemove(fdo, (BOOLEAN)(sl->MinorFunction == IRP_MN_SURPRISE_REMOVAL));'; New = '        if (sl->MinorFunction == IRP_MN_SURPRISE_REMOVAL) FdOpticalRemove(fdo, TRUE);' },
    @{ Name = "optical-query-stop-no-veto"; File = "rdcuasfd.c"; Old = ('    case IRP_MN_QUERY_STOP_DEVICE:' + $NL + '        if (!RdcuPlatIsVmm()) {'); New = ('    case IRP_MN_QUERY_STOP_DEVICE:' + $NL + '        if (sl->MinorFunction != IRP_MN_QUERY_STOP_DEVICE && !RdcuPlatIsVmm()) {') },
    @{ Name = "optical-rundown-stale-abort"; File = "rdcuaspd.c"; Old = ('cmd->Victim->OpticalLong &&' + $NL + '                cmd->Victim->InEngine'); New = 'cmd->Victim->OpticalLong' },
    @{ Name = "optical-rundown-cutoff"; File = "rdcuasfd.c"; Old = 'bound.QuadPart = -(LONGLONG)(100000000UL - elapsed);'; New = 'bound.QuadPart = -(LONGLONG)(1200000000UL - elapsed);' },
    @{ Name = "optical-ignore-background"; File = "rdcuasfd.c"; Old = '(fdo->Inst != NULL && RdcuUasOpticalBusy(fdo->Inst))'; New = '(fdo->Inst == NULL && RdcuUasOpticalBusy(fdo->Inst))' },
    @{ Name = "optical-drop-paging"; File = "rdcuaspd.c"; Old = 'cmd->Req.Flags |= RDCUUAS_RF_PAGING;'; New = 'cmd->Req.Flags &= ~RDCUUAS_RF_PAGING;' },
    @{ Name = "optical-forced-power"; File = "rdcuasfd.c"; Old = 'optical = FdOpticalBusy(fdo);'; New = 'optical = (BOOLEAN)!FdOpticalBusy(fdo);' },
    @{ Name = "mmc-qualification-format"; File = "rdcuomc.c"; Old = 'OmEqual(row->Format, format, formatLength)'; New = 'OmEqual(row->Format, format, 4)' },
    @{ Name = "mmc-qualification-flush"; File = "rdcuomc.c"; Old = 'RdcuOmTerminalPersistence && event'; New = 'RdcuOmTerminalPersistence && tur' },
    @{ Name = "optical-old-clamp"; File = "rdcuaspd.c"; Old = 'PdOpticalTimeout(cmd, cmd->PtPlan.RawTimeout);'; New = 'PdOpticalTimeout(cmd, cmd->PtPlan.Timeout);' },
    @{ Name = "optical-native-clamp"; File = "rdcuaspd.c"; Old = 'PdOpticalTimeout(cmd, srb->TimeOutValue);'; New = 'PdOpticalTimeout(cmd, 0);' },
    @{ Name = "optical-pre-cancel"; File = "rdcuaspd.c"; Old = 'cancel = irp->Cancel;'; New = 'cancel = FALSE;' },
    @{ Name = "optical-no-abort"; File = "rdcuaspd.c"; Old = '    cmd->PassCancelled = TRUE;'; New = '    cmd->PassReady = FALSE;' },
    @{ Name = "optical-query-admit"; File = "rdcuasfd.c"; Old = ('            if (busy) {' + $NL + '                PoStartNextPowerIrp(irp);'); New = ('            if (busy && hold == 0) {' + $NL + '                PoStartNextPowerIrp(irp);') },
    @{ Name = "mmc-immed-reject-cdb-byte"; File = "rdcuomc.c"; Old = 'field[1] == 0 && field[2] == 1 &&'; New = 'field[1] == 0 && field[2] != 0 &&' },
    @{ Name = "mmc-deferred-incomplete"; File = "rdcuomc.c"; Old = 'bytes >= 8 && sense[7] <= bytes - 8 &&'; New = 'bytes >= 8 &&' },
    @{ Name = "mmc-probe-any-value"; File = "rdcuomc.c"; Old = '(reply[form->Offset] & form->Mask) == form->Expected);'; New = '(reply[form->Offset] & form->Mask) <= form->Mask);' },
    @{ Name = "mmc-shared-immed"; File = "rdcuomc.c"; Old = 'cdb[1] & row->ImmedMask'; New = 'cdb[1] & 2' },
    @{ Name = "mmc-zero"; File = "rdcuomc.c"; Old = 'seconds > policy->Ceiling ? policy->Ceiling : seconds'; New = 'seconds == 0 || seconds > policy->Ceiling ? policy->Ceiling : seconds' },
    @{ Name = "mmc-pdt"; File = "rdcuomc.c"; Old = 'if (pdt != RDCU_OM_PDT)'; New = 'if (pdt == 0x1F)' },
    @{ Name = "mmc-format-offset"; File = "rdcuomc.c"; Old = 'format[8] >> 2'; New = 'format[7] >> 2' },
    @{ Name = "mmc-format-immed"; File = "rdcuomc.c"; Old = 'format[1] & 2'; New = 'cdb[1] & 2' },
    @{ Name = "mmc-qualification-identity"; File = "rdcuomc.c"; Old = 'OmEqual(row->Identity, identity, RDCU_OM_ID_BYTES)'; New = 'OmEqual(row->Identity, identity, 24)' },
    @{ Name = "mmc-qualification-profile"; File = "rdcuomc.c"; Old = 'row->Profile == profile'; New = 'row->Profile != 0' },
    @{ Name = "mmc-qualification-stale"; File = "rdcuomc.c"; Old = '|| !profileFresh ||'; New = '|| (profileFresh && cdbLength == 0) ||' },
    @{ Name = "mmc-qualification-form"; File = "rdcuomc.c"; Old = 'OmEqual(row->Cdb, cdb, cdbLength)'; New = 'OmEqual(row->Cdb, cdb, 1)' },
    @{ Name = "policy-grid"; File = "rdcuaswp.c"; Old = '(reply->CommandBytes % UAS_BR_POLICY_STEP_BYTES) != 0'; New = '(reply->CommandBytes % UAS_BR_POLICY_STEP_BYTES) == 0' },
    @{ Name = "policy-reserved"; File = "rdcuaswp.c"; Old = 'if (reply->Reserved[i] != 0)'; New = 'if (reply->Reserved[i] == 99)' },
    @{ Name = "devlim-no-bus"; File = "rdcuaswp.c"; Old = 'if (busSource != UAS_BR_TELE_SRC_BUS)'; New = 'if (busSource == 99)' },
    @{ Name = "devlim-tie"; File = "rdcuaswp.c"; Old = 'value + UAS_BR_POLICY_STEP_BYTES / 2UL'; New = 'value + UAS_BR_POLICY_STEP_BYTES / 2UL - 1UL' },
    @{ Name = "devlim-type"; File = "rdcuaswp.c"; Old = 'type != UAS_DEVLIM_REG_DWORD || length != 4UL'; New = 'type != UAS_DEVLIM_REG_DWORD && length != 4UL' },
    @{ Name = "devlim-range"; File = "rdcuaswp.c"; Old = 'value < UAS_DEVLIM_MIN_BYTES || value > UAS_DEVLIM_MAX_BYTES'; New = 'value < 1 || value > 0x400000UL' },
    @{ Name = "fd-policy-refused"; File = "rdcuasbw.c"; Old = '            sent = UAS_POLICY_SENT_REFUSED;'; New = '            sent = UAS_POLICY_SENT_FAILED;' },
    @{ Name = "fd-policy-unsupported"; File = "rdcuasbw.c"; Old = '            sent = UAS_POLICY_SENT_UNSUPPORTED;'; New = '            sent = UAS_POLICY_SENT_FAILED;' },
    @{ Name = "fd-policy-before-limit"; File = "rdcuasbw.c"; Old = '    bytes = UasDeviceLimit(bytes, source, limit.Found, limit.Type,'; New = '    bytes = UasDeviceLimit(bytes, UAS_BR_TELE_SRC_BUS, limit.Found, limit.Type,' },
    @{ Name = "fd-note-commandbytes"; File = "rdcuasbw.c"; Old = '    UasNoteDword(key, L"RdcUsbUasCommandBytes", bytes);'; New = '    UasNoteDword(key, L"RdcUsbUasCommandBytes", (bytes) ^ 1UL);' },
    @{ Name = "fd-note-commandsource"; File = "rdcuasbw.c"; Old = '    UasNoteDword(key, L"RdcUsbUasCommandSource", source);'; New = '    UasNoteDword(key, L"RdcUsbUasCommandSource", (source) ^ 1UL);' },
    @{ Name = "fd-note-commandstatus"; File = "rdcuasbw.c"; Old = '    UasNoteDword(key, L"RdcUsbUasCommandStatus", (ULONG)status);'; New = '    UasNoteDword(key, L"RdcUsbUasCommandStatus", ((ULONG)status) ^ 1UL);' },
    @{ Name = "fd-note-devicelimit"; File = "rdcuasbw.c"; Old = '    UasNoteDword(key, L"RdcUsbUasDeviceLimit", limit);'; New = '    UasNoteDword(key, L"RdcUsbUasDeviceLimit", (limit) ^ 1UL);' },
    @{ Name = "fd-note-devicelimitwhy"; File = "rdcuasbw.c"; Old = '    UasNoteDword(key, L"RdcUsbUasDeviceLimitWhy", why);'; New = '    UasNoteDword(key, L"RdcUsbUasDeviceLimitWhy", (why) ^ 1UL);' },
    @{ Name = "fd-policy-tele-source"; File = "rdcuasbw.c"; Old = '    br->PolicySource = source;'; New = '    br->PolicySource = UAS_BR_TELE_SRC_UNASKED;' },
    @{ Name = "fd-policy-count-unsupported"; File = "rdcuasbw.c"; Old = '            br->PolicyUnsupported++;'; New = '            br->PolicyUnsupported += 0;' },
    @{ Name = "fd-policy-count-malformed"; File = "rdcuasbw.c"; Old = '            br->PolicyMalformed++;'; New = '            br->PolicyMalformed += 0;' },
    @{ Name = "fd-policy-count-transport"; File = "rdcuasbw.c"; Old = '            br->PolicyTransport++;'; New = '            br->PolicyTransport += 0;' },
    @{ Name = "policy-keep-64k"; File = "rdcuaswp.c"; Old = 'iosKB != 0 ? UasRequestKB(iosKB) * 1024UL : RDCUUAS_COMMAND_MAX'; New = 'iosKB != 0 ? UasRequestKB(iosKB) * 1024UL : UAS_POLICY_FALLBACK_BYTES' },
    @{ Name = "policy-vmm-unbounded"; File = "rdcuasbw.c"; Old = 'RdcuPlatIsVmm() && !policy->Mapper'; New = 'RdcuPlatIsVmm() && 0' },
    @{ Name = "policy-adapter-ignored"; File = "rdcuaswp.c"; Old = 'pipeCeiling < commandCeiling ? pipeCeiling : commandCeiling'; New = 'pipeCeiling > commandCeiling ? pipeCeiling : commandCeiling' },
    @{ Name = "fd-policy-missing"; File = "rdcuasfd.c"; Old = 'RDCUCL_WH_IF_MATCH, FdPolicy, &policy'; New = 'RDCUCL_WH_IF_MATCH, policy.Lower == NULL ? FdPolicy : NULL, &policy' },
    @{ Name = "br-policy-source"; File = "rdcuasbr.c"; Old = '    w[UAS_BR_TELE_POLICY_SOURCE] = br->PolicySource;'; New = '    w[UAS_BR_TELE_POLICY_SOURCE] = UAS_BR_TELE_SRC_UNASKED;' },
    @{ Name = "br-policy-count-unsupported"; File = "rdcuasbr.c"; Old = '    w[UAS_BR_TELE_UNSUPPORTED] = br->PolicyUnsupported;'; New = '    w[UAS_BR_TELE_UNSUPPORTED] = 0;' },
    @{ Name = "br-policy-count-malformed"; File = "rdcuasbr.c"; Old = '    w[UAS_BR_TELE_MALFORMED] = br->PolicyMalformed;'; New = '    w[UAS_BR_TELE_MALFORMED] = 0;' },
    @{ Name = "br-policy-count-transport"; File = "rdcuasbr.c"; Old = '    w[UAS_BR_TELE_TRANSPORT] = br->PolicyTransport;'; New = '    w[UAS_BR_TELE_TRANSPORT] = 0;' },
    @{ Name = "fm-head"; File = "rdcuasfm.c"; Old = '        req->Attribute = UAS_TASK_HEAD_OF_QUEUE;'; New = '        req->Attribute = UAS_TASK_SIMPLE;' },
    @{ Name = "fm-ordered"; File = "rdcuasfm.c"; Old = '        req->Attribute = UAS_TASK_ORDERED;'; New = '        req->Attribute = UAS_TASK_SIMPLE;' },
    @{ Name = "fm-no-sense"; File = "rdcuasfm.c"; Old = 'RDCUUAS_RF_NO_SENSE : 0UL'; New = '0UL : 0UL' },
    @{ Name = "fm-timeout"; File = "rdcuasfm.c"; Old = '    req->TimeoutS = plan->TimeOutValue;'; New = '    req->TimeoutS = 0;' },
    @{ Name = "fm-kept"; File = "rdcuasfm.c"; Old = '(unsigned int)RDCUUAS_SRB_KEPT, out);'; New = '0U, out);' },
    @{ Name = "fm-overrun"; File = "rdcuasfm.c"; Old = ('    case RDCUUAS_SRB_DATA_OVERRUN:' + "`r`n"); New = '' },
    @{ Name = "fm-mask"; File = "rdcuasfm.c"; Old = '    switch (RDCUUAS_SRB_STATUS(srbStatus)) {'; New = '    switch (srbStatus) {' },
    @{ Name = "fm-cancelled"; File = "rdcuasfm.c"; Old = '        return RDCUUAS_FM_ST_CANCELLED;'; New = '        return RDCUUAS_FM_ST_IO_DEVICE_ERROR;' },
    @{ Name = "fm-timeout-status"; File = "rdcuasfm.c"; Old = '        return RDCUUAS_FM_ST_IO_TIMEOUT;'; New = '        return RDCUUAS_FM_ST_IO_DEVICE_ERROR;' },
    @{ Name = "fm-in-mdl-offset"; File = "rdcuasfm.c"; Old = '    if (offset > byteCount) {'; New = '    if (offset > byteCount + 0x10000UL) {' },
    @{ Name = "fm-at-once-busy"; File = "rdcuasfm.c"; Old = ('        return RDCUUAS_FM_ST_DEVICE_BUSY;' + "`r`n" + '    case RDCUUAS_SRB_NO_DEVICE:' + "`r`n" + '        return RDCUUAS_FM_ST_NO_SUCH_DEVICE;' + "`r`n" + '    default:'); New = ('        return RDCUUAS_FM_ST_INVALID_REQUEST;' + "`r`n" + '    case RDCUUAS_SRB_NO_DEVICE:' + "`r`n" + '        return RDCUUAS_FM_ST_NO_SUCH_DEVICE;' + "`r`n" + '    default:') },
    @{ Name = "fd-bind-before-down"; File = "rdcuasfd.c"; Old = ('        s = FdDownWait(fdo, irp);' + "`r`n" + '        if (NT_SUCCESS(s)) {' + "`r`n" + '            s = FdBind(fdo);' + "`r`n" + '        }'); New = ('        s = FdBind(fdo);' + "`r`n" + '        if (NT_SUCCESS(s)) {' + "`r`n" + '            s = FdDownWait(fdo, irp);' + "`r`n" + '        }') },
    @{ Name = "fd-interface-zero"; File = "rdcuasfd.c"; Old = 'NULL, RDCUCL_WH_IF_MATCH, FdPolicy, &policy);'; New = 'NULL, 0, FdPolicy, &policy);' },
    @{ Name = "fd-image-not-given"; File = "rdcuasfd.c"; Old = '    RdcuClAwImage(driver);'; New = '    (void)0;' },
    @{ Name = "fd-units-under-vmm"; File = "rdcuasfd.c"; Old = ('    if (!UasFeSrbChildren(fdo)) {' + "`r`n" + '        for'); New = ('    if (fdo->UnitCount == 0xFFFFFFFFUL) {' + "`r`n" + '        for') },
    @{ Name = "fd-no-invalidate"; File = "rdcuasfd.c"; Old = '        IoInvalidateDeviceRelations(fdo->Pdo, BusRelations);'; New = '' },
    @{ Name = "fd-unit-not-kept"; File = "rdcuasfd.c"; Old = 'fdo->Units[j]->Lun != info->Lun[i]'; New = 'fdo->Units[j]->Lun != 0xFFFFFFFFUL' },
    @{ Name = "fd-absent-present"; File = "rdcuasfd.c"; Old = '        fdo->Units[j]->Present = seen[j];'; New = '        fdo->Units[j]->Present = TRUE;' },
    @{ Name = "fd-relations-unreferenced"; File = "rdcuasfd.c"; Old = ('            ObReferenceObject(fdo->Units[i]->Self);' + "`r`n"); New = '' },
    @{ Name = "fd-relations-old-dropped"; File = "rdcuasfd.c"; Old = '    for (n = 0; n < had; n++) {'; New = '    for (n = 0; n < 0; n++) {' },
    @{ Name = "fd-thread-not-ended"; File = "rdcuasfd.c"; Old = ('    FdThreadEnd(fdo);' + "`r`n"); New = ('    (void)FdThreadEnd;' + "`r`n") },
    @{ Name = "fd-join-no-handle"; File = "rdcuasfd.c"; Old = ('            (void)ZwWaitForSingleObject(fdo->ThreadHandle, FALSE, NULL);' + "`r`n"); New = '' },
    @{ Name = "fd-join-no-object"; File = "rdcuasfd.c"; Old = ('            (void)KeWaitForSingleObject(fdo->ThreadObj, Executive, KernelMode, FALSE, NULL);' + "`r`n"); New = '' },
    @{ Name = "fd-join-98-object"; File = "rdcuasfd.c"; Old = ('        if (fdo->JoinThread) {' + "`r`n" + '            (void)KeWaitForSingleObject(fdo->ThreadObj'); New = ('        if (fdo->JoinThread || !fdo->JoinThread) {' + "`r`n" + '            (void)KeWaitForSingleObject(fdo->ThreadObj') },
    @{ Name = "fd-join-98-handle"; File = "rdcuasfd.c"; Old = ('        if (fdo->JoinThread) {' + "`r`n" + '            (void)ZwWaitForSingleObject'); New = ('        if (fdo->JoinThread || !fdo->JoinThread) {' + "`r`n" + '            (void)ZwWaitForSingleObject') },
    @{ Name = "fd-join-version"; File = "rdcuasfd.c"; Old = 'fdo->JoinThread = (BOOLEAN)(RdcuPlatIsNt() && IoIsWdmVersionAvailable(1, 0x10));'; New = 'fdo->JoinThread = (BOOLEAN)(RdcuPlatIsNt() && IoIsWdmVersionAvailable(1, 0x00));' },
    @{ Name = "fd-join-pause-on-nt"; File = "rdcuasfd.c"; Old = ('    if (!fdo->JoinThread) {' + "`r`n" + '        pause.QuadPart'); New = ('    if (fdo->ThreadRuns) {' + "`r`n" + '        pause.QuadPart') },
    @{ Name = "fd-join-no-pause"; File = "rdcuasfd.c"; Old = ('        (void)KeDelayExecutionThread(KernelMode, FALSE, &pause);' + "`r`n"); New = '' },
    @{ Name = "fd-join-pause-short"; File = "rdcuasfd.c"; Old = '        pause.QuadPart = -100000;'; New = '        pause.QuadPart = -10000;' },
    @{ Name = "fd-join-no-end-wait"; File = "rdcuasfd.c"; Old = ('    RdcuClAwWaitSignal(&fdo->Ended);' + "`r`n"); New = '' },
    @{ Name = "fd-join-single-end-wait"; File = "rdcuasfd.c"; Old = 'RdcuClAwWaitSignal(&fdo->Ended);'; New = '(void)KeWaitForSingleObject(&fdo->Ended, Executive, KernelMode, FALSE, NULL);'; Expected = "an early end wait retries before the UAS worker is released" },
    @{ Name = "fd-end-not-set"; File = "rdcuasfd.c"; Old = ('    (void)KeSetEvent(&fdo->Ended, IO_NO_INCREMENT, FALSE);' + "`r`n"); New = '' },
    @{ Name = "fd-end-not-initialized"; File = "rdcuasfd.c"; Old = ('    KeInitializeEvent(&fdo->Ended, NotificationEvent, FALSE);' + "`r`n"); New = '' },
    @{ Name = "fd-join-object-kept"; File = "rdcuasfd.c"; Old = ('        ObDereferenceObject(fdo->ThreadObj);' + "`r`n"); New = '' },
    @{ Name = "fd-kept-deleted"; File = "rdcuasfd.c"; Old = ('        if (!fdo->Kept) {' + "`r`n" + '            IoDeleteDevice(fdo->Self);'); New = ('        if (fdo->Kept || !fdo->Kept) {' + "`r`n" + '            IoDeleteDevice(fdo->Self);') },
    @{ Name = "fd-remove-not-unbound"; File = "rdcuasfd.c"; Old = ('        FdOpticalRemove(fdo, FALSE);' + $NL + '        FdUnbind(fdo);'); New = '        FdOpticalRemove(fdo, FALSE);' },
    @{ Name = "fd-power-iocalldriver"; File = "rdcuasfd.c"; Old = '    s = PoCallDriver(fdo->Lower, irp);'; New = '    s = IoCallDriver(fdo->Lower, irp);' },
    @{ Name = "fd-thread-failure-kept"; File = "rdcuasfd.c"; Old = ('        RdcuClWhStop(host);' + "`r`n" + '        RdcuClWhDelete(host);' + "`r`n" + '        return STATUS_INSUFFICIENT_RESOURCES;'); New = '        return STATUS_INSUFFICIENT_RESOURCES;' },
    @{ Name = "pd-data-offset"; File = "rdcuaspd.c"; Old = '    return sys + offset;'; New = '    return sys;' },
    @{ Name = "pd-data-unchecked"; File = "rdcuaspd.c"; Old = ('        *bad = TRUE;' + "`r`n"); New = ('        *bad = FALSE;' + "`r`n") },
    @{ Name = "pd-mapped-again"; File = "rdcuaspd.c"; Old = '    if ((mdl->MdlFlags & (MDL_MAPPED_TO_SYSTEM_VA | MDL_SOURCE_IS_NONPAGED_POOL)) != 0) {'; New = '    if (count == 0xFFFFFFFFUL) {' },
    @{ Name = "pd-kept-completed"; File = "rdcuaspd.c"; Old = ('    if (a.Kept) {' + "`r`n" + '        RdcuClUtLog'); New = ('    if (a.Kept == 2) {' + "`r`n" + '        RdcuClUtLog') },
    @{ Name = "pd-sense-not-copied"; File = "rdcuaspd.c"; Old = ('        RdcuClUtCopy(srb->SenseInfoBuffer, cmd->Sense, a.SenseCopy);' + "`r`n"); New = '' },
    @{ Name = "fm-past-hold"; File = "rdcuasfm.c"; Old = '        req->Flags |= RDCUUAS_RF_PAST_HOLD;'; New = '        req->Flags |= 0UL;' },
    @{ Name = "pd-lock-ignored"; File = "rdcuaspd.c"; Old = '    st = hold ? RdcuUasHoldLun(inst, pdo->Lun) : RdcuUasReleaseLun(inst, pdo->Lun);'; New = '    st = (hold && pdo != NULL) ? RDCUCL_OK : RDCUCL_OK;' },
    @{ Name = "pd-unlock-holds"; File = "rdcuaspd.c"; Old = '    st = hold ? RdcuUasHoldLun(inst, pdo->Lun) : RdcuUasReleaseLun(inst, pdo->Lun);'; New = '    st = hold ? RdcuUasHoldLun(inst, pdo->Lun) : RdcuUasHoldLun(inst, pdo->Lun);' },
    @{ Name = "pd-hold-refusal-ignored"; File = "rdcuaspd.c"; Old = '                                 st == RDCUCL_E_PARAM ? RDCUUAS_SRB_INVALID_REQUEST :'; New = '                                 st == RDCUCL_E_PARAM ? RDCUUAS_SRB_SUCCESS :' },
    @{ Name = "pd-hold-no-engine"; File = "rdcuaspd.c"; Old = ('    if (inst == NULL) {' + "`r`n" + '        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_NO_DEVICE);' + "`r`n" + '    }' + "`r`n" + '    st = hold'); New = ('    if (inst == NULL) {' + "`r`n" + '        return PdSrbAtOnce(irp, srb, RDCUUAS_SRB_SUCCESS);' + "`r`n" + '    }' + "`r`n" + '    st = hold') },
    @{ Name = "pd-abort-active-missed"; File = "rdcuaspd.c"; Old = '        for (victim = pdo->Active; victim != NULL; victim = victim->Next) {'; New = '        for (victim = NULL; victim != NULL; victim = victim->Next) {' },
    @{ Name = "pd-reset-bus-lun"; File = "rdcuaspd.c"; Old = '        return PdToThread(pdo, fdo, irp, srb, UAS_CMD_RESET_DEV);'; New = '        return PdToThread(pdo, fdo, irp, srb, UAS_CMD_RESET_LUN);' },
    @{ Name = "pd-claim-twice"; File = "rdcuaspd.c"; Old = '        if (pdo->Claimed) {'; New = '        if (pdo->Lun == 0xFFFFFFFFUL) {' },
    @{ Name = "pd-stop-close-status"; File = "rdcuaspd.c"; Old = '        PdClose(pdo, fdo, RDCUUAS_SRB_REQUEST_FLUSHED);'; New = '        PdClose(pdo, fdo, RDCUUAS_SRB_NO_DEVICE);' },
    @{ Name = "pd-unit-not-opened"; File = "rdcuaspd.c"; Old = '        st = RdcuUasOpenLun(inst, pdo->Lun);'; New = '        st = RDCUCL_OK;' },
    @{ Name = "pd-absent-kept"; File = "rdcuaspd.c"; Old = '        deleteIt = (BOOLEAN)!pdo->Present;'; New = '        deleteIt = FALSE;' },
    @{ Name = "pd-unique-id"; File = "rdcuaspd.c"; Old = '    caps->UniqueID = (BOOLEAN)(pdo->Serial[0] != 0);'; New = '    caps->UniqueID = TRUE;' },
    @{ Name = "pd-unique-never"; File = "rdcuaspd.c"; Old = '    caps->UniqueID = (BOOLEAN)(pdo->Serial[0] != 0);'; New = '    caps->UniqueID = FALSE;' },
    @{ Name = "pd-address-lun"; File = "rdcuaspd.c"; Old = '        address->Lun = (UCHAR)pdo->Lun;'; New = '        address->Lun = 0;' },
    @{ Name = "pd-adapter-max"; File = "rdcuaspd.c"; Old = '    a.MaximumTransferLength = bytes;'; New = '    a.MaximumTransferLength = 65536UL;' },
    @{ Name = "pd-not-pending"; File = "rdcuaspd.c"; Old = ('    IoMarkIrpPending(irp);' + "`r`n" + '    PdSubmit(fdo, cmd);'); New = '    PdSubmit(fdo, cmd);' },
    @{ Name = "pd-serial-given"; File = "rdcuaspd.c"; Old = 'pdo->Serial[0] != 0 ? pdo->Serial : NULL,'; New = '"X",' },
    @{ Name = "pd-serial-dropped"; File = "rdcuaspd.c"; Old = 'pdo->Serial[0] != 0 ? pdo->Serial : NULL,'; New = 'NULL,' },
    @{ Name = "pd-serial-of-fdo"; File = "rdcuaspd.c"; Old = 'pdo->Serial[0] != 0 ? pdo->Serial : NULL,'; New = 'pdo->Fdo->Serial[0] != 0 ? pdo->Fdo->Serial : NULL,' },
    @{ Name = "pd-serial-not-copied"; File = "rdcuaspd.c"; Old = '    RdcuClUtCopy(pdo->Serial, fdo->Serial, UAS_SERIAL_MAX);'; New = '    RdcuClUtSet(pdo->Serial, 0, UAS_SERIAL_MAX);' },
    @{ Name = "pd-property-no-serial"; File = "rdcuaspd.c"; Old = '        d->SerialNumberOffset = at;'; New = '        d->SerialNumberOffset = 0;' },
    @{ Name = "pd-property-revision-cut"; File = "rdcuaspd.c"; Old = '    at = PdPutString(b, at, pdo->Inquiry + 32, 4);'; New = '    at = PdPutString(b, at, pdo->Inquiry + 32, 4) - 3;' },
    @{ Name = "fd-serial-not-read"; File = "rdcuasfd.c"; Old = ('    FdSerial(fdo, host);' + "`r`n"); New = ('    (void)FdSerial;' + "`r`n") },
    @{ Name = "fv-no-begin"; File = "rdcuasfv.c"; Old = "    if (FvSide != NULL && FvSide->Begin != NULL && FvSide->Begin(driver, path) != 0) {"; New = "    if (FvSide == NULL && FvSide != NULL) {" },
    @{ Name = "fv-begin-failed-kept"; File = "rdcuasfv.c"; Old = "FvSide->Begin(driver, path) != 0) {`r`n        FvSide = NULL;`r`n"; New = "FvSide->Begin(driver, path) != 0) {`r`n        (void)0;`r`n" },
    @{ Name = "fv-publish-late"; File = "rdcuasfv.c"; Old = "    FvLink(fdo, ms);`r`n    s = RdcuClWhStart(ms, NULL, NULL, 0);"; New = "    s = RdcuClWhStart(ms, NULL, NULL, 0);`r`n    FvLink(fdo, ms);" },
    @{ Name = "fv-failed-kept"; File = "rdcuasfv.c"; Old = "        FvUnlink(fdo);`r`n        RdcuClWhDelete(ms);"; New = "        RdcuClWhDelete(ms);" },
    @{ Name = "fv-unlink-before-stop"; File = "rdcuasfv.c"; Old = "    RdcuClWhStop(ms);`r`n    FvUnlink(fdo);"; New = "    FvUnlink(fdo);`r`n    RdcuClWhStop(ms);" },
    @{ Name = "fv-request-ignored"; File = "rdcuasfv.c"; Old = "    return (BOOLEAN)(taken != 0);"; New = "    return FALSE;" },
    @{ Name = "fv-relations-none"; File = "rdcuasfv.c"; Old = "    if (FvSide == NULL || FvSide->Children == NULL) {"; New = "    if (FvSide == NULL || FvSide != NULL) {" },
    @{ Name = "fv-arrived-fe"; File = "rdcuasfv.c"; Old = "        FvSide->Arrived(fdo, Unit);"; New = "        FvSide->Arrived(NULL, Unit);" },
    @{ Name = "fv-left-lost"; File = "rdcuasfv.c"; Old = "        FvSide->Left(fdo, Unit);"; New = "        (void)Unit;" },
    @{ Name = "fv-changed-lost"; File = "rdcuasfv.c"; Old = "        FvSide->Changed(fdo, Unit);"; New = "        (void)Unit;" },
    @{ Name = "fv-rescan-none"; File = "rdcuasfv.c"; Old = "    IoInvalidateDeviceRelations(((UAS_FDO *)Fe)->Pdo, BusRelations);"; New = "    (void)Fe;" },
    @{ Name = "fv-vendor"; File = "rdcuasfv.c"; Old = "    fdo->Xport.Vendor = fdo->Vendor;"; New = "" },
    @{ Name = "fv-gone-none"; File = "rdcuasfv.c"; Old = "        FvSide->Gone(fdo);"; New = "        (void)fdo;" },
    @{ Name = "fv-attach-no-fdo"; File = "rdcuasfv.c"; Old = "    return RdcuMsAttachOver(host, &fdo->Xport, inst);"; New = "    return RdcuMsAttachOver(host, &fdo->Xport, inst) == RDCUCL_OK ? RDCUCL_E_PARAM : RDCUCL_E_PARAM;" },
    @{ Name = "fd-fv-unbind-first"; File = "rdcuasfd.c"; Old = "    RdcuClWhStop(host);`r`n    RdcuClWhDelete(host);`r`n#if !defined(_WIN64)`r`n"; New = "    UasFvUnbind(fdo);`r`n    RdcuClWhStop(host);`r`n    RdcuClWhDelete(host);`r`n#if !defined(_WIN64)`r`n" },
    @{ Name = "fd-fv-bind-none"; File = "rdcuasfd.c"; Old = "        UasFvBind(fdo, &info, policy.MaxPieceKB);"; New = "        (void)info;" },
    @{ Name = "fd-fv-bind-early"; File = "rdcuasfd.c"; Old = "    RdcuUasLunInfo(inst, &info);`r`n    FdUnits(fdo, &info);"; New = "    RdcuUasLunInfo(inst, &info);`r`n    UasFvBind(fdo, &info, policy.MaxPieceKB);`r`n    FdUnits(fdo, &info);" },
    @{ Name = "fd-fv-gone-none"; File = "rdcuasfd.c"; Old = "        UasFvGone(fdo);"; New = "        (void)0;" },
    @{ Name = "fd-fv-relations-none"; File = "rdcuasfd.c"; Old = "            !UasFvRelations(fdo, irp)) {"; New = "            irp == NULL) {" },
    @{ Name = "fd-fv-request-none"; File = "rdcuasfd.c"; Old = "    if (UasFvRequest(dev, irp, &s)) {"; New = "    if (irp == NULL && UasFvRequest(dev, irp, &s)) {" },
    @{ Name = "fd-vendor"; File = "rdcuasfd.c"; Old = "    c->Fdo->Vendor = (USHORT)(info.Device[8] | (info.Device[9] << 8));"; New = "    c->Fdo->Vendor = 0;" },
    @{ Name = "fd-serial-index"; File = "rdcuasfd.c"; Old = 'info.Device[16] == 0) {'; New = 'info.Device[17] == 0) {' },
    @{ Name = "fd-serial-language"; File = "rdcuasfd.c"; Old = '    setup[4] = 0x09;                    /* language 0409h */'; New = '    setup[4] = 0x00;' },
    @{ Name = "fd-serial-room-unbounded"; File = "rdcuasfd.c"; Old = '    if (RdcuClDevQuery(dev, RDCUCL_Q_MAX_CONTROL, &max) == RDCUCL_OK && max < room) {'; New = '    if (RdcuClDevQuery(dev, RDCUCL_Q_MAX_CONTROL, &max) == RDCUCL_OK && max < 2) {' },
    @{ Name = "fd-serial-small-room"; File = "rdcuasfd.c"; Old = '    if (room < 4) {'; New = '    if (room < 1) {' },
    @{ Name = "fd-serial-type-unchecked"; File = "rdcuasfd.c"; Old = ('        buf[1] == 0x03) {' + "`r`n"); New = ('        buf != NULL) {' + "`r`n") },
    @{ Name = "fd-serial-blength-unread"; File = "rdcuasfd.c"; Old = '        if (got > buf[0]) {'; New = '        if (got > 255) {' },
    @{ Name = "fd-serial-space-kept"; File = "rdcuasfd.c"; Old = '(ch > 0x20 && ch < 0x7F) ? ch'; New = '(ch >= 0x20 && ch < 0x7F) ? ch' },
    @{ Name = "fd-serial-wide-kept"; File = "rdcuasfd.c"; Old = '(ch > 0x20 && ch < 0x7F) ? ch'; New = '(ch > 0x20 && ch < 0x7FFF) ? ch' },
    @{ Name = "pd-engine-refusal-error"; File = "rdcuaspd.c"; Old = 'UasPdEndCmd(cmd, st == RDCUCL_E_PARAM ? RDCUUAS_SRB_INVALID_REQUEST :'; New = 'UasPdEndCmd(cmd, st == RDCUCL_E_PARAM ? RDCUUAS_SRB_ERROR :' },
    @{ Name = "pd-closed-held"; File = "rdcuaspd.c"; Old = '    if (inst == NULL || !pdo->Open || fdo->OpticalStopping) {'; New = '    if (inst == NULL || fdo->OpticalStopping) {' },
    @{ Name = "optical-stop-admission"; File = "rdcuaspd.c"; Old = '    if (inst == NULL || !pdo->Open || fdo->OpticalStopping) {'; New = '    if (inst == NULL || !pdo->Open) {' },
    @{ Name = "pd-stopped-held"; File = "rdcuaspd.c"; Old = '    if (inst == NULL || !pdo->Open || fdo->OpticalStopping) {'; New = '    if (!pdo->Open || fdo->OpticalStopping) {' },
    @{ Name = "pd-close-admits"; File = "rdcuaspd.c"; Old = ('    pdo->Open = FALSE;' + "`r`n"); New = '' },
    @{ Name = "pd-orphan-kept"; File = "rdcuaspd.c"; Old = '                deleteIt = (BOOLEAN)!pdo->Kept;'; New = '                deleteIt = FALSE;' },
    @{ Name = "pd-open-refusal-ignored"; File = "rdcuaspd.c"; Old = ('        if (st != RDCUCL_OK) {' + "`r`n" + '            /* the engine takes'); New = ('        if (st == 99) {' + "`r`n" + '            /* the engine takes') },
    @{ Name = "fd-orphan-deleted"; File = "rdcuasfd.c"; Old = '        if (pdo->Kept || !pdo->Removed) {'; New = '        if (pdo->Kept) {' },
    @{ Name = "pd-gone-unset"; File = "rdcuaspd.c"; Old = ('        pdo->Gone = TRUE;' + "`r`n"); New = '' },
    @{ Name = "pd-gone-srb"; File = "rdcuaspd.c"; Old = '        } else if (fdo == NULL || !pdo->Present || pdo->Gone) {'; New = '        } else if (fdo == NULL || !pdo->Present) {' },
    @{ Name = "pd-gone-control"; File = "rdcuaspd.c"; Old = '        s = (fdo == NULL || !pdo->Present || pdo->Gone) ?'; New = '        s = (fdo == NULL || !pdo->Present) ?' },
    @{ Name = "pd-gone-create"; File = "rdcuaspd.c"; Old = 'pdo->Gone ? STATUS_NO_SUCH_DEVICE : STATUS_SUCCESS'; New = 'STATUS_SUCCESS' },
    @{ Name = "fd-port-vmm"; File = "rdcuasfd.c"; Old = '    if (fdo->PortDev != NULL || RdcuPlatIsVmm()) {'; New = '    if (fdo->PortDev != NULL) {' },
    @{ Name = "fd-port-again"; File = "rdcuasfd.c"; Old = '    if (fdo->PortDev != NULL || RdcuPlatIsVmm()) {'; New = '    if (RdcuPlatIsVmm()) {' },
    @{ Name = "fd-port-first-try"; File = "rdcuasfd.c"; Old = '        if (s != STATUS_OBJECT_NAME_COLLISION) {'; New = '        if (s != STATUS_OBJECT_NAME_COLLISION || n != 0) {' },
    @{ Name = "fd-port-count"; File = "rdcuasfd.c"; Old = '        if (InterlockedCompareExchange((PLONG)count, (LONG)(n + 1), seen) == seen) {'; New = '        if (InterlockedCompareExchange((PLONG)count, (LONG)n, seen) == seen) {' },
    @{ Name = "fd-port-count-lowers"; File = "rdcuasfd.c"; Old = '        if ((ULONG)seen > n) {'; New = '        if ((ULONG)seen > n + 100) {' },
    @{ Name = "fd-port-holder-power"; File = "rdcuasfd.c"; Old = ('           every driver that completes one */' + "`r`n" + '        if (sl->MajorFunction == IRP_MJ_POWER) {'); New = ('           every driver that completes one */' + "`r`n" + '        if (sl->MajorFunction == 0xFF) {') },
    @{ Name = "fd-port-kept"; File = "rdcuasfd.c"; Old = ('        IoDeleteDevice(fdo->PortDev);' + "`r`n"); New = '' },
    @{ Name = "fd-power-no-suspend"; File = "rdcuasfd.c"; Old = '            s = RdcuClWhSuspend(fdo->Host, &answer);'; New = '            answer = 0; s = RDCUCL_OK;' },
    @{ Name = "fd-power-at-once"; File = "rdcuasfd.c"; Old = '            queued = (BOOLEAN)(queued && fdo->PowerDown[slot] == NULL);'; New = '            queued = FALSE;' },
    @{ Name = "fd-power-no-resume"; File = "rdcuasfd.c"; Old = '        s = RdcuClWhPowerWake(fdo->Host, &fdo->BusPower);'; New = '        s = RDCUCL_OK;' },
    @{ Name = "fd-power-resume-while-low"; File = "rdcuasfd.c"; Old = '    low = (BOOLEAN)(fdo->PowerLow != 0);'; New = '    low = FALSE;' },
    @{ Name = "fd-power-suspend-twice"; File = "rdcuasfd.c"; Old = '        if (!fdo->Asleep) {'; New = '        if (fdo->Lower != NULL) {' },
    @{ Name = "fd-power-up-not-asked"; File = "rdcuasfd.c"; Old = '        fdo->ResumeCheck = TRUE;'; New = '        fdo->ResumeCheck = FALSE;' },
    @{ Name = "fd-power-low-kept-at-start"; File = "rdcuasfd.c"; Old = ('    fdo->PowerLow = 0;' + "`r`n"); New = '' },
    @{ Name = "fd-power-asleep-kept"; File = "rdcuasfd.c"; Old = ('    fdo->Asleep = FALSE;' + "`r`n" + '    fdo->JoinThread = (BOOLEAN)(RdcuPlatIsNt() && IoIsWdmVersionAvailable(1, 0x10));'); New = '    fdo->JoinThread = (BOOLEAN)(RdcuPlatIsNt() && IoIsWdmVersionAvailable(1, 0x10));' },
    @{ Name = "fd-power-up-hold-kept"; File = "rdcuasfd.c"; Old = ('    FdRelease(fdo);' + $NL + '    return STATUS_SUCCESS;' + $NL + '}' + $NL + $NL + 'static NTSTATUS FdPowerUpSystem'); New = ('    return STATUS_SUCCESS;' + $NL + '}' + $NL + $NL + 'static NTSTATUS FdPowerUpSystem') },
    @{ Name = "fd-power-sleep-hold-kept"; File = "rdcuasfd.c"; Old = ('    (void)PoCallDriver(fdo->Lower, irp);' + "`r`n" + '    FdRelease(fdo);'); New = '    (void)PoCallDriver(fdo->Lower, irp);' },
    @{ Name = "fd-power-sleep-no-next"; File = "rdcuasfd.c"; Old = ('    PoStartNextPowerIrp(irp);' + "`r`n" + '    /* copied, not skipped'); New = '    /* copied, not skipped' },
    @{ Name = "fd-power-up-no-next"; File = "rdcuasfd.c"; Old = ('    KeReleaseSpinLock(&fdo->Lock, irql);' + "`r`n" + '    PoStartNextPowerIrp(irp);' + "`r`n" + '    if (wake) {'); New = ('    KeReleaseSpinLock(&fdo->Lock, irql);' + "`r`n" + '    if (wake) {') },
    @{ Name = "fd-power-down-dropped"; File = "rdcuasfd.c"; Old = ('                FdSleep(fdo, down);' + "`r`n"); New = ('                (void)FdSleep;' + "`r`n") },
    @{ Name = "fd-power-device-ignored"; File = "rdcuasfd.c"; Old = ('        } else if (sl->Parameters.Power.Type == DevicePowerState &&' + $NL + '                   sl->Parameters.Power.State.DeviceState >= PowerDeviceD0) {'); New = ('        } else if (sl->Parameters.Power.Type == (POWER_STATE_TYPE)99 &&' + $NL + '                   sl->Parameters.Power.State.DeviceState >= PowerDeviceD0) {') },
    @{ Name = "fd-power-up-unmarked"; File = "rdcuasfd.c"; Old = ('    if (irp->PendingReturned) {' + $NL + '        IoMarkIrpPending(irp);' + $NL + '    }' + $NL + '    KeAcquireSpinLock(&fdo->Lock, &irql);'); New = ('    if (irp->PendingReturned == 2) {' + $NL + '        IoMarkIrpPending(irp);' + $NL + '    }' + $NL + '    KeAcquireSpinLock(&fdo->Lock, &irql);') },
    @{ Name = "fd-power-down-not-low"; File = "rdcuasfd.c"; Old = 'fdo->PowerLow |= i == 0 ? UAS_FE_LOW_SYSTEM : UAS_FE_LOW_DEVICE;'; New = 'fdo->PowerLow |= 0;' },
    @{ Name = "fd-power-down-before-wake"; File = "rdcuasfd.c"; Old = 'resume = (BOOLEAN)(fdo->ResumeCheck && fdo->PowerLow == 0);'; New = 'resume = FALSE;' },
    @{ Name = "fd-stop-keeps-declaration"; File = "rdcuasfd.c"; Old = '    RdcuClWhPowerWithdraw(host, &fdo->BusPower);'; New = '    (void)host;' },
    @{ Name = "fd-power-up-not-cleared"; File = "rdcuasfd.c"; Old = ('        fdo->PowerLow &= ~low;' + $NL + '        fdo->OpticalQuery &= ~low;' + $NL + '    }'); New = ('        fdo->PowerLow &= ~(low & 0UL);' + $NL + '        fdo->OpticalQuery &= ~low;' + $NL + '    }') },
    @{ Name = "fd-power-up-failed-cleared"; File = "rdcuasfd.c"; Old = '    if (NT_SUCCESS(irp->IoStatus.Status)) {'; New = '    if (irp != NULL) {' },
    @{ Name = "fd-power-sleep-skipped"; File = "rdcuasfd.c"; Old = ('    IoCopyCurrentIrpStackLocationToNext(irp);' + "`r`n" + '    (void)PoCallDriver'); New = ('    IoSkipCurrentIrpStackLocation(irp);' + "`r`n" + '    (void)PoCallDriver') },
    @{ Name = "fd-power-up-cleared-at-dispatch"; File = "rdcuasfd.c"; Old = '        } else if (!queued) {'; New = '        } else {' },
    @{ Name = "fd-power-up-routine-swapped"; File = "rdcuasfd.c"; Old = 'slot == 0 ? FdPowerUpSystem : FdPowerUpDevice'; New = 'slot == 0 ? FdPowerUpDevice : FdPowerUpSystem' },
    @{ Name = "pd-paging-read-refused"; File = "rdcuaspd.c"; Old = '    cmd->Fs.HasData = (srb->DataBuffer != NULL || irp->MdlAddress != NULL) ? 1 : 0;'; New = '    cmd->Fs.HasData = (srb->DataBuffer != NULL) ? 1 : 0;' },
    @{ Name = "pd-refused-unbounded"; File = "rdcuaspd.c"; Old = '        if (seen >= UAS_REFUSALS_LOGGED) {'; New = '        if (seen >= 0x7FFFFFFFL) {' },
    @{ Name = "pd-refused-control-silent"; File = "rdcuaspd.c"; Old = '            PdRefused(pdo, "device control (code, in, out)", code, inLength,'; New = '        PdRefused(pdo, "device control (code, in, out)", 0, inLength,' },
    @{ Name = "pd-refused-mdl-silent"; File = "rdcuaspd.c"; Old = '            if (bad) {'; New = '            if (!bad && bad) {' },
    @{ Name = "pd-port-number"; File = "rdcuaspd.c"; Old = '        address->PortNumber = (UCHAR)(fdo->Mapper ? 0 : fdo->PortNumber);'; New = '        address->PortNumber = 0;' },
    @{ Name = "fd-settings-none"; File = "rdcuasfd.c"; Old = '    values = FdSettings(fdo, &RdcuUasClass, &policy.MaxRequestKB);'; New = "    policy.MaxRequestKB = 0;`r`n    values = (fdo == NULL) ? FdSettings(fdo, &RdcuUasClass, &policy.MaxRequestKB) : NULL;" },
    @{ Name = "fd-settings-driver-key"; File = "rdcuasfd.c"; Old = 'IoOpenDeviceRegistryKey(fdo->Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &key)'; New = 'IoOpenDeviceRegistryKey(fdo->Pdo, PLUGPLAY_REGKEY_DRIVER, KEY_READ, &key)' },
    @{ Name = "fd-settings-own-device"; File = "rdcuasfd.c"; Old = 'IoOpenDeviceRegistryKey(fdo->Pdo, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &key)'; New = 'IoOpenDeviceRegistryKey(fdo->Self, PLUGPLAY_REGKEY_DEVICE, KEY_READ, &key)' },
    @{ Name = "fd-settings-binary"; File = "rdcuasfd.c"; Old = '    if ((kv->Type != REG_DWORD && kv->Type != REG_BINARY) || kv->DataLength != sizeof(ULONG)) {'; New = '    if (kv->Type != REG_DWORD || kv->DataLength != sizeof(ULONG)) {' },
    @{ Name = "fd-settings-any-type"; File = "rdcuasfd.c"; Old = '    if ((kv->Type != REG_DWORD && kv->Type != REG_BINARY) || kv->DataLength != sizeof(ULONG)) {'; New = '    if (kv->DataLength != sizeof(ULONG)) {' },
    @{ Name = "fd-settings-length"; File = "rdcuasfd.c"; Old = '    if ((kv->Type != REG_DWORD && kv->Type != REG_BINARY) || kv->DataLength != sizeof(ULONG)) {'; New = '    if ((kv->Type != REG_DWORD && kv->Type != REG_BINARY) || kv->DataLength < 2) {' },
    @{ Name = "fd-settings-byte-order"; File = "rdcuasfd.c"; Old = '    *value = (ULONG)kv->Data[0] | ((ULONG)kv->Data[1] << 8) |'; New = '    *value = (ULONG)kv->Data[0] | ((ULONG)kv->Data[1] << 0) |' },
    @{ Name = "fd-settings-key-open"; File = "rdcuasfd.c"; Old = ('        (void)ZwClose(key);' + "`r`n"); New = '' },
    @{ Name = "fd-settings-default"; File = "rdcuasfd.c"; Old = '        v[i] = cls->Settings[i].Default;'; New = '        v[i] = 1;' },
    @{ Name = "fd-field-device-precedence"; File = "rdcuasbw.c"; Old = '    if (!r.Found || (r.Type == REG_NONE && r.Length == 0)) {'; New = '    if (name[0] != 0) {' },
    @{ Name = "fd-field-machine-fallback"; File = "rdcuasbw.c"; Old = '        UasReadRegistryValue(RTL_REGISTRY_SERVICES, L"RdcUsb", wide, &r);'; New = '        RdcuClUtSet(&r, 0, sizeof(r));' },
    @{ Name = "fd-settings-freed-early"; File = "rdcuasfd.c"; Old = ('    if (values != NULL) {' + "`r`n" + '        ExFreePool(values);' + "`r`n" + '    }' + "`r`n"); New = '' },
    @{ Name = "fd-no-extension-read"; File = "rdcuasfd.c"; Old = ('    if (fdo == NULL) {' + "`r`n" + '        if (sl->MajorFunction == IRP_MJ_POWER) {'); New = ('    if (fdo == NULL && sl == NULL) {' + "`r`n" + '        if (sl->MajorFunction == IRP_MJ_POWER) {') },
    @{ Name = "pd-pt-kind"; File = "rdcuaspd.c"; Old = '        return PdPassThrough(pdo, fdo, irp, UAS_PT_SCSI, inLength, outLength);'; New = '        return PdPassThrough(pdo, fdo, irp, UAS_PT_ATA, inLength, outLength);' },
    @{ Name = "pd-pt-direct-buffered"; File = "rdcuaspd.c"; Old = '        return PdPassThrough(pdo, fdo, irp, UAS_PT_SCSI_DIRECT, inLength, outLength);'; New = '        return PdPassThrough(pdo, fdo, irp, UAS_PT_SCSI, inLength, outLength);' },
    @{ Name = "pd-pt-ata-scsi"; File = "rdcuaspd.c"; Old = '        return PdPassThrough(pdo, fdo, irp, UAS_PT_ATA, inLength, outLength);'; New = '        return PdPassThrough(pdo, fdo, irp, UAS_PT_SCSI, inLength, outLength);' },
    @{ Name = "pd-pt-ata-direct-buffered"; File = "rdcuaspd.c"; Old = '        return PdPassThrough(pdo, fdo, irp, UAS_PT_ATA_DIRECT, inLength, outLength);'; New = '        return PdPassThrough(pdo, fdo, irp, UAS_PT_ATA, inLength, outLength);' },
    @{ Name = "pd-pt-not-zeroed"; File = "rdcuaspd.c"; Old = ('    /* no pool byte the caller never wrote goes back */' + "`r`n" + '    if (outLength > inLength) {'); New = ('    /* no pool byte the caller never wrote goes back */' + "`r`n" + '    if (outLength > 0xFFFFFFF0UL) {') },
    @{ Name = "pd-pt-irql"; File = "rdcuaspd.c"; Old = '    if (direct && KeGetCurrentIrql() != PASSIVE_LEVEL) {'; New = '    if (direct && KeGetCurrentIrql() == 99) {' },
    @{ Name = "pd-pt-thread"; File = "rdcuaspd.c"; Old = '(PVOID)irp->Tail.Overlay.Thread != (PVOID)KeGetCurrentThread()'; New = '(PVOID)irp->Tail.Overlay.Thread == NULL' },
    @{ Name = "pd-pt-mdl-present"; File = "rdcuaspd.c"; Old = '        if (irp->MdlAddress != NULL ||'; New = '        if (irp->MdlAddress == (PMDL)1 ||' },
    @{ Name = "pd-pt-lock-op"; File = "rdcuaspd.c"; Old = '        MmProbeAndLockPages(m, mode, deviceWrites ? IoWriteAccess : IoReadAccess);'; New = '        MmProbeAndLockPages(m, mode, deviceWrites ? IoReadAccess : IoWriteAccess);' },
    @{ Name = "pd-pt-raise-kept"; File = "rdcuaspd.c"; Old = ('        IoFreeMdl(m);' + "`r`n" + '        return s;'); New = '        return s;' },
    @{ Name = "pd-pt-never-unlocked"; File = "rdcuaspd.c"; Old = ('        MmUnlockPages(cmd->UserMdl);' + "`r`n"); New = '' },
    @{ Name = "pd-pt-data-offset"; File = "rdcuaspd.c"; Old = '        data = buf + cmd->PtPlan.DataOffset;'; New = '        data = buf;' },
    @{ Name = "pd-pt-past-hold"; File = "rdcuaspd.c"; Old = '    cmd->Req.Flags = RDCUUAS_RF_PROGRAM;'; New = '    cmd->Req.Flags = RDCUUAS_RF_PROGRAM | RDCUUAS_RF_PAST_HOLD;' },
    @{ Name = "pd-pt-sense-room"; File = "rdcuaspd.c"; Old = '    cmd->Req.SenseRoom = RDCUUAS_FM_SENSE;'; New = '    cmd->Req.SenseRoom = 18;' },
    @{ Name = "pd-pt-kept-completed"; File = "rdcuaspd.c"; Old = ('    if (status == RDCUUAS_SRB_KEPT) {' + "`r`n" + '        RdcuClUtLog'); New = ('    if (status == 0xFFUL) {' + "`r`n" + '        RdcuClUtLog') },
    @{ Name = "pd-pt-sense-unread"; File = "rdcuaspd.c"; Old = '    senseLength = ((req->SrbStatus & RDCUUAS_SRB_AUTOSENSE_VALID) != 0) ? req->SenseLength : 0;'; New = '    senseLength = 0;' },
    @{ Name = "pd-pt-timeout-status"; File = "rdcuaspd.c"; Old = ('    case UAS_PTR_TIMEOUT:' + "`r`n" + '        return STATUS_IO_TIMEOUT;'); New = ('    case UAS_PTR_TIMEOUT:' + "`r`n" + '        return STATUS_IO_DEVICE_ERROR;') },
    @{ Name = "pd-pt-largest"; File = "rdcuaspd.c"; Old = 'RdcuUasFmTransfer(fdo->Mapper, fdo->MaxTransfer),'; New = '0xFFFFFFFFUL,' },
    @{ Name = "pd-pt-mapfail-locked"; File = "rdcuaspd.c"; Old = ('            PdPassRelease(cmd);' + "`r`n" + '            UasPdCmdPut(cmd);'); New = '            UasPdCmdPut(cmd);' },
    @{ Name = "pd-pt-refused-locked"; File = "rdcuaspd.c"; Old = ('        PdPassRelease(cmd);' + $NL + '        (void)UasFeComplete(cmd->Irp, srbStatus'); New = '        (void)UasFeComplete(cmd->Irp, srbStatus' },
    @{ Name = "pd-smart-version-noata"; File = "rdcuaspd.c"; Old = '        if (stats.NoAtaPassThrough) {'; New = '        if (stats.FastReset) {' },
    @{ Name = "pd-smart-no-reply"; File = "rdcuaspd.c"; Old = ('        PdSiocReply(buf, err, bytes);' + "`r`n"); New = '' },
    @{ Name = "pd-smart-no-data"; File = "rdcuaspd.c"; Old = 'PdPassSubmit(fdo, cmd, cmd->Smart.Cdb, 16, cmd->Data,'; New = 'PdPassSubmit(fdo, cmd, cmd->Smart.Cdb, 16, NULL,' },
    @{ Name = "pd-smart-plan-ignored"; File = "rdcuaspd.c"; Old = '    if (err != UAS_SMART_NO_ERROR) {'; New = '    if (err == 0xFFUL) {' },
    @{ Name = "pd-name-not-secure"; File = "rdcuaspd.c"; Old = '&u, FILE_DEVICE_MASS_STORAGE, characteristics, FALSE,'; New = '&u, FILE_DEVICE_MASS_STORAGE, characteristics & ~FILE_DEVICE_SECURE_OPEN, FALSE,' },
    @{ Name = "pd-name-collision-ignored"; File = "rdcuaspd.c"; Old = '        if (s != STATUS_OBJECT_NAME_COLLISION) {'; New = '        if (s == STATUS_OBJECT_NAME_COLLISION) {' },
    @{ Name = "pd-name-no-fallback"; File = "rdcuaspd.c"; Old = '        s = IoCreateDevice(UasFeDriver, sizeof(UAS_PDO), NULL, FILE_DEVICE_MASS_STORAGE, 0, FALSE, &self);'; New = '        s = STATUS_UNSUCCESSFUL;' },
    @{ Name = "pd-port-none"; File = "rdcuaspd.c"; Old = ('        if (fdo->PortDev == NULL && !fdo->Mapper) {' + "`r`n" + '            s = STATUS_INVALID_DEVICE_REQUEST;' + "`r`n" + '            break;' + "`r`n" + '        }' + "`r`n"); New = '' },
    @{ Name = "br-no-turn"; File = "rdcuasbr.c"; Old = '    if (br->FailTurn && brFails(br, s, f, li)) {'; New = '    if (br->FailTurn && !br->FailTurn && brFails(br, s, f, li)) {' },
    @{ Name = "br-bind-not-owed"; File = "rdcuasbr.c"; Old = ('    br->FailOwed = TRUE;' + "`r`n" + '    br->FailTurn = FALSE;' + "`r`n" + '}'); New = ('    br->FailTurn = FALSE;' + "`r`n" + '}') },
    @{ Name = "br-v1-never"; File = "rdcuasbr.c"; Old = '        if (answer == UAS_BR_ANS_REFUSED && !br->FailV1) {'; New = '        if (answer == UAS_BR_ANS_REFUSED && br->FailV1 && !br->FailV1) {' },
    @{ Name = "br-off-on-busy"; File = "rdcuasbr.c"; Old = '        } else if (answer == UAS_BR_ANS_REFUSED || answer == UAS_BR_ANS_UNKNOWN) {'; New = '        } else if (answer != UAS_BR_ANS_OK) {' },
    @{ Name = "br-teleoff-any"; File = "rdcuasbr.c"; Old = ('        if (answer == UAS_BR_ANS_UNKNOWN) {' + "`r`n" + '            br->TeleOff = TRUE;'); New = ('        if (answer != UAS_BR_ANS_OK) {' + "`r`n" + '            br->TeleOff = TRUE;') },
    @{ Name = "br-sequence-compared"; File = "rdcuasbr.c"; Old = ('            br->Last[UAS_BR_TELE_SEQUENCE] = 0;' + "`r`n"); New = '' },
    @{ Name = "br-ata-by-place"; File = "rdcuasbr.c"; Old = '<< (2 * li->Lun[i]);'; New = '<< (2 * i);' },
    @{ Name = "br-times-in-v1"; File = "rdcuasbr.c"; Old = ('        if (!br->FailV1) {' + "`r`n" + '            w[UAS_BR_FAIL_TIMES_AT + i] = e->At;'); New = ('        if (!br->FailV1 || br->FailV1) {' + "`r`n" + '            w[UAS_BR_FAIL_TIMES_AT + i] = e->At;') },
    @{ Name = "br-unwritten-packed"; File = "rdcuasbr.c"; Old = '        if (e->Event == 0) {'; New = '        if (e->Event == 0 && e->Event != 0) {' },
    @{ Name = "br-skip-by-count"; File = "rdcuasbr.c"; Old = '        if (e->Event == 0) {'; New = '        if (f->Count <= i) {' },
    @{ Name = "br-sent-count"; File = "rdcuasbr.c"; Old = '            br->FailSent = br->Rec[UAS_BR_FAIL_COUNT];'; New = '            br->FailSent = 0;' },
    @{ Name = "fd-tele-no-pass"; File = "rdcuasfd.c"; Old = ('        FdTelePass(fdo);' + "`r`n"); New = ('        (void)FdTelePass;' + "`r`n") },
    @{ Name = "fd-tele-when-low"; File = "rdcuasfd.c"; Old = '    if (below) {'; New = '    if (below && !below) {' },
    @{ Name = "fd-tele-sooner"; File = "rdcuasfd.c"; Old = '    if (now - fdo->TeleAt < 10000000) {'; New = '    if (now - fdo->TeleAt < 10000000 && now == 0) {' },
    @{ Name = "fd-tele-no-cancel"; File = "rdcuasfd.c"; Old = ('        (void)IoCancelIrp(t->Irp);' + "`r`n"); New = '' },
    @{ Name = "fd-tele-never-given-up"; File = "rdcuasfd.c"; Old = ('        if (!done) {' + "`r`n" + '            t->GivenUp = TRUE;'); New = ('        if (!done && done) {' + "`r`n" + '            t->GivenUp = TRUE;') },
    @{ Name = "fd-tele-orphan-kept"; File = "rdcuasbw.c"; Old = ('    if (orphan) {' + "`r`n" + '        ExFreePool(t);'); New = ('    if (orphan && !orphan) {' + "`r`n" + '        ExFreePool(t);') },
    @{ Name = "fd-tele-not-bound"; File = "rdcuasfd.c"; Old = ('    UasBrBind(&fdo->Br);' + "`r`n"); New = '' },
    @{ Name = "fd-tele-block-kept"; File = "rdcuasfd.c"; Old = ('    if (fdo->Tele != NULL) {' + "`r`n" + '        ExFreePool(fdo->Tele);' + "`r`n" + '        fdo->Tele = NULL;' + "`r`n" + '    }' + "`r`n" + '    fdo->ThreadRuns = FALSE;'); New = '    fdo->ThreadRuns = FALSE;' },
    @{ Name = "pd-not-program"; File = "rdcuaspd.c"; Old = '    cmd->Req.Flags = RDCUUAS_RF_PROGRAM;'; New = '    cmd->Req.Flags = 0;' }
)

$crlf = "`r`n"
$MapperMutants = @(
    @{ Name = "mapper-latch"; File = "rdcuasfd.c"; Old = ('if (fdo->MapperLatched)'); New = ('if (fdo->MapperLatched && found && value == fdo->MapperValue)') },
    @{ Name = "mapper-nt"; File = "rdcuasfd.c"; Old = ('(RdcuPlatIsVmm() && value == 1)'); New = ('(value == 1)') },
    @{ Name = "mapper-family"; File = "rdcuasfd.c"; Old = ('(!RdcuPlatIsVmm() || fdo->Mapper)'); New = ('(!RdcuPlatIsVmm() || fdo->MapperValue == 2)') },
    @{ Name = "mapper-publication"; File = "rdcuasfd.c"; Old = ('fdo->Mapper && !UasFeMapperPublishes(info->Inquiry[i])'); New = ('fdo->Mapper && info->Inquiry[i][0] == 0x7F') },
    @{ Name = "mapper-qualifier"; File = "rdcuasfm.c"; Old = ('(inquiry[0] >> 5) != 0'); New = ('(inquiry[0] >> 5) == 7') },
    @{ Name = "mapper-removable"; File = "rdcuasfm.c"; Old = ('(inquiry[1] & 0x80) != 0'); New = ('(inquiry[1] & 0x01) != 0') },
    @{ Name = "mapper-simplified"; File = "rdcuasfm.c"; Old = ('type == 0x00 || type == 0x0E'); New = ('type == 0x00 || type == 0x05') },
    @{ Name = "mapper-size"; File = "rdcuasfm.c"; Old = ('mapper && maxTransfer > RDCUUAS_FM_MAP_TRANSFER'); New = ('mapper && maxTransfer < RDCUUAS_FM_MAP_TRANSFER') },
    @{ Name = "mapper-engine-size"; File = "rdcuasbw.c"; Old = ('RdcuPlatIsVmm() && !policy->Mapper'); New = ('RdcuPlatIsVmm() || policy->Mapper') },
    @{ Name = "mapper-characteristics"; File = "rdcuaspd.c"; Old = ('RdcuPlatIsVmm() ? 0 : FILE_DEVICE_SECURE_OPEN'); New = ('RdcuPlatIsVmm() ? FILE_DEVICE_SECURE_OPEN : 0') },
    @{ Name = "mapper-address"; File = "rdcuaspd.c"; Old = ('fdo->PortDev == NULL && !fdo->Mapper'); New = ('fdo->PortDev == NULL') },
    @{ Name = "mapper-port"; File = "rdcuaspd.c"; Old = ('(UCHAR)(fdo->Mapper ? 0 : fdo->PortNumber)'); New = ('(UCHAR)fdo->PortNumber') },
    @{ Name = "mapper-ioctl"; File = "rdcuaspd.c"; Old = ('if (fdo->Mapper && PdMapperRefuseIoctl(pdo, fdo, code))'); New = ('if (fdo->Mapper && code != IOCTL_SCSI_MINIPORT && PdMapperRefuseIoctl(pdo, fdo, code))') },
    @{ Name = "mapper-ioctl-once"; File = "rdcuaspd.c"; Old = ('pdo->MapperIoctls |= bit;'); New = ('pdo->MapperIoctls &= ~bit;') },
    @{ Name = "mapper-unknown"; File = "rdcuaspd.c"; Old = ('"rdcuaspd: mapper unit %lu unknown IOCTL %08lx'); New = ('"rdcuaspd: mapper unit %lu control %08lx') },
    @{ Name = "mapper-diagnostics"; File = "rdcuaspd.c"; Old = ('pdo->MapperSrbs < 16'); New = ('pdo->MapperSrbs < 17') },
    @{ Name = "mapper-bus-cap"; File = "rdcuasbw.c"; Old = '(policy->Mapper || request > 64) && bytes > busBytes'; New = '(policy->Mapper && bytes < busBytes) || (request > 64 && bytes > busBytes)' },
    @{ Name = "mapper-bus-mode"; File = "rdcuasbw.c"; Old = '(policy->Mapper || request > 64) && bytes > busBytes'; New = 'bytes > busBytes' },
    @{ Name = "mapper-pipe-cap"; File = "rdcuasfm.c"; Old = 'mapper && pipeCeiling > RDCUUAS_FM_MAP_COMMAND'; New = 'mapper && pipeCeiling < RDCUUAS_FM_MAP_COMMAND' },
    @{ Name = "mapper-pipe-mode"; File = "rdcuasfm.c"; Old = 'mapper && pipeCeiling > RDCUUAS_FM_MAP_COMMAND'; New = '!mapper && pipeCeiling > RDCUUAS_FM_MAP_COMMAND' },
    @{ Name = "mapper-policy-cap"; File = "rdcuasfd.c"; Old = 'RdcuUasFmPipeCeiling(policy->Mapper, ceiling)'; New = 'RdcuUasFmPipeCeiling((BOOLEAN)!policy->Mapper, ceiling)' },
    @{ Name = "mapper-admit-mode"; File = "rdcuasfm.c"; Old = 'if (mapper) {'; New = 'if (!mapper) {' },
    @{ Name = "mapper-admit-ceiling"; File = "rdcuasfm.c"; Old = 'if (length > maxTransfer)'; New = 'if (length >= maxTransfer)' },
    @{ Name = "mapper-admit-device"; File = "rdcuasfm.c"; Old = 'if (length > maxTransfer)'; New = 'if (length > RDCUUAS_FM_MAP_COMMAND && length > maxTransfer)' },
    @{ Name = "mapper-advertised-boundary"; File = "rdcuasfm.c"; Old = 'length > RDCUUAS_FM_MAP_TRANSFER'; New = 'length >= RDCUUAS_FM_MAP_TRANSFER' },
    @{ Name = "mapper-effective-ceiling"; File = "rdcuaspd.c"; Old = 'RdcuUasFmAdmit(fdo->Mapper, fdo->MaxTransfer, srb->DataTransferLength)'; New = 'RdcuUasFmAdmit(fdo->Mapper, RDCUUAS_FM_MAP_COMMAND, srb->DataTransferLength)' },
    @{ Name = "mapper-refuse-before-map"; File = "rdcuaspd.c"; Old = 'if (size == RDCUUAS_FM_REFUSE_SIZE)'; New = 'if (size == RDCUUAS_FM_REFUSE_SIZE && irp->MdlAddress == NULL)' },
    @{ Name = "mapper-refuse-log"; File = "rdcuaspd.c"; Old = 'if (PdMapperLog(pdo, &pdo->MapperRefused))'; New = 'if (PdMapperLog(pdo, &pdo->MapperLarge))' },
    @{ Name = "mapper-large-log"; File = "rdcuaspd.c"; Old = 'size == RDCUUAS_FM_ADMIT_LARGE && PdMapperLog(pdo, &pdo->MapperLarge)'; New = 'size == RDCUUAS_FM_ADMIT_LARGE && PdMapperLog(pdo, &pdo->MapperRefused)' },
    @{ Name = "mapper-queue-depth"; File = "rdcuaspd.c"; Old = 'depth = pdo->MapperOutstanding;'; New = 'depth = pdo->MapperOutstanding + 1;' },
    @{ Name = "mapper-queue-refused"; File = "rdcuaspd.c"; Old = 'PdMapperHandback(cmd->Pdo);'; New = 'PdMapperHandback(cmd->Pdo); cmd->Pdo->MapperOutstanding++;' },
    @{ Name = "mapper-queue-complete"; File = "rdcuaspd.c"; Old = ('    if (fdo->Mapper) {' + $crlf + '        PdMapperHandback(pdo);'); New = ('    if (!fdo->Mapper) {' + $crlf + '        PdMapperHandback(pdo);') },
    @{ Name = "mapper-queue-alloc"; File = "rdcuaspd.c"; Old = ('        if (fdo->Mapper) {' + $crlf + '            PdMapperHandback(pdo);'); New = ('        if (!fdo->Mapper) {' + $crlf + '            PdMapperHandback(pdo);') },
    @{ Name = "mapper-queue-admit"; File = "rdcuaspd.c"; Old = 'pdo->MapperOutstanding += admit;'; New = 'pdo->MapperOutstanding += !admit;' },
    @{ Name = "mapper-mdl-trace-mode"; File = "rdcuaspd.c"; Old = ('    if (fdo->Mapper) {' + $crlf + '        PdMapperData('); New = ('    if (!fdo->Mapper) {' + $crlf + '        PdMapperData(') },
    @{ Name = "mapper-mdl-missing"; File = "rdcuaspd.c"; Old = 'state = mdl == NULL ? "no MDL"'; New = 'state = mdl != NULL ? "no MDL"' },
    @{ Name = "mapper-mdl-nonpaged"; File = "rdcuaspd.c"; Old = '(flags & MDL_SOURCE_IS_NONPAGED_POOL) != 0 ? "nonpaged"'; New = '(flags & MDL_SOURCE_IS_NONPAGED_POOL) != 0 ? "mapped"' },
    @{ Name = "mapper-mdl-mapped"; File = "rdcuaspd.c"; Old = '(flags & MDL_MAPPED_TO_SYSTEM_VA) != 0 ? "mapped"'; New = '(flags & MDL_MAPPED_TO_SYSTEM_VA) != 0 ? "unmapped"' },
    @{ Name = "mapper-cancel"; File = "rdcuaspd.c"; Old = ('(unsigned)cancel,'); New = ('(unsigned)!cancel,') },
    @{ Name = "mapper-abort-arrival"; File = "rdcuaspd.c"; Old = ('ABORT_COMMAND for SRB %p'); New = ('abort for SRB %p') },
    @{ Name = "mapper-active-cap"; File = "rdcuasfm.c"; Old = ('timeout != 0 && timeout < active'); New = ('timeout != 0 && timeout > active') },
    @{ Name = "mapper-cache10"; File = "rdcuasfm.c"; Old = ('opcode == 0x35 || opcode == 0x91'); New = ('opcode == 0x36 || opcode == 0x91') },
    @{ Name = "mapper-cache16"; File = "rdcuasfm.c"; Old = ('opcode == 0x35 || opcode == 0x91'); New = ('opcode == 0x35 || opcode == 0x92') },
    @{ Name = "mapper-start-stop"; File = "rdcuasfm.c"; Old = ('opcode == 0x1B || afterResume'); New = ('opcode == 0x1A || afterResume') },
    @{ Name = "mapper-resume"; File = "rdcuasfm.c"; Old = ('opcode == 0x1B || afterResume'); New = ('opcode == 0x1B && afterResume') },
    @{ Name = "mapper-resume-once"; File = "rdcuaspd.c"; Old = ('fdo->MapperAfterResume = FALSE;'); New = ('fdo->MapperAfterResume = TRUE;') },
    @{ Name = "mapper-total"; File = "rdcuasfd.c"; Old = ('now - cmd->AdmitTick >= cmd->MapperTotal * 10000000UL'); New = ('now - cmd->AdmitTick > cmd->MapperTotal * 10000000UL') },
    @{ Name = "mapper-wait"; File = "rdcuasfd.c"; Old = 'RdcuClAwWaitSignal(event);'; New = '(void)KeWaitForSingleObject(event, Executive, KernelMode, FALSE, NULL);'; Expected = "an anomalous wait retries after one millisecond and takes the signal" },
    @{ Name = "mapper-invalidation"; File = "rdcuasfd.c"; Old = ('if (!RdcuPlatIsVmm()) {' + $crlf + '        IoInvalidateDeviceRelations'); New = ('if (UasFeSrbChildren(fdo)) {' + $crlf + '        IoInvalidateDeviceRelations') },
    @{ Name = "mapper-unread"; File = "rdcuasfm.c"; Old = ('if (inquiry == NULL || (inquiry[0] >> 5) != 0 || (inquiry[1] & 0x80) != 0) {'); New = ('if (inquiry == NULL) { return TRUE; }' + $crlf + '    if ((inquiry[0] >> 5) != 0 || (inquiry[1] & 0x80) != 0) {') },
    @{ Name = "mapper-tick-call-ref"; File = "rdcuasfd.c"; Old = ('cmd->MapperAborted = TRUE;' + $crlf + '                    (void)InterlockedIncrement(&cmd->Refs);'); New = ('cmd->MapperAborted = TRUE;') },
    @{ Name = "mapper-tick-abort-ref"; File = "rdcuasfd.c"; Old = ('(void)InterlockedIncrement(&cmd->Refs);' + $crlf + '                    victim = cmd;'); New = ('victim = cmd;') },
    @{ Name = "mapper-tick-failed-abort-put"; File = "rdcuasfd.c"; Old = ('!= RDCUCL_OK) {' + $crlf + '            UasPdCmdPut(victim);'); New = ('!= RDCUCL_OK) {') },
    @{ Name = "mapper-submit-ref"; File = "rdcuaspd.c"; Old = ('(void)InterlockedIncrement(&cmd->Refs);' + $crlf + '    }' + $crlf + '    fdo->Users++;'); New = ('}' + $crlf + '    fdo->Users++;') },
    @{ Name = "mapper-submitted"; File = "rdcuasfd.c"; Old = ('cmd->MapperSubmitted && !cmd->MapperAborted'); New = ('!cmd->MapperAborted') },
    @{ Name = "mapper-thread-tick"; File = "rdcuasfd.c"; Old = ('fdo->Mapper || (fdo->Tele != NULL && !fdo->Br.TeleOff)'); New = ('(fdo->Tele != NULL && !fdo->Br.TeleOff)') },
    @{ Name = "mapper-wake-set"; File = "rdcuasfd.c"; Old = ('fdo->MapperAfterResume = TRUE;'); New = ('fdo->MapperAfterResume = FALSE;') },
    @{ Name = "mapper-wake-clear"; File = "rdcuasfd.c"; Old = ('fdo->MapperAfterResume = FALSE;' + $crlf + '                KeReleaseSpinLock'); New = ('fdo->MapperAfterResume = TRUE;' + $crlf + '                KeReleaseSpinLock') },
    @{ Name = "mapper-unbind-guard"; File = "rdcuasfd.c"; Old = ('if (!UasFeSrbChildren(fdo)) {' + $crlf + '        UasFvUnbind(fdo);'); New = ('if (RdcuPlatIsVmm()) {' + $crlf + '        UasFvUnbind(fdo);') },
    @{ Name = "mapper-gone-guard"; File = "rdcuasfd.c"; Old = ('if (!UasFeSrbChildren(fdo)) {' + $crlf + '            UasFvGone(fdo);'); New = ('if (RdcuPlatIsVmm()) {' + $crlf + '            UasFvGone(fdo);') },
    @{ Name = "mapper-bus-relations"; File = "rdcuasfd.c"; Old = ('sl->Parameters.QueryDeviceRelations.Type == BusRelations && UasFeSrbChildren(fdo)'); New = ('UasFeSrbChildren(fdo)') },
    @{ Name = "mapper-completion-gate"; File = "rdcuaspd.c"; Old = ('fdo->Mapper && (cancel || aborted'); New = ('fdo->Mapper && (RDCUUAS_SRB_STATUS(req->SrbStatus) == RDCUUAS_SRB_SUCCESS || cancel || aborted') },
    @{ Name = "mapper-diagnostic-cap"; File = "rdcuaspd.c"; Old = ('*count < 16'); New = ('*count < 17') },
    @{ Name = "mapper-deadline-log-cap"; File = "rdcuasfd.c"; Old = ('pdo->MapperDeadlines < 16'); New = ('pdo->MapperDeadlines < 17') },
    @{ Name = "mapper-abort-once"; File = "rdcuasfd.c"; Old = ('cmd->MapperAborted = TRUE;'); New = ('cmd->MapperAborted = FALSE; cmd->AdmitTick = now; cmd->MapperTotal = 1;') }
)
if ($MapperOnly) { $Mutants = $MapperMutants }
else { $Mutants += $MapperMutants }
$Mutants += @{ Name = "inline-opts-in-winwdm"; File = "rdcuasfd.c";
               Old = "if (!fdo->Mapper && UasFvNative()) {`r`n        RdcuClWhUseInlineRetire(host);";
               New = "if (!fdo->Mapper && UasFvOn()) {`r`n        RdcuClWhUseInlineRetire(host);" }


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
    $exe = Join-Path $Dir "$($T.Name).exe"
    $log = Join-Path $Dir "$($T.Name).build.log"
    $obj = Join-Path $Dir $T.Name
    New-Item -ItemType Directory -Force -Path $obj | Out-Null
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $srcs = @($T.Main)
    $lax = @()
    if ($T.ContainsKey("Lax")) { $lax = $T.Lax }
    foreach ($u in $T.Units.Keys) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $src = Join-Path $From $u } else { $src = Join-Path $T.Units[$u] $u }
        if ($T.Name -eq "rdcuaswt" -and $u -eq "rdcuasbw.c") {
            # Exercise the log's defensive source with the host policy fixture.
            $wrapper = Join-Path $obj $u
            $body = [IO.File]::ReadAllText($src)
            [IO.File]::WriteAllText($wrapper, ("#define UasPolicyValue TestPolicyValue`r`n" + $body), [Text.Encoding]::ASCII)
            $src = $wrapper
        }
        if ($lax -contains $u) {
            # An arrived unit compiled separately with /W3 /WX or -w3 -we, then linked.
            $o = Join-Path $obj ([System.IO.Path]::GetFileNameWithoutExtension($u) + ".obj")
            $olog = "$log.$u.txt"
            if ($Tool -eq "ow") {
                $code = Invoke-Quiet { & wcl386.exe -zq -w3 -we -bt=nt -c @Opt @($T.Incs | ForEach-Object { "-i=$_" }) "-fo=$o" $src *> $olog; $LASTEXITCODE }
            } else {
                $code = Invoke-Quiet { & cl.exe /nologo /W3 /WX /c @Opt @($T.Incs | ForEach-Object { "/I$_" }) "/Fo$o" $src *> $olog; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $olog)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $olog, (Get-CompilerFault $olog)); & cl.exe /nologo /W3 /WX /c @Opt @($T.Incs | ForEach-Object { "/I$_" }) "/Fo$o" $src *> $olog }; $LASTEXITCODE }
            }
            if ($code -ne 0 -or -not (Test-Path -LiteralPath $o) -or
                (Select-String -LiteralPath $olog -Pattern "warning|Warning!" -Quiet)) {
                Get-Content -LiteralPath $olog | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
                return ""
            }
            $srcs += $o
        } else {
            $srcs += $src
        }
    }
    if ($Tool -eq "ow") {
        $code = Invoke-Quiet { Invoke-HostTestWcl $exe -zq -w3 -we -bt=nt @Opt @($T.Incs | ForEach-Object { "-i=$_" }) "-fe=$exe" "-fo=$obj\" @srcs *> $log; $LASTEXITCODE }
    } else {
        $code = Invoke-Quiet { Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @($T.Incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$obj\" @srcs *> $log; if ($LASTEXITCODE -ne 0 -and (Test-CompilerFault $log)) { Write-Host ("{0}: compiler fault ({1}), built once more" -f $log, (Get-CompilerFault $log)); Invoke-HostTestCl $exe /nologo /W4 /WX @Opt @($T.Incs | ForEach-Object { "/I$_" }) "/Fe$exe" "/Fo$obj\" @srcs *> $log }; $LASTEXITCODE }
    }
    if ($code -ne 0 -or -not (Test-Path -LiteralPath $exe) -or
        (Select-String -LiteralPath $log -Pattern "warning|Warning!" -Quiet)) {
        Get-Content -LiteralPath $log | Select-Object -First 15 | ForEach-Object { Write-Host "   $_" }
        return ""
    }
    return $exe
}

function Run-One {
    # The test's exit code and output lines. With $Seconds above 0 the test is
    # stopped after that long and TimedOut is set (its own process only).
    param([string]$Exe, [int]$Seconds = 0)
    if ($Seconds -le 0) {
        $text = @(Invoke-Quiet { Invoke-HostTestImage $Exe 2>&1 | ForEach-Object { "$_" } })
        return @{ Code = $LASTEXITCODE; Text = $text; TimedOut = $false }
    }
    $psi = New-Object System.Diagnostics.ProcessStartInfo
    Assert-HostTestManifest $Exe
    $psi.FileName = $Exe
    $psi.UseShellExecute = $false
    $psi.CreateNoWindow = $true
    $psi.RedirectStandardOutput = $true
    $psi.RedirectStandardError = $true
    $p = [System.Diagnostics.Process]::Start($psi)
    try {
        $so = $p.StandardOutput.ReadToEndAsync()
        $se = $p.StandardError.ReadToEndAsync()
        if (-not $p.WaitForExit($Seconds * 1000)) {
            # Kill() throws when the process has just ended; any other
            # failure leaves it alive, which the bounded wait below finds.
            try { $p.Kill() } catch { }
            if (-not $p.WaitForExit(30000)) { throw "$Exe did not end within 30 s of its kill" }
            return @{ Code = -1; Text = @(); TimedOut = $true }
        }
        $p.WaitForExit()
        $text = @(($so.Result + $se.Result) -split "`r?`n" | Where-Object { $_ -ne "" })
        return @{ Code = $p.ExitCode; Text = $text; TimedOut = $false }
    } finally {
        $p.Dispose()
    }
}

function Run-Leg {
    param([string]$Name, [string]$Tool, [string[]]$Opt)
    $ok = $true
    foreach ($t in $Tests) {
        $exe = Build-One $t (Join-Path $Out $Name) $Tool $Opt
        if ($exe -eq "") { Write-Host "$Name $($t.Name): BUILD FAILED"; $ok = $false; continue }
        $r = Run-One $exe
        $fails = @($r.Text | Where-Object { $_ -match "^FAIL" })
        $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
        foreach ($f in $fails) { Write-Host "   $f" }
        Write-Host "$Name $($t.Name): exit $($r.Code), $last"
        if ($r.Code -ne 0 -or $last -notmatch "(^| )\d+ checks, 0 failures$") { $ok = $false }
    }
    return $ok
}

$bad = $false
$oldEnv = @{}
foreach ($k in @("PATH", "INCLUDE", "LIB", "LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { $oldEnv[$k] = [Environment]::GetEnvironmentVariable($k) }
try {
    foreach ($k in @("LIBPATH", "CL", "_CL_", "LINK", "_LINK_", "WCL386", "WCC386", "WLINK")) { [Environment]::SetEnvironmentVariable($k, $null) }
    $env:PATH = "$m\VC98\BIN;$m\Common\MSDev98\Bin;$($oldEnv['PATH'])"
    $env:INCLUDE = "$m\VC98\INCLUDE"
    $env:LIB = "$m\VC98\LIB"
    $legs = @(@{ Name = "msvc6-c"; Opt = @("/MD", "/Za", "/Od") }, @{ Name = "msvc6-o2"; Opt = @("/MD", "/Za", "/O2") })
    foreach ($l in $legs) {
        if (-not (Run-Leg $l.Name "cl" ($l.Opt + "/DRDCU_AW_INLINE_RETIRE=1"))) { $bad = $true }
    }
    if (-not (Run-Leg "msvc6-inline-off" "cl" @("/MD", "/Za", "/Od", "/DRDCU_AW_INLINE_RETIRE=0"))) { $bad = $true }

    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong ("timed out"
        # for one that did not end in time; altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $source = if ($mu.File -eq "rdcuomc.c") { $Cdrom } else { $Uas }
            $text = [System.IO.File]::ReadAllText((Join-Path $source $mu.File))
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            $seen = $false
            $hung = $false
            $built = $true
            foreach ($t in $Tests) {
                if (-not $t.Units.Contains($mu.File)) { continue }
                $exe = Build-One $t $dir "cl" @("/MD", "/Za", "/Od", "/DRDCU_AW_INLINE_RETIRE=1") $dir
                if ($exe -eq "") { $built = $false; continue }
                $r = Run-One $exe $MutantSeconds
                if ($r.TimedOut) { $hung = $true; continue }
                # Caught by a failed check, or by a fault (an exit code below 0).
                $said = @($r.Text | Where-Object { $_ -match "^FAIL" })
                if ($mu.ContainsKey("Expected")) {
                    $failed = $said | Where-Object { $_ -clike "FAIL* $($mu.Expected)" } | Select-Object -First 1
                    if ($r.Code -ne 0 -and $failed) { Write-Host "altered copy $($mu.Name): exit $($r.Code), $failed"; $seen = $true }
                } elseif ($r.Code -lt 0 -or ($r.Code -ne 0 -and $said.Count -ne 0)) { $seen = $true }
            }
            if (-not $built) { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            if ($hung) { Write-Host "altered copy $($mu.Name): TIMED OUT after $MutantSeconds s in one of its tests (not counted as caught$(if ($seen) { ', although its other test failed a check' }))"; return "timed out" }
            if ($seen) { return "caught" }
            Write-Host "altered copy $($mu.Name): NOT CAUGHT"
            return "not caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        $timedOut = @()
        for ($i = 0; $i -lt $Mutants.Count; $i++) { if ($verdicts[$i] -eq "timed out") { $timedOut += $Mutants[$i].Name } }
        Write-Host "altered copies: $caught of $($Mutants.Count) caught, $($timedOut.Count) timed out"
        if ($timedOut.Count -gt 0) { Write-Host "timed out: $($timedOut -join ', ')" }
    }

    if (-not $env:WATCOM) {
        Write-Host "ow: NOT RUN (WATCOM)"
    } else {
        $bin = Join-Path $env:WATCOM "binnt64"
        if (-not (Test-Path -LiteralPath (Join-Path $bin "wcl386.exe"))) { $bin = Join-Path $env:WATCOM "binnt" }
        $env:PATH = "$bin;$($env:WATCOM)\binw;$($oldEnv['PATH'])"
        $env:INCLUDE = "$($env:WATCOM)\h;$($env:WATCOM)\h\nt"
        $env:LIB = $null
        if (-not (Run-Leg "ow" "ow" @("-ox", "-dRDCU_AW_INLINE_RETIRE=1"))) { $bad = $true }
    }

    $w = $env:RDCU_WDK71
    if (-not $w -or -not (Test-Path -LiteralPath "$w\bin\x86\amd64\cl.exe")) {
        Write-Host "wdk71-amd64: NOT RUN (RDCU_WDK71, tools\WinDDK71)"
    } else {
        $env:PATH = "$w\bin\x86\amd64;$w\bin\x86;$($oldEnv['PATH'])"
        $env:INCLUDE = "$w\inc\crt;$w\inc\api"
        $env:LIB = "$w\lib\crt\amd64;$w\lib\win7\amd64"
        if (-not (Run-Leg "wdk71-amd64" "cl" @("/MT", "/O2", "/DRDCU_AW_INLINE_RETIRE=1"))) { $bad = $true }
    }
} finally {
    foreach ($k in $oldEnv.Keys) { [Environment]::SetEnvironmentVariable($k, $oldEnv[$k]) }
}

if ($bad) { exit 1 }
exit 0
