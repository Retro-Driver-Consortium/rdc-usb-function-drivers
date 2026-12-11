This is the source repository's README, included for reference; its links point into the repository. For this package, see README.TXT and release-notes.md.

# rdc-usb-function-drivers

rdc-usb-function-drivers is a from-scratch implementation of USB class drivers for Windows and DOS, including HID, mass storage, UAS, floppy, audio (UAC), MIDI, video (UVC), serial and printers.

Everything that knows a device kind is here. This repository contains the source, builds and documentation.

The drivers are compiled for a minimum of WDM 1.0 (Windows 98). They work with any USB host controller driver, including Windows' own and rdc-usb-windows's.

## Release 1 and installation

Release 1 (0.1.6.0), 2026-12-11

Release 1 has been cut. It includes Windows 98 Second Edition and later, including the 32-bit editions of Windows Server 2003, Vista, 7, 8, 8.1 and 10, and every x64 target the kit supports. Windows 98 first edition, Windows 95 retail and OSR2, Windows NT 3.1 to 4.0 and rdc-winwdm-based support are for release 2.

See the [packaged installation instructions](releases/README.TXT) and the [release notes](releases/release-notes.md) for the systems and limits of each package. Each driver kind has a folder with a subfolder for each OS family it supports: `98-me/` for Windows 98 SE and ME, `nt-x86/` for 32-bit Windows 2000 to 10, including Server 2003, and `nt-x64/` for x64 Windows XP to 10, including Server 2003 x64. Each driver's family subfolder is a complete Have Disk set for its systems, except under `video/`, which holds the webcam driver and uses the INF supplied by rdc-usb-windows' installer. The INF-only packages bind drivers Windows already has. Windows Vista and later x64 need the bundled certificate (`rdc-usb-function-drivers.cer` at the package root) and Test Mode. Windows XP x64 and Server 2003 x64 load the drivers as they are. The experimental USB audio driver is in `audio/`. The rdc-usb-windows 0.1.3.0 installer offers it in one box with the MIDI driver, "USB Audio and MIDI (UAC 1.0, 2.0 and 3.0)", which stages `rdcuaud` and `rdcumidi`; Class drivers start ticked on a first install. The archive includes the x86 camera viewer at `tools/rdcucam.exe`.

The [repository layout](#repository-layout) points to the source, documentation and packaged files. [How each driver was tried](#how-each-driver-was-tried) shows the systems on which each driver was read. The full test records are in `docs/testing/`.

**Contents**

- [Release 1 and installation](#release-1-and-installation)
- [What each kind is](#what-each-kind-is)
- [What this repository holds](#what-this-repository-holds)
- [Which Windows](#which-windows)
- [Settings](#settings)
- [Known limitations](#known-limitations)
- [How each driver was tried](#how-each-driver-was-tried)
- [Building](#building)
- [Names](#names)
- [Repository layout](#repository-layout)
- [Documentation](#documentation)
- [AI usage](#ai-usage)
- [Credits](#credits)
- [Licence and provenance](#licence-and-provenance)

## What each kind is

The repository's code supports the following device kinds.

- Mass storage (Bulk-Only and CBI), floppy drives and CD and DVD drives, with UAS (USB Attached SCSI) storage
- HID: keyboards, mice, absolute pointers (tablets, touch screens, pens) and precision touchpads; and the HID class stand-in `HIDCLASS.SYS` for Windows 95 and NT 3.1 to 4.0
- Audio (USB Audio Class, UAC 1.0, 2.0 and 3.0), MIDI 1.0 and video (UVC 1.0, 1.1 and 1.5 cameras), printers
- Serial: CDC-ACM devices and FTDI, Prolific PL2303 and Silicon Labs CP210x bridges as COM ports
- Xbox-protocol game pads as ordinary game controllers (`rdcupad.sys`)
- INF-only packages that bind a driver Windows already has to a kind of device (floppy drives, printers on ME, still image cameras on ME, CDC-ACM serial devices and RNDIS network devices)

Each kind has a core, with a WDM front end where one is built. A core contains the logic and has host tests. In the table, "core" means no driver image is built from it yet, and "image" means a driver image builds with its own script. The table shows how far each kind has progressed.

| Kind | Folder | What is there |
|---|---|---|
| Mass storage | `src/basic/storage` | The core (WINUSB 1.4's Bulk-Only and CBI transports and logical units) and its WDM front end `rdcumsc.sys`, with the upper side on Windows NT 3.1 to 4.0 (a virtual SCSI port) in the x86 image; image |
| CD and DVD | `src/basic/cdrom` | The MMC command set and the medium's state, kept apart from the storage core and reached through the storage core |
| UAS | `src/basic/uas` | The core (information units, transport engine), the WDM front end `rdcuas.sys`, and its I/O Supervisor bridge `rdcuasio.pdr`; image |
| HID | `src/basic/hid`, `src/basic/standin/hidclass` | The core (keyboards, mice, absolute pointers, precision touchpads), a HID minidriver `rdcuhdu.sys` for Windows 95 and NT 3.1 to 4.0, and `HIDCLASS.SYS`; images |
| Audio | `src/class/audio` | The merged audio core (descriptor model, USB Audio 1.0, 2.0 and 3.0, the stream engine), built from one source for Windows and DOS, and the PortCls front end `rdcuaud.sys` (Windows 98 Second Edition and later); experimental release image |
| MIDI | `src/class/midi` | The MIDI 1.0 core and its WDM front end `rdcumidi.sys` (Windows 98 Second Edition and later); image |
| Video | `src/class/video` | The UVC core (formats, probe and commit, isochronous and bulk streams, frames triple buffered) and the stream class minidriver `rdcuvdu.sys`; image |
| Printers | `src/class/printer` | The printer core (IEEE 1284 device id, port names, writes), its Windows 98 front end `rdcuprn.sys` and the spooler port monitor `rdcuprmn.dll`; images |
| Serial | `src/class/serial`, `src/manufacturer/serial` | The serial core (CDC-ACM) with FTDI, PL2303 and CP210x modules, and `rdcuser.sys` with its NT and VCOMM sides; image |
| Game pads | `src/manufacturer/gamepad` | `rdcupad.sys`, usb-wdm-free's `xpad98` taken whole; image |
| INF-only packages | `src/class/inf` | `rdcuflp9.inf`, `rdcuflpm.inf`, `rdcuflpn.inf`, `rdcuprnm.inf`, `rdcuptpm.inf`, `rdcucdc.inf`, `rdcurnds.inf`; no driver binary |
| Test set | `src/test` | Drivers used only for readings and never staged: `uac1` (USB Audio 1.0 for Windows 98 SE) and `net/rdcutnet` (a CDC-ECM miniport) |

The agreed design records cover the following parts. See the [design index](docs/design/README.md).

| Part | Records |
|---|---|
| Storage unit core, slot layer and WDM front end | 0004, 0016, 0029, 0091 |
| CD and DVD command set | 0007 |
| UAS core, engine and WDM front end | 0006, 0012, 0037, 0087, 0089 |
| HID core | 0005, 0010 |
| HID class stand-in | 0023, 0032, 0035 |
| Audio core, sound engine and stream engine | 0017, 0043, 0090 |
| MIDI 1.0 core and WDM front end | 0020 |
| Video core | 0041, 0044 |
| Serial core, bridges and front end | 0013, 0038 |
| Printer core | 0040 |
| Game pad driver | 0018 |
| Test set | 0015, 0039 |

No driver in this repository serves scanners. A scanner uses its maker's driver over Windows' own still image framework.

PTP cameras get an INF for Windows ME only. The [release notes](docs/using/release-notes.md) list what the drivers serve and what falls outside their scope.

## What this repository holds

Everything that knows a device kind is here, and nothing else.

The host controller drivers (xHCI, EHCI, Thunderbolt and USB4) and the kernel shim below the drivers are in rdc-usb-windows, which knows no device kind. Its `docs/architecture.md` and `docs/roadmap.md` give the plan for both. Controller logic is in rdc-usb-core.

- **The device-kind cores** (maintainers). Each kind's logic is written once so it can serve more than one operating system.

  The maintainers decided that a core follows the rule of rdc-usb-core's controller cores (roadmap question 2, maintainers: "Confirm all (Recommended)"). It includes no operating system's header, makes no calls to an operating system and asks everything of its host through the class-driver contract. The contract is drafted in `src/include` and `docs/design/0002-class-contract.md` (record 0002).

- **The WDM front ends**, beside the cores (maintainers). Thin front ends build the cores into WDM 1.0 class driver binaries. Windows 98 and Windows 2000 and later load the binaries as they are. Windows 95 and Windows NT 3.1 to 4.0 load the same binaries on the rdc-usb-windows shim.
- **Shared code.** `src/common` holds shared code. The Windows front ends use the adapter over URBs for the contract's lower edge in `src/adapt` (record 0031, agreed). `candidate/` holds unadapted copies of source projects' files where those files arrived.

This repository is independent of rdc-usb-core (the maintainers' decision, record 0051). Other repositories can use these cores.

The adapter over rdc-usb-core moved to rdc-usb-dos, which combines these cores with rdc-usb-core for its monolithic DOS and Windows 1 to 3 drivers. The second Windows 95 driver also lives in rdc-usb-dos. This repository knows nothing of that integration and has no dependency on rdc-usb-dos.

### Upper sides and framework stand-ins

Windows 98 has no class framework for mass storage, UAS, floppy drives, serial ports or printers. For these kinds, the WDM class driver binary itself contains the upper side. Windows 98 and ME use the I/O Supervisor for storage and VCOMM for serial ports, both VxD interfaces. How one binary serves those interfaces and also runs on Windows NT is an open design question in rdc-usb-windows's architecture document.

One exception, decided by the maintainers (maintainers: "Own small .PDR bridge"; roadmap question 885): on Windows 98 and ME the mass storage side has a small port driver file beside the binary, `rdcumsio.pdr`. The I/O Supervisor loads it for a child devnode of each unit. The port driver passes the I/O Supervisor's events to the upper side in the class driver binary, where the logic stays (design record 0034, section 2.12).

The WDM front ends import the Windows 98 frameworks as ordinary WDM drivers do. On an older system without the framework, a stand-in takes its place, uses its name and exports, and connects the drivers to what the system has. No framework file of Windows is copied.

The HID class stand-in lives in `src/basic/standin/hidclass` (records 0023, 0032 and 0035, agreed). The other stand-ins are not planned in this repository. They live in rdc-winwdm. Phase 5 covers kernel streaming, the audio port layers and the stream class. Phase 6 covers NDIS.

## Which Windows

The table covers drivers in the source tree, including later-release work.

| Kind | Systems |
|---|---|
| Storage, HID, serial | Windows 98 Second Edition and later, where applicable |
| UAS | On Windows 2000 and later the `rdcuas.sys` front end exposes storage units to the system's class drivers. On Windows 98 SE and ME the front end exposes disks through the I/O Supervisor and `rdcuasio.pdr`. |
| Audio, `rdcuaud.sys` (experimental) | Windows 98 SE and ME, Windows 2000 to 10 x86, and Windows XP to 10 x64. Windows 10 uses the manual model. USB Audio 3.0 support is on by default (`RdcUsbAudioUac3`); Windows 10 still needs the manual model. |
| Video | Windows 98 Second Edition and later, until the stand-ins this kind needs exist |
| MIDI | Windows 98 Second Edition and later (`rdcumidi.inf`, `scripts/build-midi.ps1`) |
| `rdcupad.sys` | 98 SE, ME and 2000 (Xbox 360-protocol wired pads, the wireless receiver, Xbox One and Series wired pads); XP and Vista, x86 and x64 (Xbox One and Series wired pads) |
| `rdcuser.sys` | 98 SE and ME (`rdcuser9.inf`), 2000 and XP x86 (`rdcuser2.inf`, manual model) |
| `HIDCLASS.SYS` | Release 2 on Windows 95 and NT 3.1 to 4.0; never on a system that has a HID class of its own |

The installer copies UAS by default as part of the basic set. It stages the RDC driver where Windows has no UAS driver of its own. In this release that covers Windows 98 SE, ME, 2000, XP, Vista and 7. Windows 8 to 11 keep Windows' UASPStor driver.

Every x86 class driver's imports are held to Windows 98 first edition and Second Edition (the amd64 images are not held to those lists). The first edition import check remains a build check.

A driver detects what the system carries (Windows' own class drivers, NUSB on Windows 98 SE) and does not infer it from the Windows version. It replaces or removes no system or NUSB file.

In later-release work under rdc-winwdm, the printer image `rdcuprn.sys` supplies a named printing device on Windows NT 3.1 to 4.0. Windows 95 uses `rdcuprmn.dll` over rdc-winwdm's Win32 gateway. The [USB printer driver guide](docs/using/printer-driver.md) explains the two upper routes and NT's port numbering.

## Settings

Registry settings are named `RdcUsb` followed by the device kind, as in `RdcUsbUas...`, `RdcUsbHid...` and `RdcUsbAudio...`.

The [driver guides](docs/using/README.md) document settings for these drivers.

- [Game pads](docs/using/game-pad-driver.md)
- [HID class stand-in](docs/using/hid-class-stand-in.md)
- [USB serial ports](docs/using/serial-ports.md)
- [USB Audio driver, including `RdcUsbAudioUac3`](docs/using/audio-driver.md)
- [USB Audio 1.0 test driver](docs/using/uac1-test-driver.md)
- [USB Attached SCSI drives](docs/using/uas.md)

## Known limitations

- Audio, MIDI and video need Windows 98 or later until their framework stand-ins exist. Audio needs at least Windows 98 Second Edition.
- This repository provides no driver for scanners.
- Known open issues: under long UAS write load with the 16 KiB piece setting (`RdcUsbUasMaxPieceKB=16`), a Windows 9x fatal exception has been seen on the emulator, on Windows ME with the release code and on Windows 98 SE only with experimental builds; the cause is not known and it is not fixed, and runs at the default piece size were clean (issue 0001, [issue record](docs/issues/0001-9x-piece16-ring3-fault.md)). On Windows ME the same load has also shown a read-back mismatch after a reported Disk Write Error (issue 0002, [issue record](docs/issues/0002-me-piece16-readback-mismatch.md)). On Windows 98 SE, unplugging a MIDI device while MIDI input is open makes the system hang; unplugging with output only is clean, MIDI programs should be closed before unplugging, it is fixed on Windows ME, and a native input path for Windows 9x is planned for the next release (issue 0003). Pulling a USB disk out during a large copy can end in a Disk Write Error followed by a fault, a hang or a black screen on Windows 98 SE and a hang on Windows ME ([issue record](docs/issues/storage-ios-pull-during-copy.md)).
- UAS disk throughput on Windows 98 SE and ME is below that of xHCI98's UAS driver; it is a known limit of this release (rdc-usb-windows's task 5.9).
- Release 0.1.6.0 makes the worker-thread joins of the storage, UAS, video and adapter code follow the kernel actually running, so the controller disable and removal faults read on Windows 98 SE and ME in the emulator pass with it (record 0102), and records known issue 0004: on Windows 98 SE, unplugging a USB disk while it is being written can end in a fatal exception 0E; stop the disk in the USB Tree first ([issue record](docs/issues/0004-98se-storage-pull-during-write.md)). The [release notes](docs/using/release-notes.md) say what each change does.
- Release 0.1.5.0 turns each finished UAS disk piece inline on Windows 98 SE and ME, one deferred hop fewer per piece, with a measured gain in the emulator and the gap to xHCI98 kept as a known limit (record 0089, section 17); the CDC serial INFs bind ACM ports by protocol and keep RNDIS off the serial driver (record 0101); the RNDIS INF is unchanged and its check follows record 0100. The [release notes](docs/using/release-notes.md) say what each change does.
- Release 0.1.4.0 adds an opt-in larger UAS request size and performance snapshots that are off by default on Windows 98 SE and ME (records 0089 and 0095), and takes a write-protected drive's refused cache flush as nothing to flush when nothing was written. For rdc-usb-windows's NT 3.1 to 4.0 package it adds safe removal of a USB disk, keeps the disk class alias key out of `Services`, and makes the CDC-ECM miniport a class driver (records 0097, 0098 and 0096). The [release notes](docs/using/release-notes.md) say what each change does.
- Release 0.1.3.0 adds USB Audio 3.0 to the audio driver and moves the UAS disk data path on Windows 98 SE and ME off the unit's worker thread (records 0090 and 0089). On Windows 98 SE and ME a MIDI port that a program closes and opens again at once is no longer refused as busy (record 0092). The [release notes](docs/using/release-notes.md) say what each change does and does not fix.

For what this release serves and what it does not serve, see the [release notes](docs/using/release-notes.md). Individual issues are recorded in [docs/issues/](docs/issues/README.md).

The test records list what was not tried. The matrix below marks combinations with no recorded reading so that no untried combination is taken as working.

## How each driver was tried

The Release 1 matrix has columns for Windows 98 Second Edition and Me, the x86 editions of 2000, XP, Vista, 7, 8, 8.1 and 10, and the supported x64 editions, including XP x64 and Server 2003 x64. See [supported systems](#rdc-usb-function-drivers) above for the release scope, including Server 2003 x86.

The guest readings used QEMU. "Emulated" means a device model or simulator, and "real device" means USB passthrough to the emulator. A probe build exercises a particular path.

"Not tried" means there is no guest reading in the cited records for the combination. "-" means the driver is outside the applicable package for that system. The records give the exact service packs, controllers and gaps.

See also the [release notes](docs/using/release-notes.md) and the [remaining release 1 readings](docs/testing/untested-release-1.md).

| Driver or package | 98 SE | Me | 2000 | XP | Vista | 7 | 8 | 8.1 | 10 | x64 | Evidence |
|---|---|---|---|---|---|---|---|---|---|---|---|
| Mass storage, `rdcumsc.sys` | Emulated, probe build | Emulated, probe build | - | - | - | - | - | - | - | - | [98 SE and Me storage probes](docs/testing/storage-probe-98-me.md). The forced Bulk-Only StoreJet readings on 2000, XP and 7 x86 used [Windows' own USBSTOR](docs/testing/storejet-release-1.md#forced-bulk-only-over-rdc-xhci). |
| UAS, `rdcuas.sys` | Emulated, 1 LUN; deferred disk path read once on the emulator (diagnostic build: four passes with no errors, then the host time limit) and on a real SM2320 drive | Emulated, 1 LUN; default-size load runs passed all six rows and the copy check on the emulator (rig error screens before the load were judged the plug dialog); long piece16 stress runs are unstable: of five ordinary UAS legs two completed all six rows, one faulted (idd5) and two froze in a ring-0 VMM spin (idd3, idd4), and a Disk Write Error with a read-back mismatch and host-limit stops were also seen (issues 0001 and 0002, open); no real UAS drive could be read (Bulk-Only only) | Emulated and real StoreJet (streamless) | Emulated and real StoreJet (streamless) | Emulated StoreJet, S4 | Emulated and real StoreJet (streamless) | Not tried | Not tried | Not tried | Emulated, signed start on Vista and 7 | [Emulator copy and compare](docs/testing/uas-front-end.md#guest-readings-task-47-r), [S4 with the StoreJet model](docs/testing/uas-front-end.md#guest-power-readings-task-43-r), [physical drive](docs/testing/storejet-release-1.md#streamless-uas-over-usb-20), and [signed x64 loads](docs/testing/devnode-host.md). The [98 SE and Me freeze fix of record 0089](docs/issues/storage-ios-write-error.md#later-finding-the-same-symptom-has-a-second-cause-fixed-in-0130) was read on the emulator with a diagnostic build and in one real-drive CrystalDiskMark run on 98 SE, with the [build-host readings](docs/testing/uas-own-ios-async.md); the Me emulator readings are in the same record. The installer omits the RDC UAS driver on 8 through 10, where it is available by hand. |
| Serial, `rdcuser.sys` | VCOMM probe | VCOMM probe | Load-only probe | Load-only probe | - | - | - | - | - | - | [VCOMM probe](docs/testing/serial-vcomm-probe.md). No USB serial device was attached. |
| Game pads, `rdcupad.sys` | Emulated | Emulated | Emulated | Emulated, Xbox One | Not tried | - | - | - | - | Not tried | [Game pad emulator readings and x64 gap](docs/testing/game-pad-driver-guests.md). The wired 360-protocol pad and receiver were read on 98 SE, Me and 2000. |
| Audio, `rdcuaud.sys` (experimental) | Real X4, probe playback completed, capture timed out; emulated USB Audio 3.0 and BADD, passed | Not tried | Not tried | Real X4, playback completed, capture slow or stalled; emulated USB Audio 3.0 and BADD, passed | Not tried | Not tried | Not tried | Not tried | Not tried | Emulated 10 x64 USB Audio 3.0 and BADD, passed but for the device-side mute row, NOT READ | [Front-end build and host tests](docs/testing/audio-front-end.md), [98 SE probe](docs/testing/x4-passthrough.md#windows-98-se-ich9-ehci-topology-first-reading-fix1), [XP playback and capture limits](docs/testing/x4-xp-capture.md#initial-d5-and-r11-readings), and [USB Audio 3.0 and BADD on the emulator](docs/testing/audio-uac3-guests.md) (98 SE, XP SP3 and 10 x64; no real 3.0 device). |
| USB Audio 1.0 test driver, `rdcuuac1.sys` | Emulated and real devices | - | - | - | - | - | - | - | - | - | [Emulated playback](docs/testing/uac1-test-driver-w98se.md), [Play! 2 capture](docs/testing/play2-passthrough.md) and [Brio microphone capture](docs/testing/brio-passthrough.md). |
| MIDI, `rdcumidi.sys` | Emulated loopback, stop and reopen after close passed; unplugging the device while MIDI input is open hangs the system, output-only unplugging is clean (known limit, issue 0003; close MIDI programs before unplugging) | Emulated loopback, stop, reopen after close, suspend and resume, and unplugging with ports open passed | Not tried | Not tried | Not tried | Not tried | Not tried | Not tried | Not tried | Not tried | [Front-end build and host tests](docs/testing/midi-front-end.md). The [inherited UM-ONE start failure](docs/issues/midi-real-device-function.md#current-fd-binding-and-inherited-f5-evidence) remains open. |
| Webcams, `rdcuvdu.sys` | Emulated, preview and snapshot | Emulated, preview and snapshot | Emulated, preview and snapshot | Not tried | - | - | - | - | - | - | [Viewer guest readings](docs/testing/viewer.md). The XP target is pre-SP2 per the [release notes](docs/using/release-notes.md#the-systems). |
| Printers, `rdcuprn.sys` and `rdcuprmn.dll` | Not tried | - | - | - | - | - | - | - | - | - | [Printer front-end host tests](docs/testing/printer-front-end.md). Me uses an INF with its own printer driver. |
| INF-only packages | Altered INF | Altered INFs | Original CDC INF and altered floppy INF | Original RNDIS INF, corrected device model passed | Not tried | Not tried | Not tried | Not tried | Not tried | Not tried | [INF readings](docs/testing/inf-packages.md#observed). The altered floppy and printer INFs used a USB stick. [The PTP INF](docs/testing/ptp-inf.md) has no guest reading. |
| CDC-ECM test miniport, `rdcutnet.sys` | - | - | Not tried | - | - | - | - | - | - | - | [Test miniport build and host tests](docs/testing/cdc-ecm-test-miniport.md). |

For [UAS optical CLOSE cancellation](docs/testing/uas-front-end.md#windows-7-optical-class-path-cancellation-reading), the Windows 2000 SP4 and XP SP3 emulator legs demonstrated overlapped `CancelIo` with a tagged ABORT TASK, model abort and bounded cancelled handback. On Windows 7 the synchronous cancel call returned when the IOCTL completed GOOD, and the wire and model show a normal CLOSE without an abort. The section 5 cancel proof comes from the XP and 2000 guest legs and the host tests.

For [record 0091](docs/design/0091-nt35-nt31-disk-class-load.md), a USB stick that starts after boot got a drive letter and passed the storage read and write legs on NT 3.50 and NT 3.1 under rdc-winwdm's host in the emulator, one reading each ([guest readings](docs/testing/storage-nt-side.md#guest-readings-on-nt-350-and-nt-31)). That is release 2 work.

The HID stand-in, `HIDCLASS.SYS` and `rdcuhdu.sys`, is later-release work. Its [guest readings](docs/testing/class-guest-rig.md) are in the test record.

### Real devices tried

Each device with a reading was passed from the build host to Windows in QEMU or to rdc-usb-core's bare-metal harness, which runs without Windows. QEMU's `usb-host` passed one plug at a time under design record 0017, section 5.1. Each row is a single reading unless it says otherwise.

| Device | VID:PID | Driver that ran | System and controller | What was read |
|---|---|---|---|---|
| Roland UM-ONE mk2 | `0582:0168` | Windows XP's own MIDI driver; no driver of this repository | XP SP3: XP's USB stack on a UHCI companion of QEMU's ICH9 EHCI, and rdc-usb-windows's xHCI driver | Its descriptors matched the captured set; notes sent out in each leg; nothing came back, with no loopback cable ([umone-passthrough.md](docs/testing/umone-passthrough.md)). [The standalone driver start failure](docs/testing/midi-composite-binding.md#still-owed) is recorded separately |
| Creative Sound Blaster Play! 2 | `041E:323D` | `rdcuuac1.sys` | 98 SE: rdc-usb-windows's xHCI driver | One 3 s capture returned whole, slower than real time; stopped when the device's return to its idle setting failed on the host ([play2-passthrough.md](docs/testing/play2-passthrough.md)) |
| Logitech Brio 100, microphone | `046D:094C` | `rdcuuac1.sys` | 98 SE: rdc-usb-windows's xHCI driver | One 3 s capture returned whole, slower than real time; stopped as with the Play! 2 ([brio-passthrough.md](docs/testing/brio-passthrough.md)). This reading covered the microphone |
| Creative Sound Blaster X4 | `041E:3278` | usb-wdm-free's `uac2`; no driver of this repository | 98 SE: rdc-usb-windows's xHCI driver | One 3 s play and one 3 s capture; most of the play's packets dropped on the way, both streams many times their length ([x4-passthrough.md](docs/testing/x4-passthrough.md)) |
| Creative Sound Blaster X4 | `041E:3278` | `rdcuaud.sys` | XP SP3: XP's EHCI driver | Playback completed in the initial reading. Capture stalled in one run and finished slowly in another ([X4 XP capture](docs/testing/x4-xp-capture.md#initial-d5-and-r11-readings)). |
| Transcend StoreJet (ASMedia bridge) | `174C:5106` | The storage core in rdc-usb-core's bare-metal harness; no Windows | rdc-usb-core's EHCI core | The Bulk-Only alternate bound; reads at both ends of the disk and two writes compared ([storejet-passthrough.md](docs/testing/storejet-passthrough.md)). [StoreJet guest readings](docs/testing/storejet-release-1.md) include streamless UAS over EHCI and forced Bulk-Only with the inbox USBSTOR driver over RDC xHCI on 2000, XP and 7 x86 |
| Logitech USB optical mouse | `046D:C077` | The HID core in the bare-metal harness | rdc-usb-core's UHCI core | Attached as a mouse with a wheel, its report descriptor read; no movement read ([optical-mouse-passthrough.md](docs/testing/optical-mouse-passthrough.md)) |
| Verbatim 4K BD RW drive | `18A5:0428` | The storage core in the bare-metal harness | rdc-usb-core's EHCI core | Not enumerated while the build host's own storage driver still held it; after the host restarted, read only: inquiry, capacity and reads ([bd-drive-passthrough.md](docs/testing/bd-drive-passthrough.md), [bd-drive-host-binding.md](docs/testing/bd-drive-host-binding.md)) |

The Realtek RTL8157 USB Ethernet adapter (`0BDA:8157`) has no reading and no driver in this repository.

## Building

The drivers are written in C and built on Windows with each system's toolchain. The [build and test guide](docs/build-and-test.md) lists the kits, versions and SHA-256 values. Put the kits in `tools/`, which is ignored by Git.

- MSVC 6.0 with the Windows 2000 DDK and the NT 4.0 DDK
- WDK 7.1 for amd64
- Windows 98 SE DDK for the VCOMM side
- Open Watcom 2 and Python 3

The scripts need Windows PowerShell 5.1 and Git. The own-lineage arrival checks read tracked files and local Git objects. The usb-wdm-free checks read the pinned local checkout described in the build and test guide.

```
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1
```

The build runs the check self-tests, text and import checks, host suites and arrival checks. It stops at the first failure. It collects the driver images in `out\images\<arch>` with a manifest of names, sizes and SHA-256 values. Use `-NoImages` to skip the images.

Each driver also builds with its own `scripts\build-*.ps1`. Host tests run on the build host without a controller.

## Names

Decided by the maintainers, for these drivers and for the host controller drivers of rdc-usb-windows alike:

- The driver provider is `Retro Driver Consortium`.
- Every driver carries the suffix ` (RDC)` in the name Device Manager shows for it, except manufacturers' drivers.
- Output file names take the prefix `rdcu` (maintainers: "rdcu prefix") and stay within 8.3, subject to the check for names already in use that rdc-usb-windows records in its roadmap.
- Registry settings are named `RdcUsb` followed by the device kind: `RdcUsbUas...`, `RdcUsbHid...`, `RdcUsbAudio...`.

## Repository layout

The [latest release](releases/) holds the package tree from `rdc-usb-function-drivers-0.1.6.0.zip`. The [release manifest](releases/MANIFEST.md) lists each package file's size and SHA-256.

| Path | Contents |
|---|---|
| `releases/` | The latest release's package tree and its manifest, `MANIFEST.md` |
| `src/include` | The class-driver contract |
| `src/adapt` | Adapters for the contract's lower edge, independent of device kind |
| `src/common` | Code the drivers share |
| `src/basic` | Storage, CD and DVD, UAS, HID and the HID class stand-in |
| `src/class` | Audio, MIDI, video, printers, serial and INF-only packages |
| `src/manufacturer` | Drivers and lists bound by vendor and product ID, including serial bridges, game pads and the CDC composite boards' INF |
| `src/test` | Test drivers that are never staged |
| `tests/` | Host tests of the cores, run with no controller |
| `scripts/` | Build, check and arrival scripts |
| `docs/` | Roadmap, design records, issues, test records, user documents and provenance |
| `external/` and `tools/` | Reference mirrors and toolchains, ignored by Git except for a README |
| `AGENTS.md` | Maintainer and AI agent guide |

## Documentation

The user guides and project records are under [docs/](docs/README.md).

- [Using the drivers](docs/using/README.md)
- [Release notes](docs/using/release-notes.md)
- [Contributor rules](AGENTS.md)
- [Release 1 roadmap](docs/roadmap.md) and [release 2 roadmap](docs/roadmap-release-2.md)
- [Design records](docs/design/README.md)
- [Build and test](docs/build-and-test.md)
- [Test records](docs/testing/README.md) and [issues](docs/issues/README.md)
- [Legal and provenance](docs/legal-provenance.md)

The architecture these drivers fit into is described in rdc-usb-windows's `docs/architecture.md`.

## AI usage

This project is developed with substantial help from AI coding agents, under the guidance in [AGENTS.md](AGENTS.md). The maintainers direct the work and approve what goes in.

## Credits

- **Yeo Kheng Meng**, co-developer. [@yeokm1](https://github.com/yeokm1)
- **Atakan Gesmeli**, co-developer. [@ages2001](https://github.com/ages2001)

## Licence and provenance

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

The code of this repository is under the GNU General Public License version 2 or (at your option) any later version, SPDX `GPL-2.0-or-later`. See [LICENSE](LICENSE) for the full text.

The documentation of this repository is under the Creative Commons Attribution 4.0 International License, SPDX `CC-BY-4.0`, as [LICENSE-docs.md](LICENSE-docs.md) says.

rdc-usb-core, whose controller cores rdc-usb-dos builds together with the cores here, is under the Mozilla Public License 2.0 (its `LICENSE`).

The code comes from WINUSB 1.4 (its NT line, as it stood at 1.3), WINUSB 1.2, xHCI98 and usb-wdm-free, each arrival recorded with its source and what changed in [docs/legal-provenance.md](docs/legal-provenance.md).

Other open-source stacks are interface documentation, not source, except where an exception is recorded in the provenance record. Third-party documents and binaries are never tracked here.
