# 0052 - The UAS INF's binding, and a SuperSpeed configuration given at High Speed

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). Section 2 records the maintainers' class-line binding decision in roadmap question 1178. The record was written with its code.** Two questions, roadmap 1178 and 1179: 1178 decided by the maintainers (maintainers: "do it the way xHCI98 does"), 1179 under the maintainers' standing instruction by its recommended option.

**Roadmap:** task 4.3 (the INF of the front end) and task 1.4 (the URB adapter); see the [INF host check](../testing/uas-inf.md). The [High Speed fit host tests and XP xHCI guest reading](../testing/uas-front-end.md#read-again-with-the-high-speed-fit-record-0052) cover the adapter fit and binding to the class line of the earlier INF, respectively. The [StoreJet EHCI readings](../testing/storejet-release-1.md#streamless-uas-over-usb-20) cover streamless UAS at High Speed. Task 4.5-R tracks the remaining settings and pass-through readings.

## Decided

What binds this record, decided before it:

- **The INF's binding** (maintainers): first, that `rdcuas.inf`, which bound only `USB\Class_08&SubClass_06&Prot_62`, be fixed by its own wording to reach a real drive without taking Bulk-Only drives from the storage driver; then, on reading the hardware-id list that wording gave, (maintainers: "do it the way xHCI98 does"): the INF binds the class line alone, the bus driver chooses the transport and reports `Prot_62` as xHCI98's does, a drive on a foreign stack runs Bulk-Only under Windows' storage driver, and a per-drive option for UAS is an idea for release 2 (section 2).
- **The High Speed rule** (maintainers): when the UAS engine is given SuperSpeed descriptors (1024-byte bulk endpoints) on a High Speed link, its bulk pipes are opened at 512 bytes; host tests with altered copies, in the UAS core or the front end as the code is laid out.
- **The maintainers' standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name), under which question 1179 is decided.

### What was read

- **This repository** at `b721f7e6`: `src/basic/uas/rdcuas.inf`, `src/basic/storage/rdcumsc.inf`, `src/basic/uas/rdcuasxp.c` (`uasAttach`, `uasOpenPipes`), `src/include/rdcuclle.h` (`RDCUCL_PIPE_CAPS`, `RdcuClPipeOpen`, `RdcuClIfSelect`), `src/adapt/rdcuclaw.c` (the bind, `AwSelectConfig`, `RdcuClAwPipeOpen`), `src/adapt/rdcuclau.c` (`RdcuClAuSpeedOf`, `RdcuClAuPipePlace`), `src/adapt/rdcuclad.c` (`AdEndpointOk`, the pipe open); `docs/issues/uas-real-drive-alternate-1.md`; records 0029 (section 9.8), 0030 (section 2.7), 0037 (section 9).
- **rdc-usb-windows** at `dcffd191`: `src/wdm/ehci/usbdi.c` (`UsbdiQueryId`, `ClassIds`, `Composite`, `IfHighSpeed`), `src/wdm/rdcu_hcd_urb.c` (`hcdBusifHighSpeed`); xHCI98 3.6.0.0, commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`, `src/hcd_pdo.c` (the transport chosen for a storage interface that offers UAS).
- **Linux**, commit `c6859eed755df351a3978b33cb92365f9b3e8f06`, as facts only, nothing copied: `drivers/usb/storage/unusual_uas.h` (SHA-256 `82d294d79e5b87daddd4f771b736c46b0bfd629f1c545ac7886851b2f8a655aa`) and `drivers/usb/storage/uas-detect.h` (SHA-256 `3e11ad4c9b0552f2ea58d44479a8be767e605e3912742f51c20dcb45a49a8aa5`, `uas_use_uas_driver`).
- **Not read:** any guest for this record's changes when it was written; Windows' own `usbhub.sys` and `usbccgp.sys` (their ids are taken from the device installation documentation and from rdc-usb-windows's EHCI bus, which forms the same ids as section 1 says).

## 1. What Windows forms for a UAS drive

A UAS drive offers its storage interface twice: Bulk-Only (08h, 06h, 50h) at alternate 0 and UAS (08h, 06h, 62h) at alternate 1 (the real drive of `docs/issues/uas-real-drive-alternate-1.md`; QEMU's `usb-uas` is the exception, with UAS at alternate 0). The hub driver of Windows 98, 98 SE, ME, 2000 and XP, and rdc-usb-windows's EHCI bus (`UsbdiQueryId`), form for a device of one interface the hardware ids `USB\VID_v&PID_p&REV_r` and `USB\VID_v&PID_p` and the compatible ids `USB\Class_c&SubClass_s&Prot_p`, `USB\Class_c&SubClass_s` and `USB\Class_c` from the first interface descriptor of the configuration, alternate 0; for a composite device, the parent `USB\COMPOSITE` and each function `USB\VID_v&PID_p&MI_nn` with the class ids of its interface at alternate 0. So on those stacks a UAS drive's compatible ids are a Bulk-Only drive's, `Prot_62` is formed only where UAS is at alternate 0, and nothing but the hardware id tells a drive that offers UAS from one that does not. xHCI98 told them apart in its bus (`src/hcd_pdo.c`: an interface that offers UAS is presented with the UAS triple), and rdc-usb-windows's xHCI bus does the same: it reports the transport `hcdXportDecide` chose (`src/wdm/rdcu_hcd_pdo.c`; its task 5.3, done).

`rdcumsc.inf` binds Bulk-Only and CBI by their compatible ids (`USB\Class_08&SubClass_06&Prot_50` and the others), and ME's and 2000's and later systems' `usbstor.inf` do the same; the storage front end takes a UAS drive at its Bulk-Only alternate (record 0029, section 9.8: the alternate-0 pass first).

## 2. The INF (question 1178)

`rdcuas.inf` binds the class line `USB\Class_08&SubClass_06&Prot_62` and nothing else, as xHCI98's `xhciuas.inf` does (maintainers: "do it the way xHCI98 does"). The bus driver chooses a storage interface's transport and reports `Prot_62` for an interface it presents as UAS: rdc-usb-windows's xHCI bus does so (its task 5.3, `src/wdm/rdcu_hcd_pdo.c`), as xHCI98's does (section 1), so a drive that offers Bulk-Only at alternate 0 and UAS at alternate 1 gets this driver there. On another stack (Windows' own, or a bus that does not choose the transport) Windows forms only the Bulk-Only ids (section 1), so the drive runs Bulk-Only under the system's storage driver (`usbstor.sys`, or `rdcumsc.sys` on 98), which `docs/using/uas.md` says. The file names no Bulk-Only id and no hardware id, so no drive is taken from the storage driver by this file.

A list of drives by hardware id was written first and dropped by that decision: Windows forms no id that tells a UAS drive from a Bulk-Only one but the hardware id, and a hardware-id line takes every drive of that id, including those that offer Bulk-Only alone. A setting with which the user asks for UAS on one drive is a release 2 idea of the maintainers, not this record's.

Options: (a) the class line alone, the transport chosen by the bus; (b) the drives listed by hardware id beside the class line; (c) the Bulk-Only class id added below the storage INFs in rank. **Decided by the maintainers** (maintainers: "do it the way xHCI98 does"): (a).

## 3. The drive list (withdrawn)

A list of drives by hardware id, drawn from Linux's `unusual_uas.h` (the files read above), stood here and in `rdcuas.inf` until the maintainers' decision of section 2 (maintainers: "do it the way xHCI98 does") withdrew it. The section keeps its number so that the references to sections 4 and 5 stand.

## 4. Where the packet size is fixed

The engine opens each pipe by a pointer to its endpoint descriptor inside the configuration the layer below gives (`RdcuClPipeOpen`; `RDCUCL_DEV_INFO.Config`, read only); `RDCUCL_PIPE_CAPS` has no packet size, and both adapters take the size from that descriptor (`rdcuclad.c`, the pipe open; `rdcuclaw.c` through `RdcuClAuPipeInit`). On WDM the bus opens every pipe itself, from the configuration `SELECT_CONFIGURATION` carries, at the bind, before any core attaches; `SELECT_INTERFACE` names an alternate of that configuration and carries no copy. So the engine alone cannot open a pipe at a size its descriptor does not give, and on WDM nothing after the bind can.

The layer below reports the operating speed. QEMU's `usb-host` can pass a configuration with SuperSpeed companions on a 480 Mb/s port. rdc-usb-windows design record 0079 (question 1902) makes `IsDeviceHighSpeed` true for a High Speed link on both its buses. Section 7 gives that answer precedence before selection.

## 5. The High Speed fit (question 1179)

- **The URB adapter** (`src/adapt/rdcuclau.c`, `RdcuClAuFitHighBulk`; called by `rdcuclaw.c`'s bind): when the speed it decided is `RDCUCL_SPEED_HIGH`, before `SELECT_CONFIGURATION`, every bulk endpoint of its copy of the configuration whose `wMaxPacketSize` is above 512 is written as 512 (`0x0200`), the one size USB 2.0 allows a High Speed bulk endpoint (5.8.3, 9.6.6). The fit itself changes only the packet size fields. The bus then opens those pipes at 512, and every core reads the same copy. A configuration of a conforming device at High Speed has no such endpoint, so nothing changes for one; it is the adapter's because the configuration's copy is, and it knows no device kind.
- **The UAS engine** (`uasAttach`): at `RDCUCL_SPEED_HIGH` a bulk endpoint of the UAS alternate above 512 bytes, which a layer below that does not fit the configuration gives, is not opened: the attach answers `RDCUCL_E_NOT_SUPPLIED` before the alternate is selected, the interface left at alternate 0, as section 4.8 of record 0012 leaves it for its other cases. So the engine never opens a bulk pipe above 512 at High Speed through either adapter.

The fit applies to bulk endpoints of every device kind. It preserves conforming High Speed configurations and leaves the contract unchanged. Section 7 describes the companion removal that precedes the fit when the bus identifies a High Speed link.

Options: (a) the adapter fits its copy before the select and the engine refuses what was not fitted; (b) a packet size added to `RDCUCL_PIPE_CAPS`, a contract change that the WDM adapter still could not honour after the bind; (c) the engine opens through a patched copy of the descriptor, which both adapters refuse (the descriptor must lie in their configuration) and the bus would not see. **Recommended: (a)**: the only place on WDM where the size the bus opens can be chosen, with the engine's check for the other layer below. **Decided under the maintainers' standing instruction**: (a).

## 6. How it is tested

- `scripts/check-uasinf.py --self-test`: the INF against section 2 (the class line alone), and its altered copies.
- `tests/host/rdcuclwt.c` (`scripts/test-urbad.ps1`): `RdcuClAuFitHighBulk` on a configuration of two alternates with bulk endpoints of 1024, 2047, 513, 512 and 64 bytes beside an interrupt and an isochronous endpoint of 1024: the three above 512 written as 512, every other byte kept, a second fit changing nothing, a walk that stops at a refused descriptor, a cut and a bad configuration. `RdcuClAuDropSuperCompanions` removes both companions, updates the returned length and `wTotalLength`, and preserves the other descriptors. The invalid-input cases cover NULL, a short header, a descriptor cut short and a descriptor length below 2, with the bytes checked for preservation where a buffer is supplied. Altered copies of `rdcuclau.c` include accepting an invalid descriptor walk and leaving the high byte of `wTotalLength` stale.
- `tests/host/rdcuclwx.c`: the bind of a configuration with 1024-byte bulk endpoints and no companions on a bus that answers High Speed: `SELECT_CONFIGURATION` carries the fitted configuration and the core reads it; with no bus answer, the configuration without companions reads Full Speed and the one with companions reads SuperSpeed. Neither is fitted. With the captured StoreJet configuration and a High Speed answer, both the bus and core receive the compacted configuration with 512-byte bulk endpoints, and the UAS engine binds streamless through REPORT LUNS and INQUIRY. With no bus answer, the captured configuration still requires streams and the engine returns `RDCUCL_E_NOT_SUPPLIED` when the bus grants zero. Altered copies of `rdcuclaw.c` include ignoring the bus answer, giving companions precedence and keeping companions at High Speed.
- `tests/host/rdcuastx.c` (`scripts/test-uas.ps1`): the StoreJet's SuperSpeed configuration at High Speed refused with nothing selected and no command; one UAS pipe at 513 refused; a Bulk-Only pipe at 1024 beside UAS pipes at 512 attached; engine mutants it must catch.
- A guest: Windows XP SP3 with qemu-xhci and QEMU's `usb-uas` (case `uasf2`), the INF installed (task 4.5-R's leg).

## 7. A bus answer of High Speed takes precedence

The StoreJet on XP under QEMU EHCI returned its 121-byte SuperSpeed
configuration at 480 Mb/s. Alternate 1 selected successfully, but the
companions took the adapter down the SuperSpeed path. The bus granted zero
streams, Attach returned -11, and XP reported problem 10.

The adapter queries USBDI `IsDeviceHighSpeed` on each bind before inferring
speed from the configuration. On a positive answer, it removes SuperSpeed
endpoint companions and applies the 512-byte bulk fit before selecting the
configuration. It checks the whole descriptor walk before
compacting the configuration. If it fails, keep the original bytes and fail
the bind before selection. On success record the compacted length in the
adapter and in `wTotalLength`. A negative answer cannot distinguish SuperSpeed
from a slower link (the RDC xHCI bus also returns false at SuperSpeed), so
retain the companion inference
in that case and when the query is unavailable. Without companions, keep the
existing interpretation of a negative answer as full speed. The adapter host
suite uses the captured configuration with a High Speed answer and with no
answer. The pure-part cases check the removal of several companions, the
rewritten length and preservation of the original bytes on invalid input.

The XP rig snapshots disk numbers during installation, before the test drive
is attached. When probing for a missing drive letter, it assigns S: only to a
single newly listed disk and reports when none appeared.
