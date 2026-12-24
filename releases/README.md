This is the source repository's README, included for reference; its links point into the repository. For this package, see README.TXT and release-notes.md.

# rdc-usb-function-drivers

Drivers that let older Windows use USB devices: USB sticks and disks, fast UAS drives, keyboards and mice, sound cards, MIDI keyboards, webcams, USB serial adapters, printers and game pads.

They run on Windows 98 Second Edition and later, with Windows' own USB drivers or with [rdc-usb-windows](https://github.com/Retro-Driver-Consortium/rdc-usb-windows). SuperSpeed UAS drives need a controller driver that provides streams; the [UAS guide](docs/using/uas.md) says what to expect.

**Contents:** [Getting the drivers](#getting-the-drivers) - [What is supported](#what-is-supported) - [Real devices tested](#real-devices-tested) - [Known problems](#known-problems) - [Settings](#settings) - [For developers](#for-developers) - [AI usage](#ai-usage) - [Credits](#credits) - [Licence](#licence)

## Getting the drivers

The easiest way is through rdc-usb-windows' Setup, which offers these drivers and installs the right ones for your Windows.

To install by hand, use the [latest release](releases/): Release 1 (0.2.2.0), 2026-12-24. Pick the folder for your device, then the folder for your Windows, and point Device Manager's "Have Disk" at it:

| Folder | For |
|---|---|
| `98-me/` | Windows 98 Second Edition and ME |
| `nt-x86/` | 32-bit Windows 2000 to 10 |
| `nt-x64/` | 64-bit Windows XP to 10 |

On 64-bit Vista and later, first install the included certificate (`rdc-usb-function-drivers.cer`) and turn on Test Mode. Step-by-step instructions are in [README.TXT](releases/README.TXT); what changed in each release is in the [release notes](docs/using/release-notes.md).

On Windows 98 first edition only the serial driver is served. On Windows 95 the serial driver is served when rdc-usb-windows installs it with rdc-winwdm 1.6 or later. The other drivers on these two systems, and Windows NT 3.1 to 4.0, are planned for release 2.

## What is supported

| Device | Windows |
|---|---|
| USB sticks, disks, card readers and CD or DVD drives | Windows 98 SE, where Windows has no USB storage driver of its own; Windows ME for Realtek card readers. Later Windows uses its own driver |
| Floppy drives (INF files that bind Windows' own driver) | Windows 98 SE and later |
| Fast USB 3 disks (UAS) | Windows 98 SE and ME with our driver; 2000 to 7 with our driver under Windows' own disk drivers. Windows 8 and later have their own, so Setup leaves ours out there |
| Sound cards and headsets (USB Audio 1.0, 2.0 and 3.0), experimental | 98 SE and ME; 2000 to 10 (64-bit from XP). Windows 10 is set up by hand |
| MIDI keyboards and interfaces | 98 SE and later |
| Webcams (UVC), with a small viewer program | 98 SE, ME, 2000 and XP before SP2 (32-bit) |
| USB-to-serial adapters (FTDI, Prolific, Silicon Labs, WCH, MosChip and others, standard CDC) as COM ports | 98, 98 SE and ME; 2000 and XP; XP x64, and 64-bit Vista and 7 |
| USB printers | 98 SE (ME uses its own driver with our INF) |
| Xbox 360 controllers, wired or with the wireless receiver; Xbox One and Series wired controllers | 98 SE, ME and 2000; Xbox One and Series also XP and Vista |
| Keyboards, mice and touchpads | Windows' own drivers on 98 and later; our own for Windows 95 and NT in release 2 |

There is no scanner driver: scanners need their maker's driver. The [release notes](docs/using/release-notes.md) list exactly what each driver covers.

## Real devices tested

Most testing is done in emulators. These real devices have also been tried, each once unless noted. Most were passed through into an emulated Windows; the bare-metal harness runs without Windows.

- **Transcend StoreJet disk:** on Windows 2000, XP and 7 in an emulator, a test file was written and read back both through our UAS driver (without streams) and through Windows' own driver in Bulk-Only mode. On the bare-metal harness, reads and two writes were compared.
- **SM2320 UAS drive:** on a real laptop running Windows 98 SE, a CrystalDiskMark run finished with no freeze and no errors.
- **Creative Sound Blaster X4:** playback worked on Windows XP; recording was slow or stalled.
- **Creative Sound Blaster Play! 2 and Logitech Brio 100 microphone:** one short recording each on Windows 98 SE with the test audio driver, slower than real time.
- **Logitech optical mouse and Verbatim Blu-ray drive:** on the bare-metal harness, the mouse was recognised and its report descriptor read; the drive answered inquiry, capacity and reads. Neither has been tried on Windows with these drivers.
- **Roland UM-ONE mk2:** tried with Windows XP's own MIDI driver only; not yet with ours.

The full list, with every Windows version and emulated device, is in the [test matrix](docs/testing/release-1-matrix.md).

## Known problems

- **Windows 98 SE:** pulling out a USB disk while it is writing can crash Windows. Use Safely Remove in the USB Tree first ([details](docs/issues/0004-98se-storage-pull-during-write.md)). On Windows ME a pull during a large copy can hang the system whatever the driver ([details](docs/issues/storage-ios-pull-during-copy.md)).
- **Windows 98 SE:** unplugging a MIDI device while a music program has it open hangs Windows. Close the program first ([details](docs/issues/0003-midi-98se-removal-open-ports.md)).
- **UAS disks on Windows 98 SE and ME** are slower than with xHCI98's driver.
- **The 16 KiB UAS piece setting** (`RdcUsbUasMaxPieceKB=16`) can crash Windows 98 and ME under long writes, and on ME it has shown a read-back mismatch after a write error. Leave it at the default ([details](docs/issues/0001-9x-piece16-ring3-fault.md), [ME](docs/issues/0002-me-piece16-readback-mismatch.md)).
- **Write-protected cards and sticks:** a refused write to a write-protected card or stick, or a refused write-class command with no data (such as FORMAT UNIT or ERASE), can leave the drive marked as holding unflushed data when the driver cannot show that nothing was written: the reader (Bulk-Only or CBI, and UAS on Windows 98 SE and ME) took the data before refusing, reported a partial residue or counts it cannot trust, or answered with deferred, truncated or incomplete sense. While the drive keeps refusing its cache flush, Safely Remove fails and unplugging is the way out; a cache flush that succeeds clears the mark. A write that was never sent, and a write that transferred nothing and was refused with complete write-protect sense (on Bulk-Only with a valid failed status giving the whole length as residue, from a reader not yet seen to give bogus residues), leave nothing marked; a CBI reader that stalls after accepting the command and a refusal that follows an earlier marked write stay marked ([details](docs/issues/0005-write-protected-card-safe-removal.md)).

Every known issue: [docs/issues](docs/issues/README.md).

## Settings

Optional registry settings are named `RdcUsb...` and explained in the [driver guides](docs/using/README.md): [UAS disks](docs/using/uas.md), [audio](docs/using/audio-driver.md), [serial ports](docs/using/serial-ports.md), [game pads](docs/using/game-pad-driver.md).

## For developers

**How it is built.** Each kind of device has a core holding its logic, written once with no Windows code in it and tested on the build machine. A thin layer around each core turns it into a Windows driver. Host controller drivers live in rdc-usb-windows, controller logic in rdc-usb-core, and support for older Windows in rdc-winwdm. The [design records](docs/design/README.md) explain each part.

**Building.** C, with each Windows version's own tools: MSVC 6.0 with the Windows 2000 and NT 4.0 DDKs, WDK 7.1, the Windows 98 SE DDK, Open Watcom 2, Python 3, PowerShell 5.1 and Git. Put the kits in `tools/` (versions in the [build and test guide](docs/build-and-test.md)), then run:

```
powershell -NoProfile -ExecutionPolicy Bypass -File scripts\build.ps1
```

It runs every check and test, stops at the first failure, and puts the drivers in `out\images\`.

**Where things are.**

| Path | Contents |
|---|---|
| `releases/` | The latest release, with its file list and hashes (`MANIFEST.md`) |
| `src/basic` | Storage, CD and DVD, UAS, keyboards and mice |
| `src/class` | Audio, MIDI, webcams, printers, serial |
| `src/manufacturer` | Drivers for specific makers' devices (serial adapters, game pads) |
| `src/include`, `src/adapt`, `src/common` | Shared code |
| `tests/`, `scripts/` | Tests and build scripts |
| `docs/` | Guides, design records, test records, issues, roadmap |

More: [roadmap](docs/roadmap.md), [test records](docs/testing/README.md), [contributor rules](AGENTS.md), [legal and provenance](docs/legal-provenance.md).

## AI usage

Developed with substantial help from AI coding agents under [AGENTS.md](AGENTS.md). The maintainers direct the work and approve what goes in.

## Credits

- **Yeo Kheng Meng**, co-developer. [@yeokm1](https://github.com/yeokm1)
- **Atakan Gesmeli**, co-developer. [@ages2001](https://github.com/ages2001)

## Licence

Copyright (c) 2026 Retro Driver Consortium. Original author: Yeo Kheng Meng.

Code: GPL version 2 or later ([LICENSE](LICENSE)). Documentation: Creative Commons Attribution 4.0 ([LICENSE-docs.md](LICENSE-docs.md)). rdc-usb-core, whose controller cores rdc-usb-dos builds together with the cores here, is under the Mozilla Public License 2.0.

The code builds on WINUSB 1.4 (its NT line, as it stood at 1.3), WINUSB 1.2, xHCI98 and usb-wdm-free; each arrival is recorded with its source and what changed in [docs/legal-provenance.md](docs/legal-provenance.md). Other open-source stacks are interface documentation, not source, except where an exception is recorded there. Third-party documents and binaries are never tracked here.
