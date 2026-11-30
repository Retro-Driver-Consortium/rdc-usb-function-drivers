# Read-only real storage probe

Readings for [design record 0068](../design/0068-real-storage-probe.md).

## Emulator readings with physical devices

Each cell is a single reading. All 18 legs used read-only commands
through the read-only build of `rdcumsc.sys` and found one Bulk-Only
LUN per device.

| Guest | Controller driver | sdu3 | sd32 | vbd |
| --- | --- | --- | --- | --- |
| XP SP3 | EHCI (`rdcuehci`) | PASS | PASS | PASS |
| XP SP3 | UHCI (inbox) | PASS | PASS | FAIL |
| XP SP3 | OHCI (inbox) | PASS | PASS | PASS |
| Windows 2000 SP4 | EHCI (`rdcuehci`) | PASS | PASS | PASS |
| Windows 2000 SP4 | UHCI (inbox) | PASS | PASS | PASS |
| Windows 2000 SP4 | OHCI (inbox) | PASS | PASS | PASS |

- Windows 2000 EHCI passed after setup restored `usbd.sys` and the rig
  required `E0 CHECK ehci-usbd PASS` before presenting EHCI. Before that
  gate, `usbhub20.sys` stopped with `0xC000026C` and the rig kept
  retrying the boot.
- The XP UHCI optical leg stopped in the inbox `usbuhci.sys` with
  `STOP 0xD1` during `READ(10)`. QEMU presented 512-byte bulk
  endpoints at 12 Mb/s. The failure is attributed to the passthrough
  environment. The exact fault mechanism remains unknown. The screen
  walker in rdc-usb-windows's `tests/guests/screens.py` misread the
  STOP screen as the New Hardware wizard. The scratch diagnosis
  `F-diag.txt` records the capture and screen evidence.
- The SanDisk U3 Titanium (`sdu3`) returned `00` to `GET_MAX_LUN`,
  so this unit exposed no U3 CD LUN. Its device `GET_STATUS` returned
  one byte. The SanDisk 3.2Gen1 (`sd32`) offered no UAS alternate.
- The Verbatim optical drive (`vbd`) reported last LBA `0x23053f` and
  2048-byte blocks. The disc was present and the TOC was read on the
  passing optical legs.
- The NT 5 virtual SCSI port exposes the units to the probe. The
  reading does not check drive letters. The probe skips the virtual
  port's synthetic empty-slot identity, which older serial logs show
  as `RO inquiry 1 00`.

## Build-host checks

- `scripts/build-msfe.ps1 -ReadOnlyProbe -LogE9 -Out <build>` built the
  x86 reading image with MSVC 6.0 and the Windows 2000 DDK. The image's 52
  imports passed the lists for both Windows 98 editions and the WINWDM.386
  coverage check. `tests/guests/winwdm/build-rdcumro.cmd` built the x86
  probe with MSVC 6.0.
- `python -B tests/guests/winwdm/test_realmsc.py` passed 14 tests on
  the build host. Made-up results exercised the 18 legs, storage
  verdicts, the USB configuration capture, INF narrowing and the
  checks before the one attachment request. The boot tests covered
  the gate on Windows 2000 and XP EHCI, the watchdog limits selected
  at construction, and COM1 silence before and after the first line.
- `python -B tests/guests/winwdm/test_stochecks.py` passed 1612 assertions
  and caught all 72 altered copies.
- The class rig's `run_clswdm.py selftest` passed 6252 checks.
  `test_fdrigs.py` passed the StoreJet and hosted hub fixtures.
- `scripts/test-msxp.ps1` passed 505 checks on each of MSVC 6.0 and
  Open Watcom, and caught all 46 altered copies. The probe build checks
  the local CHECK CONDITION, retained sense and absence of transport
  commands for refusals and ordinary START STOP.
- The storage arrival comparison found zero differences in all three
  destinations.

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.
