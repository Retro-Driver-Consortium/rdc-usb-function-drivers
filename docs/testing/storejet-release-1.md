# Physical StoreJet readings for release 1

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

The device was a physical Transcend StoreJet (`174C:5106`) passed
through by QEMU's `usb-host` to Windows guests. Each row is a single
emulator reading. The [maintainers' StoreJet decision](../roadmap.md#storejet-release-1-acceptance)
accepted the Bulk-Only result and closed the StoreJet item for release 1.
Streamed SuperSpeed UAS was to be read in release 2 task 4.8, dropped for release 2 by the maintainers ([roadmap](../roadmap.md)).
Question 1341 closed task 4.3-R on the [S4 emulator readings with the StoreJet model](uas-front-end.md#guest-power-readings-task-43-r).

## Streamless UAS over USB 2.0

QEMU EHCI reported 480 Mb/s. The UAS driver started one unit in
streamless mode and passed the guest file write and readback in every
run. The model-trace checks and diskpart fallback content check were
recorded as `not_read`.

| Guest | Run | Result |
|---|---|---|
| Windows XP SP3 | `final.realdev.xp-ehci-uas-sj3` | PASS, `D:\RAND1.BIN` |
| Windows 2000 SP4 | `final.realdev.w2k-ehci-uas-sj4` | PASS, `E:\RAND1.BIN` |
| Windows 7 x86 | `final.realdev.w7-ehci-uas-sj6` | PASS, `D:\RAND1.BIN` |

See the [XP reading](uas-front-end.md#storejet-on-windows-xp-over-ehci)
and the [2000 and 7 readings](uas-front-end.md#real-drive-high-speed-passes).

## Forced Bulk-Only over RDC xHCI

The rig was at rdc-usb-function-drivers dev `8d248ebe`
([record 0071](../design/0071-real-storejet-bulk-only.md)). The
rdc-usb-windows package was built at `b932a756` with function drivers
pinned to `fc06f70b`. In each run, QEMU reported 5000 Mb/s and the rig
confirmed that `rdcuxhci` was running and the StoreJet was started under
its root hub. The inbox `USBSTOR` driver bound in forced Bulk-Only mode.
The guest mapped the drive letter to the StoreJet's disk, wrote the
4 MiB `RDCUSJ.BIN` and read it back byte for byte. The USB capture
showed the test payload in successful WRITE(10) and READ(10) commands.
Each result ended with exit 0 and transport `bot`. The rig recorded
the UAS checks as `not_read`.

| Guest | Guest queue ID | Result |
|---|---|---|
| Windows XP SP3 | `final.wininst.wsb2-xp-xhci-bot` | PASS, `D:\RDCUSJ.BIN` |
| Windows 2000 SP4 | `final.wininst.wsb2-w2k-xhci-bot` | PASS, `E:\RDCUSJ.BIN` |
| Windows 7 x86 | `final.wininst.wsb2-w7-xhci-bot` | PASS, `D:\RDCUSJ.BIN` |

## SuperSpeed UAS attempt on the Windows test host

In `final.realdev.sjrel3-xp-xhci-uas`, Windows XP SP3 enumerated the
StoreJet at 5000 Mb/s and installed `rdcuas`. During start, the capture
shows SET_INTERFACE to UAS alternate 1, then back to alternate 0
(records 73 and 75 in `usbhost-b2.pcap`). QEMU's Windows `usb-host`
backend returned `libusb_alloc_streams: -12 [NOT_SUPPORTED]`
(`qemu-b2.err`, line 49). The rig stopped on that error before disk I/O.
The logs are kept outside the repository in the
`realdev/final.realdev.sjrel3-xp-xhci-uas/xp` run folder. SHA-256:

- `usbhost-b2.pcap`: `01c76197bc36c7a155c1c2cfc11ea35d92a378f693c06dd6c27190dcc815142c`
- `qemu-b2.err`: `f0934a444a19b4c85a29bb7043f3b656c95039e2dd5621eb733f22476e14e8e5`

UAS 1.0, section 4, requires streams for SuperSpeed UAS. See
[design record 0012, section 4.8](../design/0012-uas-transport-engine.md#48-when-uas-cannot-run-on-the-device).
`rdcuas` correctly withdrew when streams were unavailable and has no
automatic Bulk-Only fallback. A streamed reading needs a Linux QEMU
host with bulk-stream passthrough support or a bare-metal xHCI system.
