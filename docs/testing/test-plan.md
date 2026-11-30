# The test plan

Roadmap task 0.8: for each kind, the systems and the devices it is read on, and which reading is its consumer's. This is a plan, not a reading: a row says where a kind is read or is to be read, from the records named, and nothing in it says that a reading was made unless a record of this folder is named as holding it. The readings themselves are in the other files of this folder.

## Three kinds of reading, and whose

- **The core's own readings, made here.** Host tests on the build host (`tests/host`, one script for each suite, MSVC 6.0 and Open Watcom 2, with altered copies that must be caught; roadmap question 18: the cores' tests and the fakes are here), the arrival checks, and the bare-metal harnesses on QEMU (`tests/storage`, `tests/harness-hid`) that run a core on rdc-usb-core's controller cores with no operating system. These are read here and recorded here.
- **The consumer's readings.** A core built into a driver is read as that driver, on that driver's systems, and the record is the consumer's: rdc-usb-dos's drivers on MS-DOS and FreeDOS and on Windows 1 to 3 (its roadmap phases are named in the tables), and the class drivers of this repository as installed and run on Windows by rdc-usb-windows's drivers (its tasks are named in the tables) or, on Windows 3.x, Windows 95 and Windows NT 3.1 to 4.0, by rdc-winwdm. Each adapter's tests are where the adapter lives (roadmap question 18). The Exit line of each phase of this repository's roadmap says which task of a consumer reads it.
- **The reading on a machine.** A real device on a real controller, for what an emulator cannot show; asked of the maintainers before each session (rules below).

A reading on an emulator is called that, and a reading made once is called single (`AGENTS.md`, "How work is done"). A change that a guest cannot show (documents, citations, build scripts, arithmetic an emulator never reaches) is read on the host only, and its record says so.

## Rules that bind every reading

- A guest is read through an overlay over a base image that is never written; the overlay and the scratch of a reading are deleted after it, and the logs a record cites are kept.
- Real devices: record 0017, section 5.1, "Rules for every real-device reading", holds. The real CX31993 is never passed through and never sent a request; no stress loop to a real device; no `isobsize=1` on a high-speed isochronous OUT endpoint by passthrough; the maintainers are asked before each session with the device, the settings and the plan; a high-speed audio device is read first on a machine that plays it straight into this project's drivers.
- Emulator readings may close a task whose full text they meet, the line saying so (roadmap questions 237 and 288).
- Where a core came from WINUSB 1.2 or 1.3, its defects are looked up in WINUSB 1.4-pre and the finding recorded with the reading (record 0022, section 8, is the form).

## Kind by kind

"Read" below means a record in this folder holds it; "planned" means the design record says it is to be read; "not readable" means the design record says an emulator cannot show it.

### The contract and its adapters (tasks 1.x and 2.x)

| Part | Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|---|
| The lower edge, the services, the entries, the fakes (record 0002, sections 10 to 12) | `scripts/test-contract.ps1`; read: `contract-lower-edge.md`, `contract-beside-edge.md`, `contract-draft-0.3.md`, `contract-no-thread.md`, `common-helpers.md` | None | None | The first proof of the contract (task 2.4): Bulk-Only through a DOS adapter and a WDM adapter, planned (record 0002, section 8); the build-host halves of task 2.4 are read (roadmap task 2.4) |
| The adapter over rdc-usb-core's interim seam (record 0008) and the seam host (record 0016, section 15), removed with the seam (record 0016, section 20; `seam-end.md`); the contract form, `scripts/test-ctadapt.ps1` and `test-ctglue.ps1` | Was `scripts/test-adapt.ps1`; read: `adapter-over-core.md`, `seam-host.md` | The harness readings of the storage core, below | None | rdc-usb-dos Phase 3, where its adapter lives |
| The adapter over URBs (task 1.4) | Read on the build host: the pure part and the kernel part's host tests (`adapter-over-urbs-pure.md`, `adapter-over-urbs-kernel.md`) | Planned, with the task | None | rdc-usb-windows, on the bus driver's side |

### Storage: Bulk-Only, CBI, UFI (Phase 3; records 0004, 0009, 0016)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| Was `scripts/test-storage.ps1` (`rdcumstr`, `rdcumstw`, `rdcumstl`, `rdcumsct`), removed with the interim seam (record 0016, section 20; `seam-end.md`); read: `storage-core-rules.md`, `storage-winusb-parity.md`, `storage-logical-units.md`, `storage-transports.md` | Read, in rdc-usb-core's harness on QEMU's UHCI, OHCI and EHCI: `usb-storage` and `usb-bot` with one and two logical units, a stick behind a hub, an unplug during a write, Bulk-Only reset recovery (`storage-core-harness-reading.md`). Not readable: CBI and UFI (QEMU has no such device), the queued Bulk-Only form (no controller core of rdc-usb-core sets its flag) | A CBI drive and a UFI floppy drive: none read, and no record names which | rdc-usb-dos Phase 3 (drive letters, 4K sectors, write protection); rdc-usb-windows task 11.21 on Windows 98 Second Edition, with this repository's tasks 5.1 and 5.4; the hosted readings under rdc-usb-windows tasks 15.5 and 16.3 are for release 2 |

### CD and DVD command set (task 3.4; records 0007 and 0024)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| `scripts/test-cdrom.ps1` against a fake MMC drive (`rdcucdtm`); read: `cdrom-command-set.md` | Read, in rdc-usb-core's bare-metal harness on QEMU (record 0024; question 42, option (c)), the CD core reached through the storage core: on EHCI a `usb-bot` with a `scsi-cd` of 64 MB, and a `usb-bot` with a `scsi-hd` of 16 MB as LUN 0 and a `scsi-cd` of 800 MB as LUN 1; on UHCI a `usb-bot` with a `scsi-cd` of 64 MB. Each configuration read twice, 236 checks, 222 pass, 0 fail, 14 not read (`cdrom-storage-harness.md`). Not readable on an emulator (that record): READ CD (raw, 2,352 bytes), READ SUB-CHANNEL and the audio play state, READ TOC format 1's first track, a disc of several tracks or sessions, CD-TEXT, the ATIP and the PMA, a DVD's own structures | A real drive: none read by the CD core. The Verbatim 4K BD RW drive (`18A5:0428`) of the passthrough reading (`bd-drive-host-binding.md`) was read through the storage harness's own test host after a host restart: its descriptors, INQUIRY, readiness, capacity, READ TOC, GET CONFIGURATION and READ(10) blocks, a single reading, the contents not compared or decoded; the session was the storage harness's, not the CD core's | rdc-usb-dos task 3.6 (the CD device for MSCDEX, its audio calls) |

Record 0007 names no drive of its own: it tests the command set against a fake MMC drive on the build host, and a drive read through the core waits for rdc-usb-dos's Phase 3 (record 0007, section 6; question 533). The devices the emulator cell reads are QEMU's, the `usb-bot` with a `scsi-cd` of record 0024 and its two-unit host, and the real drive is the Verbatim BD drive of the passthrough reading, read by the storage harness's test host.

### UAS (Phase 4; records 0006 and 0012)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| `scripts/test-uas.ps1`; read: `uas-core-pure-part.md` (the pure part). The engine's suites come with the engine (record 0012, section 12) | Planned (record 0012, section 12): QEMU `usb-uas` with one and two `scsi-hd` logical units, on `usb-ehci` (streamless) and `qemu-xhci` (streams), through the adapter in the storage harness's form; a command that never completes, for the tag rule | Not readable on an emulator (record 0012, section 12): a controller that needs the stream restriction (`8086:1E31`), a drive that refuses ATA pass-through, a drive that needs the faster reset | rdc-usb-windows Phase 5 (SuperSpeed with streams, the contract path on a flagged controller, High Speed without streams), recorded there; rdc-usb-dos Phase 3 builds the core |

### HID: keyboard, mouse, absolute pointers, touchpads (Phase 6; records 0005, 0010, 0016)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| `scripts/test-hid.ps1`, its suites over the interim seam's fakes removed with the seam but the parser's (record 0016, section 20; `seam-end.md`); read: `hid-signed-values.md`, `hid-winusb-parity.md`, `hid-absolute-pointers.md`, `hid-instances.md`, `hid-report-parser.md` | Read, in the HID harness on QEMU (`tests/harness-hid`, removed with the seam): keys, LEDs, typematic, mouse, wheel, the tablet's absolute position, unplug and replug, and the Wacom PenPartner model (`hid-core-harness.md`, `hid-absolute-pointers.md`) | A touchpad on a device: asked by task 6.1, not read | rdc-usb-windows's `docs/testing/feature-parity-round.md`, rows 2 and 5, for release 1 keyboard and mouse readings through Windows' own HID drivers; the DOS host reading (task 6.2) and the hosted paths of rdc-usb-windows tasks 15.5 and 16.3 are for release 2 |

### Audio, the test set, the platform answer (Phase 7; records 0015, 0017, 0021)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| `scripts/test-audio.ps1`, `scripts/test-uac1.ps1`, `scripts/test-plat.ps1`; read: `audio-vectors.md`, `uac1-test-driver.md`, `platform-answer.md`. The nine captured descriptor sets are read from a usb-wdm-free checkout, none tracked until the maintainers say which come in (record 0017, section 5.1) | Read: the test set's `rdcuuac1.sys` on Windows 98 SE under rdc-usb-windows's xHCI driver with QEMU's `usb-audio` (`uac1-test-driver-w98se.md`). Planned: recording and the return to Windows' own driver (task 0.12); `rdcuuac1.sys` and the platform helper on ME (task 0.13; record 0021, section 8), with 98 first edition in release 2; usb-wdm-free's simulators and the models of WINUSB 1.4-pre (task 7.7), begun on Windows 98 SE, 2000 and XP and recorded as work in progress in `uac-qemu-models-readings.md`, which lists what is not read | The four devices the maintainers can attach later (record 0017, section 5.1): a Creative Sound Blaster X4 (UAC2 with feedback), a Sound Blaster Play! 2 (UAC1), a Roland UM-ONE (USB MIDI), a Logitech Brio 100; the CX31993 emulated only | rdc-usb-dos Phase 8 (the sound drivers, the synthesizer) |

### MIDI 1.0 (task 7.9; record 0020)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| `scripts/test-midi.ps1`; read: `midi-core.md`, build host only, with descriptors made up there; `midi-umtab.md`, the captured set `umtab` over the contract's fake lower edge | None read: the front end is written and built (`midi-front-end.md`), not read in a guest | The UM-ONE of the four devices above: by `usb-host` to XP SP3 with XP's own MIDI driver, under XP's USB drivers and under rdc-usb-windows's xHCI test driver; its descriptors equal to `umtab`, messages sent, none proven to go round (`umone-passthrough.md`); no driver of this repository read | rdc-usb-dos Phase 8 (USB MIDI output) |

### Video (Phase 8; records 0003, 0014, 0041 and 0044)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| `scripts/test-video.ps1` (record 0041, sections 3 and 7; task 8.1); read: `video-core.md`, build host only, the UVC core on the class-driver contract over the fake lower edge with descriptors and a camera made up there, isochronous and bulk streaming included; no emulator, no device. The captured `brio100` set is the one the audio vectors share (record 0017, section 5.1). Task 8.2's request policy and WDM file: `scripts/test-videofl.ps1` and `scripts/test-videosm.ps1` (record 0044, sections 14 and 16); read: `video-flow.md` and `video-sm.md`, build host only. Streaming on a device waits on the isochronous slice | None read. Planned for task 8.2: Windows 98 SE and later, since audio, MIDI and video are for Windows 98 and later until their stand-ins exist. Record 0044, section 10, plans QEMU readings on Windows 98 SE and 2000 with `uvc98`'s simulated camera (`uvcsim.py`, through usbredir) | The Logitech Brio 100 of the four devices (record 0017, section 5.1), a camera whose video function has not been opened: `brio-passthrough.md` read only its microphone and no video; any session with it follows the rules above and the maintainers are asked before it | rdc-usb-dos Phase 9 (the video driver that builds the core in) |

### Printers (task 11.1; record 0040)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| Read on the build host only, none in a guest: the pure parts' host test `tests/host/rdcuprtp.c` against `src/class/printer/rdcuprco.c` (from usb-wdm-free's `hosttest.c`) by `scripts/test-printer.ps1`, MSVC 6.0 and Open Watcom 2, host-only and not visible in a guest, and the arrival by `scripts/arrival-prn/prn_arrival.py` (record 0040, section 7), and the engine's, the Windows 98 front end's and the port monitor's host tests by `scripts/test-printer.ps1` and `scripts/test-prnmon.ps1` (record 0040, sections 9 to 11; `printer-core.md`, `printer-front-end.md`) | Planned, none read (record 0040, sections 4.1 and 6): readings on QEMU's printer model, as usb-wdm-free read its driver on Windows 98 SE and ME (record 0003, section 2.4), now that this repository's Windows 98 front end and port monitor are written (host-tested, not read in a guest); the front end binds on Windows 98 Second Edition, with the first edition reading in release 2; Windows ME is served by `rdcuprnm.inf` with Windows' own `usbprint.sys`, and 2000 and later by Windows' own driver (record 0040, section 4.1). None is due for the arrival, which no guest can show | A real printer: none named in a record | rdc-usb-dos's INT 17h printer body, its own design on this record's interface (record 0040, section 4.3); this repository's Windows 98 front end and port monitor, written and host-tested, not read in a guest (sections 10 and 11) |

### Serial (Phase 9; record 0013)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| `scripts/test-serial.ps1`; read: `serial-pure-part.md`, build host only | Read: the VCOMM probe on Windows 98 first edition, 98 SE and ME, and started on 2000 and XP (`serial-vcomm-probe.md`). Planned (record 0013, section 12): QEMU `usb-serial` (an FT232BM) for FTDI; CDC-ACM and the other bridges by the simulators over usbredir; MS-DOS and FreeDOS on UHCI, OHCI, EHCI and xHCI; Windows 98 SE and ME with `rdcuser.sys` under the in-box stack, NUSB and rdc-usb-windows's drivers; Windows 2000 and later with `rdcucdc.inf` and `usbser.sys`; Windows 98 first edition for release 2, along with Windows 95 and NT 3.1 to 4.0 under rdc-winwdm | Not readable on an emulator (record 0013, section 12): a real board's reset by DTR (an Uno R3), the 1200-baud touch's re-enumeration (a Pico), a real bridge's rates | Task 9.2-R for the Windows 98 Second Edition FTDI reading; rdc-usb-dos (its BIOS and FOSSIL tests); the hosted paths of rdc-usb-windows task 17.1 on rdc-winwdm are for release 2 |

### Card readers (task 13.1; record 0022)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| `scripts/test-cardrd.ps1` and `scripts/test-rtsx.ps1`; read: `card-readers.md` (the block command check, the watch, and the Realtek readers through the unit core on a fake reader, record 0022, section 14) | Planned (record 0022, section 7): `usb-bot` with four removable `scsi-hd` units on Windows 98 SE, ME, NT 4.0, 2000 and XP under rdc-usb-windows's controllers, a card exchanged and the volume compared byte for byte, a card taken out during a write; `usb-rtsx` built from the patch (question 460) | None named | The upper sides of tasks 5.1 to 5.4 |

### Game pads (task 11.1; record 0018)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| `scripts/test-pads.ps1`; read: `game-pad-driver.md` | Read: Windows 98 SE, ME, 2000 and XP in QEMU with the simulator, `JOYTEST`, the receiver, unplug and replug (`game-pad-driver-guests.md`, which lists what is left). Planned there and not read, each an emulator reading with the simulator unless a pad is at hand: the `xone` profile on Windows XP and Vista x86, XP x64 and Vista x64 (test-signed), the receiver on 98 SE and ME, unplug while a program reads, standby, all under rdc-usb-windows's host controller drivers | A real pad where one is at hand (record 0018, section 7) | rdc-usb-windows's packaging of the driver |

### Still image (task 11.1; record 0045)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| `scripts/check-ptpinf.py`: the Windows ME INF's text and every section it references, held to ME's `sti.inf` as record 0045 reads it; read: `ptp-inf.md` | None in the first release: no PTP camera model is read here, and the INF is not installed (record 0045, section 7) | None | rdc-usb-windows's installer and packaging, to offer it on ME alone (task 11.3) |

Scanners have no host suite and no guest reading here: they are served through their makers' drivers over Windows' own `usbscan.sys` and still image framework, which this repository ships nothing for (record 0045, section 2). PTP cameras on Windows XP are served by Windows' own `ptpusb.inf` (section 1).

### INF-only packages (task 11.2; record 0011)

| Build host | Emulator | Machines | Consumer's reading |
|---|---|---|---|
| The text check (`scripts/check-text.ps1`) and the one-off section and reference checks `inf-packages.md` records | Read, by INF and system (`inf-packages.md`): `rdcucdc.inf` on Windows 2000 and `rdcurnds.inf` on XP, each on QEMU's RNDIS device (matched by class ids; XP stops at code 10 with the original model and starts with the corrected model; the XP SP3 UHCI repeat with the binding check of record 0069 passed all eight checks); `rdcuflpn.inf` on 2000, `rdcuprnm.inf` and `rdcuflpm.inf` on ME and `rdcuflp9.inf` on 98 SE, each as an altered copy naming the class id of the bulk-only stick QEMU gives, since QEMU has no UFI floppy and no CDC-ACM device | A real floppy drive and a real printer: none read | rdc-usb-windows's installer and packaging |

### Windows 98 first edition, Windows 95 and Windows NT 3.1 to 4.0 (release 2)

Release 1 covers Windows 98 Second Edition and later, including the 32-bit editions of Windows Server 2003, Vista, 7, 8, 8.1 and 10, and every x64 target the kit supports. Windows 98 first edition, Windows 95 retail and OSR2, Windows NT 3.1, 3.50, 3.51 and 4.0, and rdc-winwdm-based support are for release 2. See [the deferred readings](later-release.md) (roadmap question 1345).

rdc-usb-windows's own hosts for Windows 95 and Windows NT 3.1 to 4.0 are retired: this project's drivers there are loaded on rdc-winwdm's loaders, `WINWDM.386` on Windows 95 and `WDMHOST.SYS` on NT 3.1 to 4.0 (record 0013, questions 188 and 189; record 0038, section 1). A row is given for every kind: it says what record plans an older-system reading, or that no record here plans one; none is read yet, and none of these rows names a machine reading.

| Kind (record) | Build host | Emulator: the systems and devices | Consumer's reading |
|---|---|---|---|
| Storage (records 0029, section 11, and 0034, sections 2.9 and 3) | `scripts/test-msis.ps1` and `scripts/build-msfe.ps1`; read: `storage-upper-side-95.md` and `storage-nt-side.md` | Planned, none read: Windows 95 retail and OSR2 under `WINWDM.386`, a Bulk-Only stick seen as a drive letter, read and written with its data compared on the host, then removed without warning, record 0034's V1 to V5 and record 0027's U1 to U8 beside (record 0034, sections 2.9 and 3); NT 4.0 and NT 3.51 with `rdcumsc.sys` under `WDMHOST.SYS`, a Bulk-Only stick seen as a disk, read and written, its log read (record 0029, section 11) | Tasks 5.2 (the NT side) and 5.3 (the 95 side), to be read on rdc-winwdm's loaders; jobs of the shared guest queue |
| HID (records 0032, section 6, and 0035, section 2.9) | `scripts/test-ntport.ps1` (`hid-nt-port.md`), `scripts/test-95port.ps1` (`hid-95-port.md`) and `scripts/build-hidclass.ps1` | Planned, none read: NT 4.0, NT 3.51 and NT 3.1 on QEMU under `WDMHOST.SYS` started before the class groups, with this project's minidriver and the stand-in, QEMU's `usb-kbd` (keys, E0 keys, Pause, SysRq, the lights, typematic), `usb-mouse` and `usb-tablet` (motion, buttons, the wheel on NT 4.0 and none on 3.51), a PS/2 keyboard beside it, unplug and replug (record 0032, section 6, step 4); Windows 95 OSR2 and the first release under `WINWDM.386`, V1 to V6: the keys in Notepad and in a DOS box, windowed and full screen, the lights, a PS/2 keyboard beside it, the pointer with the PS/2 mouse present and removed, the buttons with both mice held across each other, the middle button, a tablet's absolute position, the side's `int 20h` sites (record 0035, section 2.9); they need record 0023, step 4 (the HID minidriver) | rdc-usb-windows tasks 15.5 and 25.5, to be read on rdc-winwdm's loaders |
| Serial (records 0013, section 12, and 0038, sections 6 to 10) | `scripts/test-srnt.ps1` and `scripts/build-srfe.ps1`; read: `serial-nt-side.md`, `serial-vcomm-side.md` | Planned, none read: NT 4.0 and NT 3.51 under `WDMHOST.SYS`, and Windows 95 OSR2 under `WINWDM.386`, a terminal session through QEMU's `usb-serial` (an FTDI FT232BM) and a PL2303 by `chipemu.py` over usbredir: the port opened by name, settings set, bytes echoed both ways with a checksum, DTR and RTS, a removal while open (record 0038, section 7); on Windows 95, V1 to V3 beside: the registration's `DriverControl`, the global events' context, and a child devnode (record 0038, section 6) | rdc-usb-windows tasks 17.1 and 25.6, to be read on rdc-winwdm's loaders; jobs of the shared guest queue |
| Card readers (record 0022, section 7) | `scripts/test-cardrd.ps1`; read: `card-readers.md` | Planned, none read: NT 4.0, a `usb-bot` with four removable `scsi-hd` units under rdc-usb-windows's controllers: the letters of four units with and without cards; a file written on card A, A exchanged for B, B's FAT and files compared byte for byte with B's image; a card taken out during a write; the reader unplugged and plugged back | The NT side (rdc-usb-windows task 5.2), to be read on rdc-winwdm's `WDMHOST.SYS` |
| CD and DVD command set (records 0007, section 6, and 0024) | `scripts/test-cdrom.ps1`; read: `cdrom-command-set.md`, `cdrom-storage-harness.md` | Not planned: no record here plans a CD or DVD drive on Windows 95 or NT 3.1 to 4.0; the storage rows above read a Bulk-Only stick, and a drive read through the CD core waits for rdc-usb-dos's Phase 3 (record 0007, section 6; question 533) | rdc-usb-dos task 3.6, on its own host; none on these systems |
| UAS (records 0006 and 0012, section 9) | `scripts/test-uas.ps1`; read: `uas-core-pure-part.md` | The storage driver's UAS path has single emulator readings on Windows 95 OSR2, NT 3.51 and NT 4.0 (record 0057, [task 5.7-R readings](storage-uas-path.md)). NT 3.1 remains unread | rdc-usb-windows Phase 5; rdc-usb-dos Phase 3 builds the core |
| Audio and the test set (records 0015, 0017 and 0021) | `scripts/test-audio.ps1`, `scripts/test-uac1.ps1`, `scripts/test-plat.ps1`; read: `audio-vectors.md`, `uac1-test-driver.md`, `platform-answer.md` | Not planned: audio is for Windows 98 and later until its stand-ins exist (`AGENTS.md`, "What `README.md` records"), and record 0017 plans no reading on Windows 95 or NT 3.1 to 4.0 | rdc-usb-dos Phase 8; none on these systems |
| MIDI 1.0 (record 0020) | `scripts/test-midi.ps1`; read: `midi-core.md`, `midi-umtab.md` | Not planned: MIDI is for Windows 98 and later until its stand-in exists (`AGENTS.md`, "What `README.md` records"), and record 0020 plans no reading on Windows 95 or NT 3.1 to 4.0 | rdc-usb-dos Phase 8; none on these systems |
| Video (records 0003, 0014, 0041 and 0044) | `scripts/test-video.ps1`, `scripts/test-videofl.ps1` and `scripts/test-videosm.ps1`; read: `video-core.md`, `video-flow.md`, `video-sm.md` | Not planned: video is for Windows 98 and later until its stand-in exists (`AGENTS.md`, "What `README.md` records"), and record 0044, section 10, plans readings on Windows 98 SE and 2000 alone | rdc-usb-dos Phase 9; none on these systems |
| Printers (record 0040) | `scripts/test-printer.ps1` and `scripts/test-prnmon.ps1`; read: `printer-core.md`, `printer-front-end.md` | Not planned: record 0040, section 4.1, serves Windows 98 first edition and later, and plans no reading on Windows 95 or NT 3.1 to 4.0 | rdc-usb-dos's INT 17h body; none on these systems |
| Game pads (record 0018) | `scripts/test-pads.ps1`; read: `game-pad-driver.md`, `game-pad-driver-guests.md` | Not planned: record 0018 serves Windows 98 SE, ME, 2000, XP and Vista and plans no reading on Windows 95 or NT 3.1 to 4.0 | rdc-usb-windows's packaging; none on these systems |
| Still image (record 0045) | `scripts/check-ptpinf.py`; read: `ptp-inf.md` | Not planned: record 0045's one item is Windows ME's `rdcuptpm.inf`, and the kind is not served on Windows 95 or NT 3.1 to 4.0 (sections 5 and 7) | rdc-usb-windows's installer and packaging, for ME's INF alone; none on these systems |
| INF-only packages (record 0011) | The text check (`scripts/check-text.ps1`) and the one-off section and reference checks `inf-packages.md` records | Not planned: the packages' systems are 98 SE, ME, 2000 and XP, the readings of their row above; none on Windows 95 or NT 3.1 to 4.0 | rdc-usb-windows's installer and packaging; none on these systems |

The contract and its adapters are not a kind and have no row here: their consumer's readings are those of the kinds whose drivers build them.

### The build's own checks (tasks 0.4, 0.5 and 0.10)

Build host only, no guest: the text check, the import check against the lists of Windows 98 first edition and Second Edition, the core commit check and the lists check, each with its self-test; read: `layout-move.md` (the self-tests and the whole build), `import-lists.md`.

## What no record yet plans

- Windows 95 and Windows NT 3.1 to 4.0: the table above gives every kind; storage, HID, serial and card readers are planned where a record plans them, and the other kinds say plainly that no record here plans a reading.
- The upper side on Windows 98 and ME of storage and of the other kinds that have no framework there (roadmap task 5.4): storage's readings are planned through record 0027's probe using record 0034's side (`storage-probe-98-me.md`), guest readings of it are recorded there (readings 25 and 26 among them, emulator readings, single) with their limits stated; the other kinds have no record, so their readings are not planned.
- Printers have their row, written from record 0040, which records the printer pure part and its engine, front end and port monitor. Still image has a record and no core (record 0045): its one item, ME's `rdcuptpm.inf`, gets a host check and no guest reading in the first release (its section 7). The [UAS front-end record](uas-front-end.md) has build-host and guest readings, including single QEMU xHCI disk passes on Windows 98 SE and ME. Question 1341 closed task 4.3-R on the S4 emulator readings. The [release 1 test gaps](untested-release-1.md) list the unchanged-epoch S3 wake, telemetry, thread exit and dedicated first-step jobs. Tasks 4.5-R through 4.7-R track the other release 1 front-end readings. [Release 2 task 4.8](../roadmap-release-2.md#phase-4---uas) tracks streamed SuperSpeed UAS with the physical StoreJet.
