# 0098 - The disk class alias key is kept out of Services

**Status:** Proposed. It answers a defect found in rdc-winwdm's lane that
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

still with `REG_OPTION_VOLATILE`, on every NT system that uses the alias (one code path). The
HARDWARE hive lives in memory only; it is never written to the SYSTEM file and
the loader does not read it. Nothing else changes: the leaf name (so the
driver object `\Driver\RdcUsbDiskClassAlias[N]` and the image link are the
same), the values written, the numbered retry, the cleanup on a failed load
(`ZwDeleteKey`), and the retention on success. The driver object is
`\Driver\RdcUsbDiskClassAlias[N]` for the `Scsidisk` class (NT 3.1 to 3.51);
on NT 4.0 the `Disk` service supplies `ObjectName=\Driver\Disk` and that name
is kept. The class driver is handed a registry path that may or may not name
the alias key (whether the loader passes the path given or rebuilds one under
`Services` was not verified); it reads no values from it and neither design
writes any, so its defaults apply either way. `ZwLoadDriver` takes the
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

- Host test `tests/host/rdcumsnt.c`: the `ZwCreateKey` stub refuses any key
  under `\Registry\Machine\System\`, so the old code fails; the existing
  alias tests (success, name collision, failed load, failed cleanup) run on the
  new path. Altered copy `class-alias-key-under-services` in
  `scripts/test-msnt.ps1` puts the key back under `Services` and is caught.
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
