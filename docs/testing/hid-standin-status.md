# The HID class stand-in's status record: host and guest readings

Readings of design record 0023, section 13 (roadmap task 6.6): the status record of `HIDCLASS.SYS` that names the key `RdcUsbHidPollMs` was read from and the interval applied. Build-host readings, then the guest readings of task 6.6-R, each a single emulator reading; no real machine.

## What was run

- `scripts/test-hcwdm.ps1`, exit 0: MSVC 6.0 C (`/Za /Od`, `/Za /O2`), MSVC 6.0 C++, Open Watcom 2 and WDK 7.1 amd64, 419 checks, 0 failures each; the layout check `tests/host/rdcuhcwl.c` compiled for x86 and amd64 with the WDK 7.1's kernel headers; altered copies of `rdcuhcwm.c` 61 of 61 caught (23 of them this task's); altered copies of `rdcuhcwm.h` 4 of 4 refused by the layout check.
- `scripts/build-hidclass.ps1`: `x86\hidclass.sys` built, its imports within `scripts/imports/hidclass.imports` and both Windows 98 floors (`scripts/check-imports.ps1`), one import more than before, `IoCreateSymbolicLink`.

## What the checks read

- **The entries taken:** every entry of a driver object taken; the minidriver's create, cleanup, device control and the one before Plug and Play kept; the registration's three (internal device control, Plug and Play, power), already the stand-in's, not kept; taken again, nothing that calls the stand-in kept.
- **Where a request goes,** for every major code: a port device's to the port part, the status device's to its own; a function device's Plug and Play and power to the stand-in's, its internal device control refused, the rest to the minidriver's kept entry; a device of the minidriver's own given the minidriver's registration entries for those three and its kept entry for the rest.
- **The layout:** 556 bytes, the path at offset 36 and its length at 32, the control code `0x00222300` (`CTL_CODE(FILE_DEVICE_UNKNOWN, 0x8C0, METHOD_BUFFERED, FILE_ANY_ACCESS)` by the WDK 7.1), `STATUS_INVALID_DEVICE_REQUEST` and `STATUS_BUFFER_TOO_SMALL` by value, and the seven `IRP_MJ_` values and `IRP_MJ_MAXIMUM_FUNCTION` the entries use.
- **The fill:** size, version 1, the flags of a key opened and a number read, bits not taken dropped; the default and the bounds; the path as given and ended; a second fill refused and the first kept.
- **The stored number and the one in force:** a number read and used at 1, 35 and 1,000; 0 and 1,001 read and not used; one in the bounds not used where the interval in force differs; a number not read not stored.
- **The path:** none, an odd length taken as whole characters, at its room not cut, one character past and far past cut with the whole length kept and the record ended within its room.
- **Shown:** not readable before it is shown; the registration that made the stand-in refused and a later one refused, not shown; the first taken shown, the record still naming the first path, its "registered" flag clear; shown once; never written once shown; the maker taken sets the flag; the device tried once, a later registration taken not trying again.
- **The request:** the whole record; a larger output given the record's bytes alone; eight bytes given the head; seven bytes, no output and another code refused, nothing written or answered.

## What this does not read

- The WDM file's part that calls the system (the device, its link, the entries written into the driver object and its lookup, the NT ports made at the first registration taken, a refused power request's `PoStartNextPowerIrp`): it has no host test (record 0023, section 10). The guest readings below read its working path; a device or link that cannot be made is not induced.

## The guest readings (task 6.6-R)

Emulator readings, QEMU under TCG, each once on a fresh overlay. The class rig (`tests/guests/winwdm`, cases `hid-status` and `hid-status-out`) for Windows 95 and NT 4.0, the device leg (`tests/guests/devleg`, `--hid-status`) for Windows 98 SE.

**Images.** `hidclass.sys` 58,912 bytes, SHA-256 `16c5b27ead9028074013dbf2aa6db56002905fdd57c24939e1240e6b8293903d`, `rdcuhdu.sys` `6e95906b6eaabdfe498e39aaace0a42a8e25b323b5bc35558b1cc09236227f22`, `rdcupad.sys` x86 `65978e4e24083fd36468cdd92fdb4f5987ffbf357563aeabefdcc016eab94d1a`, from the full build at `2adcd32f` (exit 0, 103 steps); after it the driver sources changed in one comment of `rdcuhcsr.h` only. `WINWDM.386` and `WDMHOST.SYS` of the rdc-winwdm 1.5 kit, `rdcuxhci.sys` and `rdcuehci.sys` of rdc-usb-windows 0.1.9.0.

| System, controller | Seeded `RdcUsbHidPollMs` | `AppliedMs` | `StoredMs` | `Flags` | Opened | Verdict |
|---|---|---|---|---|---|---|
| Windows 95 first release, xHCI | 35 | 35 | 35 | `3d` | gateway | 27 checks, 0 failed |
| Windows 95 first release, xHCI | 5000 | 10 | 5000 | `2d` | gateway | 27 checks, 0 failed |
| Windows 95 OSR2, xHCI | 35 | 35 | 35 | `3d` | gateway | 27 checks, 0 failed |
| Windows 95 OSR2, xHCI | 5000 | 10 | 5000 | `2d` | gateway | 27 checks, 0 failed |
| Windows NT 4.0, OHCI | 35 | 35 | 35 | `3d` | the link | 27 checks, 0 failed |
| Windows NT 4.0, OHCI | 5000 | 10 | 5000 | `2d` | the link | 27 checks, 0 failed |

- **Two minidrivers.** `rdcuhdu.sys`'s `DriverEntry` returned success and then `rdcupad.sys`'s. The record names the first one's key: `System\CurrentControlSet\Services\Class\USB\0002` on Windows 95, `\REGISTRY\Machine\System\ControlSet001\Services\WDMHOST\Drivers\rdcuhdu` on NT 4.0, the path that run's host logged with the minidriver's key after it.
- **A changed value.** The two numbers were read in two starts of two overlays, not by a change and a restart of one installation: the number in the key at a start is the one that start's record shows.
- **Refusals.** Another control code gives Win32 error 1, a 7-byte output error 122, on each system.
- **Keys and pointer.** With the same images, `hid-keys` (40 checks) and `hid-mouse` (21 checks) on Windows 95 OSR2, 0 failed: a USB keyboard's keys and a USB mouse reach a Windows program and an MS-DOS box through the stand-in.
- **Windows 98 SE** (inbox UHCI, the system's own HID class), passed: QEMU's USB mouse started under `rdcuhdu.sys` (a test INF) and its USB tablet under Windows' own `hidusb.sys`, each with started `HID\` nodes below it, so two minidrivers registered; `HIDCLASS.SYS` on the disk is 23,520 bytes, the system's own size; the reader found neither the link nor the gateway (`HS tried direct 2 gate 2`, `HS absent 2`), so no record is answered.

**Earlier attempts.** On NT 4.0 with xHCI the case's files did not fit the floppy, and the rig stopped before the guest; the first OHCI run read the same record, but text NT leaves on COM1 ran into the reader's first line, so that two checks failed, and the rig now ends that line first. On the first release of Windows 95 the registry file was not imported under the boot floppy's DOS, no driver loaded and both runs reached their limit; it is now imported under the installed system's own. On Windows 98 SE the first run plugged the second device while the first had no HID node yet, and its wait ran out before the reader was started.

**Not read.**

- Keys and pointer reaching `kbdclass` and `mouclass` on NT 4.0: they wait for rdc-winwdm's host to start before those classes (record 0032, section 8).
- A value changed and applied by a restart of one installation.
- NT 3.1 to 3.51, Windows 98 first edition and ME, and any real machine.
