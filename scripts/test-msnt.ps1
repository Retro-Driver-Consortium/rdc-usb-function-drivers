# test-msnt.ps1 - the host test of the storage upper side on Windows NT 3.1
# to 4.0, the virtual SCSI port (design record 0029, section 11; question
# 665): src\basic\storage\rdcumsnp.c, with the slot layer built for it
# (rdcumsns.c, which includes rdcumssl.c unchanged), the SRB part
# (rdcumsfs.c) and src\common\rdcuclut.c and rdcuscmd.c (the SCSI command
# helpers the slot layer calls, design record 0025, section 7), over the test's small kernel
# (tests\host\msntk) with a unit core and a WDM host of the test's, by
# tests\host\rdcumsnt.c. Built with MSVC 6.0 (x86: /W4 /WX, as C with /Za,
# unoptimized and with /O2) and with Open Watcom 2's wcl386; run on the
# build host; a separate read-only probe build checks the cache SRB reply.
# The altered copies of the port or slot layer must each fail. Then
# scripts\test-msnl.ps1 tests the native link export resolver. No amd64
# leg: the side is x86 alone, as no NT before Windows 2000 runs a
# 64-bit image (rdcumswd.h), and rdcumsnp.c refuses to build for one.
#
#   powershell -NoProfile -ExecutionPolicy Bypass -File scripts\test-msnt.ps1
#       [-NoMutants] [-AlterJobs <n>] [-Rebuild] [-Out <dir>]
#
# Every test is
# built at every run. Exit 0 when each test built with no warning and
# passed and every altered copy was caught; 1 otherwise. Without WATCOM
# that leg is not run and the run says so.
#
# Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

[CmdletBinding()]
param(
    [switch]$Rebuild, # This suite always rebuilds.
    [switch]$NoMutants,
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
# Kits: RDCU_MSVC6 and WATCOM win when set; else tools\MSVC600 or tools\msvc6, and tools\watcom.
if (-not $env:RDCU_MSVC6) { foreach ($kitName in @("MSVC600", "msvc6")) { $kitDir = Join-Path $Root "tools\$kitName"; if (Test-Path -LiteralPath (Join-Path $kitDir "VC98\BIN\CL.EXE")) { $env:RDCU_MSVC6 = $kitDir; break } } }
if (-not $env:WATCOM) { $kitDir = Join-Path $Root "tools\watcom"; if (Test-Path -LiteralPath $kitDir) { $env:WATCOM = $kitDir } }
if ($Out -eq "") { $Out = Join-Path $Root "out\msnt-test" }
$Out = Resolve-HostTestOut $Out
$Storage = Join-Path $Root "src\basic\storage"
$Uas = Join-Path $Root "src\basic\uas"
$Adapt = Join-Path $Root "src\adapt"
$Common = Join-Path $Root "src\common"
$Inc = Join-Path $Root "src\include"
$KFake = Join-Path $Root "tests\host\msntk"
$Test = Join-Path $Root "tests\host\rdcumsnt.c"
$Units = @{ "rdcumsnp.c" = $Storage; "rdcumsns.c" = $Storage; "rdcumsfs.c" = $Storage; "rdcuclut.c" = $Common;
    "rdcuscmd.c" = $Common }

$m = $env:RDCU_MSVC6
if (-not $m) { Write-Host "test-msnt.ps1: RDCU_MSVC6 not set"; exit 1 }
if (-not (Test-Path -LiteralPath "$m\VC98\BIN\CL.EXE")) { Write-Host "test-msnt.ps1: no MSVC 6.0 at $m"; exit 1 }

# Each altered copy: a name, its file, the fragment and its replacement.
$Mutants = @(
    @{ Name = "eject-deletes-present-child"; File = "rdcumsnp.c"; Old = "    if (Child->Present) {`r`n        KeReleaseSpinLock(&NtChildLock, irql);`r`n        return;`r`n    }"; New = '    Child->Present = FALSE;' },
    @{ Name = "eject-unlinked-falls-through"; File = "rdcumsnp.c"; Old = (@(
        '        if (dev->DriverObject != NtDriver || dev->DeviceExtension == NULL ||',
        '            ((NT_CHILD *)dev->DeviceExtension)->Signature != NT_CHILD_SIGNATURE) {',
        '            *Taken = 0;',
        '            return 0;',
        '        }',
        '',
        '        child = NtFindChild(dev);',
        '        *Taken = 1;') -join "`r`n"); New = "        child = NtFindChild(dev);`r`n        *Taken = child != NULL;`r`n        if (child == NULL) return 0;" },
    @{ Name = "eject-open-refusal-ignored"; File = "rdcumsnp.c"; Old = '    } else if (NtNothingMounted(st)) {'; New = '    } else {' },
    @{ Name = "eject-open-no-read-only-retry"; File = "rdcumsnp.c"; Old = (@(
        '    if (st == STATUS_MEDIA_WRITE_PROTECTED || st == STATUS_ACCESS_DENIED) {',
        '        st = ZwCreateFile(&handle, SYNCHRONIZE | FILE_READ_DATA, &attrs, &ios,',
        '                          NULL, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, FILE_OPEN,',
        '                          FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);',
        '        NtLogVolumeOpen(Slot, Volume, " read-only", st);',
        '    }') -join "`r`n"); New = '' },
    @{ Name = "eject-cache-refusal-ignored"; File = "rdcumsnp.c"; Old = '    if (req.Req.SrbStatus != SRB_STATUS_SUCCESS) {'; New = '    if (req.Req.SrbStatus == 0x00) {' },
    @{ Name = "eject-cache-failure-no-unlock"; File = "rdcumsnp.c"; Old = '            st = NtVolumeIrp(volume->File, NT_FSCTL_UNLOCK_VOLUME);'; New = '            st = STATUS_SUCCESS;' },
    @{ Name = "eject-letterless-partition-skipped"; File = "rdcumsnp.c"; Old = '    st = NtOpenVolume(Child->Slot, volume);'; New = '    if (volume->Letter == 0) return STATUS_SUCCESS; st = NtOpenVolume(Child->Slot, volume);' },
    @{ Name = "eject-lettered-partition-skipped"; File = "rdcumsnp.c"; Old = (@(
        '    for (i = 0; i < NT_LETTERS && NT_SUCCESS(st); i++) {',
        '        if (letters[i].Object != NULL && !letters[i].Cd && letters[i].Slot == Child->Slot) {',
        '            st = NtLockPartition(Child, letters[i].Disk, letters[i].Part, letters);',
        '        }',
        '    }') -join "`r`n"); New = '' },
    @{ Name = "eject-unnumbered-partitions-skipped"; File = "rdcumsnp.c"; Old = (@(
        '        for (i = 1; unnumbered && i <= layout->PartitionCount && i <= RDCUMS_NT_PARTS && NT_SUCCESS(st); i++) {',
        '            st = NtLockPartition(Child, number, i, letters);',
        '        }') -join "`r`n"); New = '        (void)unnumbered;' },
    @{ Name = "eject-identity-failure-ignored"; File = "rdcumsnp.c"; Old = 'failure = st;'; New = 'failure = STATUS_SUCCESS;' },
    @{ Name = "eject-identity-failure-ends-search"; File = "rdcumsnp.c"; Old = '            failure = st;'; New = "            failure = st;`r`n            break;" },
    @{ Name = "eject-superfloppy-number-skipped"; File = "rdcumsnp.c"; Old = "        if (NT_SUCCESS(st) && layout->PartitionCount == 1 && layout->PartitionEntry[0].PartitionNumber != 0) {`r`n            st = NtLockPartition(Child, number, layout->PartitionEntry[0].PartitionNumber, letters);`r`n        }`r`n"; New = '' },
    @{ Name = "eject-container-opened"; File = "rdcumsnp.c"; Old = " &&`r`n                !IsContainerPartition(part->PartitionType)"; New = '' },
    @{ Name = "eject-not-ready-refused"; File = "rdcumsnp.c"; Old = ' || Status == STATUS_DEVICE_NOT_READY'; New = '' },
    @{ Name = "eject-disk-mount-type"; File = "rdcumsnp.c"; Old = '&name, FILE_DEVICE_MASS_STORAGE, 0, FALSE, &pdo'; New = '&name, FILE_DEVICE_DISK, 0, FALSE, &pdo' },
    @{ Name = "eject-set-power-keeps-status"; File = "rdcumsnp.c"; Old = 'sp->MinorFunction == IRP_MN_SET_POWER || sp->MinorFunction == IRP_MN_QUERY_POWER'; New = 'sp->MinorFunction == IRP_MN_QUERY_POWER' },
    @{ Name = "eject-letter-pin-lost"; File = "rdcumsnp.c"; Old = "    object = Link->Object;`r`n    Link->Object = NULL;"; New = "    Link->Object = NULL;`r`n    object = Link->Object;" },
    @{ Name = "eject-instance-id-no-terminator"; File = "rdcumsnp.c"; Old = "size = (size + 1) * sizeof(WCHAR);"; New = "size *= sizeof(WCHAR);" },
    @{ Name = "eject-duplicate-child"; File = "rdcumsnp.c"; Old = "child->Fe == Fe && child->Unit == Unit && child->Present) {`r`n            break;"; New = "child->Fe == Fe && child->Unit == Unit && !child->Present) {`r`n            break;" },
    @{ Name = "eject-unsupported-major-keeps-status"; File = "rdcumsnp.c"; Old = "        st = STATUS_INVALID_DEVICE_REQUEST;`r`n        Irp->IoStatus.Information = 0;"; New = "        st = Irp->IoStatus.Status;" },
    @{ Name = "eject-power-not-started"; File = "rdcumsnp.c"; Old = "        PoStartNextPowerIrp(Irp);"; New = "        (void)Irp;" },
    @{ Name = "eject-unknown-pnp-overwrites-status"; File = "rdcumsnp.c"; Old = "            st = NtEject(Child, sp->MinorFunction);`r`n            break;`r`n        default:`r`n            break;"; New = "            st = NtEject(Child, sp->MinorFunction);`r`n            break;`r`n        default:`r`n            st = STATUS_INVALID_DEVICE_REQUEST;`r`n            break;" },
    @{ Name = "eject-unknown-id-overwrites-status"; File = "rdcumsnp.c"; Old = "                    size = (size + 1) * sizeof(WCHAR);`r`n                }`r`n                break;`r`n            default:`r`n                break;"; New = "                    size = (size + 1) * sizeof(WCHAR);`r`n                }`r`n                break;`r`n            default:`r`n                st = STATUS_INVALID_DEVICE_REQUEST;`r`n                break;" },
    @{ Name = "eject-removes-replacement"; File = "rdcumsnp.c"; Old = "(NtRemoving->Unit == Unit && NtRemoving->Present)"; New = "(NtRemoving->Unit != Unit || NtRemoving->Present)" },
    @{ Name = "eject-lock-refusal-ignored"; File = "rdcumsnp.c"; Old = '        return NT_SUCCESS(st) ? STATUS_DEVICE_DOES_NOT_EXIST : st;'; New = '        return STATUS_SUCCESS;' },
    @{ Name = "eject-cancel-keeps-locks"; File = "rdcumsnp.c"; Old = '        NtCloseVolumes(child);'; New = '        if (NtEjectMinor != IRP_MN_CANCEL_REMOVE_DEVICE) NtCloseVolumes(child);' },
    @{ Name = "eject-dismount-before-all-locks"; File = "rdcumsnp.c"; Old = '        st = NtLockVolume(Child, volume);'; New = '        (void)NtVolumeIrp(volume->File, NT_FSCTL_DISMOUNT_VOLUME); st = NtLockVolume(Child, volume);' },
    @{ Name = "eject-no-slot-remove"; File = "rdcumsnp.c"; Old = '            RunAndWait(&req);'; New = '            req.Req.SrbStatus = SRB_STATUS_SUCCESS;' },
    @{ Name = "eject-child-for-cd"; File = "rdcumsnp.c"; Old = ('    if (ui.Type == 0) {' + [Environment]::NewLine + '        int slot = RdcuMsNsSlot(Unit);'); New = ('    if (ui.Type == 0 || ui.Type == 5) {' + [Environment]::NewLine + '        int slot = RdcuMsNsSlot(Unit);') },
    @{ Name = "class-version-legacy-rejected"; File = "rdcumsnp.c"; Old = ('{ L"3.51", FALSE }, { L"3.5", FALSE }, { L"3.50", FALSE },' + [Environment]::NewLine + '        { L"3.1", TRUE }, { L"3.10", TRUE }'); New = '{ L"3.51", FALSE }' },
    @{ Name = "class-version-malformed-accepted"; File = "rdcumsnp.c"; Old = '{ L"3.10", TRUE }'; New = '{ L"3.10", TRUE }, { L"3.510", FALSE }' },
    @{ Name = "nt31-zero-partition-rejected"; File = "rdcumsnp.c"; Old = '{ L"3.1", TRUE }, { L"3.10", TRUE }'; New = '{ L"3.1", FALSE }, { L"3.10", FALSE }' },
    @{ Name = "zero-partition-any-version"; File = "rdcumsnp.c"; Old = 'NtScsidisk31 && RtlEqualUnicodeString'; New = '(NtScsidisk31 || scsidisk.Length != 0) && RtlEqualUnicodeString' },
    @{ Name = "zero-partition-any-owner"; File = "rdcumsnp.c"; Old = 'RtlEqualUnicodeString(&Owner->DriverName, &scsidisk, TRUE)'; New = 'scsidisk.Length != 0' },
    @{ Name = "mounted-partition-redirect-omitted"; File = "rdcumsnp.c"; Old = 'device = file->DeviceObject;'; New = '(void)file;' },
    @{ Name = "mounted-partition-redirect-any-version"; File = "rdcumsnp.c"; Old = 'if (zeroNumber && file->FileName.Length == 0 && device->DeviceType == FILE_DEVICE_DISK_FILE_SYSTEM) {'; New = 'if (file->FileName.Length == 0 && device->DeviceType == FILE_DEVICE_DISK_FILE_SYSTEM) {' },
    @{ Name = "cache-jumps-ahead"; File = "rdcumssl.c"; Old = "    if (QueueTail != NULL) {"; New = "    if (Req->Internal == 2 && QueueHead != NULL) { Req->Next = QueueHead; QueueHead = Req; RdcuMsSlUnlock(tok); RdcuMsSlWake(); return; } if (QueueTail != NULL) {" },
    @{ Name = "cache-assumed-done"; File = "rdcumsnp.c"; Old = 'return QueueCacheSrb(Irp, srb, t);'; New = 'if (srb->Function == SRB_FUNCTION_FLUSH) return CompleteSrb(Irp, srb, SRB_STATUS_SUCCESS, STATUS_SUCCESS); return QueueCacheSrb(Irp, srb, t);' },
    @{ Name = "shutdown-assumed-done"; File = "rdcumsnp.c"; Old = 'return QueueCacheSrb(Irp, srb, t);'; New = 'if (srb->Function == SRB_FUNCTION_SHUTDOWN) return CompleteSrb(Irp, srb, SRB_STATUS_SUCCESS, STATUS_SUCCESS); return QueueCacheSrb(Irp, srb, t);' },
    @{ Name = "cache-operation-omitted"; File = "rdcumsnp.c"; Old = 'return QueueSrb(r, Irp, Srb, Target, 2);'; New = 'return QueueSrb(r, Irp, Srb, Target, 0);' },
    @{ Name = "cache-error-ignored"; File = "rdcumsnp.c"; Old = '    if (Req->Internal == 2) {'; New = '    if (Req->Internal == 2) { a.SrbStatus = SRB_STATUS_SUCCESS;' },
    @{ Name = "cache-failure-unlogged"; File = "rdcumsnp.c"; Old = ('RdcuClUtLog(level, "rdcumsnp: disk %u cache flush failed for SRB function %02x, status %02x\n",' + "`r`n" + '                        (unsigned)Req->Target, (unsigned)srb->Function, (unsigned)a.SrbStatus);'); New = '(void)level;' },
    @{ Name = "probe-cache-pends"; File = "rdcumsnp.c"; Probe = $true; Old = "        return QueueCacheSrb(Irp, srb, t);`r`n#endif"; New = "        return QueueCacheSrb(Irp, srb, t);`r`n#else`r`n        return STATUS_PENDING;`r`n#endif" },
    @{ Name = "class-alias-disabled"; File = "rdcumsnp.c"; Old = "            if (NtLoadClassAlias(service) == STATUS_SUCCESS)"; New = "            if (Work == 0 && NtLoadClassAlias(service) == STATUS_SUCCESS)" },
    @{ Name = "class-alias-writes-existing-key"; File = "rdcumsnp.c"; Old = "if (disposition != REG_CREATED_NEW_KEY)"; New = "if (disposition == 0)" },
    @{ Name = "class-alias-scsidisk-key-under-services"; File = "rdcumsnp.c"; Old = '"Scsidisk", NT_CLASS_ALIAS_KEY_HARDWARE'; New = '"Scsidisk", NT_CLASS_ALIAS_KEY_SERVICES' },
    @{ Name = "class-alias-disk-key-under-hardware"; File = "rdcumsnp.c"; Old = '"Disk", NT_CLASS_ALIAS_KEY_SERVICES'; New = '"Disk", NT_CLASS_ALIAS_KEY_HARDWARE' },
    @{ Name = "class-alias-key-persists"; File = "rdcumsnp.c"; Old = "REG_OPTION_VOLATILE, &disposition"; New = "0, &disposition" },
    @{ Name = "class-alias-custom-image"; File = "rdcumsnp.c"; Old = 'if (!imageDefault)'; New = 'if (!imageDefault && Service->Image == NULL)' },
    @{ Name = "class-alias-custom-owner"; File = "rdcumsnp.c"; Old = 'if (!ownerDefault)'; New = 'if (!ownerDefault && Service->Owner == NULL)' },
    @{ Name = "class-alias-image-name"; File = "rdcumsnp.c"; Old = 'RtlInitUnicodeString(&image, aliasImage);'; New = 'RtlInitUnicodeString(&image, Service->Image);' },
    @{ Name = "class-alias-stale-load"; File = "rdcumsnp.c"; Old = "if (Service->Ready()) {"; New = "if (NtBegun) {" },
    @{ Name = "class-alias-link-leak"; File = "rdcumsnp.c"; Old = "cleanup = IoDeleteSymbolicLink(&link);"; New = "cleanup = STATUS_SUCCESS;" },
    @{ Name = "class-alias-key-leak"; File = "rdcumsnp.c"; Old = "cleanup = ZwDeleteKey(handle);"; New = "cleanup = STATUS_SUCCESS;" },
    @{ Name = "class-alias-object-name-on-351"; File = "rdcumsnp.c"; Old = "if (NT_SUCCESS(st) && Service->UseObjectName)"; New = "if (NT_SUCCESS(st))" },
    @{ Name = "class-alias-owner-unrecognized"; File = "rdcumsnp.c"; Old = "NtDiskAlias.Loaded != 0 && NtDiskAlias.Owner[0][0] != 0"; New = "NtDiskAlias.Loaded != 0 && NtDiskAlias.Owner[0][0] == 0" },
    @{ Name = "class-alias-after-cleanup-collision"; File = "rdcumsnp.c"; Old = "if (!NT_SUCCESS(cleanup) || retryName)"; New = "if (retryName && NT_SUCCESS(cleanup))" },
    @{ Name = "class-alias-key-collision-pinned"; File = "rdcumsnp.c"; Old = "if (disposition != REG_CREATED_NEW_KEY) {`r`n        alias->Number++;"; New = "if (disposition != REG_CREATED_NEW_KEY) {`r`n        alias->Number += 0;" },
    @{ Name = "class-alias-link-collision-pinned"; File = "rdcumsnp.c"; Old = "retryName = (BOOLEAN)(st == STATUS_OBJECT_NAME_COLLISION);"; New = "retryName = FALSE;" },
    @{ Name = "class-alias-success-deleted"; File = "rdcumsnp.c"; Old = "if (st == STATUS_SUCCESS) {`r`n                if (!Service->UseObjectName)"; New = "if (st == STATUS_PENDING) {`r`n                if (!Service->UseObjectName)" },
    @{ Name = "class-alias-reloaded"; File = "rdcumsnp.c"; Old = "if (file == NULL && NtDiskAlias.Loaded == 0)"; New = "if (file == NULL)" },
    @{ Name = "class-alias-vacancy-forgotten"; File = "rdcumsnp.c"; Old = 'RdcuClUtCopy(NtAliasVacant, vacant, sizeof(NtAliasVacant));'; New = 'RdcuClUtSet(NtAliasVacant, 0, sizeof(NtAliasVacant));' },
    @{ Name = "class-alias-load-under-gate"; File = "rdcumsnp.c"; Old = "                st = ZwLoadDriver(&key);"; New = "                NtGateTake(NULL);`r`n                st = ZwLoadDriver(&key);`r`n                NtGateGive();" },
    @{ Name = "class-alias-full-image-refused"; File = "rdcumsnp.c"; Old = "if (RtlEqualUnicodeString(&have, &expected, TRUE))"; New = "if (!ImagePath && RtlEqualUnicodeString(&have, &expected, TRUE))" },
    @{ Name = "class-alias-malformed-image-accepted"; File = "rdcumsnp.c"; Old = "value->DataLength % sizeof(WCHAR) != 0) {`r`n        return FALSE;"; New = "value->DataLength % sizeof(WCHAR) != 0) {`r`n        return ImagePath;" },
    @{ Name = "class-alias-creates-after-pull"; File = "rdcumsnp.c"; Old = ('if (!Service->Ready()) {' + "`r`n" + '        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: %s class %s alias deferred'); New = ('if (!NtBegun) {' + "`r`n" + '        RdcuClUtLog(RDCUCL_UT_INFO, "rdcumsnp: %s class %s alias deferred') },
    @{ Name = "cd-arrival-not-queued"; File = "rdcumsnp.c"; Old = "        NtQueueRescan(NtScanCd);"; New = "        ;" },
    @{ Name = "cd-service-of-other-version"; File = "rdcumsnp.c"; Old = "disk == &NtDiskService ? &NtCdromService : &NtScsicdrmService"; New = "disk != &NtDiskService ? &NtCdromService : &NtScsicdrmService" },
    @{ Name = "cd-key-under-services"; File = "rdcumsnp.c"; Old = '"Scsicdrm", NT_CD_ALIAS_KEY_HARDWARE'; New = '"Scsicdrm", NT_CD_ALIAS_KEY_SERVICES' },
    @{ Name = "cd-key-under-hardware"; File = "rdcumsnp.c"; Old = '"Cdrom", NT_CD_ALIAS_KEY_SERVICES'; New = '"Cdrom", NT_CD_ALIAS_KEY_HARDWARE' },
    @{ Name = "cd-alias-with-object-name"; File = "rdcumsnp.c"; Old = 'FALSE, "Cdrom"'; New = 'TRUE, "Cdrom"' },
    @{ Name = "cd-alias-without-load"; File = "rdcumsnp.c"; Old = "        st == STATUS_IMAGE_ALREADY_LOADED) {`r`n        RdcuClUtLog"; New = "        st == STATUS_PENDING) {`r`n        RdcuClUtLog" },
    @{ Name = "cd-loads-for-served-drive"; File = "rdcumsnp.c"; Old = "if (!unserved) {"; New = "if (!unserved && count == 0) {" },
    @{ Name = "cd-load-failure-ignored"; File = "rdcumsnp.c"; Old = "if (st != STATUS_SUCCESS && st != STATUS_IMAGE_ALREADY_LOADED) {"; New = "if (st == STATUS_PENDING) {" },
    @{ Name = "cd-alias-names-reused"; File = "rdcumsnp.c"; Old = "                alias->Number++;`r`n                RdcuClUtLog"; New = "                RdcuClUtLog" },
    @{ Name = "cd-alias-owner-unknown"; File = "rdcumsnp.c"; Old = "i < NtCdAlias.Loaded && i < NT_ALIASES_MAX"; New = "i < NtCdAlias.Loaded && i < 1" },
    @{ Name = "cd-alias-unbounded"; File = "rdcumsnp.c"; Old = "if (alias->Loaded >= NT_ALIASES_MAX) {"; New = "if (alias->Loaded > NT_ALIASES_MAX) {" },
    @{ Name = "cd-foreign-driver-asked"; File = "rdcumsnp.c"; Old = "if (!NtIsCdClass(&cd->DriverObject->DriverName)) {"; New = "if (!NtIsCdClass(&cd->DriverObject->DriverName) && cd->DriverObject == NULL) {" },
    @{ Name = "cd-volume-asked"; File = "rdcumsnp.c"; Old = "if (device->DeviceType == FILE_DEVICE_CD_ROM_FILE_SYSTEM) {"; New = "if (device->DeviceType == FILE_DEVICE_CD_ROM) {" },
    @{ Name = "cd-short-address-taken"; File = "rdcumsnp.c"; Old = "st = NtDiskControl(file, device, IOCTL_SCSI_GET_ADDRESS, &addr, sizeof(addr), &bytes, NULL);`r`n        if (!NT_SUCCESS(st) || bytes != sizeof(addr) ||"; New = "st = NtDiskControl(file, device, IOCTL_SCSI_GET_ADDRESS, &addr, sizeof(addr), &bytes, NULL);`r`n        if (!NT_SUCCESS(st) ||" },
    @{ Name = "cd-address-error-taken"; File = "rdcumsnp.c"; Old = "st = NtDiskControl(file, device, IOCTL_SCSI_GET_ADDRESS, &addr, sizeof(addr), &bytes, NULL);`r`n        if (!NT_SUCCESS(st) || bytes"; New = "st = NtDiskControl(file, device, IOCTL_SCSI_GET_ADDRESS, &addr, sizeof(addr), &bytes, NULL);`r`n        if (bytes" },
    @{ Name = "cd-port-unchecked"; File = "rdcumsnp.c"; Old = "addr.PortNumber == NtPortNumber && addr.PathId == 0 && addr.Lun == 0 &&"; New = "addr.PathId == 0 && addr.Lun == 0 &&" },
    @{ Name = "cd-target-unchecked"; File = "rdcumsnp.c"; Old = "addr.Lun == 0 &&`r`n                   addr.TargetId < UsbScsiSlotCount) {`r`n            i = addr.TargetId;"; New = "addr.Lun == 0) {`r`n            i = addr.TargetId % UsbScsiSlotCount;" },
    @{ Name = "cd-system-letter-doubled"; File = "rdcumsnp.c"; Old = "if (Present[i] && NtCdLate[n]) {"; New = "if (Present[i]) {" },
    @{ Name = "cd-letter-after-pull"; File = "rdcumsnp.c"; Old = "    return NtSlotsOfType(5, NULL);"; New = "    return TRUE;" },
    @{ Name = "cd-late-device-forgotten"; File = "rdcumsnp.c"; Old = "        if (n >= Late) {"; New = "        if (n >= Late && NtCdReadyNow()) {" },
    @{ Name = "cd-lettered-twice"; File = "rdcumsnp.c"; Old = "NtLetters[i].Cd && NtLetters[i].Disk == N"; New = "NtLetters[i].Cd && NtLetters[i].Disk != N" },
    @{ Name = "cd-letter-lost-with-medium"; File = "rdcumsnp.c"; Old = "        return NtSlotCd(Link->Slot);"; New = "        return (BOOLEAN)(NtSlotCd(Link->Slot) && !NtSlotMedium(Link->Slot, &gen) && gen == 0);" },
    @{ Name = "cd-letter-kept-after-pull"; File = "rdcumsnp.c"; Old = "        return NtSlotCd(Link->Slot);"; New = "        return (BOOLEAN)(NtSlotCd(Link->Slot) || Link->Object != NULL);" },
    @{ Name = "cd-hive-not-waited"; File = "rdcumsnp.c"; Old = "if ((Work & NtScanCd) && NtRescanCd()) {"; New = "if ((Work & NtScanCd) && NtRescanCd() && Work == 0x80) {" },
    @{ Name = "cd-served-wait-kept"; File = "rdcumsnp.c"; Old = "} else if (waiting && Work != 0) {"; New = "} else if (waiting && Work == 0x80) {" },
    @{ Name = "cdfs-not-loaded"; File = "rdcumsnp.c"; Old = "if (st == STATUS_SUCCESS && first) {"; New = "if (st == STATUS_PENDING && first) {" },
    @{ Name = "cdfs-not-loaded-for-alias"; File = "rdcumsnp.c"; Old = "            if (first) {"; New = "            if (first && NtCdfsWanted) {" },
    @{ Name = "cdfs-beside-boot-drive"; File = "rdcumsnp.c"; Old = "first = (BOOLEAN)(count == 0);"; New = "first = TRUE;" },
    @{ Name = "cdfs-not-retried"; File = "rdcumsnp.c"; Old = "    if (NtCdfsWanted) {"; New = "    if (NtCdfsWanted && count == 0) {" },
    @{ Name = "cdfs-not-retried-for-second"; File = "rdcumsnp.c"; Old = "    if (NtCdfsWanted) {"; New = "    if (NtCdfsWanted && !unserved) {" },
    @{ Name = "cdfs-retried-for-ever"; File = "rdcumsnp.c"; Old = "        NtCdfsWanted = FALSE;`r`n        RdcuClUtLog"; New = "        RdcuClUtLog" },
    @{ Name = "cdfs-type-unchecked"; File = "rdcumsnp.c"; Old = "type != NT_CDFS_TYPE"; New = "type == 0" },
    @{ Name = "cd-autorun-dropped"; File = "rdcumsnp.c"; Old = "if (NT_SUCCESS(st) && haveSetting) {"; New = "if (NT_SUCCESS(st) && haveSetting && setting > 1) {" },
    @{ Name = "cd-autorun-failure-stops-load"; File = "rdcumsnp.c"; Old = "        (void)NtClassAliasValue(Service, handle, Service->Setting"; New = "        st = NtClassAliasValue(Service, handle, Service->Setting" },
    @{ Name = "cd-autorun-invented"; File = "rdcumsnp.c"; Old = "if (NT_SUCCESS(st) && haveSetting) {"; New = "if (NT_SUCCESS(st) && Service->Setting != NULL) {" },
    @{ Name = "cd-autorun-asked-of-scsicdrm"; File = "rdcumsnp.c"; Old = "&NtCdAlias, NULL"; New = '&NtCdAlias, L"Autorun"' },
    @{ Name = "cd-left-out-of-shared-wait"; File = "rdcumsnp.c"; Old = "    if (waiting && Work != 0) {`r`n        Work |="; New = "    if (waiting && Work == 0x80) {`r`n        Work |=" },
    @{ Name = "disk-class-for-cd"; File = "rdcumsnp.c"; Old = "    if (!NtScanReadyNow()) {`r`n        return FALSE;`r`n    }`r`n    if (NtDiskAlias.Loaded"; New = "    if (NtDiskAlias.Loaded" },
    @{ Name = "cd-in-disk-slot"; File = "rdcumssl.c"; Old = "return (BOOLEAN)(SlotNotDisk(c) && !(c->TypeFixed && c->Type != Want));"; New = "return (BOOLEAN)!(c->TypeFixed && c->Type != Want);" },
    @{ Name = "disk-in-cd-slot"; File = "rdcumssl.c"; Old = "return (BOOLEAN)!SlotNotDisk(c);"; New = "return TRUE;" },
    @{ Name = "cd-slot-shows-disk"; File = "rdcumssl.c"; Old = "Out[0] = (UCHAR)(SlotUnused(s) ? 0x7F : s->Type);"; New = "Out[0] = s->Type;" },
    @{ Name = "cd-refused-after-freeze"; File = "rdcumssl.c"; Old = "return (BOOLEAN)(SlotNotDisk(c) && !(c->TypeFixed"; New = "return (BOOLEAN)(SlotNotDisk(c) && !Frozen && !(c->TypeFixed" },
    @{ Name = "cd-slot-type-changed"; File = "rdcumssl.c"; Old = "return (BOOLEAN)(SlotNotDisk(c) && !(c->TypeFixed && c->Type != Want));"; New = "return SlotNotDisk(c);" },
    @{ Name = "unsplit-type-ignored"; File = "rdcumssl.c"; Old = "    if (!Frozen) {`r`n        return TRUE;`r`n    }`r`n    if (IsDiskType(Want)) {"; New = "    return TRUE;`r`n    if (IsDiskType(Want)) {" },
    @{ Name = "slots-not-split"; File = "rdcumsnp.c"; Old = "    UsbScsiSplitSlots();`r`n"; New = "" },
    @{ Name = "placeholder-unrecognized-partition"; File = "rdcumsnp.c"; Old = 'part.PartitionLength.QuadPart <= 0 || !NtLetterType(&part)'; New = 'part.PartitionLength.QuadPart <= 0' },
    @{ Name = "placeholder-new-medium-refresh"; File = "rdcumsnp.c"; Old = ('if (!NtSlotMedium(Slot, &current) || current != Gen) {' + "`r`n" + '            break;'); New = ('if (!NtSlotMedium(Slot, &current)) {' + "`r`n" + '            break;') },
    @{ Name = "placeholder-new-medium-letter"; File = "rdcumsnp.c"; Old = 'NtSlotMedium(Link->Slot, &gen) && gen == Link->MediaGen'; New = 'NtSlotMedium(Link->Slot, &gen)' },
    @{ Name = "placeholder-kept-with-ready-media"; File = "rdcumssl.c"; Old = ('        s->PhDeferred = (UCHAR)Ready;' + "`r`n" + '        s->Ph = 0;'); New = ('        s->PhDeferred = (UCHAR)Ready;' + "`r`n" + '        s->Ph |= 0;') },
    @{ Name = "placeholder-over-ready-slot"; File = "rdcumssl.c"; Old = 'Slots[i].Ph = (UCHAR)(!ready && !SlotNotDisk(&Slots[i]));'; New = 'Slots[i].Ph = (UCHAR)!SlotNotDisk(&Slots[i]);' },
    @{ Name = "placeholder-lost-on-empty-reader"; File = "rdcumssl.c"; Old = 'if (!Ready && IsDiskType(s->Type))'; New = 'if (!Ready && !IsDiskType(s->Type))' },
    @{ Name = "placeholder-reader-not-polled"; File = "rdcumssl.c"; Old = '&& !ui.MediumReady && (ms == 0'; New = '&& ui.MediumReady && (ms == 0' },
    @{ Name = "placeholder-reader-not-serviced"; File = "rdcumssl.c"; Old = ('if (!s->Present || s->Unit == NULL) {' + "`r`n" + '            continue;' + "`r`n" + '        }' + "`r`n" + '        SlPoll(s);'); New = ('if (!s->Present || s->Unit == NULL || (s->Ph && Frozen)) {' + "`r`n" + '            continue;' + "`r`n" + '        }' + "`r`n" + '        SlPoll(s);') },
    @{ Name = "placeholder-lost-on-early-pull"; File = "rdcumssl.c"; Old = "if (s->PhDeferred) {"; New = "if (s->PhDeferred == 2) {" },
    @{ Name = "placeholder-restored-after-real-scan"; File = "rdcumssl.c"; Old = 's->PhDeferred = 0;       /* the class'; New = 's->PhDeferred |= 0;      /* the class' },
    @{ Name = "placeholder-without-attention"; File = "rdcumssl.c"; Old = "s->MaybeMounted || s->PhAttention"; New = "s->MaybeMounted" },
    @{ Name = "placeholder-repeats-attention"; File = "rdcumssl.c"; Old = "s->PhAttention = 0;"; New = "s->PhAttention |= 0;" },
    @{ Name = "placeholder-keeps-geometry"; File = "rdcumsnp.c"; Old = 'if (placeholderSeen || NtScsidisk31) {'; New = 'if ((placeholderSeen && bytes == 0) || NtScsidisk31) {' },
    @{ Name = "nt31-geometry-refresh-omitted"; File = "rdcumsnp.c"; Old = 'if (placeholderSeen || NtScsidisk31) {'; New = 'if (placeholderSeen) {' },
    @{ Name = "nt31-geometry-failure-blocks-layout"; File = "rdcumsnp.c"; Old = 'if (placeholderSeen) {' + "`r`n" + '                return;'; New = 'if (placeholderSeen || NtScsidisk31) {' + "`r`n" + '                return;' },
    @{ Name = "placeholder-refreshes-scsidisk"; File = "rdcumsnp.c"; Old = 'placeholderSeen = RtlEqualUnicodeString(&File->DeviceObject->DriverObject->DriverName, &owner, TRUE);'; New = 'placeholderSeen = (BOOLEAN)(owner.Length != 0);' },
    @{ Name = "placeholder-short-geometry"; File = "rdcumsnp.c"; Old = " || bytes != sizeof(geometry)"; New = "" },
    @{ Name = "placeholder-geometry-after-pull"; File = "rdcumsnp.c"; Old = ('if (!NtSlotMedium(addr.TargetId, &current) || current != gen) {' + "`r`n" + '            return;'); New = ('if (NtSlotMedium(addr.TargetId, &current) && current != gen) {' + "`r`n" + '            return;') },
    @{ Name = "placeholder-refresh-after-pull"; File = "rdcumsnp.c"; Old = ('if (!NtSlotMedium(Slot, &current) || current != Gen) {' + "`r`n" + '            break;'); New = ('if (NtSlotMedium(Slot, &current) && current != Gen) {' + "`r`n" + '            break;') },
    @{ Name = "placeholder-refresh-type-ignored"; File = "rdcumsnp.c"; Old = " && entry->PartitionType == part.PartitionType"; New = "" },
    @{ Name = "placeholder-refresh-extra-opens"; File = "rdcumsnp.c"; Old = "                Missing--;"; New = "                Missing += 0;" },
    @{ Name = "placeholder-refresh-wrong-disk"; File = "rdcumsnp.c"; Old = "NtOpenPartition(N, n, &file, &device)"; New = "NtOpenPartition(Slot, n, &file, &device)" },
    @{ Name = "placeholder-refresh-gap-unlogged"; File = "rdcumsnp.c"; Old = "has unnumbered extents with no matching partition device"; New = "has no recognized partition" },
    @{ Name = "placeholder-layout-unrefreshed"; File = "rdcumsnp.c"; Old = "            if (missing != 0 && NtRefreshLetters"; New = "            if (missing == 0 && NtRefreshLetters" },
    @{ Name = "placeholder-refresh-start-ignored"; File = "rdcumsnp.c"; Old = "entry->StartingOffset.QuadPart == part.StartingOffset.QuadPart"; New = "entry->StartingOffset.QuadPart > 0" },
    @{ Name = "placeholder-refresh-length-ignored"; File = "rdcumsnp.c"; Old = "entry->PartitionLength.QuadPart == part.PartitionLength.QuadPart"; New = "entry->PartitionLength.QuadPart > 0" },
    @{ Name = "placeholder-refresh-number-ignored"; File = "rdcumsnp.c"; Old = ('if (!NT_SUCCESS(st) || bytes != sizeof(part) ||' + "`r`n" + '            (part.PartitionNumber != n && !(zeroNumber && part.PartitionNumber == 0)) ||'); New = ('(void)zeroNumber;' + "`r`n" + '        if (!NT_SUCCESS(st) || bytes != sizeof(part) ||') },
    @{ Name = "placeholder-refresh-owner-ignored"; File = "rdcumsnp.c"; Old = "if (file->DeviceObject->DriverObject != Owner)"; New = "if (Owner == NULL)" },
    @{ Name = "placeholder-refresh-short-reply"; File = "rdcumsnp.c"; Old = "bytes != sizeof(part)"; New = "bytes > sizeof(part)" },
    @{ Name = "cache-gone-logged-as-error"; File = "rdcumsnp.c"; Old = 'a.SrbStatus == SRB_STATUS_NO_DEVICE) ? RDCUCL_UT_INFO : RDCUCL_UT_ERR;'; New = 'a.SrbStatus == SRB_STATUS_NO_DEVICE) ? RDCUCL_UT_ERR : RDCUCL_UT_ERR;' },
    @{ Name = "cache-waits-at-dispatch"; File = "rdcumsnp.c"; Old = 'return QueueCacheSrb(Irp, srb, t);'; New = '{ KEVENT done; KeInitializeEvent(&done, NotificationEvent, TRUE); (void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL); } return QueueCacheSrb(Irp, srb, t);' },
    @{ Name = "rejects-write10"; File = "rdcumsnp.c"; Old = "    NoteClassDevice(t, Irp);"; New = "    if (srb->Cdb[0] == 0x2A) { ExFreePool(r); return CompleteSrb(Irp, srb, SRB_STATUS_BUSY, STATUS_DEVICE_BUSY); } NoteClassDevice(t, Irp);" },
    @{ Name = "rescan-at-boot"; File = "rdcumsnp.c"; Old = "start >= 1 && start <= 3"; New = "start <= 3" },
    @{ Name = "rescan-unreadable-start"; File = "rdcumsnp.c"; Old = "    return FALSE;`r`n`r`nnotHosted:"; New = "    return TRUE;`r`n`r`nnotHosted:" },
    @{ Name = "rescan-before-arrival"; File = "rdcumsnp.c"; Old = " ? NtScanReady : NtScanOff;"; New = " ? NtScanQueued : NtScanOff;" },
    @{ Name = "rescan-init-after-thread"; File = "rdcumsnp.c"; Old = "    NtScan = NtLateHost((PUNICODE_STRING)Path) ? NtScanReady : NtScanOff;`r`n    NtBegun = TRUE;`r`n    st = PsCreateSystemThread(&h, 0, NULL, NULL, NULL, NtThread, NULL);"; New = "    NtBegun = TRUE;`r`n    st = PsCreateSystemThread(&h, 0, NULL, NULL, NULL, NtThread, NULL);`r`n    NtScan = NtLateHost((PUNICODE_STRING)Path) ? NtScanReady : NtScanOff;" },
    @{ Name = "rescan-never-started"; File = "rdcumsnp.c"; Old = "queued = (BOOLEAN)(NtScan == NtScanQueued);"; New = "queued = FALSE;" },
    @{ Name = "rescan-duplicate-thread"; File = "rdcumsnp.c"; Old = "queued = (BOOLEAN)(NtScan == NtScanQueued);"; New = "queued = (BOOLEAN)(NtScan == NtScanQueued || NtScan == NtScanRunning);" },
    @{ Name = "rescan-later-arrival-ignored"; File = "rdcumsnp.c"; Old = "        NtScan = NtScanReady;"; New = "        NtScan = NtScanOff;" },
    @{ Name = "rescan-unbounded-followups"; File = "rdcumsnp.c"; Old = "if (NtScan == NtScanRunningAgain)"; New = "if (NtScan == NtScanRunningAgain || NtScan == NtScanRunning)" },
    @{ Name = "rescan-no-media-retry"; File = "rdcumsnp.c"; Old = "        NtQueueRescan(NtScanDisk);"; New = "" },
    @{ Name = "rescan-loses-in-flight-change"; File = "rdcumsnp.c"; Old = "NtScan = NtScanRunningAgain;"; New = "NtScan = NtScanRunning;" },
    @{ Name = "rescan-invalid-start-unlogged"; File = "rdcumsnp.c"; Old = "host Start is not a DWORD (type"; New = "cannot read the host start type (type" },
    @{ Name = "rescan-overflow-start-unlogged"; File = "rdcumsnp.c"; Old = "if (st == STATUS_BUFFER_OVERFLOW)"; New = "if (st == STATUS_BUFFER_TOO_SMALL)" },
    @{ Name = "rescan-short-start-allowed"; File = "rdcumsnp.c"; Old = "value->Type != REG_DWORD || value->DataLength != sizeof(start)"; New = "value->Type != REG_DWORD" },
    @{ Name = "rescan-owner-unlogged"; File = "rdcumsnp.c"; Old = 'name[0] ? name : "(unnamed)"'; New = '"(unnamed)"' },
    @{ Name = "rescan-empty-owner-unlogged"; File = "rdcumsnp.c"; Old = 'name[0] ? name : "(unnamed)"'; New = 'name' },
    @{ Name = "rescan-repeats-errors"; File = "rdcumsnp.c"; Old = "if (NtScanErrors & Error)"; New = "if (NtScanErrors & Error & 0)" },
    @{ Name = "rescan-repeats-owner"; File = "rdcumsnp.c"; Old = "NtSkipLogged[n] = TRUE;"; New = "NtSkipLogged[n] = FALSE;" },
    @{ Name = "rescan-thread-failure-spent"; File = "rdcumsnp.c"; Old = "        NtFinishRescan();`r`n        return;"; New = "        NtScan = NtScanOff;`r`n        return;" },
    @{ Name = "rescan-thread-not-terminated"; File = "rdcumsnp.c"; Old = "    (void)PsTerminateSystemThread(STATUS_SUCCESS);"; New = "" },
    @{ Name = "rescan-unbounded-lookup"; File = "rdcumsnp.c"; Old = "#define NT_DISKS_MAX    64"; New = "#define NT_DISKS_MAX    65" },
    @{ Name = "rescan-only-first-disk"; File = "rdcumsnp.c"; Old = "n < NT_DISKS_MAX; n++) {`r`n        st = NtOpenPartition(n, 0, &probe, &other);"; New = "n < 1; n++) {`r`n        st = NtOpenPartition(n, 0, &probe, &other);" },
    @{ Name = "rescan-any-disk-owner"; File = "rdcumsnp.c"; Old = "file == NULL && classDisk"; New = "file == NULL" },
    @{ Name = "rescan-no-scsidisk"; File = "rdcumsnp.c"; Old = "RtlEqualUnicodeString(Owner, &scsidisk, TRUE)"; New = "RtlEqualUnicodeString(Owner, &disk, TRUE)" },
    @{ Name = "rescan-checks-top-owner"; File = "rdcumsnp.c"; Old = "&probe->DeviceObject->DriverObject->DriverName"; New = "&other->DriverObject->DriverName" },
    @{ Name = "rescan-surplus-reference-kept"; File = "rdcumsnp.c"; Old = "                ObDereferenceObject(probe);"; New = "                (void)probe;" },
    @{ Name = "rescan-no-disk-unlogged"; File = "rdcumsnp.c"; Old = "rdcumsnp: no SCSI class disk to rescan"; New = "rdcumsnp: no disks" },
    @{ Name = "rescan-wrong-ioctl"; File = "rdcumsnp.c"; Old = "NtDiskControl(file, disk, IOCTL_DISK_FIND_NEW_DEVICES,"; New = "NtDiskControl(file, disk, IOCTL_SCSI_RESCAN_BUS," },
    @{ Name = "rescan-no-file-object"; File = "rdcumsnp.c"; Old = "    IoGetNextIrpStackLocation(irp)->FileObject = File;"; New = "    (void)File;" },
    @{ Name = "rescan-no-wait"; File = "rdcumsnp.c"; Old = "(void)KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);"; New = "(void)done;" },
    @{ Name = "rescan-status-ignored"; File = "rdcumsnp.c"; Old = "        st = ios.Status;"; New = "        st = STATUS_SUCCESS;" },
    @{ Name = "rescan-ignores-unready-slot"; File = "rdcumsnp.c"; Old = "if (slot.Present && slot.DevIndex != 0xFF && slot.DeviceType == Type)"; New = "if (slot.DevIndex != 0xFF && slot.DeviceType == Type)" },
    @{ Name = "rescan-ignores-removal-before-open"; File = "rdcumsnp.c"; Old = "    if (!NtScanReadyNow() && !NtCdReadyNow()) {"; New = "    if (!NtScanReadyNow() && !NtCdReadyNow() && Work == 0x80) {" },
    @{ Name = "rescan-ignores-removal-during-open"; File = "rdcumsnp.c"; Old = "    if (!NtScanReadyNow()) {`r`n        ObDereferenceObject(file);"; New = "    if (!NtScanReadyNow() && file == NULL) {`r`n        ObDereferenceObject(file);" },
    @{ Name = "rescan-with-slot-gate"; File = "rdcumsnp.c"; Old = "    st = IoCallDriver(Disk, irp);"; New = "    NtGateTake(NULL);`r`n    st = IoCallDriver(Disk, irp);`r`n    NtGateGive();" },
    @{ Name = "rescan-with-spin-lock"; File = "rdcumsnp.c"; Old = "    st = IoCallDriver(Disk, irp);"; New = "    {`r`n        KIRQL irql;`r`n        KeAcquireSpinLock(&ClaimLock, &irql);`r`n        st = IoCallDriver(Disk, irp);`r`n        KeReleaseSpinLock(&ClaimLock, irql);`r`n    }" },
    @{ Name = "rescan-file-released-before-completion"; File = "rdcumsnp.c"; Old = "    st = IoCallDriver(Disk, irp);"; New = "    ObDereferenceObject(File);`r`n    st = IoCallDriver(Disk, irp);" },
    @{ Name = "rescan-new-disk-unchecked"; File = "rdcumsnp.c"; Old = "classDisk && Vacant[n] && After != NULL"; New = "classDisk && After != NULL" },
    @{ Name = "class-start-missing-unlogged"; File = "rdcumsnp.c"; Old = "service Start unavailable"; New = "service unavailable" },
    @{ Name = "class-start-disabled-unchecked"; File = "rdcumsnp.c"; Old = "if (start == 4)"; New = "if (start == 5)" },
    @{ Name = "class-type-unchecked"; File = "rdcumsnp.c"; Old = "(type != 1 || start > 3)"; New = "(start > 3)" },
    @{ Name = "class-351-wrong-service"; File = "rdcumsnp.c"; Old = "service = &NtScsidiskService;"; New = "service = &NtDiskService;" },
    @{ Name = "class-load-under-gate"; File = "rdcumsnp.c"; Old = "    st = ZwLoadDriver(&key);`r`n    RdcuClUtLog"; New = "    NtGateTake(NULL);`r`n    st = ZwLoadDriver(&key);`r`n    NtGateGive();`r`n    RdcuClUtLog" },
    @{ Name = "class-ignore-success"; File = "rdcumsnp.c"; Old = "st == STATUS_SUCCESS || st == STATUS_IMAGE_ALREADY_LOADED"; New = "st == STATUS_IMAGE_ALREADY_LOADED" },
    @{ Name = "class-ignore-already-loaded"; File = "rdcumsnp.c"; Old = "st == STATUS_SUCCESS || st == STATUS_IMAGE_ALREADY_LOADED"; New = "st == STATUS_SUCCESS" },
    @{ Name = "class-ignore-load-failure"; File = "rdcumsnp.c"; Old = "st == STATUS_SUCCESS || st == STATUS_IMAGE_ALREADY_LOADED"; New = "st == STATUS_SUCCESS || st != STATUS_SUCCESS" },
    @{ Name = "class-recheck-disabled"; File = "rdcumsnp.c"; Old = ('file = NtFindClassDisk(&disk, vacant, "disk class load");' + "`r`n" + '        if (file == NULL && st == STATUS_IMAGE_ALREADY_LOADED) {'); New = ('file = NULL;' + "`r`n" + '        if (file == NULL && st == STATUS_IMAGE_ALREADY_LOADED) {') },
    @{ Name = "class-missing-after-load-unlogged"; File = "rdcumsnp.c"; Old = "no SCSI class disk after disk class load"; New = "no class disk" },
    @{ Name = "class-load-retried-on-media"; File = "rdcumsnp.c"; Old = "if (!(Work & NtScanLoad))"; New = "if (Work == 0)" },
    @{ Name = "class-load-unbounded"; File = "rdcumsnp.c"; Old = "        work = NtScanWork;"; New = "        work = NtScanWork | NtScanLoad;" },
    @{ Name = "class-40-wrong-service"; File = "rdcumsnp.c"; Old = "service = &NtDiskService;"; New = "service = &NtScsidiskService;" },
    @{ Name = "class-version-read-status-ignored"; File = "rdcumsnp.c"; Old = 'L"CurrentVersion", value, sizeof(buf), &openStatus);'; New = 'L"CurrentVersion", value, sizeof(buf), &openStatus); if (st == STATUS_OBJECT_NAME_NOT_FOUND) st = STATUS_INVALID_PARAMETER;' },
    @{ Name = "class-hive-no-slow-cadence"; File = "rdcumsnp.c"; Old = "if (!NtHiveWaitSlow && now - NtHiveWaitStart >= NT_HIVE_WAIT_MS)"; New = "if (!NtHiveWaitSlow && now - NtHiveWaitStart >= NT_HIVE_WAIT_MS && !NtHiveWait)" },
    @{ Name = "class-hive-clears-on-missing"; File = "rdcumsnp.c"; Old = "NT_HIVE_SLOW_RETRY_MS : NT_HIVE_RETRY_MS);`r`n    NtGateGive();"; New = "NT_HIVE_SLOW_RETRY_MS : NT_HIVE_RETRY_MS);`r`n    NtHiveWait = FALSE;`r`n    NtGateGive();" },
    @{ Name = "class-hive-wait-kept-after-disk-found"; File = "rdcumsnp.c"; Old = "} else if (waiting && Work != 0) {"; New = "} else if (waiting && Work != 0 && !NtScanReadyNow()) {" },
    @{ Name = "class-version-skipped-with-existing-disk"; File = "rdcumsnp.c"; Old = 'file != NULL && !NtVersionKnown'; New = 'file == NULL && !NtVersionKnown' },
    @{ Name = "class-version-reread-with-existing-disk"; File = "rdcumsnp.c"; Old = 'file != NULL && !NtVersionKnown'; New = 'file != NULL' },
    @{ Name = "class-hive-wait-ended-with-existing-disk"; File = "rdcumsnp.c"; Old = "    if (hiveMissing) {`r`n        return TRUE;"; New = "    if (hiveMissing) {`r`n        return FALSE;" },
    @{ Name = "class-hive-letter-pass-runs-early"; File = "rdcumsnp.c"; Old = "    if (hiveMissing) {`r`n        return TRUE;`r`n    }"; New = "" },
    @{ Name = "class-hive-any-read-failure"; File = "rdcumsnp.c"; Old = "openStatus == STATUS_OBJECT_NAME_NOT_FOUND ||`r`n                             openStatus == STATUS_OBJECT_PATH_NOT_FOUND"; New = "!NT_SUCCESS(st)" },
    @{ Name = "class-version-type-ignored"; File = "rdcumsnp.c"; Old = "value->Type != REG_SZ || "; New = "" },
    @{ Name = "class-version-odd-size-accepted"; File = "rdcumsnp.c"; Old = ("value->DataLength % sizeof(WCHAR) != 0) {" + "`r`n" + "        if (NtFirstScanError"); New = ("value->DataLength % sizeof(WCHAR) > 1) {" + "`r`n" + "        if (NtFirstScanError") },
    @{ Name = "class-version-unsupported-unlogged"; File = "rdcumsnp.c"; Old = "unsupported NT version for disk class load"; New = "unexpected NT version" },
    @{ Name = "class-version-errors-repeated"; File = "rdcumsnp.c"; Old = "NtFirstScanError(NtScanVersionRead)"; New = "NtFirstScanError(0)" },
    @{ Name = "class-native-short-header"; File = "rdcumsnp.c"; Old = "got < FIELD_OFFSET(KEY_VALUE_PARTIAL_INFORMATION, Data) ||"; New = "got == 0 ||" },
    @{ Name = "class-native-past-buffer"; File = "rdcumsnp.c"; Old = "got > Size || Data->DataLength"; New = "Data->DataLength" },
    @{ Name = "class-native-short-data"; File = "rdcumsnp.c"; Old = "Data->DataLength > got -"; New = "Data->DataLength / 2 > got -" },
    @{ Name = "class-already-loaded-gap-unlogged"; File = "rdcumsnp.c"; Old = "disk class image already loaded without a SCSI class disk"; New = "no SCSI class disk after disk class load" },
    @{ Name = "letter-address-failure-ignored"; File = "rdcumsnp.c"; Old = "valid = NT_SUCCESS(st) && bytes"; New = "valid = bytes" },
    @{ Name = "letter-address-size-unchecked"; File = "rdcumsnp.c"; Old = "valid = NT_SUCCESS(st) && bytes == sizeof(addr)"; New = "valid = NT_SUCCESS(st)" },
    @{ Name = "letter-address-length-unchecked"; File = "rdcumsnp.c"; Old = "addr.Length == sizeof(addr);"; New = "addr.Length != 0;" },
    @{ Name = "letter-address-path-unchecked"; File = "rdcumsnp.c"; Old = "addr.PathId != 0 || "; New = "" },
    @{ Name = "letter-address-lun-unchecked"; File = "rdcumsnp.c"; Old = "addr.Lun != 0 ||"; New = "addr.Lun == 255 ||" },
    @{ Name = "letter-address-absent-target-unlogged"; File = "rdcumsnp.c"; Old = "addr.TargetId >= UsbScsiSlotCount"; New = "(addr.TargetId >= UsbScsiSlotCount && addr.TargetId == 0)" },
    @{ Name = "letter-address-unlogged"; File = "rdcumsnp.c"; Old = "SCSI address rejected"; New = "address request failed" },
    @{ Name = "letter-address-target-ignored"; File = "rdcumsnp.c"; Old = "NtSlotState(addr.TargetId, &gen, &placeholderSeen)"; New = "NtSlotState(0, &gen, &placeholderSeen)" },
    @{ Name = "letter-tracks-slot-zero"; File = "rdcumsnp.c"; Old = "    record.Slot = Slot;`r`n    record.MediaGen = Gen;"; New = "    record.Slot = Slot * 0;`r`n    record.MediaGen = Gen;" },
    @{ Name = "letter-layout-header-unchecked"; File = "rdcumsnp.c"; Old = "bytes >= header && "; New = "" },
    @{ Name = "letter-layout-buffer-unchecked"; File = "rdcumsnp.c"; Old = "bytes <= NT_LAYOUT_SIZE &&"; New = "" },
    @{ Name = "letter-layout-no-memory-unlogged"; File = "rdcumsnp.c"; Old = "rdcumsnp: cannot allocate Harddisk%u partition layout"; New = "rdcumsnp: layout allocation failed" },
    @{ Name = "letter-partition-number-zero"; File = "rdcumsnp.c"; Old = "else if (part->PartitionNumber != 0 && part->PartitionNumber <= layout->PartitionCount)"; New = "else if (part->PartitionNumber <= layout->PartitionCount)" },
    @{ Name = "letter-partition-linked-twice"; File = "rdcumsnp.c"; Old = "NtLetters[i].Part == Part &&`r`n            NtLetters[i].Disk == Disk"; New = "NtLetters[i].Part == Part &&`r`n            NtLetters[i].Disk != Disk" },
    @{ Name = "letter-ignores-new-medium"; File = "rdcumsnp.c"; Old = "return (BOOLEAN)(NtSlotMedium(Link->Slot, &gen) && gen == Link->MediaGen);"; New = "return (BOOLEAN)(NtSlotMedium(Link->Slot, &gen) && (gen == Link->MediaGen || Link->Object != NULL));" },
    @{ Name = "letter-skips-early-cleanup"; File = "rdcumsnp.c"; Old = "    NtCleanLetters();`r`n    NtRescan("; New = "    NtRescan(" },
    @{ Name = "letter-skips-late-cleanup"; File = "rdcumsnp.c"; Old = "    NtCleanLetters();`r`n    NtFinishRescan();"; New = "    NtFinishRescan();" },
    @{ Name = "letter-create-error-ignored"; File = "rdcumsnp.c"; Old = "if (st != STATUS_SUCCESS) {`r`n            RdcuClUtLog(RDCUCL_UT_ERR, `"rdcumsnp: cannot create DOS letter"; New = "if (st == STATUS_INVALID_PARAMETER) {`r`n            RdcuClUtLog(RDCUCL_UT_ERR, `"rdcumsnp: cannot create DOS letter" },
    @{ Name = "letter-delete-error-forgotten"; File = "rdcumsnp.c"; Old = "if (NT_SUCCESS(st)) {`r`n                    if (link->Cd) {"; New = "if (NT_SUCCESS(st) || st == STATUS_IO_DEVICE_ERROR) {`r`n                    if (link->Cd) {" },
    @{ Name = "class-empty-version-accepted"; File = "rdcumsnp.c"; Old = "value->DataLength < sizeof(WCHAR) ||"; New = "value->DataLength == 1 ||" },
    @{ Name = "letter-same-port-info"; File = "rdcumsnp.c"; Old = 'valid && addr.PortNumber != NtPortNumber ? RDCUCL_UT_INFO : RDCUCL_UT_ERR'; New = 'RDCUCL_UT_INFO' },
    @{ Name = "letter-foreign-port-error"; File = "rdcumsnp.c"; Old = "valid && addr.PortNumber != NtPortNumber ? RDCUCL_UT_INFO : RDCUCL_UT_ERR"; New = "RDCUCL_UT_ERR" },
    @{ Name = "letter-whole-offset-unchecked"; File = "rdcumsnp.c"; Old = " && first->StartingOffset.QuadPart == 0"; New = "" },
    @{ Name = "letter-whole-zero-length"; File = "rdcumsnp.c"; Old = "first->PartitionLength.QuadPart > 0"; New = "first->PartitionLength.QuadPart >= 0" },
    @{ Name = "letter-whole-negative-length"; File = "rdcumsnp.c"; Old = "first->PartitionLength.QuadPart > 0"; New = "first->PartitionLength.QuadPart != 0" },
    @{ Name = "letter-whole-hidden-unchecked"; File = "rdcumsnp.c"; Old = " && first->HiddenSectors == 0"; New = "" },
    @{ Name = "letter-whole-boot-unchecked"; File = "rdcumsnp.c"; Old = " && !first->BootIndicator"; New = "" },
    @{ Name = "letter-whole-count-unchecked"; File = "rdcumsnp.c"; Old = "layout->PartitionCount == 1 && first->StartingOffset"; New = "first->StartingOffset" },
    @{ Name = "letter-no-huge-whole-disk"; File = "rdcumsnp.c"; Old = "first->PartitionType == PARTITION_HUGE"; New = "first->PartitionType == PARTITION_FAT_12" },
    @{ Name = "letter-no-fat12-partition"; File = "rdcumsnp.c"; Old = "Part->PartitionType == PARTITION_FAT_12 || "; New = "" },
    @{ Name = "letter-no-fat-whole-disk"; File = "rdcumsnp.c"; Old = "first->PartitionType == PARTITION_FAT_16"; New = "first->PartitionType == PARTITION_FAT_12" },
    @{ Name = "letter-no-whole-disk"; File = "rdcumsnp.c"; Old = "NtLinkPartition(N, 0, addr.TargetId, gen, File->DeviceObject->DriverObject);"; New = "NtLinkPartition(N, 1, addr.TargetId, gen, File->DeviceObject->DriverObject);" },
    @{ Name = "letter-on-foreign-port"; File = "rdcumsnp.c"; Old = "addr.PortNumber != NtPortNumber || "; New = "" },
    @{ Name = "letter-short-layout"; File = "rdcumsnp.c"; Old = "layout->PartitionCount <= (bytes - header) / sizeof(PARTITION_INFORMATION)"; New = "layout->PartitionCount <= 128" },
    @{ Name = "letter-ignores-recognized"; File = "rdcumsnp.c"; Old = "Part->RecognizedPartition &&"; New = "" },
    @{ Name = "letter-assigns-container"; File = "rdcumsnp.c"; Old = "Part->PartitionType == PARTITION_HUGE || Part->PartitionType == PARTITION_IFS"; New = "Part->PartitionType == 0x05 || Part->PartitionType == PARTITION_IFS" },
    @{ Name = "letter-stops-before-z"; File = "rdcumsnp.c"; Old = "#define NT_LETTERS      24"; New = "#define NT_LETTERS      23" },
    @{ Name = "letter-ignores-collision"; File = "rdcumsnp.c"; Old = "st = NtLinkRoutines.Create(&handle, DELETE, &attrs, Target);`r`n        if (st == STATUS_OBJECT_NAME_COLLISION)"; New = "st = NtLinkRoutines.Create(&handle, DELETE, &attrs, Target);`r`n        if (st == STATUS_OBJECT_NAME_NOT_FOUND)" },
    @{ Name = "letter-after-pull"; File = "rdcumsnp.c"; Old = "    if (!NtLetterLive(&record)) {"; New = "    if (NtLetterLive(&record) && record.Slot == 0xFF) {" },
    @{ Name = "cd-letter-after-late-pull"; File = "rdcumsnp.c"; Old = "        if (!NtLetterLive(Record)) {`r`n            return NT_LETTER_STALE;`r`n        }`r`n"; New = "" },
    @{ Name = "letter-removal-not-queued"; File = "rdcumsnp.c"; Old = "    NtQueueRescan(0);"; New = "" },
    @{ Name = "letter-replacement-deleted"; File = "rdcumsnp.c"; Old = 'if (object != link->Object)'; New = 'if (object == NULL)' },
    @{ Name = "letter-dangling-target-forgotten"; File = "rdcumsnp.c"; Old = 'st = NtLinkRoutines.Open(&handle, DELETE, &attrs);'; New = 'st = NtLinkRoutines.Open(&handle, DELETE, &attrs); if (NT_SUCCESS(st)) { PFILE_OBJECT file; PDEVICE_OBJECT device; NTSTATUS target = IoGetDeviceObjectPointer(&name, FILE_READ_ATTRIBUTES, &file, &device); if (NT_SUCCESS(target)) { ObDereferenceObject(file); } else { (void)ZwClose(handle); st = target; } }' },
    @{ Name = "letter-reused-target-forgotten"; File = "rdcumsnp.c"; Old = 'ObDereferenceObject(object); /* The handle keeps it alive. */'; New = 'ObDereferenceObject(object); { PFILE_OBJECT file; PDEVICE_OBJECT device; if (NT_SUCCESS(IoGetDeviceObjectPointer(&name, FILE_READ_ATTRIBUTES, &file, &device))) { if (file->DeviceObject->Flags & DO_VERIFY_VOLUME) object = NULL; ObDereferenceObject(file); } }' },
    @{ Name = "letter-reassignment-unlogged"; File = "rdcumsnp.c"; Old = "if (object != link->Object) {`r`n                    RdcuClUtLog(RDCUCL_UT_INFO, `"rdcumsnp: DOS letter %c: reassigned, left in place"; New = "if (object != link->Object) {`r`n                    RdcuClUtLog(RDCUCL_UT_INFO, `"rdcumsnp: DOS letter %c: verification changed" },
    @{ Name = "letter-absent-reported-as-error"; File = "rdcumsnp.c"; Old = "if (st == STATUS_OBJECT_NAME_NOT_FOUND || st == STATUS_OBJECT_PATH_NOT_FOUND) {`r`n            NtForgetLetter(link);"; New = "if (st == STATUS_NO_SUCH_DEVICE) {`r`n            NtForgetLetter(link);" },
    @{ Name = "letter-lookup-error-forgotten"; File = "rdcumsnp.c"; Old = "        RdcuClUtLog(RDCUCL_UT_ERR, `"rdcumsnp: cannot verify DOS letter"; New = "        NtForgetLetter(link);`r`n        RdcuClUtLog(RDCUCL_UT_ERR, `"rdcumsnp: cannot verify DOS letter" },
    @{ Name = "letter-removal-leaks"; File = "rdcumsnp.c"; Old = "                st = NtLinkRoutines.MakeTemporary(handle);"; New = "                st = STATUS_SUCCESS;" },
    @{ Name = "letter-delete-by-name"; File = "rdcumsnp.c"; Old = "                st = NtLinkRoutines.MakeTemporary(handle);"; New = "                st = IoDeleteSymbolicLink(&name);" },
    @{ Name = "letter-rollback-failure-unlogged"; File = "rdcumsnp.c"; Old = "if (!NT_SUCCESS(rollback))"; New = "if (!NT_SUCCESS(rollback) && rollback == STATUS_SUCCESS)" },
    @{ Name = "letter-discovery-never-retries"; File = "rdcumsnp.c"; Old = "if ((work & (NtScanDisk | NtScanCd)) && NtLinkRoutines.Create == NULL &&"; New = "if ((work & (NtScanDisk | NtScanCd)) && NtLinkRoutines.Create == NULL && !NtLinkDiscoveryLogged &&" },
    @{ Name = "letter-type-replacement-retained"; File = "rdcumsnp.c"; Old = 'if (st == STATUS_OBJECT_TYPE_MISMATCH) {'; New = 'if (st == STATUS_OBJECT_TYPE_MISMATCH && st == STATUS_SUCCESS) {' },
    @{ Name = "uas-caps-legacy"; File = "rdcumsnp.c"; Old = "caps->MaximumTransferLength = bytes;"; New = "caps->MaximumTransferLength = 0x100000;" },
    @{ Name = "uas-caps-pages"; File = "rdcumsnp.c"; Old = "caps->MaximumPhysicalPages = bytes / PAGE_SIZE + 1;"; New = "caps->MaximumPhysicalPages = bytes / PAGE_SIZE;" },
    @{ Name = "uas-wrapper-missing"; File = "rdcumsnp.c"; Old = "        return &NtUasClass;"; New = "        return Base;" },
    @{ Name = "uas-attach-storage"; File = "rdcumsnp.c"; Old = "return NtAttachOf(&RdcuMsUwClass, host, dev, ifn, inst);"; New = "return NtAttachOf(&RdcuMsClass, host, dev, ifn, inst);" },
    @{ Name = "uas-work-storage"; File = "rdcumsnp.c"; Old = "return NtWorkOf(&RdcuMsUwClass, inst, notBefore);"; New = "return NtWorkOf(&RdcuMsClass, inst, notBefore);" },
    @{ Name = "reader-attach-storage"; File = "rdcumsnp.c"; Old = "return NtAttachOf(&RdcuRtsxClass, host, dev, interface_number, inst);"; New = "return NtAttachOf(&RdcuMsClass, host, dev, interface_number, inst);" },
    @{ Name = "reader-detach-storage"; File = "rdcumsnp.c"; Old = "NtDetachOf(&RdcuRtsxClass, inst);"; New = "NtDetachOf(&RdcuMsClass, inst);" },
    @{ Name = "reader-work-storage"; File = "rdcumsnp.c"; Old = "return NtWorkOf(&RdcuRtsxClass, inst, not_before);"; New = "return NtWorkOf(&RdcuMsClass, inst, not_before);" },
    @{ Name = "reader-class-unfilled"; File = "rdcumsnp.c"; Old = "    NtRtsxClass = RdcuRtsxClass;`r`n    NtRtsxClass.Attach = NtAttachRtsx;`r`n    NtRtsxClass.Detach = NtDetachRtsx;`r`n    NtRtsxClass.Work = NtWorkRtsx;"; New = "    (void)NtAttachRtsx;`r`n    (void)NtDetachRtsx;`r`n    (void)NtWorkRtsx;" },
    @{ Name = "class-always-storage"; File = "rdcumsnp.c"; Old = "    if (Base == &RdcuMsClass) {"; New = "    if (Base != NULL) {" },
    @{ Name = "reader-class-storage"; File = "rdcumsnp.c"; Old = "        return &NtRtsxClass;"; New = "        return &NtClass;" },
    @{ Name = "carry-always-direct"; File = "rdcumsnp.c"; Old = "    if (r == NtRunner) {`r`n        NtDo(c);"; New = "    if (r != NULL) {`r`n        NtDo(c);" },
    @{ Name = "carry-no-wake"; File = "rdcumsnp.c"; Old = "    RdcuClWakeWork(r->Host);`r`n"; New = "" },
    @{ Name = "work-no-serve"; File = "rdcumsnp.c"; Old = "    if (given) {`r`n        NtServe(r);"; New = "    if (given) {`r`n        (void)NtServe;" },
    @{ Name = "work-not-held"; File = "rdcumsnp.c"; Old = "    r->Held = TRUE;`r`n    next = Base->Work(inst, not_before);"; New = "    next = Base->Work(inst, not_before);" },
    @{ Name = "work-not-again"; File = "rdcumsnp.c"; Old = "        *not_before = RdcuClClockMs();`r`n        return RDCUCL_WORK_PASS_DONE;"; New = "        *not_before = RdcuClClockMs();`r`n        return RDCUCL_WORK_IDLE;" },
    @{ Name = "attach-runner-unset"; File = "rdcumsnp.c"; Old = "    NtGateTake(NULL);`r`n    NtRunner = r;`r`n    r->Held = TRUE;"; New = "    NtGateTake(NULL);`r`n    r->Held = TRUE;" },
    @{ Name = "attach-no-end"; File = "rdcumsnp.c"; Old = "    RdcuMsSlAttachEnd();`r`n"; New = "" },
    @{ Name = "detach-no-end"; File = "rdcumsnp.c"; Old = "    RdcuMsSlDetachEnd();`r`n"; New = "" },
    @{ Name = "detach-record-kept"; File = "rdcumsnp.c"; Old = "    KeReleaseSpinLock(&NtRecLock, irql);`r`n    ExFreePool(r);`r`n}"; New = "    KeReleaseSpinLock(&NtRecLock, irql);`r`n}" },
    @{ Name = "attach-failed-record-kept"; File = "rdcumsnp.c"; Old = "    if (s != RDCUCL_OK) {`r`n        ExFreePool(r);`r`n    }"; New = "" },
    @{ Name = "storage-register-target-zero"; File = "rdcumsnp.c"; Old = "NtPort, 0, (UCHAR)slot, 0, Publish"; New = "NtPort, 0, 0, 0, Publish" },
    @{ Name = "storage-withdraw-publishes"; File = "rdcumsnp.c"; Old = "    NtPublishSlot(Fe, Unit, FALSE);"; New = "    NtPublishSlot(Fe, Unit, TRUE);" },
    @{ Name = "inquiry-no-freeze"; File = "rdcumsnp.c"; Old = "    UsbScsiFreeze();`r`n"; New = "" },
    @{ Name = "inquiry-any-irql"; File = "rdcumsnp.c"; Old = "    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {`r`n        return STATUS_INVALID_DEVICE_REQUEST;`r`n    }`r`n    NtGateTake(NULL);"; New = "    NtGateTake(NULL);" },
    @{ Name = "inquiry-claimed"; File = "rdcumsnp.c"; Old = "        d->DeviceClaimed = claimed[i];"; New = "        d->DeviceClaimed = FALSE;" },
    @{ Name = "inquiry-next"; File = "rdcumsnp.c"; Old = "first + (i + 1) * entry : 0;"; New = "first + (i + 1) * entry : first;" },
    @{ Name = "port-first-name"; File = "rdcumsnp.c"; Old = "n < NT_PORTS_MAX && st == STATUS_OBJECT_NAME_COLLISION"; New = "n < 1 && st == STATUS_OBJECT_NAME_COLLISION" },
    @{ Name = "port-initializing"; File = "rdcumsnp.c"; Old = "    NtPort->Flags &= ~DO_DEVICE_INITIALIZING;`r`n"; New = "" },
    @{ Name = "port-buffered"; File = "rdcumsnp.c"; Old = "    NtPort->Flags |= DO_DIRECT_IO;`r`n"; New = "" },
    @{ Name = "link-colon"; File = "rdcumsnp.c"; Old = "    NtLink[len++] = L':';`r`n"; New = "" },
    @{ Name = "thread-failure-port-kept"; File = "rdcumsnp.c"; Old = "        IoDeleteDevice(NtPort);`r`n        NtPort = NULL;`r`n        return st;"; New = "        NtPort = NULL;`r`n        return st;" },
    @{ Name = "thread-failure-link-kept"; File = "rdcumsnp.c"; Old = "            (void)IoDeleteSymbolicLink(&NtLinkName);"; New = "            ;" },
    @{ Name = "srb-target-past"; File = "rdcumsnp.c"; Old = "t >= UsbScsiSlotCount || srb->Lun != 0"; New = "t > UsbScsiSlotCount || srb->Lun != 0" },
    @{ Name = "srb-lun"; File = "rdcumsnp.c"; Old = " || srb->Lun != 0) {"; New = ") {" },
    @{ Name = "claim-not-busy"; File = "rdcumsnp.c"; Old = "busy = (BOOLEAN)(Claimed[t] && srb->Function == SRB_FUNCTION_CLAIM_DEVICE);"; New = "busy = (BOOLEAN)(Claimed[t] && srb->Function == 0x77);" },
    @{ Name = "claim-no-device"; File = "rdcumsnp.c"; Old = "        srb->DataBuffer = Dev;`r`n"; New = "        (void)Dev;`r`n" },
    @{ Name = "release-kept"; File = "rdcumsnp.c"; Old = "        Claimed[t] = FALSE;`r`n"; New = "" },
    @{ Name = "flush-refused"; File = "rdcumsnp.c"; Old = "    case SRB_FUNCTION_FLUSH:`r`n"; New = "" },
    @{ Name = "plan-ignored"; File = "rdcumsnp.c"; Old = "    if (plan != RDCUMS_FS_GO) {"; New = "    if (plan == 0x7777) {" },
    @{ Name = "data-past-mdl"; File = "rdcumsnp.c"; Old = " || Srb->DataTransferLength > MmGetMdlByteCount(mdl) - ofs"; New = "" },
    @{ Name = "data-nomem-as-bad"; File = "rdcumsnp.c"; Old = "            return NT_DATA_NOMEM;"; New = "            return NT_DATA_BAD;" },
    @{ Name = "sense-length-kept"; File = "rdcumsnp.c"; Old = "    srb->SenseInfoBufferLength = a.SenseInfoBufferLength;`r`n"; New = "" },
    @{ Name = "sense-not-copied"; File = "rdcumsnp.c"; Old = "        RdcuClUtCopy(srb->SenseInfoBuffer, Req->Sense, a.SenseCopy);"; New = "        ;" },
    @{ Name = "information-zero"; File = "rdcumsnp.c"; Old = "(r->Plan.Direction != RDCUMS_FS_DIR_NONE) ? a.DataTransferLength : 0;"; New = "0;" },
    @{ Name = "pending-unmarked"; File = "rdcumsnp.c"; Old = "    IoMarkIrpPending(Irp);`r`n"; New = "" },
    @{ Name = "gone-as-error"; File = "rdcumsnp.c"; Old = "    case SRB_STATUS_SELECTION_TIMEOUT:`r`n    case SRB_STATUS_NO_DEVICE:`r`n        return STATUS_DEVICE_DOES_NOT_EXIST;`r`n"; New = "" },
    @{ Name = "range-by-sum"; File = "rdcumsnp.c"; Old = "    return (BOOLEAN)(Off <= Size && Len <= Size - Off);"; New = "    return (BOOLEAN)(Off + Len <= Size);" },
    @{ Name = "data-in-header"; File = "rdcumsnp.c"; Old = "(dataOff < sizeof(SCSI_PASS_THROUGH) ||`r`n                         !RangeInside"; New = "(`r`n                         !RangeInside" },
    @{ Name = "data-out-past-input"; File = "rdcumsnp.c"; Old = "(dataIn == SCSI_IOCTL_DATA_IN) ? OutLen : InLen"; New = "(dataIn == SCSI_IOCTL_DATA_IN) ? OutLen : OutLen" },
    @{ Name = "sense-past-output"; File = "rdcumsnp.c"; Old = "!RangeInside(senseOff, senseLen, OutLen)"; New = "!RangeInside(senseOff, senseLen, InLen > OutLen ? InLen : OutLen)" },
    @{ Name = "output-not-cleared"; File = "rdcumsnp.c"; Old = "        RdcuClUtSet((UCHAR *)pt + InLen, 0, OutLen - InLen);"; New = "        ;" },
    @{ Name = "length-from-buffer"; File = "rdcumsnp.c"; Old = "? dataOff + r->Req.Transferred :"; New = "? (ULONG)pt->DataBufferOffset + r->Req.Transferred :" },
    @{ Name = "unspecified-taken"; File = "rdcumsnp.c"; Old = "    if (dataLen != 0 && dataIn != SCSI_IOCTL_DATA_IN && dataIn != SCSI_IOCTL_DATA_OUT) {"; New = "    if (dataLen == 0x77777777UL) {" },
    @{ Name = "passthrough-any-irql"; File = "rdcumsnp.c"; Old = "        return STATUS_INVALID_PARAMETER;`r`n    }`r`n    if (KeGetCurrentIrql() != PASSIVE_LEVEL) {`r`n        return STATUS_INVALID_DEVICE_REQUEST;`r`n    }`r`n    r = "; New = "        return STATUS_INVALID_PARAMETER;`r`n    }`r`n    r = " },
    @{ Name = "media-not-marked"; File = "rdcumsnp.c"; Old = "            c->Dev->Flags |= DO_VERIFY_VOLUME;"; New = "            ;" },
    @{ Name = "media-dead-device"; File = "rdcumsnp.c"; Old = "    return FALSE;`r`n}`r`n`r`nvoid OsScsiMediaChange"; New = "    return TRUE;`r`n}`r`n`r`nvoid OsScsiMediaChange" },
    @{ Name = "class-any-type"; File = "rdcumsnp.c"; Old = " || (d->DeviceType != FILE_DEVICE_DISK && d->DeviceType != FILE_DEVICE_CD_ROM)"; New = "" },
    @{ Name = "open-refused"; File = "rdcumsnp.c"; Old = "    case IRP_MJ_CREATE:`r`n"; New = "" },
    @{ Name = "other-device-taken"; File = "rdcumsnp.c"; Old = "if (NtPort == NULL || dev != NtPort) {"; New = "if (NtPort == NULL || Dev == NULL) {" },
    @{ Name = "notice-held-silently"; File = "rdcumsnp.c"; Old = "    if (r->Held) {`r`n        return FALSE;"; New = "    if (r != NULL) {`r`n        return FALSE;" },
    @{ Name = "serve-not-held"; File = "rdcumsnp.c"; Old = "        r->Held = TRUE;`r`n        NtDo(c);"; New = "        NtDo(c);" },
    @{ Name = "unit-not-kept"; File = "rdcumsnp.c"; Old = "        r->Units[r->UnitCount++] = Unit;"; New = "        ;" },
    @{ Name = "work-unwrapped"; File = "rdcumsnp.c"; Old = "    NtClass.Work = NtWork;`r`n"; New = "    NtClass.Work = (NtClass.Work != NULL) ? NtClass.Work : NtWork;`r`n" },
    @{ Name = "device-number-lost"; File = "rdcumsnp.c"; Old = "(r != NULL) ? r->Number : 0xFF"; New = "(r != NULL) ? 0xFF : 0xFF" },
    @{ Name = "stray-not-gone"; File = "rdcumsnp.c"; Old = "        Out->Gone = 1;"; New = "        ;" },
    @{ Name = "stray-request-answered"; File = "rdcumsnp.c"; Old = "        Req->Status = RDCUMS_S_NO_DEVICE;"; New = "        Req->Status = RDCUMS_S_SUCCESS;" }
)

function Invoke-Quiet {
    # Runs a script block with errors of native programs not stopping the run.
    param([scriptblock]$Block)
    $old = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try { & $Block } finally { $ErrorActionPreference = $old }
}

function Build-One {
    # The test with the units of the tree, or, where $From holds a copy of
    # one, that copy in its place; the image or "".
    param([string]$Dir, [string]$Tool, [string[]]$Opt, [string]$From = "")
    New-Item -ItemType Directory -Force -Path $Dir | Out-Null
    $exe = Join-Path $Dir "rdcumsnt.exe"
    $log = Join-Path $Dir "rdcumsnt.build.log"
    if (Test-Path -LiteralPath $exe) { Remove-Item -LiteralPath $exe -Force }
    $Opt += $(if ($Tool -eq "ow") { "-dRDCUMS_WD_UAS" } else { "/DRDCUMS_WD_UAS" })
    $srcs = @($Test, (Join-Path $Uas "rdcuasmu.c"))
    foreach ($u in $Units.Keys) {
        if ($From -ne "" -and (Test-Path -LiteralPath (Join-Path $From $u))) { $srcs += (Join-Path $From $u) } else { $srcs += (Join-Path $Units[$u] $u) }
    }
    # the test's kernel before any kit's; the storage folder for the slot
    # layer that rdcumsns.c includes
    $incs = @($KFake, $Uas, $Storage, $Adapt, $Common, $Inc)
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
    param([string]$Exe, [string[]]$RunArgs = @())
    $text = @(Invoke-Quiet { Invoke-HostTestImage $Exe @RunArgs 2>&1 | ForEach-Object { "$_" } })
    return @{ Code = $LASTEXITCODE; Text = $text }
}

function Run-Exe {
    param([string]$Name, [string]$Exe, [string[]]$RunArgs = @())
    $r = Run-One $Exe $RunArgs
    $fails = @($r.Text | Where-Object { $_ -match "^FAIL: " })
    $last = if ($r.Text.Count -gt 0) { $r.Text[$r.Text.Count - 1] } else { "" }
    foreach ($f in $fails) { Write-Host "   $f" }
    Write-Host "$Name`: exit $($r.Code), $last"
    return ($r.Code -eq 0 -and $last -match "^rdcumsnt: \d+ checks, 0 failures$")
}
function Run-Leg {
    param([string]$Name, [string]$Tool, [string[]]$Opt, [string[]]$RunArgs = @())
    $exe = Build-One (Join-Path $Out $Name) $Tool $Opt
    if ($exe -eq "") { Write-Host "$Name`: BUILD FAILED"; return $false }
    $good = Run-Exe $Name $exe $RunArgs
    # A unit neither disk nor CD, in a process of its own (a slot keeps its first unit's kind).
    if ($RunArgs.Count -eq 0 -and -not (Run-Exe "$Name-other" $exe @("other"))) { $good = $false }
    return $good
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
    foreach ($l in $legs) { if (-not (Run-Leg $l.Name "cl" $l.Opt)) { $bad = $true } }

    if (-not (Run-Leg "msvc6-roprobe" "cl" @("/MD", "/Za", "/Od", "/DRDCUMS_READ_ONLY_PROBE") @("probe"))) {
        $bad = $true
    }

    if (-not $NoMutants -and -not $bad) {
        # Each copy's verdict: "caught", else what went wrong (altpar.ps1).
        $verdicts = Invoke-AlteredCopies -Items $Mutants -Jobs $AltJobs -WorkDir (Join-Path $Out "altpar") -Body {
            param($mu)
            $source = if ($mu.File -eq "rdcumssl.c") { $Storage } else { $Units[$mu.File] }
            $text = [System.IO.File]::ReadAllText((Join-Path $source $mu.File))
            $at = $text.IndexOf($mu.Old, [System.StringComparison]::Ordinal)
            if ($at -lt 0) { Write-Host "altered copy $($mu.Name): its fragment is not in $($mu.File)"; return "not applied" }
            if ($text.IndexOf($mu.Old, $at + 1, [System.StringComparison]::Ordinal) -ge 0) { Write-Host "altered copy $($mu.Name): its fragment is in $($mu.File) more than once"; return "not applied" }
            $dir = Join-Path $Out ("mutant-" + $mu.Name)
            New-Item -ItemType Directory -Force -Path $dir | Out-Null
            [System.IO.File]::WriteAllText((Join-Path $dir $mu.File), $text.Substring(0, $at) + $mu.New + $text.Substring($at + $mu.Old.Length), (New-Object System.Text.ASCIIEncoding))
            if ($mu.File -eq "rdcumssl.c") {
                Copy-Item -LiteralPath (Join-Path $Storage "rdcumsns.c") -Destination $dir
            }
            $opt = @("/MD", "/Za", "/Od")
            $runArgs = @()
            if ($mu.ContainsKey("Probe")) {
                $opt += "/DRDCUMS_READ_ONLY_PROBE"
                $runArgs += "probe"
            }
            $exe = Build-One $dir "cl" $opt $dir
            if ($exe -eq "") { Write-Host "altered copy $($mu.Name): BUILD FAILED"; return "build failed" }
            $r = Run-One $exe $runArgs
            # Caught by a failed check, or by a fault (an exit code below 0).
            $said = @($r.Text | Where-Object { $_ -match "^FAIL: " })
            if ($r.Code -ge 0 -and ($r.Code -eq 0 -or $said.Count -eq 0)) { Write-Host "altered copy $($mu.Name): NOT CAUGHT"; return "not caught" }
            Write-Host "altered copy $($mu.Name): caught"
            return "caught"
        }
        $caught = @($verdicts | Where-Object { $_ -eq "caught" }).Count
        if ($caught -ne $Mutants.Count) { $bad = $true }
        Write-Host "altered copies: $caught of $($Mutants.Count) caught"
    }

    if (-not $env:WATCOM) {
        Write-Host "ow: NOT RUN (WATCOM)"
    } else {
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

# The native link export resolver the side calls, with its own altered copies.
$msnlArgs = @("-Out", (Join-Path $Out "msnl"))
if ($NoMutants) { $msnlArgs += "-NoMutants" }
& powershell -NoProfile -ExecutionPolicy Bypass -File (Join-Path $PSScriptRoot "test-msnl.ps1") @msnlArgs
if ($LASTEXITCODE -ne 0) { Write-Host "msnl: FAILED"; $bad = $true }

if ($bad) { exit 1 }
exit 0
