# 0098 - The disk class alias key is kept out of Services

**Status:** Agreed under the maintainers' blanket decision, an independent
review agreeing with the record as amended by section 5. It answers a defect found in rdc-winwdm's lane that
read the NT 3.50 and NT 3.51 boot loader stop (rdc-winwdm record 0092 and its
test record). Standing instruction (maintainers): defects are fixed properly
in the release that finds them; the fix is the owner's, in this repository.

## 1. What was seen

`rdcumsnp.c` (record 0029, section 11.3) loads a second copy of the inbox disk
class when the first is already loaded but exposes no SCSI class disk. It made
the volatile service key `Services\RdcUsbDiskClassAlias` (or `...Alias<N>`)
under `HKLM\SYSTEM\CurrentControlSet`, loaded the class with `ZwLoadDriver`
from it, and kept it until the reboot.

On NT 3.50 and NT 3.51 the SYSTEM file records the count of volatile subkeys
of the `Services` key with the key itself. The OS Loader lists `Services` by
index over the stable and volatile subkeys together; the volatile entry has no
cell in the file, the lookup answers "none" and the loader reads that cell
without checking, and the next start stops in the loader (`TRAP 0000000E`,
linear address `00000FFC`). Any volatile subkey under `Services` does this.
The earlier suspicion of a size limit of about 1 MB on the SYSTEM file was
wrong: hives of up to 16 MB start. The readings are in rdc-winwdm's test record
(`nt35-volatile-services-key.md`, runs `wwhive-nt35-old-r2` and
`wwhive-nt351-old-r2`, rdc-winwdm 1.2 as the control).

## 2. The change

The key is made under the HARDWARE hive,

    \Registry\Machine\Hardware\RdcUsbDiskClassAlias     (numbered suffix as before)

still with `REG_OPTION_VOLATILE`, for the `Scsidisk` alias of NT 3.1 to 3.51 (section 5 keeps the
NT 4.0 `Disk` alias under `Services`). The
HARDWARE hive lives in memory only; it is never written to the SYSTEM file and
the loader does not read it. Nothing else changes: the leaf name (so the
driver object `\Driver\RdcUsbDiskClassAlias[N]` and the image link are the
same), the values written, the numbered retry, the cleanup on a failed load
(`ZwDeleteKey`), and the retention on success. The driver object is
`\Driver\RdcUsbDiskClassAlias[N]` for the `Scsidisk` class (NT 3.1 to 3.51);
on NT 4.0 the `Disk` service supplies `ObjectName=\Driver\Disk` and that name
is kept. The class driver is handed a registry path that may or may not name
the alias key (not verified for this class); it reads no values from it and neither design
writes any, so its defaults apply either way. On NT 4.0 the loader passes the
path of the alias key given: the CD class alias (record 0029, section 11.3)
follows an `Autorun` value in its own key and not the one in the `Cdrom` key
(emulator readings, `docs/testing/storage-nt-side.md`). `ZwLoadDriver` takes the
registry path it is given; the native service keys it reads first
(`Services\Disk`, `Services\Scsidisk`) are only opened, never written.

Other choices considered: a stable key under `Services` deleted after the load
(the loaded class returned `C0000121h` on deletion and may reopen the key, record
0029, so it must stay), and a volatile key under a volatile parent of the
control set (the loader still reads the control set). The HARDWARE hive keeps
the key for the whole boot with no `Services` entry at all.

Every other `ZwCreateKey` in this repository was read: none other creates a
volatile key under `Services` (the printer monitor key under
`Control\Print\Monitors` is stable and is not a `Services` subkey).

A machine on which an older rdcumsc.sys (rdc-usb-windows packages before the
one that carries this change) has already made the key and the system has
flushed the SYSTEM file carries the volatile count in the file; installing the
new package does not clear it, and only the offline repair that rdc-winwdm's
test record describes (the count set to 0) lets that machine start. A machine
that gets the new package before the older driver runs never has the count.

## 3. How it is tested

- Host test `tests/host/rdcumsnt.c` (as amended by section 5): the
  `ZwCreateKey` stub fails a named check for a `Scsidisk` alias key under
  `\Registry\Machine\System\`, so the old code fails on NT 3.1 to 3.51; the
  existing alias tests (success, name collision, failed load, failed cleanup)
  run on the new path. The altered copy that put the key back under `Services`
  is replaced by the two of section 5.
- Guest: NT 3.50 and NT 3.51 with a keyboard, a mouse and a stick hosted by the
  released rdc-winwdm 1.2, three starts each ending without a shutdown, every
  start reaching the graphical screen, the Services volatile count read from the
  file as 0, and the host's debug log showing the alias loaded and retained
  (a start that never makes the alias proves nothing; the judge requires it).
  The test record is in rdc-usb-windows (`older-nt-0140-readings.md`). NT 4.0
  and NT 3.1 are read as regression; whether each of them took the alias path
  is stated in that record from the host's debug log, not assumed. On NT 3.1 the class leg took the direct load: its log has "disk class Scsidisk load status 00000000" and a disk found after it, and no "alias key create" line. The alias is made only when that load answers "image already loaded" and finds no disk (`rdcumsnp.c`, the NtScan path after `NtLoadDiskClass`), so NT 3.1 did not exercise it. The NT 4.0 run (fdvol-nt40-fix-r1) has no "alias key create" line either; only NT 3.50 and 3.51 are read creating the key under HARDWARE (status 00000000).
- xHCI98: not applicable (it has no WDM disk class alias and no registry-backed
  service load of this kind).

## 4. Open points

None.

## 5. Amendment: the NT 4.0 Disk alias stays under Services

**What was seen.** On NT 4.0 with the system disk on `Atdisk` and no SCSI or
ATAPI port at boot (the IDE-only fixture: `Disk` Start 0, `Atdisk` Start 0,
`Atapi` Start 4), a stick hosted by `WDMHOST.SYS` started on demand got no
drive letter (an emulator reading, single, rdc-usb-windows reading
`uwr-fd-msc-ide-only-nt40-r6`, `rdcumsc.sys`
`31e7f69df0ad00b1ca917ec05c5560dafcce316f54300b84833b904c0a9c7748`). The host's
log reads `disk class Disk load status c000010e`, the alias key made under
HARDWARE with every value written (status 00000000), then
`disk class alias Disk result c0000034` and no class disk. Before this record
the same alias, with its key under `Services`, loaded `Disk` on the same
fixture and the stick got D: with both file comparisons (record 0029, section
11.3, and `docs/testing/storage-nt-side.md`, the `d21e53a5` reading). That
image also differed in other alias details (a fixed alias name, and a key
deletion attempted after a successful load, where the current code numbers
its retries and keeps the key), so the two readings do not isolate the key's
place; they show that NT 4.0 loads the alias from `Services`. NT 3.51 and NT 3.50
load their `Scsidisk` alias from HARDWARE (rdc-usb-windows's
`older-nt-0140-readings.md`, runs `fdvol-nt35-fix-r1` and `fdvol-nt351-fix-r1`,
section 3 above).

**Where C0000034h comes from.** It is not the class driver's answer: NT 4.0's
`disk.sys` entry (RVA EE0h) returns what `CLASS2.SYS`'s `ScsiClassInitialize`
returns, and that routine (RVA 1F13h to 201Bh) answers only success,
`C000000Eh` or `C0000059h`. In the native load path of the NT 4.0 kernel
(base image `ntoskrnl.exe`
`50732823246e25e6165cc309aeb6291b062e3c7f2c5cffeb6ee7c21d3b5869af`), the
status kept after the entry call (RVA 6A590h) is the entry's own, and the
code from there to the return (6A664h) does not replace it, so by this
reading the load failed before calling `DriverEntry`; no guest log confirms
whether the entry ran. That path takes the service name from the key and
keeps per-service state under the control set (its legacy device
registration, called at RVA 6A163h, reads and writes the service's `Enum`
data); which step answers C0000034h was not pinned. The fix does not depend
on that site: the key goes back where NT 4.0's loader found it.

**Why Services is safe on NT 4.0.** The loader stop of section 1 is NT 3.50's
and NT 3.51's. NT 4.0 starts with a SYSTEM file that records a volatile
`Services` subkey (rdc-winwdm's test record `nt35-volatile-services-key.md`:
"NT 4.0 base with the count 1: starts", and NT 4.0 starts in all its rows).

**The change.** Each class service descriptor in `rdcumsnp.c` names its alias
key base. `Disk` (NT 4.0) uses

    \Registry\Machine\System\CurrentControlSet\Services\RdcUsbDiskClassAlias

and `Scsidisk` (NT 3.1 to 3.51) keeps the HARDWARE key of section 2. Both stay
volatile, with the same leaf, numbered retry, values, cleanup and retention.
The driver object and owner rules of record 0029, section 11.3, are
unchanged. When the class disk is found by the ordinary load or the rescan no
alias is made, on any version. A `Disk` service that is missing or disabled
(`Start` 4) is logged and left as it is; the alias is not tried.

**How it is tested.**

- Host test `tests/host/rdcumsnt.c`: the fake `ZwCreateKey` and `ZwLoadDriver`
  take the alias key only at the place for the class being aliased; a
  `Disk` alias key under HARDWARE and a `Scsidisk` alias key under the System
  hive each fail a named check. The altered copy
  `class-alias-key-under-services` is replaced by
  `class-alias-scsidisk-key-under-services` and
  `class-alias-disk-key-under-hardware` in `scripts/test-msnt.ps1`, each
  caught.
- Guest (emulator readings, single each; `docs/testing/storage-nt-side.md`,
  "The disk class alias key by class"): NT 4.0 IDE-only loads `Disk` through
  the alias and gets D: with read and write comparisons. The NT 4.0 stick case
  on the unchanged base takes no alias and gets E:. NT 3.51 IDE-only and the NT 3.50 stick case load
  `Scsidisk` through the HARDWARE alias and get D:. The IDE-only fixture covers
  NT 3.51 and 4.0 only, so NT 3.50 is read through the stick case.
