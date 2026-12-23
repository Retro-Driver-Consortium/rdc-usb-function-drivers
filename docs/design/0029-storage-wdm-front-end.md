# 0029 - The storage WDM front end: one image over the unit core, its upper sides by system, and the one SRB part every SRB taker shares

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The one-image design follows the maintainers' rule for the WDM front ends, recorded in the Decided section. The record was written before its code; its first step, the SRB part (section 4), is made with its host test (section 7); its third, the image over the URB adapter and the WDM host of record 0031 (section 9), is made with its host test and its WDM build, not read yet in a guest, a request passed down holding the device until it completes (section 9.7); of the upper sides, the NT side (task 5.2, section 11) is built with its host test and has on-demand NT 4.0 emulator readings, and the I/O Supervisor side (task 5.3, record 0034) is built in the x86 image under VMM, with its host test, not read yet in a guest.** Twenty-three questions, roadmap 588 to 593, 630 to 635, 656 to 665 and 757, each decided under the maintainers' standing instruction by its recommended option, recorded as delegated and not as the maintainers' pick.

**Roadmap:** task 5.1, which this record designs; the parts of tasks 5.2 (the NT upper side), 5.3 (Windows 95) and 5.4 (Windows 98 and ME, record 0027) that the front end carries; the SRB translation of task 4.3 (the UAS WDM front end, record 0030, on its own branch, not read here), which uses section 4's part.

## Decided

- **The WDM front ends** (`README.md`, "What this repository holds"): thin drivers at WDM 1.0 that build a core into a class driver binary; Windows 98 and 2000 and later load the binary as it is, Windows 95 and NT 3.1 to 4.0 on the loaders of rdc-winwdm. **The upper side of a kind with no class framework on Windows 98** (mass storage among them) is part of the WDM class driver itself, in the one binary (`README.md`; answered for serial, maintainers: "One binary (README rule)"; question 176).
- **Two storage drivers from one core** (question 7): UAS everywhere, Bulk-Only and CBI where Windows has none, sharing the CDB and logical-unit layer. **The storage WDM front end is installed only where rdc-usb-windows's task 11.21 finds no storage driver** (task 5.1). On 98 SE the user's NUSB storage is used where it is found and this project's driver installed where NUSB is absent, an ambiguous or mixed install left untouched (rdc-usb-windows task 11.21); on 98 first edition and below mass storage is this project's own driver (maintainers: "98 FE and below will use our own from scratch mass storage drivers"; rdc-usb-windows task 11.8).
- **A front end holds no device-kind logic** (`AGENTS.md`, "The rules that define this repository").
- **The unit core and its request** (record 0016, sections 5 and 18; questions 301 and 494 to 499): an instance an interface, a unit a logical unit, `RDCUMS_REQ` with a CDB of at most 16 bytes, data, direction, timeout, sense, answered in the SRB numbers with a bit for sense valid; `RdcuMsSubmit` and its completion come with record 0016's step 6 (`wt/step6`, `aaacfda`, not merged; at this record's base `rdcumsun.h` has step 5's synchronous `RdcuMsExecute` alone).
- **The UAS core's upward request** is to become the unit core's form (question 122; record 0016, section 5), and a request whose buffer is kept completes with a status of its own (question 126).
- **The upper side on Windows 98 and ME** (record 0027, `wt/clsnext9`, `726777e`, not merged; questions 558 to 563 decided under the maintainers' standing instruction): in the one storage image, registering with the I/O Supervisor itself, a CD drive's SRBs passed one for one into the unit core's request and back.
- **The platform asked by fact** (record 0021, `RdcuPlatIsVmm`).

### What was read

- **This repository** at `bfe659d` (`dev`): records 0002 (section 9), 0012 (sections 2, 8 and 9), 0016 (sections 5 to 7), 0021; `src/basic/storage/rdcumsun.h`; `src/basic/uas/rdcuasiu.c` and `.h` (`UasCdbDataDirection`, 471-480; `UAS_DIR_*`, 172-174); `candidate/xhci98/uas/uas_pdo.c` (SHA-256 `a9a0f2b8ca5b76e2751d07837e8156327acdc97edf0c9d2b26946e14cbc1271d`), `uasSrbDone` (451-466) and `UasPdoScsi` with `uasPdoScsiInside` (557-654); `candidate/xhci98/uas/uas_xport.c` (`711ec0ddbdff6573258294a64bce9d9436a10a6e7785476dee021ea3ef7c6314`), `uasCompleteRequest` (442-496), the answer of a slot, `uasFinish` (724-757) and the start of one (862-882). `wt/step6` at `aaacfda`: its `rdcumsun.h` (`RdcuMsSubmit`, `RDCUMS_S_KEPT` 3Fh, `RDCUMS_DIR_*`). `wt/clsnext9` at `726777e`: record 0027, sections 2 to 4.
- **WINUSB 1.4-pre**, by reading, nothing run: `src/nt/src/ntscsi.c` (`c6b0ab4355135e5ef443f1e5fa49be530b368851db7a019911582b10e6d5fbea`), `SrbToStatus` (202-216), `SrbDone` (257-288), `SrbForSlot` (395-468), `GetInquiryData` (470) and its `IOCTL_SCSI_GET_INQUIRY_DATA` (659); `src/nt/src/wdmbus.c` (`69646039d01ee40214768ce5eaf926cd9df060595cb46cfdd860c53683d96922`), its head comment (1-27) and `BuildChildId` (1091-1174).
- **The Windows 2000 DDK**, as a header of the interface, not copied: `inc/ddk/srb.h` (`e3d36b00e4bccb01435c8a3c833baa5454caacac8af44414052aad24009ab8ae`), `SCSI_REQUEST_BLOCK` (446-482), the functions (517 on), the statuses (541-590), the flags (596-610), the queue actions (621-623).
- **rdc-usb-windows** at `964be266` (`dev`): `docs/architecture.md`, the systems table (116-121) and "The upper side on Windows 98 itself"; `docs/roadmap.md`, tasks 11.8 and 11.21.

**Not read:** rdc-winwdm's `WDMHOST.SYS` and `WINWDM.386` beyond the roadmap lines that name them; how Windows 98's hub driver presents the interfaces of a composite device to a class driver; Windows' own `usbstor.sys`. No code is copied here; the record states no legal conclusion.

## 1. What the parents do

**xHCI98's UAS driver** is the one WDM storage driver among the parents that stands on Windows' own USB stack: a function device on the interface, a device for each logical unit, and the SRBs of Windows' disk and CD class drivers taken on those devices (`uas_pdo.c` 557-654), translated into its engine's slots (`uas_xport.c` 862-880) and answered from them (724-757). Record 0012, section 2, places its Plug and Play, its devices per unit and its SRB handling in the UAS WDM front end (tasks 4.3, 4.5).

**WINUSB 1.4-pre** reaches disks two ways. Its NT host is a virtual SCSI port: `SrbForSlot` takes SRBs for a slot (`ntscsi.c` 395-468) and NT's class drivers find the disks by `IOCTL_SCSI_GET_INQUIRY_DATA` (`GetInquiryData`, 470, 659). Built for WDM (`USB_WDM`), the same file serves Windows 2000 and XP under its own device bus, which reports a device for each disk slot with ids of `usbstor`'s form for `disk.sys` and `cdrom.sys` (`wdmbus.c` 1-27, 1091-1174); that bus stands on WINUSB's own controller drivers, in place of Windows' USB stack, which this project does not replace.

Both translate an SRB the same way in outline and differ in four details, each a question below: what a short transfer that ended good answers (question 590), what data with no direction in the flags becomes (591), whose buffer takes the sense (592) and what the timeout means (593).

## 2. Where the image runs (question 588)

Task 5.1 installs the front end only where no storage driver is found. Of the systems, that is 98 first edition, 98 SE without NUSB (or by the migration of rdc-usb-windows task 11.21), 95, and NT 3.1 to 4.0; ME carries its own mass storage driver, and 2000 and later carry `usbstor.sys` (rdc-usb-windows `docs/architecture.md`, systems table; for 2000 and later, rdc-usb-windows task 5.3 runs Bulk-Only "on `usbstor.sys`", and their media were not read for it here). On every one of those systems a disk is reached through something that is not a WDM disk class driver over a device of the driver's: the I/O Supervisor on 98 and 95, a SCSI port's class drivers on NT 3.1 to 4.0.

The image is the function device on each mass storage interface and its upper sides; it makes no device for a unit for a WDM disk class to stand on. Whether the 98 and ME side announces each unit to the I/O Supervisor by a child device of the image's (a devnode with `DevLoader` `*IOS`) or by the I/O Supervisor's own services is record 0027's unknown U2, left to its probe; such a child, if the probe needs one, is that side's, and nothing here closes it.

| Part | On every system | Where it differs |
|---|---|---|
| `DriverEntry`, the dispatch table, `AddDevice` | A function device on the interface's device that the hub driver gives | - |
| Start, stop, removal | Start: the instance bound over the URB adapter (task 1.4) and the unit core attached by its class table (`RdcuMsClass`, record 0016, step 6); stop and removal: the core detached, the instance unbound | 98 and ME send no surprise removal (record 0027, Decided) |
| The services | `rdcuclsv.h` over the kernel: a spin lock an instance, the work entry on one thread, `Deferred` from a DPC stopped before `Detach` (record 0016, section 7) | - |
| The notices | `RdcuMsUnitArrived`, `RdcuMsUnitLeft`, `RdcuMsMediumChanged` passed to the upper side the platform check selects | 98 and 95: the I/O Supervisor side (record 0027; task 5.3); on ME that side serves the UAS image alone (record 0027, section 2.7). NT 3.1 to 4.0: the virtual SCSI port (task 5.2), on the slot layer with one executor (record 0016, section 7) |
| Settings | Read from the registry, passed to the core by index (`rdcuclen.h`) | - |

This replaces, for the storage front end, record 0016, section 7's "a device a unit, SRBs to `RdcuMsSubmit`": no system the front end is installed on has a WDM disk class above it (record 0027's U2 aside, above). The UAS WDM front end keeps a device for each unit (record 0012, section 9), since UAS is served everywhere (question 7) and Windows' own UAS driver comes with Windows 8 (rdc-usb-windows `docs/roadmap.md`, Phase 5's exit); both take SRBs through section 4's part.

A device for each unit on 2000 and later, offered beside Windows' `usbstor.sys`, is option (b): it would put a second Bulk-Only driver on systems that have one, against task 5.1's rule.

## 3. What the front end holds

No command and no policy: commands are the core's or `src/common`'s, a medium's change is the core's watch (record 0022), a letter is the system's. It holds the Plug and Play around the instance, the services, the settings it reads, and the choice of upper side; the upper sides hold what record 0027, section 3, lists for 98 and ME and what tasks 5.2 and 5.3 will say for theirs.

**The image's name** is given at its step (section 6, step 3), after rdc-usb-windows's check of names in use (`docs/names-to-avoid.md`); it is the maintainers' (`AGENTS.md`, "Names").

## 4. The SRB part (questions 589 to 593)

Three parts of this project take SRBs: the UAS front end on 2000 to 7 (record 0012, section 9), the 98 and ME side for a CD drive (record 0027, section 2.2), and the NT side (task 5.2). Question 589 uses one translation for all, `src/basic/storage/rdcumsfs.c` and `.h`, pure, over the unit core's request form: no header of any system, no lock, no allocation, no call into a core, so it is the same on each and the caller completes in whatever context its own completion runs.

| Call | What it does |
|---|---|
| `RdcuMsFsPlan(srb, senseRoom, dirOf, plan)` | The request an SRB becomes, or the SRB status to answer at once, nothing sent |
| `RdcuMsFsAnswer(srb, plan, status, scsiStatus, senseLength, transferred, keptStatus, answer)` | The SRB's fields from the request's answer |

The caller reads the SRB's fields into `RDCUMS_FS_SRB` (function, CDB and its length, flags, the data's length and whether it has an address, the timeout, the queue action, the sense buffer's length and whether it has one), copies the plan into its own request, and writes the answer's fields back into the SRB, copying `SenseCopy` bytes of its sense buffer into the SRB's.

**Its rules,** each read by the host test (section 7). They hold what the UAS front end asks of the part, as relayed from record 0030 (on its own branch, not read here): `EXECUTE_SCSI` alone translated; the timeout and the queue action carried; a sense room up to 252 bytes; the status passed as its SRB number, a kept one included; the sense copied no further than the SRB's buffer and none under `SRB_FLAGS_DISABLE_AUTOSENSE`; nothing that waits, so the caller's completion is asynchronous; and the hold's bypass carried.

- **`SRB_FUNCTION_EXECUTE_SCSI` only.** Claim and release, the queue's lock, unlock, release and flush, abort, the resets, flush and shutdown are each front end's or side's own, answered before or instead of the call (xHCI98's `uasPdoScsiInside`, `uas_pdo.c` 580-654, and `ntscsi.c`'s `SrbForSlot`, 402-429, answer them before the transport). Another function given here is answered `SRB_STATUS_INVALID_REQUEST`.
- **The CDB:** 1 to 16 bytes, copied; the plan's bytes past it are 0. None, 0 or more than 16: `INVALID_REQUEST`.
- **The data:** none when the SRB's length is 0, whatever its flags; `DATA_IN` alone in, `DATA_OUT` alone out; data with no address `INVALID_REQUEST`. Both bits or neither, with data: question 591.
- **The sense room:** the caller's buffer, 18 to 252 bytes (question 592); outside that, `INVALID_REQUEST`.
- **A held queue:** `SRB_FLAGS_BYPASS_LOCKED_QUEUE` (80000h) carried as the plan's `PastHold`, so a request the class driver sends while it holds the queue (its power path, `SRB_FUNCTION_LOCK_QUEUE`; xHCI98 lets such a request pass its hold, `uas_pdo.c` 24-26, `uas_xport.c` 998-999) passes the hold of the front end or its core; `SRB_FLAGS_BYPASS_FROZEN_QUEUE` (10h) is not that bypass and is not carried, since no queue is frozen (below).
- **The queue action** carried only when `SRB_FLAGS_QUEUE_ACTION_ENABLE` is set, 0 otherwise; the timeout in seconds carried as given, beside the milliseconds of question 593.
- **The status** passed as its SRB number, the sense and queue frozen bits off (`srb.h`'s `SRB_STATUS()` masks both): `ABORTED`, `BUSY`, `NO_DEVICE`, `TIMEOUT`, `SELECTION_TIMEOUT`, `BUS_RESET`, `DATA_OVERRUN`, `REQUEST_FLUSHED`, `INVALID_LUN` and a core's own numbers as they are. Two exceptions: a completion answered 0 (`SRB_STATUS_PENDING`) is a core's fault and is answered `SRB_STATUS_ERROR`, since an SRB completed so reads as not done; and no queue is frozen: neither parent's completion sets the frozen bit of its own (`uas_xport.c` 724-757, as `uas_pdo.c` 22-23 says; `ntscsi.c` 257-288), and both answer `RELEASE_QUEUE` at once (`uas_pdo.c` 631-633, `ntscsi.c` 420-427).
- **A kept buffer:** the caller names the number its core keeps by (the unit core's `RDCUMS_S_KEPT`, 3Fh on `wt/step6`; the UAS core's own), and the answer's `Kept` says that neither the SRB's data nor the caller's request may be freed or reused for the run (question 126). What a front end then does with the IRP is its own, as record 0012, section 7, decides for UAS.
- **The bytes moved** for every request with data, short and failed ones too (record 0027, section 2.2), held to what was asked; 0 with no data.
- **The SCSI status** passed as given.

**Question 590, a short transfer that ended good.** The unit core answers success with fewer bytes than asked (record 0027, section 2.2, citing `rdcumsco.c` 1220-1223), as WINUSB 1.4-pre's NT host passes it (`ntscsi.c` 270-271, `SrbToStatus` taking `SUCCESS` and `DATA_OVERRUN` alike, 205-207); xHCI98's engine answers `SRB_STATUS_DATA_OVERRUN` with the bytes moved, the port drivers' form for an underrun, its IRP left a success (`uas_xport.c` 416-422, 469-471). (a) The core's status passed unchanged, so each kind keeps the answer its own parent was read with; (b) a short success rewritten to `DATA_OVERRUN`; (c) `DATA_OVERRUN` rewritten to `SUCCESS`. **Recommended: (a).**

**Question 591, data whose direction the flags do not say.** `ntscsi.c` takes `DATA_IN` first, so both bits are read as in, and neither as no data, the length dropped (447-453); xHCI98 asks the command's direction of its UAS table (`uas_xport.c` 870-882, `UasCdbDataDirection`) and refuses one it does not know. (a) The kind's direction function where the caller gives one (the UAS front end gives `UasCdbDataDirection`, whose values are the part's), else refused `INVALID_REQUEST`, nothing sent; a function's "none" with data refused as xHCI98 refuses it; (b) as `ntscsi.c`; (c) refused always. **Recommended: (a):** the direction of a command is device-kind logic, the UAS core's table its one place, and a guess sends a write's buffer as a read's or drops data; whether the storage front end's callers send such an SRB at all is read at the upper sides' guest steps.

**Question 592, the sense buffer.** (a) The caller's own, of 18 to 252 bytes, given to the core; at the answer the sense copied into the SRB's buffer only up to that buffer's length, none when it has none, its length is 0 or its flags disable autosense; the autosense bit only with sense so copied; the SRB's sense length the count copied, 0 otherwise (as record 0027, section 2.2); (b) the SRB's own buffer given to the core when it holds 18 bytes or more and autosense is on, the caller's otherwise; (c) as `ntscsi.c` 273-282, which leaves the SRB's sense length as it was when it copies nothing. **Recommended: (a):** one form for every caller, the core's refusal of a buffer under 18 bytes never met (`rdcumsun.h`, `RdcuMsExecute`), and the SRB never claiming sense it does not hold.

**Question 593, the timeout.** An SRB's `TimeOutValue` is seconds for the command; the unit core's `TimeoutMs` is the bound of each transfer of the data and status stages, 0 its own 20 s (`wt/step6`'s `rdcumsun.h`; at this record's base a value other than 0 is refused). (a) The seconds times 1,000, held at 4,294,967,000 ms where more would not fit 32 bits, 0 left 0, and the seconds carried beside them for a front end whose core bounds the whole command (xHCI98's slot, `uas_xport.c` 862-868, which clamps at 7FFFFFFFh); (b) the SRB's timeout ignored, the core's own always; (c) the seconds divided among the stages. **Recommended: (a):** the class driver's bound reaches the core in the core's own terms, no value wraps, and a core with a whole-command bound has the seconds as given.

## 5. What the front end asks of others

| Of | What | State |
|---|---|---|
| This repository, task 1.4 | The URB adapter: `rdcuclle.h` over the bus driver's URBs | Drafted (record 0002, section 9); made since by record 0031's steps 1 and 2 (`src/adapt/rdcuclau.c`, `rdcuclaw.c`), not read yet in a guest |
| This repository, a WDM host of `rdcuclsv.h` | The services over the kernel, shared with the HID and UAS front ends, knowing no kind, in `src/adapt` beside the URB adapter | Named here; made since by record 0031's step 2 (`src/adapt/rdcuclwh.c`) |
| This repository, record 0016, step 6 | `RdcuMsSubmit`, its completion, the class table | On `wt/step6` when this record was written; in `dev` since |
| Record 0027 | The 98 and ME side, and its probe (its section 5) | Plan |
| rdc-usb-windows, tasks 11.21 and 11.22 | The detection, the INF offered only where no storage driver is | Open there |
| rdc-winwdm | `WINWDM.386` loading the image on 95 and the side reaching the I/O Supervisor there (task 5.3); `WDMHOST.SYS` and what it gives an upper side on NT (task 5.2) | Asked there; the NT side's imports held to the names both loaders give (section 11.9), nothing else of them read here |

## 6. Steps

| Step | What | After |
|---|---|---|
| 1 | The SRB part, `rdcumsfs.c` and `.h`, with its host test | Made (section 7) |
| 2 | The WDM host of the services and the URB adapter | Task 1.4's record (record 0031, its steps 1 and 2) |
| 3 | The image: `DriverEntry`, the function device, Plug and Play, the services bound, the notices passed to an upper side; its name approved | Made (section 9), not read yet in a guest |
| 4 | Its first reading, with record 0027's side, on 98 first edition and 98 SE without NUSB, emulator readings (QEMU) | 3; record 0027's probe and its side |
| 5 | Windows 95 (task 5.3) and NT 3.1 to 4.0 (task 5.2) | 4; rdc-winwdm. The NT side built (section 11), with on-demand NT 4.0 emulator readings |

## 7. Tests

**Step 1, as made:** `tests/host/rdcumsft.c` by `scripts/test-msfe.ps1`, the part's every rule of section 4: each function other than `EXECUTE_SCSI` refused, the CDB's lengths, the sense room's bounds, each direction with and without a kind's function (the function asked once, with the CDB, and not asked when the flags say), the timeout's bounds, the queue action with and without its flag, the hold's bypass and the frozen queue's flag beside it, every status passed, pending and the queue frozen bit, both kept numbers and another core's, the bytes moved held, and the sense copy by every bound; and altered copies of `rdcumsfs.c`, each of which must fail. The readings are in `docs/testing/storage-front-end-srb.md`. Host-only; not visible in a guest: no guest runs the part until step 3.

**Step 3, as made:** section 9.6.

**Later steps:** step 4's guest readings, emulator readings, a Bulk-Only stick and a CBI floppy on 98 first edition and 98 SE without NUSB, through record 0027's side.

## 8. What changes, what stays

Changes: `src/basic/storage` gains `rdcumsfs.c` and `.h`; `tests/host/rdcumsft.c`; `scripts/test-msfe.ps1`; the test record; the roadmap's task 5.1 line and questions 588 to 593; record 0016, section 7's storage row is replaced by section 2 when the record is next edited. Stays: the unit core, the slot layer and their interfaces; record 0027's design; the UAS front end's devices per unit.

Step 3 changes: `src/basic/storage` gains `rdcumswd.c` and `.h`; `src/adapt` gains `rdcuclwm.c` and `.h`, and `rdcuclwh.c` and `.h` take `RDCUCL_WH_IF_MATCH` (record 0031, section 11); `scripts/build-msfe.ps1` and its import lists `scripts/imports/rdcumsc.imports` and `rdcumsc.amd64.imports`; `scripts/test-mswd.ps1`, a step of `scripts/build.ps1`; `tests/host/rdcumswt.c` and its small kernel `tests/host/mswdm`; `scripts/build-urbad.ps1` and `scripts/test-urbad.ps1` link `rdcuclwm.c` beside `rdcuclwh.c`; the test record `docs/testing/storage-front-end-image.md`; the roadmap's task 5.1 line and questions 630 to 635; the READMEs of `src/basic/storage`, `src/adapt`, `scripts` and `docs/testing`. Stays: the unit core, the contract's headers, the URB adapter's kernel part and pure part, the SRB part.

## 9. Step 3: the image as made (questions 630 to 635)

`src/basic/storage/rdcumswd.c`, with the upper side's table in `rdcumswd.h`: a WDM 1.0 file that holds no device-kind logic. Linked with the unit core (`rdcumsco.c`, `RdcuMsClass`), `src/common`'s `rdcuclut.c`, `rdcuclsx.c` and `rdcuplat.c`, and `src/adapt`'s `rdcuclaw.c`, `rdcuclwh.c`, `rdcuclau.c` and `rdcuclwm.c`.

### 9.1 The interface the core is given (question 630)

The WDM host binds a function and runs the core's `Attach` for one interface number (record 0031, section 11), and a front end on a hub's device object does not know the number before the bind. **Decided:** the host chooses: `RdcuClWhStart` with `RDCUCL_WH_IF_MATCH` attaches the core to the first interface of the bound set, at alternate 0, that a row of the core's class table matches (`RDCUCL_MATCH`, `rdcuclen.h`: class, subclass and protocol against the interface descriptor, USB 2.0 9.6.5; vendor and product against the device descriptor, 9.6.1); none matching answers `RDCUCL_E_PARAM`, as an `Attach` that refuses. The walk is pure, `src/adapt/rdcuclwm.c`, so it is read on the host; the storage core's table matches class 08h (`rdcumsco.c`, `RdcuMsMatch`), and the core refuses a protocol other than Bulk-Only and CBI itself.

Section 9.8 extends this decision only when the alternate-0 walk finds no match.

### 9.2 The upper side (question 631)

The notices (`RdcuMsUnitArrived`, `RdcuMsUnitLeft`, `RdcuMsMediumChanged`) are defined by the front end and passed to a side table, `RDCUMS_WD_SIDE` (`rdcumswd.h`), chosen at `DriverEntry` from the platform helper's answer (record 0021). At this step no side was made: the I/O Supervisor side (record 0027; tasks 5.4 and 5.3) and the NT side (task 5.2) are their own steps, and until then the log side holds the place of each (the I/O Supervisor side has since been made under record 0034, step 2, and is taken under VMM in the x86 image): a line for each unit that arrives, leaves or whose medium changes, nothing presented to the system and no poll set (`RdcuMsSetPoll` is the side's). The front end keeps the units passed up, at most 16 a device (Bulk-Only's GET MAX LUN answers 0 to 15, Bulk-Only Transport 1.0, 3.2), so a notice of a unit not passed up, or of a host that is not one of its devices, goes nowhere.

### 9.3 Plug and Play and power (question 632)

| Request | What the front end does |
|---|---|
| `IRP_MN_START_DEVICE` | Passed down and waited for; on success, the settings read (9.4), the host made (`RdcuClWhCreate` with `RdcuMsClass`) and started on the device below with every interface and `RDCUCL_WH_IF_MATCH`; the start fails with the host's answer (`RDCUCL_E_NOMEM` as `STATUS_INSUFFICIENT_RESOURCES`, `RDCUCL_E_GONE` as `STATUS_NO_SUCH_DEVICE`, any other as `STATUS_UNSUCCESSFUL`), the host freed |
| `IRP_MN_STOP_DEVICE`, `IRP_MN_SURPRISE_REMOVAL` | The core detached (`RdcuClWhStop`, its `Detach` telling each unit it leaves) and the host freed, then passed down with success set |
| `IRP_MN_REMOVE_DEVICE` | No request admitted from here; the core detached as at a stop (Windows 98 sends no surprise removal, record 0027), passed down, the requests in flight waited for, the device detached from the stack and deleted |
| The queries and cancels of a stop or removal | Success set, passed down; whether a side refuses a query while a unit is in use is that side's step |
| Any other | Passed down untouched |
| Power | `PoStartNextPowerIrp`, then passed down by `PoCallDriver`: the unit core has no suspend or resume entry (`RdcuMsClass`) |
| System control | Passed down |
| Every other major function (opens, controls, SRBs) | Refused `STATUS_INVALID_DEVICE_REQUEST` until a side takes it |

A request in flight holds the device by a count of its own, the removal waiting for it; a request passed down, other than the removal, holds it until it completes (section 9.7): `IoAcquireRemoveLockEx` is in the Second Edition list and not in the first edition's (`scripts/imports/win98-first.exports` and `win98-second.exports`), so the kit's remove lock is not used. The function device is `FILE_DEVICE_MASS_STORAGE`, with no name, and takes `DO_POWER_PAGABLE` from the device below it, set only where that device has it, since a driver is not to be pageable for power above one that is not.

### 9.4 The settings (question 634)

Each of the core's settings (`RdcuMsClass.Settings`: `RdcUsbStorageMaxTransferKB`) is read at the start as a `REG_DWORD`, or a `REG_BINARY` of 4 bytes as a Windows 9x installation file may write a number (as the game pad driver reads its settings, `src/manufacturer/gamepad/rdcupad/rdcupdmd.c`), of its name in the device's driver key (`IoOpenDeviceRegistryKey` with `PLUGPLAY_REGKEY_DRIVER`), the key an installation file's `HKR` writes; a value absent, of another type or of another length reads as the setting's `Default`, and the WDM host holds each to its `Min` and `Max` (record 0031, section 11). No installation file of the image exists yet; the setting is to be written by it and documented in `docs/using/` (`AGENTS.md`) at the step that makes it.

### 9.5 The image (question 633)

**Approved name:** `rdcumsc.sys` (`rdcu`, `ms` for mass storage, as the storage files are named, and `c` for class), within 8.3; no name on any medium read begins with `rdcu` (rdc-usb-windows `docs/names-to-avoid.md`). The name is the maintainers' (`AGENTS.md`, "Names"); the maintainers approved this name in roadmap question 1333. Built by `scripts/build-msfe.ps1` for x86 (MSVC 6.0 with the Windows 2000 DDK) and amd64 (WDK 7.1), with the flags of `scripts/build-urbad.ps1`; its imports held to `scripts/imports/rdcumsc.imports` (38 rows, each in both Windows 98 lists and declared by the Windows 98 DDK's import libraries) and `rdcumsc.amd64.imports` (34 rows). Not packaged and with no installation file at this step.

### 9.6 How step 3 is checked (question 635)

- **The host test** `tests/host/rdcumswt.c`, by `scripts/test-mswd.ps1`: `rdcumswd.c` over a small kernel of the test's own (`tests/host/mswdm`: the kit's names, the test's layouts), with a WDM host, a unit core, a platform helper and a driver below of the test's in place of `rdcuclwh.c`, `rdcumsco.c` and `rdcuplat.c`; and `rdcuclwm.c` on configurations of the test's own. It reads `DriverEntry`'s table and side; `AddDevice` and its failures; the start passed down first, the core bound after it with the settings read and the interface left to the match, and its failures (the bus's, the host's create, the core's attach) leaving no host; the notices to the side and the units kept; the stop, the surprise removal and the removal detaching before passing down; the queries; another request passed down untouched; each request passed down holding the device until it completes (section 9.7); power; a request of the upper sides refused; the match by each field, the set, the alternate and malformed descriptors; no memory left; and altered copies of `rdcumswd.c` and `rdcuclwm.c`, each of which must fail. Built with MSVC 6.0, Open Watcom 2 and WDK 7.1 amd64.
- **The WDM build** `scripts/build-msfe.ps1` (9.5).
- **The readings:** `docs/testing/storage-front-end-image.md`. Host-only so far: the image is not read yet in a guest.
- **Not read on the host:** the real WDM host and core under the image (their own suites: record 0031, section 12; the storage suites), the threads, the stacks' answers to the start and the removal, the registry of a running system. Each is a job of the shared guest queue: the image loaded on 98 first edition and 98 SE without NUSB with a Bulk-Only stick, its log read (the units' arrival, a removal), with record 0031, sections 6 and 12's list read beside it; none read yet in a guest.

### 9.7 A request's hold until it completes (question 757)

As first made, `rdcumswd.c` released a forwarded request's hold when its dispatch returned (`WdRelease` after `IoCallDriver` or `PoCallDriver`, for the stop, the surprise removal, the queries and cancels, any other Plug and Play request, power, system control and the removal itself), so a request a driver below answered `STATUS_PENDING` no longer held the device, and the removal could reach no holds and delete the device while that request was still below, against section 9.3's "the requests in flight waited for".

**Decided (question 757):** every request the front end passes down other than the removal (the stop, the surprise removal, the queries and cancels, any other Plug and Play request, power and system control) goes with this driver's stack location copied to the next (`IoCopyCurrentIrpStackLocationToNext`) and a completion routine, `WdForwardDone`, set for success, error and cancel; the routine marks the request pending where the driver below returned pending (`Irp->PendingReturned`, `IoMarkIrpPending`), releases the request's hold once, and lets completion go on (`STATUS_SUCCESS`). The dispatch returns the answer of `IoCallDriver` or `PoCallDriver` and touches neither the request nor the hold after it. The removal (`WdRemove`) is passed down as a function driver passes it, with no completion routine (`IoSkipCurrentIrpStackLocation`), so no code of this image runs for it once the device is gone: no request admitted, the core detached, the removal passed down, then its hold and the device's own dropped and every request still below waited for, before the device leaves the list, is detached and is deleted, the order of section 9.3 kept; the wait after the removal has gone down lets the drivers below end their outstanding requests at the removal, the order the kit documents for its remove lock (`IoReleaseRemoveLockAndWait` after the removal is passed down; the kit's documentation, not re-read here). The start is unchanged: passed down, waited for and completed by this driver, its hold released after its completion. No import is added: the kit names used are macros of the kit's `wdm.h` (not re-read here, inferred from the import check passing at the same image's build, `docs/testing/storage-front-end-image.md`).

**Not covered:** the routine runs this image's code after it releases the hold, so an unload between that release and the routine's return is not guarded; `IoSetCompletionRoutineEx`, which would guard it, is in neither Windows 98 list (`scripts/imports/win98-first.exports`, `win98-second.exports`). The unload follows the deletion of the last device, which follows the wait; that the gap is never met is inferred, not read.

**Checked by** `tests/host/rdcumswt.c` (section 9.6): the test's kernel carries a pending mark per stack location and reads it as completion goes up, as the kernel does; a power request, a system control request, another Plug and Play request, a query and a surprise removal are each held below while the device is removed, and the removal must complete each before the device is deleted, each with its pending mark carried up; a removal answered later below leaves the device deleted without waiting for itself, and its later completion runs no routine of the front end's; requests completed at once before them must release once. The front end as first made fails these (10 failures); eight altered copies of `rdcumswd.c` (the pending mark not carried, the hold never released or released twice, the hold released at the dispatch's return, the Plug and Play, power and system control paths each releasing early, and a routine set on the removal) must each fail.

### 9.8 A class found only at a non-zero alternate (question 1177)

The real Transcend StoreJet, ASMedia 174C:5106, offers Bulk-Only at interface 0 alternate 0 and UAS at interface 0 alternate 1. Its captured interface descriptors are `09 04 00 00 02 08 06 50 00` and `09 04 00 01 04 08 06 62 00`. Its SuperSpeed configuration is 121 bytes (`09 02 79 00 01 01 00 c0 00`); the verbatim device and configuration bytes are held as facts in `tests/host/rdcusjcf.h`. The report in `docs/issues/uas-real-drive-alternate-1.md` reaches SET_CONFIGURATION but no SET_INTERFACE: the alternate-0-only match refuses before the engine's Attach.

**Decided under the maintainers' standing instruction**: keep section 9.1's first pass unchanged, in configuration order over alternate 0, within the bound set and against the class table. Only if it finds nothing, walk again in configuration order over non-zero alternates within the same set. Return the first matching interface number; the core's Attach still selects its alternate. A table with no rows takes the first alternate-0 interface, or the first non-zero alternate only when none at alternate 0 exists. Both passes stop at bLength below 2 or a descriptor extending beyond ConfigLength. No descriptor beyond that boundary is read.

Every successful alternate-0 choice, the set mask, class-table comparisons, bind, pipe operations and core selection stay unchanged. No contract or INF change is needed. This supersedes only the no-match outcome of question 630. Record 0037, section 2's inference about every bound UAS interface having protocol 62h at alternate 0 is disproved by this observation.

**Checked on the build host:** the matcher suite uses the captured configuration, the storage class row, alternate-0 preference over an earlier alternate-1 match, an alternate outside the set and malformed input before a later match. An altered copy removes the preference. The engine suite passes the StoreJet through the matcher before Attach at SuperSpeed and High Speed, checking alternate 1, Pipe Usage routing, streams and discovery. The WDM host suite checks the match reaching Attach and SELECT_CONFIGURATION at alternate 0 followed by SELECT_INTERFACE at alternate 1 with four pipes. The original matcher must refuse the StoreJet cases; the one-pass matcher must fail the preference case. The scripts and images are recorded in `docs/testing/uas-front-end.md`. The later [real-drive High Speed guest readings](../testing/uas-front-end.md#real-drive-high-speed-passes) passed. The [physical StoreJet's streamed SuperSpeed UAS reading](../testing/storejet-release-1.md#superspeed-uas-attempt-on-the-windows-test-host) was blocked on the Windows QEMU host and is deferred to [release 2 task 4.8](../roadmap-release-2.md#phase-4---uas).

## 10. Questions

Each is also a numbered question of `docs/roadmap.md`, decided not by the maintainers' own choice but under their standing instruction, by its recommended option.

- **588. Where the image runs, and a device for each unit** (section 2). (a) The function device on each interface and its upper sides, no device for a unit for a WDM disk class, since no system it is installed on has one above it, record 0027's unknown U2 (a child device to announce a unit to the I/O Supervisor) left to its probe (recommended); (b) also a device for each unit on 2000 and later, beside `usbstor.sys`; (c) a device for each unit everywhere, the upper sides on top of them. Decided: (a).
- **589. One SRB part** (section 4). (a) `rdcumsfs`, pure, over the unit core's request form, `EXECUTE_SCSI` only, for the UAS front end, the 98 and ME side and the NT side (recommended: the four details of section 1 are settled once); (b) each translates its own, as the parents do; (c) the translation inside the unit core, which then knows a system's request. Decided: (a).
- **590. A short transfer that ended good** (section 4). (a) The core's status unchanged (recommended); (b) rewritten to `DATA_OVERRUN`; (c) `DATA_OVERRUN` rewritten to `SUCCESS`. Decided: (a).
- **591. Data whose direction the flags do not say** (section 4). (a) The kind's direction function, else refused (recommended); (b) as `ntscsi.c`; (c) refused always. Decided: (a).
- **592. The sense buffer** (section 4). (a) The caller's own, 18 to 252 bytes, copied back bounded, the SRB's sense length the count copied (recommended); (b) the SRB's own where it is large enough; (c) as `ntscsi.c`. Decided: (a).
- **593. The timeout** (section 4). (a) Seconds to milliseconds held at what fits, the seconds carried too (recommended); (b) ignored; (c) divided among the stages. Decided: (a).
- **630. The interface the core is given** (section 9.1). (a) The WDM host's match of the class table's rows on the bound set at alternate 0, `RDCUCL_WH_IF_MATCH` (recommended); (b) the front end reads the configuration before the start; (c) the first interface of the set. Decided: (a).
- **631. The notices before any upper side** (section 9.2). (a) A side table chosen by the platform helper, the log side in each side's place until it is made (recommended); (b) the image waits for the sides; (c) a device for each unit now. Decided: (a).
- **632. Plug and Play and power** (section 9.3). (a) Start down first then bind; stop, surprise removal and removal detach before going down; queries succeed; power passed down; the upper sides' requests refused; a count of its own for the requests in flight (recommended); (b) queries refused while a unit stands; (c) the core bound through a stop. Decided: (a).
- **633. The image's name** (section 9.5). (a) `rdcumsc.sys` (recommended, a proposal: the name is the maintainers'); (b) `rdcustor.sys`; (c) `rdcumass.sys`. Decided: (a), as a proposed name.
- **634. Where the settings are read** (section 9.4). (a) `REG_DWORD`s, or `REG_BINARY`s of 4 bytes, in the device's driver key, a value of another form read as its `Default` (recommended); (b) the service key's `Parameters`; (c) none until the installation file. Decided: (a).
- **635. How step 3 is checked** (section 9.6). (a) The WDM build with the import check, the host test over a small kernel of the test's own with altered copies, the guest readings as queue jobs (recommended); (b) guest readings alone; (c) the build alone. Decided: (a).
- **656. One executor for the slots on the NT side** (section 11.2). (a) The side's own thread for the slot layer's turns, a gate held by whoever runs the slot layer (the core's own `Work` among them), each unit core call made on its instance's executor, directly or carried there and waited for (recommended); (b) a slot layer for each instance; (c) one executor for every instance in the WDM host. Decided: (a).
- **657. The SCSI port's number** (section 11.3). (a) The first `\Device\ScsiPortN` no device has, no count raised (recommended); (b) `IoGetConfigurationInformation` asked of rdc-winwdm and the count raised as WINUSB 1.4; (c) a number from a setting. Decided: (a).
- **658. The side in the front end** (section 11.1). (a) The side table's `Begin`, `Request`, `Class` and `Pinned`, the side's requests asked first by every dispatch routine, the NT side under NT in an x86 image (recommended); (b) a driver object of the side's own; (c) the front end recognising the side's device. Decided: (a).
- **659. The NT side's settings** (section 11.8). (a) The defaults until the installation file (recommended); (b) read from the driver key; (c) read from the service key's `Parameters`. Decided: (a).
- **660. SRBs on the NT side** (section 11.4). (a) `EXECUTE_SCSI` through the SRB part with a sense room of 18 bytes and no direction function, the other functions as WINUSB 1.4, the claims under a lock, data outside its MDL given no address, the SRB's timeout not carried (recommended); (b) WINUSB 1.4's translation as it stands; (c) the part for every function. Decided: (a).
- **661. The inquiry data** (section 11.5). (a) A snapshot taken on the side's thread, the slots frozen first under the gate, refused above `PASSIVE_LEVEL` (recommended); (b) the slots read on the request's thread; (c) the freeze asked of the next turn by a flag. Decided: (a).
- **662. The pass-through** (section 11.6). (a) Ranges checked with no sum that wraps, data out within the bytes given and data in and the sense within the bytes taken back, the rest of the output cleared, the checked values used after the command, data of no direction refused (recommended); (b) as WINUSB 1.4; (c) refused. Decided: (a).
- **663. What the NT side does not carry, and its kit header** (section 11, "Not carried", and 11.7). (a) No page lists, no Windows 2000 and XP branches, no control device's eject, no priority raise, `ntddk.h` for the volume block (recommended); (b) each carried as it stands; (c) `wdm.h` with the volume block's fields declared here. Decided: (a).
- **664. The x86 image's imports against rdc-winwdm's loaders** (section 11.9). (a) Each held to `winwdm-surface.exports` in the build (recommended); (b) the Windows 98 lists alone; (c) a list of the side's own. Decided: (a).
- **665. How task 5.2 is checked** (section 11.10). (a) The host test over a small kernel of the test's own with altered copies, the front end's test, the build with the surface check, the guest readings as queue jobs (recommended); (b) the guest readings alone; (c) the build alone. Decided: (a).
- **757. When a request passed down gives up its hold** (section 9.7). (a) In a completion routine of the front end's, once, the pending mark carried up, for every request passed down but the removal; the removal passed down with no routine, then its hold and the device's dropped and every other hold waited for (recommended); (b) at the dispatch's return, as first made; (c) the removal waiting for every hold before it goes down, the other requests as (a). Decided: (a).

## 11. Task 5.2: the upper side on Windows NT 3.1 to 4.0, the virtual SCSI port (questions 656 to 665)

`src/basic/storage/rdcumsnp.c` and `rdcumsnp.h`, the side, and `rdcumsns.c`, the slot layer built for it: the virtual SCSI port through which NT's `disk.sys` and `cdrom.sys` find and reach the USB mass storage slots, in the x86 image alone (no NT before Windows 2000 runs a 64-bit image, `rdcumswd.h`), hosted on NT 3.1 to 4.0 by rdc-winwdm's `WDMHOST.SYS` (task 5.2). Built with its host test and the image's WDM build. The on-demand NT 4.0 reads are in `docs/testing/storage-nt-side.md`.

**What was read for it:** WINUSB 1.4-pre, by reading, nothing run: `src/nt/src/ntscsi.c` (SHA-256 `c6b0ab4355135e5ef443f1e5fa49be530b368851db7a019911582b10e6d5fbea`, 689 lines), its branch without `USB_WDM`; `src/nt/src/ntmain.c` (`f1d9c7189356ac2e04f1692ebc1e7b4e9013a1e0782289b33584451621afa62e`), the dispatch of its port device's requests and its worker (160-175). This repository: `src/basic/storage/rdcumssl.c` (the slot layer: the internal request 4 at 720, `UsbScsiInit` 830-847, `UsbScsiFreeze` 850-856, `UsbScsiGetSlot` from 858), `src/adapt/rdcuclwh.h` (an executor for each instance, 13-16), `scripts/imports/win98-first.exports`, `win98-second.exports` and `winwdm-surface.exports`.

**Carried, function by function,** not by a range map: `NtScsiCreate` (49-105) as `NtPortCreate` and `NtBegin`; `NoteClassDevice`, `ClassDevAlive` and `OsScsiMediaChange` (124-200), the class drivers' devices remembered and marked for verification at a medium's change; `SrbToStatus` (202-216); `LogFailure` (224-255); `SrbDone` (257-288); `CompleteSrb` (290); `SrbData` (341-357); `NtScsiSrb` (361-378); `SrbForSlot` (395-468); `GetInquiryData` (470-503); `PassThrough` and `PassThroughAt` (510-605); `NtScsiDeviceControl` (from 635); from `ntmain.c`, the port device's opens, closes and cleanups answered with success, its device controls and SRBs passed to these, anything else refused. What changed is in the subsections below.

**Not carried** (question 663): the page lists (`SrbPages`, 300-339: the unit core takes an address, record 0016, section 19); the Windows 2000 and XP branches (`USB_WDM`), since this side runs on NT 3.1 to 4.0 alone; the control device's eject (`NtCtlEject`, 607-633), a request of WINUSB's own control device, which this image does not make; the setting `MaxPartitions` (100), its default fixed (11.8); the worker's raise of its own priority to `LOW_REALTIME_PRIORITY` (`ntmain.c` 167) and its shorter wait where a poll asks for one (169): the side's thread waits its longest wait, 200 ms, or a wake (11.2).

### 11.1 The side in the front end (question 658)

The side table of section 9.2 gains four members (`rdcumswd.h`): `Begin`, called at `DriverEntry` once the dispatch table stands, with the driver object, its failure failing `DriverEntry` with its status; `Request`, asked first by every dispatch routine of the front end (`WdSideTakes`, `rdcumswd.c` 378), which takes a request on a device of the side's own and leaves every other untouched; `Class`, the class table the front end binds an interface with in place of `RdcuMsClass`; and `Pinned`, which clears `DriverUnload` once `Begin` has succeeded, since the side's device and thread stand for the system's run. The log side has none of them. `WdSideFor` (`rdcumswd.c` 101) takes the NT side when the platform helper answers NT and not VMM, in an x86 image; under VMM the x86 image, built with `RDCUMS_WD_IOS`, takes the I/O Supervisor side of record 0034 first, and the log side when that side is not taken (`RdcuMsIvSide` returns NULL); the log side also stays in an amd64 image and when the platform is not sure. NT is not asked its version: under NT the front end is installed only on NT 3.1 to 4.0 (task 5.1). (a) As above (recommended: the side's device lives on the image's driver object, so the front end's dispatch asks the side first); (b) a driver object of the side's own, which `WDMHOST.SYS` would have to load as a second image; (c) the side's requests recognised by the front end itself, which would then know the side's device.

### 11.2 One executor for the slots (question 656)

The slot layer is entered by one at a time, its executor one for the image (record 0016, section 5; question 307). The WDM host gives each instance an executor of its own, which runs the core's `Attach`, `Work` and `Detach` (`rdcuclwh.h` 13-16), and the unit core's calls marked "work" are to be made on the executor of the instance whose unit they name (`rdcumsun.h`). The side joins the two:

- **One thread of the side's own** (`NtThread`, made by `NtBegin` with `PsCreateSystemThread`) runs a turn of the slot layer's service (`RdcuMsNtTurn`: its queue, then the media work of its slots) at each wake (`RdcuMsSlWake`, the slot layer's hook) and every 200 ms, the longest wait of WINUSB 1.4's worker (`ntmain.c` 169).
- **A gate** (`NtGate`, a synchronization event) is held by whoever runs the slot layer: the side's turn, an instance's attach and detach (`NtAttach`, `NtDetach`, which put the slot layer's `RdcuMsSlAttachBegin`, `RdcuMsSlAttachEnd` and `RdcuMsSlDetachEnd` around the core's own entries), and the inquiry's freeze (11.5). `NtRunner` names the instance the slot layer runs for.
- **The slot layer's calls of the unit core** are renamed in `rdcumsns.c`, which includes `rdcumssl.c` whole and unchanged, to the `RdcuMsNt*` calls of `rdcumsnp.h`. Each is made directly when the instance whose unit it names is `NtRunner`; otherwise it is given to that instance (`NtCarry`), its executor woken (`RdcuClWakeWork`), made by the side's class table's `Work` (`NtWork`) and waited for. A call for a unit no instance holds answers as for a unit gone (`Gone` set, `RDCUMS_S_NO_DEVICE`, `RDCUCL_E_GONE`).
- **The side's work entry** (`NtWork`): with a call given, it makes that call alone and asks to be called again at once (`RDCUCL_WORK_PASS_DONE`, `not_before` now); otherwise it takes the gate (making the calls given while it waits), runs the unit core's `Work` with the slot layer held for the instance, and gives the gate back. So a notice the core makes from its `Work` (`rdcumsun.h` allows one there) passes on with no wait, and no call is made for the slot layer while the core is inside its entry, where `rdcumsun.h` allows only the information, poll, attention and kept-sense calls.
- **A detach waiting for the gate** makes each call given to it while it waits (`NtGateTake` with the instance), since the holder may be waiting for exactly that call; an attach waits plainly, its instance holding no unit yet.
- **Whether the slot layer is already held for the instance** is the instance's own mark, `Held`, set and read on its executor alone (in its attach, detach and work entry, around a call made for it, and while a notice holds the gate), not `NtRunner`: a holder carrying a call to the instance names it in `NtRunner` while it waits. A notice made outside all of these (none is expected) is logged and takes the gate itself, making the calls given to the instance while it waits (`NtNoticeHold`).

(a) As above (recommended: the slot layer and the unit core both unchanged, each call on the executor its rule names); (b) a slot layer for each instance, each disk under a port of its own, against question 307's one table; (c) one executor for every instance in the WDM host, a change of record 0031 for one side. Not read on the host: two threads at once (the test runs one, 11.10).

### 11.3 The port device (question 657)

`\Device\ScsiPortN` and its link `\DosDevices\ScsiN:`, as WINUSB 1.4 makes them, with its capabilities (1 MB transfers, word alignment, no tagged queuing, programmed I/O). WINUSB 1.4 takes N from the configuration's count of SCSI ports and raises the count (`ntscsi.c` 51, 62, 87). `IoGetConfigurationInformation` is in both Windows 98 lists but not among the names rdc-winwdm's loaders give a driver (`winwdm-surface.exports`), so the side takes the first N from 0 to 63 whose name no device has (`IoCreateDevice` answering `STATUS_OBJECT_NAME_COLLISION` for the others) and raises no count. The NT 4.0 image reading below answers how that system walks the ports. The other systems' class scans have no image reading here.

**When the class drivers look.** NT's disk class driver is a boot start service in the group "SCSI Class" in the installed systems' registry (read in the NT 3.51 and NT 4.0 guest images' `SYSTEM` hives: `Scsidisk` on 3.51 and `Disk` on 4.0, `Start` 0; the CD class drivers `Scsicdrm` and `Cdrom` are system start, `Start` 1), and it asks the ports for their units at its own start. Every boot start driver has started before any system start driver is loaded, so a port made after that start is not found by the disk class. Under `WDMHOST.SYS` the side's port is made when the host loads the image, so the disk class's automatic boot scan finds it only in the boot case: `WDMHOST.SYS` a boot start service in "SCSI miniport" taking the hosted images from rdc-usb-windows's boot piece `rdcuboot.sys` (rdc-winwdm's design record 0035, sections 2 and 5; rdc-usb-windows's design record 0068, section 3). The host started on demand (`HOSTCTL start`) or as a system start service (`HOSTCTL boot`) is too late: on NT 3.51 under `WDMHOST.SYS` started after log on (an emulator reading, single), the side made `\Device\ScsiPort1` and its slot held the stick, and no drive letter came. (a) The first free number, no count raised (recommended: every call within what `WDMHOST.SYS` gives); (b) `IoGetConfigurationInformation` asked of rdc-winwdm and the count raised as WINUSB 1.4 does; (c) a number from a setting.

**The NT 4.0 class scan, read again.** The installed Disk and Class2
images (4.0.1371.1) from the NT 4.0 emulator base show that Class2 opens successive
ScsiPort names until a lookup fails (ScsiClassInitialize, offsets
1F8Fh to 2001h from the image base). Disk handles
IOCTL_DISK_FIND_NEW_DEVICES by entering the same initialization path
as at boot (offsets 17A4h and 1D08h). Disk returns the status
from ScsiClassInitialize to the loader (0EE0h to 0F4Bh). Class2
returns STATUS_NO_SUCH_DEVICE when none of the port callbacks reports
success (1FF1h to 200Eh). Thus this image cannot successfully start
with no disk. The NT 4.0 kernel (4.0.1381.1) makes the driver object
temporary on failed boot initialization (C3564h to C35A2h).
The IDE-only readings below cover what happens on a subsequent load.
The NT 3.51 Scsidisk image (3.51.1025.1) has its own consecutive
port loop and returns the same no-device status if every callback
fails (2113h to 21F1h).
The storage side's
IOCTL_SCSI_RESCAN_BUS answer is success on its own port; this does
not invoke the class scan.

**The late port.** The maintainers chose the class rescan and kept the
boot-start route (maintainers: "option B, with option A kept"). The side
reads the existing host service's Start value above the hosted driver's
registry key (WDMHOST\Drivers\<service>). It asks for a rescan on a
system, automatic or demand start. A boot-start host, another loader, an
unreadable start value and the read-only probe keep the original path.
The xHCI boot reading on NT 4.0 made SCSI port 2 and read the stick
(storage-nt-side.md, "Hosted Windows NT 4.0 attachment").
Hosted boot packages on NT 3.1, 3.5, 3.51 and 4.0 require the host's
system-module fallback (rdc-winwdm record 0035, section 5), since the
loader can call the host before it fills its loader record.

A disk arrival or media change requests a rescan. The slot executor
starts a separate passive system thread for the request. Disk may wait
on inquiry and I/O served by the slot executor, so neither that executor
nor a shared worker waits for the IRP. The rescan thread waits until the
IRP completes, retaining its event, status block and file reference for
as long as Disk can use them. A stuck request can hold this one thread
for the lifetime of the image.

The scan thread holds no slot gate across a native driver call. It
looks up numbered Harddisk Partition0 devices, through 63, and sends
IOCTL_DISK_FIND_NEW_DEVICES with the first referenced Disk or Scsidisk
file object. Atdisk and other owners cannot receive that request. Each
new notice either queues a scan or leaves a single pending pass while a
scan is active. A pass can run again only for another notice. A later
arrival or replug remains eligible after a successful pass. A removal
notice alone queues a cleanup pass without a rescan. Removal can proceed
during the wait, and the pinned port answers against its current slots.
Repeated lookup, allocation and thread creation errors are logged once
per port.

On an IDE-only system there may be no class-owned disk. The maintainers
chose option 1 for the IDE-only case: load the native class with
ZwLoadDriver from the passive scan thread.
The installed system's CurrentVersion value under Windows NT in the
Software hive uses exact comparisons. It selects Disk for `4.0` and
Scsidisk for `3.51`, either `3.5` or `3.50` (NT 3.50), and either
`3.1` or `3.10` (NT 3.1).
The earlier gate refused `3.50` and `3.1` before opening the class
service (wwusb4-nt35-xhci-msc-r3 and wwusb4-nt31-xhci-msc-r3).
The NT storage host suite checks the service reads, load and rejection
of unsupported strings. The late-start guest readings are still owed on
NT 3.50 and NT 3.1 (task 5.2-R), alongside an NT 4.0 boot with the host
set to `Start=1` and a disk present before the Software hive loads.
The scan thread reports a failed CurrentVersion read, a malformed value
or an unsupported version once per port. It reads the native service's
existing Start and Type after selecting a class. Missing, malformed,
disabled or non-kernel services are reported and left intact.

A new disk arrival permits one attempt. During a hosted boot, including
a late-start (`Start=1`) NT 4.0 boot, a CurrentVersion key open that
returns STATUS_OBJECT_NAME_NOT_FOUND or STATUS_OBJECT_PATH_NOT_FOUND
indicates that the Software hive may still be loading. The scan thread
logs the start of the wait once. The side's PASSIVE_LEVEL executor uses
its existing clock and turns to queue a disk rescan with another load
attempt every 2 seconds for the first 120 seconds from the initial
missing-hive result. At 120 seconds it logs the change to one attempt
every 30 seconds and continues at that cadence while a disk unit remains
and the key is missing (maintainers). With a class disk already present,
the first scan still reads CurrentVersion (to set the NT 3.1 zero
partition number allowance, record 0091); if the key is missing it keeps
the same wait and defers the letter pass until the hive appears. The
wait ends when no disk unit remains, the version is read or a load
attempt reports any other result. A missing CurrentVersion value and other failures still get one
attempt per disk arrival. Media changes and scan completion do not re-arm
the load. The retry uses no timer, DPC or new import. The NT storage host
suite checks both retry cadences, the transition across clock wrap, class
load and discovery, disk removal and the distinction between a missing
key and a missing value.

After success or STATUS_IMAGE_ALREADY_LOADED the
thread looks for a class-owned disk again, reports the result, and uses
the rescan IOCTL when it finds one. Already-loaded with no class disk
has its own diagnostic. The hosted x86 image uses the native
ZwLoadDriver name through WDMHOST.SYS. The same name binds on Windows 95
to the WINWDM.386 refusal stub. The late NT path is the only caller.

On NT 4.0 a successful late class rescan can create Partition0 while the
batch still reports no drive letter. The system assigns boot letters at
startup. The late scan checks for new native disk names after class load
or rescan and asks the disk class for its SCSI address to establish the
port and slot. The sampled Class2 4.0.1371.1 and Scsidisk 3.51.1025.1
answer IOCTL_SCSI_GET_ADDRESS from their device extensions. Only disks
discovered by this late path take its letters. Each scan pass can report
refused or mismatched addresses, malformed layouts, layouts with no
eligible volume, and attempts to link Partition0. A well-formed address
from another port is informational. Failures to read a valid address
and rejections on this port are errors.
The drive layout from Partition0 supplies partition numbers and types.
A successful empty layout permits a Partition0 letter, including on
blank, media-ready disks whose layouts are empty. A single entry permits
the same letter if its offset and hidden sectors are zero, its length is
positive, its boot flag is clear, and its type is PARTITION_ENTRY_UNUSED,
PARTITION_FAT_16 or PARTITION_HUGE. Other layouts use the numbered path.
A FAT12 or IFS entry can receive a numbered letter if the class reports
it as recognized with a valid nonzero partition number. A FAT12
whole-disk entry without such a number reports no recognized partition.

**Loading the native class after a failed boot start.** An IDE-only
NT 4.0 emulator run found Atdisk's Harddisk0, no SCSI class disk and
STATUS_IMAGE_ALREADY_LOADED from the Disk service. In the x86 NT 4.0
and 3.51 base kernels, the boot path calls DriverEntry (RVAs C3564h
and ACFE5h) and makes the driver object temporary on failure
(C359Dh and AD002h), without unloading the image there. Its loader
entry remains after the boot attempt. The native load path calls
MmLoadSystemImage before allocating a driver object (6A317h and
5ADAAh). The memory manager compares the supplied full path against
the loaded entry's FullDllName case insensitively (78325h to 78335h
and 65D8Ah to 65D9Ah) and returns C000010Eh for a match (78435h and
65E79h). NT 4.0 SP6a does the same at 7D184h to 7D194h and 7D294h.
Changing the filename's case cannot distinguish the images.

The native load also checks the service-derived name against flagged
loader entries (NT 4.0 6A12Bh to 6A142h, NT 3.51 5ABD1h to
5ABE7h). The alias service has a distinct name for that check.
On NT 3.51 the ImagePath reader adds the SystemRoot prefix to a
relative path (5AC58h to 5ACF3h). It passes paths beginning with a
backslash through to MmLoadSystemImage, which passes the name to
ZwOpenFile (5ADAAh and 65CEBh). SystemRoot and DosDevices paths use
the corresponding object-manager names, as do full Device paths.
NT 3.51 creates DosDevices at ACB77h to ACBBAh. NT 4.0 creates
the two-question-mark directory at CB3EDh to CB428h and handles
the legacy DosDevices name from CB488h. A path whose leading
directory is absent fails the object-manager lookup.

The NT 3.51 guest returned C000003Bh with the image symbolic link and
all the registry values in place. Its ObjectName reader copies from
the registry reply header toward the data, then hands the header to
ObCreateObject as the name string (5A61Bh to 5A65Eh, 5ADFAh).
The zero title index is the first character. A rootless name without
a leading backslash produces C000003Bh (797F8h to 79810h). The
alias omits ObjectName on NT 3.51, so the native loader builds the
driver name from the service leaf (5A663h to 5A781h). The NT 4.0
alias uses the original ObjectName as before. The scan accepts the
service-derived owner only for the NT 3.51 alias it loaded.

After the ordinary load returns C000010Eh and a fresh lookup still
finds no class disk, the scan creates its own volatile demand-start
key and an object-manager symbolic link for the inbox drivers
directory. The image path keeps the native basename. A configured
image path or object name outside the inbox defaults leaves the
ordinary result in place. The scan releases the slot gate before both
loads, and checks disk presence before creating the alias and again
before loading. A foreign object collision leaves the other owner's
object untouched. If a load fails or is deferred after creating the link and key, the
scan removes them and closes its handle. After a collision or failed
cleanup, the next attempt uses numbered names so it can proceed
without altering an existing object. A failed load with clean
cleanup can reuse both names. The unused names expire with the
boot session.

Before alias retention, the NT 4.0 guest loaded the alias and published
class disks, and the loaded service key returned C0000121h on deletion.
On success, keep
the volatile service key and image link until reboot so that the
class can reopen its RegistryPath or ImagePath. The alias uses the
class defaults for Parameters. It copies neither installation tuning
nor system files and changes neither installed service. The UAS
image has no caller of the alias path.

The loader unwinds a failed DriverEntry. The inbox Scsidisk and Disk
entry paths report success only after at least one disk creation
succeeds (Scsidisk 21E0h to 21ECh and 2341h to 234Eh, Disk FF3h
to 1003h and Class2 1FF1h to 200Eh). Those paths create Partition0
(Scsidisk 24EAh to 253Eh, Disk 1180h to 11A2h). If the first lookup
cannot open a class disk after a successful alias load, the scan
retains the vacant names across later arrivals and checks again. The
class must supply an accessible device to receive FIND_NEW_DEVICES.
A pull, lookup failure or media change cannot trigger another alias
load after success. Once a disk is visible the usual owner, SCSI address and
partition checks and the rescan of an existing class disk apply.

The remaining boot image has no supported public entry for creating
and initializing a replacement driver object on these kernels.
Both export ObCreateObject and IoDriverObjectType, but the I/O
manager itself fills the object and its private extension, supplies
the registry path, and owns image and object cleanup. Calling an
entry out of the old image would rely on those private contracts
and on the lifetime of its initialization code. An RDC disk class
would also need to supply the partition, volume and class behavior
already available in the inbox driver. Rebooting remains the boot
route. The alias uses no system-file copy and changes neither
installed service. ZwCreateKey and ZwDeleteKey are available in
both native kernels, both Windows 98 import lists and both WINWDM
loaders.

Host tests exercise both service versions, retries after collisions
and failed cleanup, and a successful alias whose first disk lookup
fails. They check that the next arrival uses the existing image and
that a class disk appearing after C000010Eh bypasses the alias.
One NT 4.0 IDE-only xHCI emulator reading reached a class disk, D:,
and both file comparisons. NT 3.51 still owes this reading.

**Loading the CD class late (task 5.11).** Without this step a USB CD or DVD
drive under the host started after log on gets no drive letter on NT 3.51
and 4.0, whether the system had an ATAPI CD drive at boot, had none, or had
its system disk on Atdisk with no ATAPI port: the port and the slot (type 5)
were made and the guest found no volume (emulator readings, single each,
`docs/testing/storage-nt-side.md`, "A USB optical drive before the CD class
late load"). The side asks the disk class to rescan, and loads it, for disk
units only. The CD class (`Cdrom` on 4.0, `Scsicdrm` on 3.1 to 3.51; `Start`
1 in the installed hives, `DependOnGroup` "SCSI miniport") is not asked.

What the installed images do was read from their code, by disassembly at the
RVAs given (not run):

| | NT 3.1 `scsicdrm.sys` | NT 3.50 `scsicdrm.sys` | NT 3.51 `scsicdrm.sys` | NT 4.0 `cdrom.sys` over `class2.sys` |
|---|---|---|---|---|
| SHA-256, first 16 digits | `0ea1131a2bbda439` | `f25a02ab133bca3e` | `ea953b83c9d3a746` | `35dc86246a939e99`, `5b2812f937e88579` |
| Walks `\Device\ScsiPort0` on, to the first name not found | 3859h to 38E2h | 2C7h to 34Ch | 180Ah, back to 1787h | class2 1F8Fh to 2001h |
| Takes a unit of type 5 not claimed (inquiry entry, offset 3) | 3984h to 3991h | 3DBh to 3E8h | 189Bh to 18A8h | 365Ah to 3670h |
| Claims it at the port before the device is made; goes on past a refusal | 39A5h | 499h, 3FBh to 3FDh | 1954h, 18BDh | 36FCh, 368Dh |
| Names it `\Device\CdRom<n>`, n the configuration's CD-ROM count | 3A40h on | 4AFh, 50Dh | 1967h, 19C2h | 3712h, 3736h |
| Raises the count only for a device made | 39AEh | 404h | 18C4h | 3693h |
| Entry reports `C000000Eh` with no device made | 38E8h to 38F4h | 352h to 359h | 1812h to 1819h | class2 2003h to 2009h |
| Answers `IOCTL_SCSI_GET_ADDRESS` with port, path, target, LUN and 8 bytes | 27BBh to 281Fh | 2922h to 298Dh | 1320h to 138Bh | class2 15DCh on |

It follows that a second instance of the class leaves the drives already
claimed alone, takes the USB drive, and gives it the next free number; that
the names in use have no gap, so a lookup from `CdRom0` may stop at the first
name not found; and that the class device itself says which slot it serves.
The images look at the ports in their entry only, as far as this reading of
the code went: no other caller of the port walk was found. NT 4.0's
`cdrom.sys` does not import `ScsiClassFindUnclaimedDevices`, by which
`disk.sys` answers `IOCTL_DISK_FIND_NEW_DEVICES`. The guest readings of task
5.11-R are what shows the whole path to work.

**The slots.** A disk slot that is empty answers as a removable disk and is
claimed by the disk class, and after the first inquiry the slot layer refused
a unit that is not a disk any slot of no fixed type. A CD drive that came
later than the first scan therefore had no slot, and one that came first took
a slot from the disks. This side now splits the slots (`UsbScsiSplitSlots`),
and its port has all eight targets:

- targets 0 to `RdcUsbStorageMaxDisks` less one (four by default) are the
  disk slots, as before, for disks alone;
- the rest are for the units that are not disks. Such a slot answers INQUIRY
  with peripheral qualifier 3 and type 1Fh (no unit) until its first unit
  comes, so no class claims it; it takes that unit whether or not the classes
  have looked, and holds only units of the same type from then on, since a
  class device may stand on its target. It shows no placeholder disk.

With the setting at 8 no such slot is left and a CD drive is refused with a
log line; this side takes the default (section 11.8, question 659). The
port names target 7 as its initiator in the inquiry data too; none of the
four class images' port walks compares a unit's target with it. The host
test runs a drive on each of targets 4 to 7 (its slot, device, letter,
requests and registration); the guest readings hold one USB CD drive and
cover target 4 alone. WINUSB
1.4 put any unit into the first free slot. A host of the slot layer that does
not ask for the split keeps that rule and its slot count (record 0112).

**The rule**, for a slot whose unit is type 5:

1. The arrival of a type 5 unit queues the scan with a CD reason beside the
   disk reasons. The scan thread runs it after the disk work, with the slot
   gate free, as the disk work is run. A CD arrival alone does no disk work.
   A media change of a type 5 unit queues nothing.
2. The scan opens `\Device\CdRom0` on, to the first name not found (at most
   64), for attributes only, so that nothing is mounted. It keeps the devices
   whose driver is `\Driver\Cdrom`, `\Driver\Scsicdrm` or a CD alias of the
   side's, and asks the class device for its SCSI address. An address on this
   port, path 0, LUN 0 serves the slot of its target. An address that cannot
   be read is logged, and that device serves none.
3. If a present type 5 slot has no such device, the side loads the CD class.
   The version read of the disk class selects the service: `Cdrom` for 4.0,
   `Scsicdrm` for 3.1, 3.10, 3.5, 3.50 and 3.51. A missing service or `Start`
   value, a `Start` of 4 or a `Type` other than 1 is logged and left as it is;
   nothing is enabled. The ordinary load (`ZwLoadDriver` on the service key)
   is tried first and the lookup repeated. Any status but success and
   `C000010Eh` ends the attempt until the next arrival.
4. When that load answers `C000010Eh` (the image is loaded, running for
   another drive or left by a failed boot attempt) and the lookup still finds
   no device for the slot, the side loads a CD alias, as the disk alias of
   this section and record 0098: a volatile key named `RdcUsbCdClassAlias`,
   under `Services` on NT 4.0 and under HARDWARE on NT 3.1 to 3.51, with
   `Type` 1, `Start` 3, `ErrorControl` 0 and `ImagePath` through the link
   `\Device\RdcUsbCdClassImage` to the inbox drivers directory and the inbox
   basename. It writes no `ObjectName`: the running class may own
   `\Driver\Cdrom`, so the alias's driver object is
   `\Driver\RdcUsbCdClassAlias`. Each retained alias and each name collision
   raises the number the next key, link and driver object carry.
   NT 4.0's `cdrom.sys` reads `Autorun` from its registry path (43DDh to 4414h;
   the start value is 0, 4290h), then from `Parameters` and
   `Parameters\Device<n>` below it, and makes its media polling only when the
   result is 1. The user's value stands in the `Cdrom` key, so the alias key
   gets a copy of it (`Autorun`, `REG_DWORD`), read again for each alias; an
   absent or malformed one is not written, which leaves the class's own 0. A
   later change by the user reaches a drive's device at the next load, as it
   does for the class's own devices. Not copied: `Autorun` under `Parameters`
   and `Parameters\Device<n>`, and `TimeOutValue`, which `class2.sys` reads
   from the same path (1C9Dh to 1CCCh). An alias goes by the copied `Autorun`
   and the class's own time-out, so a user who has `Autorun` 1 in the `Cdrom`
   key and turned it off only under `Parameters` still gets the polling on an
   alias's drive. A copy that cannot be written is logged and the class is
   loaded without it. `Scsicdrm` has neither name in its image. A configured
   `ImagePath` or `ObjectName` outside the inbox defaults leaves the ordinary
   result in place. On success the key and the link stay for the boot; on
   failure both are removed as for the disk alias.
5. A later type 5 unit in a slot that no device serves needs its own alias.
   At most eight are retained, one for each target. No load is made for a slot
   a device already serves: a unit pulled and plugged back, or another CD
   drive in its place, is served by the device made for the slot, as the disk
   class's devices are.
6. A device that a load of the side's made (its number was not in use before
   the load) gets a letter, the first free from C to Z, `\DosDevices\X:` to
   `\Device\CdRomN`, made and checked as the partition letters are. A device
   that was there without such a load was made by the system's own start of the
   class, which letters it: the side gives it no second one. The side's loads
   wait for the Software hive, so they come after the system has assigned its
   boot letters.
7. The letter belongs to the drive's stay in the slot, not to its medium: an
   eject and a new medium keep it. When the drive leaves, the letter is
   released through the same check of the link object as a partition's, and it
   is given again when a drive is back in the slot. A drive pulled during a
   load gets none; its device is noted, and the next drive in the slot gets
   the letter without a load.
8. When a drive leaves its slot or comes back, the CD class's mounted device is
   marked for verification, as the disk class's are, so a file system does not
   read another drive's medium through what it kept of the last one. A disc
   changed in a drive that stays sends no such notice from the side: the drive
   reports it to the CD class by its own UNIT ATTENTION.
9. A missing Software hive starts the same wait as for the disk class. There is
   one wait: a pass made during it does the work of both classes, and the wait
   goes on only while a disk or a CD drive still needs the hive. It ends when
   the version is read, when the system's own class serves the drive that
   waited, and when that drive leaves, also beside a drive that needs nothing.

10. When a load of the side's made the boot's first CD device (no `CdRom` name
   was in use before it), the side also loads the system's CD file system,
   the service `Cdfs`, before it gives the letter. The system's recognizer
   registers for CD volumes only when the configuration counts a CD drive at
   its start, and nothing else loads `Cdfs`: NT 3.1 `cdfs_rec.sys`
   (`d9e1ed27e3d3c05c`, A54h to A5Dh), and `fs_rec.sys` on NT 3.50
   (`d56b26e7cb48f43f`, 15AAh to 15B3h), 3.51 (`bccee06046abe523`, 1768h to
   1771h) and 4.0 (`3e59eabd50df0955`, 101Eh to 1027h). Without this rule the
   NT 4.0 guest had the device and the letter and found no volume behind it.
   `cdfs.sys` itself asks for no count on the four systems. The service's
   `Type` must be 2 (a file system driver). Its `Start` is not asked: it is 4
   as installed (read in the NT 3.50, 3.51 and 4.0 hives), and the recognizer
   loads the service all the same. A failed load is logged, the drive keeps
   its letter, and the next arrival tries again, also when that is another
   drive. With a CD drive at boot the recognizer is there and the side loads
   nothing.

A type 5 unit gets no child node, so the USB Tree offers no removal for it
(unchanged). No new import is needed: `ZwLoadDriver`, `ZwCreateKey`,
`ZwDeleteKey`, `IoCreateSymbolicLink`, `IoDeleteSymbolicLink` and
`IoGetDeviceObjectPointer` are already imports of `rdcumsc.sys`, and the
letter routines are the ones the partition letters use. NT 3.1 and 3.50 are
read with no CD drive at boot: their installed bases have no ATAPI driver
serving an IDE CD drive (NT 3.1 has none; the NT 3.50 base has `Atapi`
disabled).

**Occupied slots and the first partition read.** A disk slot with ready
media answers readiness, capacity and partition reads from the unit.
An empty slot, including an attached reader without a card, supplies
the synthetic MBR and extended chain to reserve removable partition
devices on NT 3.x and 4.0. The placeholder ends on ready media, the last
extended table, a read outside the tables, a write, or the existing
timeout. If ready media leaves before the class reads real capacity or
data, the slot can still supply its reserved table. Once the class
reads a real medium's layout, later media with more partitions can only
use the numbered devices the first scan created.

The slot polls an unready removable unit in this mode at the existing
media poll interval, even while the placeholder is active. The unit's
media-change notice queues a letter pass. The slot finishes the handoff
on the slot executor after the unit's media work or attach and before
the scan can examine the layout. It raises UNIT ATTENTION 06h/28h once
for a served placeholder. The slot keeps the history for geometry
refresh because the class may still cache it. The side still marks
mounted volumes for verification through its existing media notice.
Host tests cover a ready unit present when placeholders are set, a
pull before the scan, and an empty reader that gets a card later.

**Replacing the placeholder's partition extents.** A late disk with a
synthetic medium in its history first gets GET_DRIVE_GEOMETRY on its
whole disk when owned by Disk. The host model exercises the inferred
NT 4.0 behavior in which the request rereads removable capacity before
GET_DRIVE_LAYOUT reads the real table. The late-medium guest reading
still owes this refresh. The side checks the medium generation again
after the geometry call. An error or short reply leaves the disk
unlettered for that pass. Scsidisk keeps the layout and numbered
partition path without requiring a geometry reply.

Disk can return a real extent without a partition number if a device
still carries the old start or length. The side then asks the existing
numbered removable partition devices for GET_PARTITION_INFO, which
rereads the table and updates their extents. An extent must agree in
type, start and length before the side uses the returned number.
The side validates the disk's SCSI address, the owner of the numbered
partition and the medium generation. The letter is the first free
one from C: upward. The controls read the disk and write no table.

The host checks both scan orders. With the stick attached before the
rescan, Disk gets the real capacity and the type 06h partition at LBA
63 from slot 0, and empty slots supply their synthetic tables. With
the empty slot seen first, the checks follow the medium attention,
geometry and numbered partition reads, including a pull during the
refresh.

The thread tries the DOS names C: through Z: in order. It opens the
named partition with FILE_READ_ATTRIBUTES, checks its class driver
and rechecks the slot's media generation before claiming a letter.
On the sampled NT kernels IoCreateSymbolicLink calls
ZwCreateSymbolicLinkObject with attributes 50h and returns its status
(NT 3.51 at 52064h, NT 4.0 at 606A4h).
The atomic create and collision check is accepted under the maintainers'
standing instruction.
The scan calls the native create directly to get a handle to the
object it created. The thread takes an object reference
and closes the handle. The reference preserves the identity without
keeping the name open after another owner removes it.

When the generation leaves, ZwOpenSymbolicLinkObject opens the DOS
link itself with DELETE access. A missing name is retired quietly.
A different object, including a new link to the same partition name,
is left alone and logged. If the reference matches, the thread calls
ZwMakeTemporaryObject on that handle and closes it. This removes the
name when its last handle closes, as IoDeleteSymbolicLink does. The
operation names the opened object, so a concurrent replacement is
safe. The partition can be gone or its name reused. Cleanup sends
no create request to the partition or to a replacement target.
The thread logs a failed check or delete and retries at a later
scan. If pinning the new link fails, the thread makes it temporary
through its creation handle before closing it and logs any rollback
failure. If both calls fail, the permanent link can remain until
reboot. The partition owner check and link creation are separate
operations, so the partition name can change between them.

The native link routines are absent from the Windows 98 import floor,
and the host control device has no routine lookup service. The hosted
NT scan reads the resident kernel's PE export directory. The lookup
always starts from the ntoskrnl import ZwCreateFile, on every route and
whether or not the registry path shows WDMHOST, so it does not depend on
detecting the host. It does not start from ZwLoadDriver: on NT 3.1
to 4.0, WDMHOST rebinds ZwLoadDriver to its own stub
(`WhLoadKmdfDriver`), which would send the walk into the host's image,
where the page below the header can be unmapped (STOP 0x50). WDMHOST
binds no stub for ZwCreateFile, as `resolveImport` stands: the import
falls through to the kernel's own export (rdc-winwdm v1.4,
`src/host/hexport.c`, lines 214-221 for the rebinding and the final
kernel lookup after the override tables). ZwCreateFile is a real
ntoskrnl export on NT 3.1 to 4.0 and lies 16, 43, 28 and 26 pages
from the kernel header, counting the header page, on the sampled NT 3.1,
3.5, 3.51 and 4.0 kernels. A host that
rebound ZwCreateFile would break the lookup in the same way. This
repository holds no stub of WDMHOST's bindings, so no test here fails if
the host starts rebinding the anchor; the matching check belongs to
rdc-winwdm. The bounded search accepts only a
PE32 image that exports the selected name at the anchor address. It
refuses an anchor page below the kernel address range, reads at most
256 pages (1 MiB) backwards from the anchor, and stops on an exception
delivered to its handler or before stepping below the bottom of the
kernel address range. The mapped image size becomes available only once a
candidate header is found, and it bounds export reads at that point.
The supported host contract
provides no loaded-module enumeration. The fixed limit bounds probes
of unrelated pages and covers all four sampled kernels (see
[NT storage readings](../testing/storage-nt-side.md)). In the sampled
kernel files, ZwCreateFile lies within the 256-page bound on every
kernel (16 pages on NT 3.1, 43 on NT 3.5, 28 on NT 3.51 and 26 on
NT 4.0, counting the header page). A stub farther from the header leaves
temporary letters unavailable.
The three native link routines add no static imports. A failed lookup
is logged once, and a subsequent disk scan can retry. Removal-only
scans do not discover exports. The lookup and all DOS name operations
run on the passive NT scan thread outside the slot gate.
The port is pinned for system lifetime after a successful start. The
system assigns letters on the boot route. A late letter can be reused
after cleanup while the old volume awaits verification, or can occupy
a letter reserved in the DISK key for an absent volume. Disk
Administrator handles persistent assignments.

Host checks cover native service validation, matching the OS version,
post-load discovery, bounds and notices during and after dispatch, class
ownership, partition selection, occupied letters and cleanup. The cleanup
checks cover an original, dangling or reused partition target, replacement
by another link even to the same target, a missing name, an open failure
and a retry. Guest readings still owe both late paths on NT 3.51 and
NT 4.0, their boot route, and I/O and removal after the letter arrives.
The first IDE-only reading checks whether the boot-loaded class can run
DriverEntry again or reports already-loaded without publishing a disk.
Also watch for a scan thread waiting in ZwLoadDriver if the I/O manager
serializes class loading against WDMHOST's own startup load. The replug
reading checks link reuse and repeated scans. The on-demand msc-stick
and IDE-only legs allow up to eight rescans to catch a notice loop
during native media probing. The IDE-only leg can discover a disk
during the class load, with zero rescans.

In the IDE-only rig, RUN.CMD requests the stick only after HOSTCTL start
succeeds and the startup hold ends. The poller and evaluator read the
whole request line, allowing the trailing space written by cmd before
COM1 redirection. The stick starts detached and goes on the first xHCI
port when QMP accepts the addition. The evaluator requires the request
and the host's successful plug line. Host checks replay the serial
output on both NT legs, including polls before the request and after
a successful addition.

For the superfloppy reading, format a raw image as FAT16 from sector
zero, without an MBR. Copy TESTDATA.BIN from the rig's data set to its
root. In the IDE-only rig substitute the raw image for the generated
stick image and set the stk block node's driver to raw. Keep the USB
stick's identity and wait for the same insertion request. Read the layout
and Partition0 letter, the read compare and the write compare. Use a
separate raw FAT12 volume to check whether the class returns an empty
layout, a whole-disk FAT12 entry rejected with no recognized partition,
or a recognized numbered partition. NT 3.5 retains the volume and file
checks.

WDMHOST passes the same registry path for each driver whether it maps
the image from disk or from the boot provider (rdc-winwdm,
`src/host/hmain.c`, `hostDriver`). A provider-backed WDMHOST service
configured at Start 3 therefore enables the same class load, rescan and
temporary letters as the other late starts. The provider's retry and
the identification of what starts the two services belong to
rdc-usb-windows.

### 11.4 SRBs (question 660)

An SRB for target T, path 0, logical unit 0, T below the slot count, is the slot's; any other is answered `SRB_STATUS_SELECTION_TIMEOUT`. The remaining immediate functions are answered as `SrbForSlot` answers them (claim and attach, `BUSY` for a claim of a slot claimed; release and remove; the queue's release and flush, abort, the resets, terminate I/O with success; any other `INVALID_REQUEST`). A slot's claim is looked at and set in one hold of a lock of its own, so that of two claims at once one is answered busy (WINUSB 1.4 looked and set with no lock, 405-416); the release and the inquiry's copy of the claims take the same lock. `EXECUTE_SCSI` goes through the SRB part (question 589): its data's address taken from the IRP's MDL, data that does not lie inside the MDL given no address (`SrbData`; WINUSB 1.4's checked neither end, 341-357), one whose MDL cannot be mapped answered `SRB_STATUS_ERROR` with `STATUS_INSUFFICIENT_RESOURCES`; planned by `RdcuMsFsPlan` with a sense room of 18 bytes (the slot layer's `SCSI_REQ` sense) and no kind's direction function, so data whose direction the flags do not say is refused (question 591; WINUSB 1.4 took both bits as in and neither as no data, 447-454); queued to the slot layer as its request; and answered at the slot layer's completion, on the side's thread, by `RdcuMsFsAnswer` with no kept number (the slot layer keeps no buffer), the sense copied as far as the SRB's buffer, the IRP's status from `SrbToStatus` and its information the bytes moved where the request has data. The SRB's timeout is not carried: the slot layer's request (`SCSI_REQ`, `rdcumssc.h`) has no field for it, so the unit core's request leaves `TimeoutMs` 0, its own bound (as WINUSB 1.4's NT host, whose slot request is the same); carrying it changes the slot layer's interface, its own change. (a) As above (recommended); (b) `SrbForSlot`'s translation as it stands, beside the part; (c) the part also for the other functions.

The NT port queues `SRB_FUNCTION_FLUSH` and `SRB_FUNCTION_SHUTDOWN`
as the slot layer's cache flush (internal request 2), in the same FIFO
as SCSI writes. An earlier accepted write completes on the unit
executor before the side starts the flush. The slot layer calls
`UsbScsiSync`, which asks the unit executor to run `RdcuMsFlush`.
The port completes the SRB in `SrbDone` after the slot layer has
the result. The unit sends SYNCHRONIZE CACHE(10) with IMMED clear.
It treats an unsupported command as success and reports a transport
timeout as a failed flush. The port logs the slot and SRB function
at informational level for a gone device and at error level for
other failures. The unit also logs a lost device during the command
at informational level. Dispatch marks the IRP pending and does not
wait. A write arriving after shutdown stays eligible and is ordered
after the shutdown flush in the same FIFO. NT can still send final
filesystem writes while it shuts down. The read-only probe retains
its immediate response to these SRBs.

One FIFO serves all slots. The side's gate serializes requests with
slot changes and lets an instance be detached once the current turn
gives up the gate. Several slots can also share a device transport
that runs one command at a time. Another slot and the media poll can
therefore wait behind a slow flush. The existing 20-second bound on
a Bulk-Only data or status stage lets the turn advance after transport
recovery. This is a stage bound. REQUEST SENSE, recovery and the one
UNIT ATTENTION retry can add to the elapsed time. Parallel service
would change both the gate and the order in which accepted writes
and cache requests reach the device.

The host checks queue a write, the cache SRB and a later write before
running the side's turn. They check dispatch IRQL, order over two
logical units, removal before service, completion and diagnostic
levels. A separate build checks the probe's immediate response. The
transport checks the wire command, unsupported response and timeout.
The guest reading compares the written files from the host after
the NT guest shuts down with the updated host driver.

### 11.5 The inquiry data (question 661)

`IOCTL_SCSI_GET_INQUIRY_DATA` is how NT's class drivers find the slots. WINUSB 1.4's `GetInquiryData` reads each slot (`UsbScsiGetSlot`, which reads the slot and asks the unit core for its unit's information) on the thread of the request (`ntscsi.c` 491), beside the worker that changes the slots and whose device detach frees what a slot points at (as the comment at `rdcumssl.c` 721-727 says). The side reads a snapshot of the slots instead, the slot layer's internal request 4 (record 0004, section 11), made on the side's thread and waited for. The slots are frozen first, as WINUSB 1.4 froze them (478; the slots' types and the placeholders held from the first inquiry on), with the gate held, so that the freeze is made before the snapshot is asked for and outside every turn; asked above `PASSIVE_LEVEL`, where no wait is allowed, the request is refused with nothing frozen, where WINUSB 1.4 froze the slots and checked no level. WINUSB 1.4-pre is this side's source, so the read on the request's thread is not solved there (`GetInquiryData`, 470-503, the file's SHA-256 above). (a) The snapshot on the side's thread, the freeze under the gate first (recommended); (b) the slots read on the request's thread, as WINUSB 1.4; (c) the freeze asked of the side's next turn by a flag (the first form written here: a turn already past its look at the flag could take the snapshot before freezing).

### 11.6 The device controls and the pass-through (question 662)

`IOCTL_SCSI_GET_CAPABILITIES`, `GET_ADDRESS`, `RESCAN_BUS` and `GET_INQUIRY_DATA` as WINUSB 1.4 answers them. `IOCTL_SCSI_PASS_THROUGH` (`PassThrough`): WINUSB 1.4 checks the data's and the sense's ranges by a sum that can wrap (`DataBufferOffset + DataTransferLength > sz`, 549 and 553), and reads the structure's fields again after the command, when the sense it wrote back may lie over them (579-603). The side checks each range as an offset not past the buffer and a length not past what is left (`RangeInside`), copies the fields it checked before the command and uses the copies after it, holds data sent out to the bytes the program gave (`InLen`) and data read in and the sense to the bytes it takes back (`OutLen`), clears the output's bytes past the input before the command so that nothing the program did not give or the device did not write goes back (the buffer is the I/O manager's copy, `METHOD_BUFFERED`; WINUSB 1.4 checks both against the larger of the two lengths, 548, and clears nothing), and refuses data whose direction is neither in nor out (question 591, where WINUSB 1.4 took any other value as out). WINUSB 1.4-pre is the source, so none of these is solved there (`PassThroughAt`, 538-605). (a) As above (recommended); (b) as WINUSB 1.4; (c) the pass-through refused.

### 11.7 The kit's header (question 663)

`rdcumsnp.c` includes `ntddk.h`, not `wdm.h`: it runs on NT 3.1 to 4.0 alone, and the volume parameter block a medium's change looks at (`DEVICE_OBJECT`'s `Vpb`, `VPB_MOUNTED`, `DO_VERIFY_VOLUME`, in `OsScsiMediaChange`) is in `ntddk.h`, which `wdm.h` hides. What it imports is held to both Windows 98 lists all the same, since the image is one (11.9).

### 11.8 The settings (question 659)

The slot layer reads one setting, `RdcUsbStorageMaxDisks` (`UsbScsiInit`: the slot count, on this side the disk slots of section 11.3, 4 by default without `USB_WDM`, at least 1 and at most 8), through the interim seam's `OsGetConfig`; WINUSB 1.4 also reads `MaxPartitions` (24). No installation file of the image exists yet, and a value read is to be written by one and documented in `docs/using/` (`AGENTS.md`), so on this side `OsGetConfig` answers every name with its default (`rdcumsns.c`) and the partitions are `RDCUMS_NT_PARTS`, 24. (a) The defaults until the installation file (recommended); (b) read from the driver key as the front end reads the core's (question 634), with no file to write them; (c) read from the service key's `Parameters`, as WINUSB 1.4.

### 11.9 The imports (question 664)

The x86 image links the NT side, slot and SRB code and native link
resolver. Its import list has 61 rows, all within both Windows 98
export floors. The build checks each row against
`scripts/imports/winwdm-surface.exports`, the names both rdc-winwdm
loaders give a driver (from rdc-winwdm's coverage table with the source
hashes in the list header), or one of the three names supplied beside
that table:

- `ZwWaitForSingleObject` is supplied by the NT kernel or the NT 3.1
  host, and by the WINWDM.386 scheduler on Windows 95.
- `ZwLoadDriver` is supplied by the NT kernel. On Windows 95 the build
  checks the WINWDM.386 refusal stub in its source.
- `RtlUnwind`, used by the resolver's exception handling, is supplied by
  the NT kernel. On Windows 95 the build requires its entry in
  `WkSehExports` and checks that the stage-2 loader searches that table.

The alternatives in question 664 were (a) check the shared surface at
build time (recommended), (b) check the Windows 98 lists alone, or
(c) use an import list for the NT side alone.

### 11.10 How task 5.2 is checked (question 665)

- **The host test** `tests/host/rdcumsnt.c`, by `scripts/test-msnt.ps1`, a step of `scripts/build.ps1`: `rdcumsnp.c` with `rdcumsns.c` (so `rdcumssl.c` unchanged), the SRB part and `src/common`'s `rdcuclut.c`, over a small kernel of the test's own (`tests/host/msntk`: the kit's names, the test's layouts), with a unit core and a WDM host of the test's. One thread: the side's turn is called by the test, and by the kernel's wait where a device control waits for it; an instance's executor is the test running the side's class table's entries with that host named, and the unit core's calls check that they are made on it. Built with MSVC 6.0 (`/W4 /WX /Za`, unoptimized and `/O2`) and Open Watcom 2; no amd64 leg, the side being x86 alone. Altered copies of `rdcumsnp.c`, each of which must fail.
- **The front end's test** `tests/host/rdcumswt.c` (`scripts/test-mswd.ps1`) reads 11.1 with an NT side of the test's: chosen under NT in an x86 image, begun once with the driver object, the image pinned, `DriverEntry` failing as its beginning fails, every request on its device its alone, a function device's requests asked of it and kept by the front end, the host made with its class table; with eleven altered copies of those rules.
- **The WDM build** `scripts/build-msfe.ps1` with the surface check (11.9).
- **The readings:** `docs/testing/storage-nt-side.md`. On-demand NT 4.0 emulator readings and the host suites are recorded there.
- **Not read on the host:** two threads at once (the detach's wait for the gate while a call is carried, the side's thread itself), the real unit core and WDM host under the side (their own suites), NT's class drivers, `WDMHOST.SYS`. Each is a job of the shared guest queue: NT 4.0 and NT 3.51 with `rdcumsc.sys` under `WDMHOST.SYS`, a Bulk-Only stick seen as a disk, read and written, its log read; none read yet in a guest. Those readings are made in the boot case (11.3): `rdcuboot.sys` carrying `rdcuxhci.sys` and `rdcumsc.sys`, and `WDMHOST.SYS` a boot start service in "SCSI miniport", so that the disk class finds the side's port at its start; a reading with the host started after log on reads the side's start and its slots, not a disk.

(a) The host test with altered copies, the front end's test, the build with the surface check, the guest readings as queue jobs (recommended); (b) guest readings alone; (c) the build alone.


## 12. Shared-port inventory on WDMHOST

**Status:** proposed, pending independent review.

- How does the NT side report shared slots? Take the recommended version
  1 optional WDMHOST registration service (rdc-winwdm record 0056).
  Discover it once at port startup through the kernel internal control
  on `\Device\WdmHost`. Publish `(port, 0, slot, 0)` from the NT side
  when assigning a slot and withdraw it before release. Pass the front
  end's function device so the host derives the node. No unit core or
  other upper side needs the service. Slot operation is independent of
  discovery and registration success.
- Where does the disk address come from? The NT class caches the target
  from the distinct inquiry row for each slot (`GetInquiryData`), and
  addresses its SRBs with the same target. When the service is present,
  refuse a GET_ADDRESS forwarded to the shared port since the port has
  no target in that request. Without the service keep its previous
  port-level reply. The Windows 2000 DDK's ntddscsi.h declares the
  address and IOCTL. Read the stock class replies on NT 3.1, 3.50 and
  3.51 under rdc-winwdm task 4.10-R.

Run the NT storage suite with and without the service, covering
publication of distinct targets and withdrawals on detach. Build the
storage image and check its WDM imports.
