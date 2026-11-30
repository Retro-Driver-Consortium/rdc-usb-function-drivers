# 0003 - usb-wdm-free as a source: its drivers by device kind, and what each kind would take from it

**Status: Agreed by the maintainers (task 0.9). All eight questions of section 7 are answered by the maintainers, their answers quoted where they are recorded; the rule for what is installed automatically (section 5.4) is decided, (a) (roadmap question 27; maintainers: "Confirm all (Recommended)"); `noaud` stays outside (section 3.1; roadmap question 26).** Every recommendation not covered by an answer is a proposal, among them the camera features of section 4.9; the questions at the end are the maintainers' (each is also a numbered question of `docs/roadmap.md`, "Open questions", given as "(roadmap n)").

## What this record is

Roadmap task 0.9 and question 3. Record 0001 (section 6, question 1) found that none of the three parents has network, serial, printer, still-image or game-pad code, sampled usb-wdm-free, and proposed it as a fourth source to be inventoried by a record of its own. The maintainers then asked whether USB Audio Class code and other code of xHCI98 or of usb-wdm-free could be taken into the class drivers, "since they are more battle tested" (maintainers). xHCI98's one class driver, its UAS driver, is already the decided UAS base (record 0001, section 5; roadmap question 6); xHCI98 has no other class code (record 0001, section 2.1). This record answers the rest: what usb-wdm-free has, kind by kind; what its own documents say of its testing; what in it is third-party; where it overlaps the parents; what each kind could take from it, with cost; what the class-driver contract (record 0002) would need to serve it; and the questions this leaves for the maintainers.

It rests on:

- `README.md`, the maintainers' decisions for this repository: one core per device kind, built by more than one system's driver; thin WDM front ends at WDM 1.0; rdc-usb-dos building the same cores; the upper side of a kind with no class framework on Windows 98 inside the class driver; stand-ins for the HID class and NDIS planned, for kernel streaming, the audio port layers and the stream class later, not scheduled; the names (provider `Retro Driver Consortium`, the suffix ` (RDC)`, the prefix `rdcu`, settings `RdcUsb` and the device kind).
- Records 0001 (the parents' class code, the original base proposals per kind, with current decisions in the roadmap) and 0002 (the contract, a first draft), which this record extends.
- rdc-usb-windows `docs/roadmap.md`, its feature-parity table: "The class drivers xHCI98's downloads carry from its free pack: audio, MIDI, webcams, serial, network, game pads, floppy drives, printing", given to this repository (record 0001, section 6).

The source read: usb-wdm-free, https://github.com/yeokm1/usb-wdm-free, at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b` (`8f8ad83`), the commit record 0001 sampled. Its version there is release 0.1.12 with the development work set aside at that release brought back onto its main branch in the same commit (its commit message; `docs/release-notes.md`, "Release 0.1.12"); the drivers' own resource files at that commit give `uac2` 0.1.12.0, `uac1` 0.1.2.0, `usbmidi` 0.1.3.0, `usbcom` 0.1.6.0, `rtl815x` 0.2.4.0, `cdcnet` and `ax88179` 0.1.4.0, `uvc98` 0.1.3.0, `xpad98`, `ax88772` and `sr9700` 0.1.1.0, `absptr`, `usbprn` and `usbmtp` 0.1.0.0 (`FILEVERSION` of each `.rc`). It is the maintainers' own project. Nothing of it is in this repository and nothing is copied here: paths, routine names, request codes, line counts and what its documents say are given as facts. Paths are relative to its root. Its test records are named by a file name that begins with a date; they are cited here as `docs/testing/<d>-name.md`, the date left out by `AGENTS.md`'s rule. This record states no legal conclusion.

## 1. What was read

| Read | Files |
|---|---|
| In full | `README.md`, `NOTICE.md`. |
| In part | `LICENSE` (title and version lines, line count), `LICENSE-docs.md` 1-30, `docs/status.md` 299-374 ("Tested by the author") and its section list, `docs/testing/hcd-matrix.md` 1-40, `docs/testing/open-items.md` 1-25 and its section list, `docs/release-notes.md` 7-24, `docs/design/build.md` its section list and profile table (60-74), `docs/design/mtp.md` 1-12, `src/video/uvcdec/README.md` 1-30, `free/tools/camcheck/NOTICE.TXT`, the head of `src/generic/libusb0/exports98/*.txt`. |
| Head comment only | The first twelve lines of every C and C++ file built into a driver (section 2.1), and of the test helpers beside them. |
| Build scripts, for their module lists and toolchains | Each driver's `build.cmd` or `build.ps1` (`set MODULES`, `set SOURCES`, the `cl` lines, the kit checks). |
| Counted by script only (section 9) | Every tracked file: per driver, the files built into it with their lines; which of them include an operating system's or kit's header, directly or through the driver's own headers; the URB functions, IOCTL codes, `IoCallDriver` sites, NDIS, PortCls and stream-class calls, waits, spin locks and work items in their code; the host tests and simulators; the test records by name; the binaries in the tree. |
| Not read | The bodies of the source files; the design records under `docs/design` (32,421 lines) beyond what is cited; the test records beyond their names and the summaries cited; `handoff.md`, `AGENTS.md`, `STAGE.TXT`, `SHA256.TXT` beyond their first lines; `src/video/uvcdec/turbo/` beyond its file list and line count. |

So every split below between device-kind logic and system glue is drawn from which headers a file includes and from its own head comment, not from reading its code; a file that includes no operating system's header may still carry the shape of one system's interface (named where its head comment says so).

## 2. Inventory

### 2.1 The drivers

"Lines" counts the C and C++ files and headers built into the driver, from its build script's module list and the project headers they include (`wc -l`; section 9). "Systems" are the folders of `free/` that carry its built files at this commit, with the README's driver table where it says more. The four Ethernet drivers share one network core, identical in each driver's folder (section 4.6), counted once as "Ethernet core".

| Driver | Kind | Built from (lines) | Systems | Presents upward |
|---|---|---|---|---|
| `uac2` (`uac2wdm.sys`, with `UACCI1.DLL`) | USB Audio 2.0 playback and recording, volume and mute | `src/audio/common` (10 C files and `uacwdm.cpp`, 13 headers) and `src/audio/uac2/uacco.c`: 10,779 | 98 SE and ME; 2000 and XP; XP x64; Vista to 8 x86 and x64 (README: "98 SE to 8; x64 from XP") | A PortCls adapter: WaveCyclic render and capture and a topology filter (`uacwdm.cpp` head: "uac2's (and uac1's) WaveCyclic/USB streaming"; `uactopo.c`: "The KS filter graphs this driver offers"); the co-installer `UACCI1.DLL` keeps Windows' USB Audio 1.0 driver off a USB Audio 2.0 function (`uacco.c` head) |
| `uac1` (`uac1wdm.sys`) | USB Audio 1.0 | The same common files with `UAC_V1` defined, `uacconv.c`, and `src/audio/uac1` (`uac1desc.c`, `uac1model.c`, `uacfmt.c`): 11,670 | 98 SE only ("for testing 98 SE in a virtual machine; on a real PC keep Windows' own driver", README) | As `uac2` |
| `usbmidi` (`usbmidi.sys`) | USB MIDI 1.0 | `usbmidi.cpp`, `umusb.c`, `umpkt.c`, `msdesc.c` and two headers: 2,131 | 98 SE, ME, 2000, XP, XP x64, Vista to 8 x86 and x64; on ME and XP onward listed devices only (README, note 1) | A PortCls adapter with "one IMiniportMidi filter per MIDI port pair" (`usbmidi.cpp` head) |
| `uvc98` (`uvcm2.sys`) | USB Video 1.0, 1.1 and 1.5 webcams | `uvcm1.c` (which includes `uvcmini.c`) and 13 modules of `src/video/uvc98`: 4,327 | 98 SE and ME, 2000 | A stream class minidriver (`strmini.h`; `uvcmini.c` head: "STREAM.SYS metadata/STOP-pin"), seen by Video for Windows applications (`camcheck.c`: "VfW preview") |
| `uvcdec` (`UVCDEC.DLL`) | The MJPEG codec beside `uvc98` | `uvcdec.c`, `uvcjpeg.c` and a header: 876, with libjpeg-turbo 3.2.0 (section 3) | 98 SE, ME, 2000 (`src/video/uvcdec/README.md`) | A Video for Windows compression manager driver (`DriverProc`, `ICM_DECOMPRESS*`) |
| `usbcom` (`USBCOM.SYS`, `USBCOMV.VXD`; `USBCDC.INF`) | CDC-ACM serial, and FTDI, PL2303 and CP210x bridges on 98 SE and ME | `usbcom.c`, `ucio.c`, `acmcore.c`, `chipcore.c`, `ftdibaud.c`, `usbcomv.c` and four headers: 6,447 | 98 SE and ME (driver and VxD); 2000 to 8 an INF for Windows' `usbser.sys` | On 98 SE and ME a WDM bus driver with one child per function (`usbcom.c` head) and a VCOMM port driver, `USBCOMV.VXD` (`usbcomv.c` head: "the VCOMM port driver"); on 2000 and later Windows' own driver |
| `cdcnet` (`CDCNET.SYS`; `CDCRNDIS.INF`) | CDC-ECM, CDC-NCM, RNDIS | `cdcnet.c`, `cdcusb.c`, `cdcdesc.c`, `cdcncm.c`, `cdcrndis.c` and two headers: 3,396 | 98 SE and ME; 2000 and XP; XP x64; Vista and 7 x86 and x64 (README: "98 SE to 7; x64 from XP"); RNDIS on XP to 7 an INF for Windows' own driver (note 2) | "A deserialized NDIS 5 miniport with a WDM lower edge" (`cdcnet.c` head): NDIS 5.0 on x86 (Windows 2000 DDK), NDIS 5.1 on x64 (WDK 7.1) |
| Ethernet core | Shared by the four below | `netcore.c`, `netusb.c`, `netchip.c`, `netchip.h`, `netusb.h`: 3,302 | | "USB Ethernet core, NDIS 5.0 upper edge" (`netcore.c` head), "WDM/USB lower edge" (`netusb.c` head); the chip behind `netchip.h` |
| `rtl815x` (`RTL815X.SYS`) | Realtek RTL8152, 8153, 8156, 8157, 8159 | The Ethernet core and `rtlchip.c`, `rtlchip.h`: 6,079 | 98 SE, ME, 2000; XP to 7 x86 and x64 for the newer chips (README, note 6) | NDIS 5.0 miniport on x86; NDIS 5.1 on x64 (`build.cmd` profiles `ndis5`, `ndis51`) |
| `ax88179` (`AX179F.SYS`) | ASIX AX88179, AX88178A | The Ethernet core and `axchip.c`, `axframe.c` with headers: 4,162 | 98 SE, ME, 2000 | NDIS 5.0 miniport |
| `ax88772` (`AX772F.SYS`) | ASIX AX88772B and C, CoreChips SR9800 | The Ethernet core and `ax7chip.c`, `ax7chip.h`: 4,271 | 98 SE and ME; the SR9800 also 2000 to 7, x64 from XP (note 7) | NDIS 5.0 on x86, 5.1 on x64 |
| `sr9700` (`SR9700F.SYS`) | CoreChips SR9700 | The Ethernet core and `srchip.c`, `srchip.h`: 3,636 | 98 SE to 7; x64 from XP | NDIS 5.0 on x86, 5.1 on x64 |
| `xpad98` (`xpad98.sys`) | Xbox-compatible game pads | `xpad98.c`, `usbio.c`, `xusb.c`, `gip.c`, `devtab.c`, `xpcfg.c`, `report.c` and two headers: 2,922 | 98 SE and ME, 2000, XP, XP x64, Vista x86 and x64, with the limits of README note 3 | A HID minidriver under `hidclass.sys` with a report descriptor it synthesizes (`xpad98.c`, `report.c` heads) |
| `absptr` (`absptr.sys`) | Pen tablets, HID touch screens, absolute mice | `absptr.c`, `usbio.c`, `apcore.c` and two headers: 2,619 | 98 SE and ME; 2000 and XP; XP to 7 x64 (`free/hid/absptr`); not in the README's driver table, listed in its changelog for release 0.1.9 | A HID minidriver under `hidclass.sys` (`absptr.c` head) |
| `usbprn` (`USBPRN.SYS`, `USBPRNMN.DLL`; `USBPRNME.INF`) | USB printers and USB-to-parallel cables | `usbprn.c`, `prncore.c`, `usbprnmn.c` and two headers: 2,855 | 98 SE (driver and port monitor); ME an INF for ME's own `usbprint.sys` | A WDM function driver with the `IOCTL_USBPRINT_*` requests, and a print spooler port monitor giving ports `USB001`, `USB002` and on (`usbprnmn.c` head) |
| `usbflop` (`USBFLOP.INF`) | USB floppy drives (UFI) | No driver code: three INFs; one test probe, `fread.c` (95) | 98 SE (on a storage driver set such as NUSB's), ME, 2000 to 8, x64 from XP | Windows' own `usbstor.sys` |
| `noaud` (`NOAUD98.INF`) | Opt-in: no driver for a listed webcam's microphone | No code: an INF | 98 SE | Nothing: it keeps `usbaudio.sys` from loading |
| `libusb0` | libusb-win32 0.1.12.2, driver and library | 23 C files and 3 headers of `src/generic/libusb0/src/driver`: 3,615; the library besides (section 3) | 98 SE and ME | A generic USB device interface to programs |
| `usbmtp` (`USBMTP.SYS`) | MTP and PTP phones and cameras | `sys/usbmtp.c`, `slot.c`, `cfgwalk.c` and three headers: 3,959 | Designed for 98 SE and ME; no built files under `free/` | "the WDM transport for MTP and PTP devices ... It moves bytes; the protocol is the library's (mtplib)" (`usbmtp.c` head); `docs/design/mtp.md` 3-12: "no package code", "no library code" |
| `mediakeys` | Keyboard media keys | A design (`docs/design/mediakeys.md`), a host test `keytest.c` (621) and a simulator; no driver | | |

Beside them, test helpers that are no driver: `src/generic/usbprobe` (718 lines of diagnostics), `src/generic/wdmsmoke` (193, "a disposable WDM function driver that proves the build chain"), and the CamCheck preview, `free/tools/camcheck/CAMCHECK.EXE` (`src/video/uvc98/camcheck.c`, 255).

Files in the tree that no driver's build links at this commit (by the build scripts): `src/audio/common/uacalt.c` and `uacroute.c` (built by `uac2`'s `test.cmd`), `src/audio/uac2/uacmix.c` (its `mtest.cmd`), `src/audio/usbmidi/umroland.c` (its `test.ps1`) and `umclean.c` ("Research prototype ... NOT safe for installation", its head), `src/net/ax88179/axctrl.c` (its `ctrl.cmd` and `test.cmd`).

### 2.2 How each reaches the bus driver

Counted by script in the code of the files of section 2.1, comments and strings stripped (section 9), as record 0001 counted the parents' seams. A URB function is counted where its code is named; where a driver builds its URBs with the kit's `UsbBuild*` macros the function is inside the macro and is not counted, so those drivers' counts are low by the macro calls shown.

| Driver | URB functions named (distinct: references) | `IOCTL_INTERNAL_USB_*` | `IoCallDriver` sites | Other below | Above, as counted |
|---|---|---|---|---|---|
| `uac2`, `uac1` | 7: 19 (`SELECT_CONFIGURATION`, `SELECT_INTERFACE`, `GET_DESCRIPTOR_FROM_DEVICE`, `CLASS_INTERFACE` 4, `CLASS_ENDPOINT` 3, `ISOCH_TRANSFER`, `GET_CURRENT_FRAME_NUMBER` 4) | `SUBMIT_URB` 4 | 4 | | PortCls and KS calls (`Pc*`, `Ks*`) 23 |
| `usbmidi` | 5: 6 (`SELECT_CONFIGURATION`, `SELECT_INTERFACE`, `GET_DESCRIPTOR_FROM_DEVICE`, `BULK_OR_INTERRUPT_TRANSFER` 2, `RESET_PIPE`) | `SUBMIT_URB` 2 | 3 | | `Pc*`, `Ks*` 6 |
| `uvc98` | 7: 7 (`SELECT_CONFIGURATION`, `SELECT_INTERFACE`, `GET_DESCRIPTOR_FROM_DEVICE`, `CLASS_INTERFACE`, `ISOCH_TRANSFER`, `GET_CURRENT_FRAME_NUMBER`, `ABORT_PIPE`) | `SUBMIT_URB` 2 | 2 | | `StreamClass*` 14 |
| `usbcom` | 7: 7 (`SELECT_CONFIGURATION`, `CLASS_DEVICE`, `CLASS_INTERFACE`, `VENDOR_DEVICE`, `VENDOR_INTERFACE`, `ABORT_PIPE`, `RESET_PIPE`) and 5 `UsbBuild*` | `SUBMIT_URB` 2 | 7 | Its own `IOCTL_USBCOM_GET_INTERFACE` 2 (the VxD's direct-call table, `ucif.h`) | `VCOMM_*` 4 |
| `cdcnet` | 8: 13 (`SELECT_CONFIGURATION`, `SELECT_INTERFACE`, `GET_DESCRIPTOR_FROM_DEVICE`, `GET_STATUS_FROM_DEVICE`, `CLASS_INTERFACE`, `BULK_OR_INTERRUPT_TRANSFER`, `ABORT_PIPE`, `RESET_PIPE` 6) | `SUBMIT_URB` 2 | 2 | | `Ndis*` 75 |
| Ethernet core | 6: 11 (`SELECT_CONFIGURATION`, `GET_DESCRIPTOR_FROM_DEVICE`, `VENDOR_DEVICE`, `BULK_OR_INTERRUPT_TRANSFER`, `ABORT_PIPE`, `RESET_PIPE` 6) | `SUBMIT_URB` 2 | 2 | The chip cores (`rtlchip.c`, `axchip.c`, `axframe.c`, `ax7chip.c`, `srchip.c`) name none: they reach the device through `netchip.h` | `Ndis*` 87 |
| `xpad98` | 5: 7 (`SELECT_CONFIGURATION` 2, `GET_DESCRIPTOR_FROM_DEVICE`, `BULK_OR_INTERRUPT_TRANSFER` 2, `VENDOR_INTERFACE`, `ABORT_PIPE`) | `SUBMIT_URB` 2 | 4 | | `IOCTL_HID_*` 7 kinds; `HidRegisterMinidriver` |
| `absptr` | 6: 7 (`SELECT_CONFIGURATION` 2, `GET_DESCRIPTOR_FROM_DEVICE`, `GET_DESCRIPTOR_FROM_INTERFACE`, `CLASS_INTERFACE`, `BULK_OR_INTERRUPT_TRANSFER`, `ABORT_PIPE`) | `SUBMIT_URB` 2 | 5 | | `IOCTL_HID_*` 7 kinds; `HidRegisterMinidriver` |
| `usbprn` | 4: 10 (`CLASS_INTERFACE` 4, `CLASS_OTHER`, `ABORT_PIPE` 3, `RESET_PIPE` 2) and 5 `UsbBuild*` | `SUBMIT_URB` 1 | 5 | | `IOCTL_USBPRINT_*` 5 kinds, its own `IOCTL_USBPRN_*` 2 |
| `usbmtp` | 2: 2 (`CLASS_INTERFACE`, `RESET_PIPE`) and 7 `UsbBuild*` | `SUBMIT_URB` 2 | 8 | | Its own `IOCTL_USBMTP_*` 11 kinds |
| `libusb0` | 34: 46 (every standard, class and vendor request form, `ISOCH_TRANSFER` 7) | `SUBMIT_URB` 14, `RESET_PORT` 1, `CYCLE_PORT` 1 | 3 | | Its own requests to the library |

So every driver here reaches the bus through the same WDM interface xHCI98's UAS driver uses (record 0001, section 4.1): `IOCTL_INTERNAL_USB_SUBMIT_URB` to the device object below, a handful of URB functions each, and no private request of xHCI98's bus. Beside them, the waits, locks and work items in the same files (counted the same way): `uac2` and `uac1` 35 waits (`KeWaitForSingleObject`, `KeDelayExecutionThread`), 63 spin lock acquisitions, 5 work items or threads; `usbmidi` 15, 28, 3; `uvc98` 13, 14, 5; `usbcom` 8, 19, 1; `cdcnet` 5 (with `NdisMSleep`), 29, 1; the Ethernet core 5, 32, 1; `xpad98` 5, 13, 0; `absptr` 9, 16, 1; `usbprn` 6, 7, 2; `usbmtp` 4, 56, 2.

### 2.3 Toolchain and build

By `docs/design/build.md`, section 3 (its profile table) and the build scripts: MSVC 6.0 with the Windows 2000 DDK for every x86 driver (`wdmx86`, and `ndis5` for NDIS 5.0); WDK 7.1 in its Windows Server 2003 amd64 environment for x64 (`wdm64`, and `ndis51` for NDIS 5.1); the Windows 98 DDK's import libraries and headers as a second link or compile that checks the 98 SE imports (`usbmidi`'s `build.cmd`: "every import resolves ... in the 98 SE DDK wdm.lib/portcls.lib"), and its VxD tools for `USBCOMV.VXD` (`vxd9x`); MSVC 6.0 for the Win32 parts (the co-installer, the port monitor, the codec, CamCheck); NASM for libjpeg-turbo's SIMD routines (`src/video/uvcdec/README.md`, "Files"). Two drivers have C++ sources: `uacwdm.cpp` (2,787 lines) and `usbmidi.cpp` (632), PortCls adapters; every other driver file is C. The kits sit in a git-ignored `tools/`; built output goes to a git-ignored `out/`; each build writes a record of its commit and whether its folder was clean (`rtl815x`'s `build.cmd`: `git rev-parse HEAD`, `status --porcelain`).

The same toolchains are this repository's for its WDM front ends (`AGENTS.md`, "Coding style"): MSVC 6.0 with the Windows 2000 DDK, WDK 7.1 for amd64. Open Watcom 2 and the NT 4.0 DDK, which the cores here are built with for rdc-usb-dos and NT (roadmap question 17), are not used by usb-wdm-free.

### 2.4 Its tests and what its documents say of its state

Host tests are C programs built with the driver's own compiler and run on the build host; simulators are Python usbredir models of a device that a QEMU guest sees as a USB device. Test records are the files of `docs/testing`: 172 dated records, with `hcd-matrix.md` (which legs ran under which host controller driver), `open-items.md`, `simulator-coverage.md`, `proof-index.md`, 14 patches for QEMU or libusb and their runners. Records by name (a record can name more than one driver): `uac2` 34, `uac1` 4, `usbmidi` 7, `uvc` 15, `usbcom` 5, `cdcnet` 6, `rtl815` 18, `ax88179` 9, `ax88772` 2, `sr9700` 1, `xpad` 3, `absptr` 1, `usbflop` 6, `libusb` 2, `usbprn` 1, `mtp` 4, `mediakeys` 1, releases 11.

| Driver | Host tests (C files: lines); simulators | Its README's evaluation table ("How each driver was evaluated") | `docs/status.md`, "Tested by the author" | Known issues its documents state |
|---|---|---|---|---|
| `uac2` | 15: 5,737 (descriptors, alternates, capture, levels, rates, routes, volume, streams); `uacemu.py`, `uacsimtest.py`, `uac1emu.py` | 98 SE "Real PC (l) (s); simulator (a)"; ME simulator only; 2000 not evaluated; XP, Vista, 7 and 8 a real device in a VM, x64 too (b, q), Vista x86 simulator only | 98 SE "Tested on a real PC (10)"; every other system "Built, not tested" | 98 SE may freeze at the first plug of a USB audio device after a boot, with Windows' own driver too; unplugging while playing can stop 98 SE; XP installs its own driver first and changing it hangs (avoided by the co-installer on 2000 to 7); 2000 can stop when a disabled `uac2` device is enabled; XP, rarely, a STOP 0x7E at plug (README, "Known issues") |
| `uac1` | 2: 890; `uac1simtest.py` | 98 SE "Real PC (r); real device (VM); simulator (o)" | 98 SE "Tested on a real PC (11)": the real Sound Blaster Play! 2 under xHCI98 3.4.2.0; "Under an EHCI stack ... not yet run on a real PC" | As `uac2` on 98 SE; "Not supported: MaxPacketsOnly recording from an asynchronous device, or in 8-bit, A-law or mu-law" (README) |
| `usbmidi` | 4: 991; `midiemu.py` | Simulator only on 98 SE to XP; 7 "Real device (VM), open and close only" | "Built, not tested" everywhere | 98 SE: after a USB MIDI device is unplugged, MIDI devices plugged in afterwards cannot be opened until a restart |
| `uvc98` | 11: 2,209; `uvcemu.py`, `uvcsim.py` | 98 SE "Real PC (l); real device (VM) (c)"; 2000 real device in a VM (d); ME not evaluated | 98 SE "Tested on a real PC (10)"; ME and 2000 "Built, not tested" | (c) "160x120 works under xHCI98, 320x240 fails; under NUSB's EHCI no frame arrived in the VM"; (d) 640x480 fails in the VM; `uvcportn.c` head: "M1 native start/cleanup and mapped frame delivery remain unresolved" |
| `usbcom` | 2: 2,354; `acmemu.py`, `chipemu.py` | Simulator only on 98 SE, ME, 2000, 7 x64; XP real device in a VM, open and close only | "Built, not tested" | (e) "Windows 2000's `usbser.sys` stops reading after a zero-length packet"; `hcd-matrix.md`: under NUSB a 64 KiB echo fails about 1 run in 6 |
| `cdcnet` | 4: 1,577; `ncmemu.py` | Simulator only, x86 and x64 | "Built, not tested" | (f) "RNDIS through Windows' own driver failed on the simulated device"; 98 SE limits of five adapters and the Advanced settings reset on update (README) |
| `rtl815x` | 2: 3,411 (with the Ethernet core's `coretest.c`); `rtlemu.py` | A real RTL8157 in a VM on 98 SE, 2000, XP (p); simulator elsewhere | "Built, not tested" | (j) no firmware patch is loaded, so the RTL8159 links at 5 Gb/s at most; forced full duplex needs the other end forced too (README) |
| `ax88179` | 4: 2,945; `axemu.py` | 98 SE "Real PC (l); real device (VM)"; ME real device in a VM; 2000 not evaluated | 98 SE "Tested on a real PC (10)" | (l) "The device, the host controller driver and what was exercised are not recorded here yet" |
| `ax88772` | 2: 2,959; `ax7emu.py` | Simulator only | "Built, not tested" | |
| `sr9700` | 2: 2,231; `sremu.py` | Simulator only, under xHCI98 (m, n) | Not in that table | (n) NUSB's EHCI does not take the USB 1.1 SR9700; 98 SE's own USB 1.1 stack not run |
| `xpad98` | 3: 1,235; `xpademu.py` | Simulator only, 98 SE to Vista | "Built, not tested" | (g) the Xbox 360 wireless receiver fails under xHCI98 3.1.0.0, works under 3.2.0.0 |
| `absptr` | 2: 648; `absemu.py` | Not in the README's table | Not in that table | |
| `usbprn` | 1: 269 | Simulator only, 98 SE and ME (QEMU's printer model) | "Built, not tested" | Most current inkjets have no Windows 98 or ME printer driver (README, note 5) |
| `usbflop` | `ufiemu.py` | Real device in a VM on 98 SE to 7 x64 (h: "recognised but no disk was read"; reading passed with a simulated drive) | "Built, not tested" | `hcd-matrix.md`: under NUSB's EHCI "REAL CHECK NEEDED" |
| `noaud` | | Real device in a VM | "VM legs only (9)": 0 of 30 plugs froze with the INF, 16 of 30 without | |
| `libusb0` | 2: 416 | Simulator only (i): "Install and device listing only; no data transfers" | "Built, not tested" | |
| `usbmtp` | 3: 3,948 (with a model check of its slot transitions, `slotmodel.c`); `mtpemu.py` | Not released | Not released | `docs/design/mtp.md` 3-12: "no package code"; "no library code" |

The README says of every driver: "These drivers are experimental. They may not work with every device and can make Windows unstable." `docs/status.md` 301-307 defines its own word: "'Tested' means the author installed the driver and used it on that system with real hardware"; any other cell "says nothing either way". Four drivers reach that word, all on 98 SE (`uac2`, `uvc98`, `ax88179` by the owner's report, whose device, host controller driver and coverage "are not recorded yet", note 10; `uac1` with a named device and bench, note 11). Its own readiness rule (`docs/testing/hcd-matrix.md`, from its `AGENTS.md`): a driver is not ready until its legs pass under an EHCI driver and under xHCI98, and on 98 SE under NUSB's EHCI and xHCI98; `hcd-matrix.md` shows that gap per driver. Every other reading is in QEMU guests, with a real device passed through or with a simulated one, as its tables say.

## 3. Third-party content and what is built

Facts as usb-wdm-free's files state them. Where a listed licence is not GPL-2.0-or-later, or a source is not named by a commit, the row is marked **for the maintainers' attention**; nothing is concluded from it.

Its own statements: `README.md`, "License": "GPL-2.0-or-later ... Code adapted from other projects keeps its own licence and is listed in NOTICE.md"; documentation, "every Markdown file outside `src/video/uvcdec/turbo/`", under CC BY 4.0; `LICENSE-docs.md` adds that "Images, screenshots, photos and captured device data are not covered". `LICENSE` is the GNU General Public License, version 2 (352 lines). `NOTICE.md` lists 48 rows:

| Files (`NOTICE.md`) | Adapted from, as it states | Licence, as it states | |
|---|---|---|---|
| `src/audio/uac2/uacmix.c`, `uacmix.h` | Linux 6.12 `sound/usb/mixer.c`, commit `adc218676eef25575469234709c2d87185ca223a`; notices retained | GPL-2.0-or-later | Built into tests only (section 2.1) |
| `src/audio/usbmidi/umroland.c`, `umroland.h` | Linux 6.12 `sound/usb/midi.c`, the same commit | "GPL-2.0-or-later (upstream dual licence)" | For the maintainers' attention: the row names an upstream dual licence; built into tests only |
| `src/print/usbprn/prncore.c`, `prncore.h` | Linux 6.12 `drivers/usb/class/usblp.c`, the same commit: the alternate-setting order, quirk rows, the 1284 id clamp | "GPL-2.0-or-later (upstream GPL-2.0+)" | |
| `src/hid/xpad98/xusb.c`, `gip.c`, `xpcore.h`, `devtab.c`, `xp2k.inf`, `xp98me.inf`, `xpxpv.inf`, `xpad98.rc` | Linux `drivers/input/joystick/xpad.c`, commit `a804c5742bff224d4cb4d25dd383554d598be32b`: packet handling, init packets, the device table, the INFs' id lists | GPL-2.0-or-later | 1,468 of `xpad98`'s 2,922 lines are these files with `report.c` and `xpcfg.c` |
| `src/net/ax88179/axframe.c`, `axframe.h`, `axctrl.c`, `axctrl.h`, `axnet.py`, `axemu.py` | Linux 6.12 `drivers/net/usb/ax88179_178a.c`, commit `adc21867...` | GPL-2.0-or-later | |
| `src/net/ax88179/axchip.c`, `axchip.h`, `chiptest.c` | Linux `ax88179_178a.c`, commit `f47d223627f80cb7a1eb14c585fe6cb35de5e984` | GPL-2.0-or-later | |
| `src/net/ax88772/ax7chip.c`, `ax7chip.h`, `chiptest.c`, `ax7emu.py` | Linux `drivers/net/usb/asix_common.c`, `asix_devices.c`, `asix.h`, named by a release tag and no commit; the SR9800's values "are facts from Linux `sr9800.c` and `sr9800.h` (GPL version 2 only), no code"; a PHY rule from `drivers/net/phy/ax88796b.c` | GPL-2.0-or-later | For the maintainers' attention: the source is not named by a commit; facts taken from files the row states to be GPL version 2 only |
| `src/net/sr9700/srchip.c`, `srchip.h`, `chiptest.c`, `sremu.py`, `sr9simtest.py` | "Original code"; facts from Linux `drivers/net/usb/sr9700.c` and `sr9700.h`, named by a release tag, "(GPL version 2 only), restated; no upstream code, names, comments or structure" | GPL-2.0-or-later | For the maintainers' attention: as the row above |
| `src/net/rtl815x/rtltest.c`, `rtlemu.py` | Original; expected values first written from Linux `drivers/net/usb/r8152.c`, commit `f47d2236...`; "no upstream code copied" | GPL-2.0-or-later | `rtlchip.c` itself is not listed |
| `src/serial/usbcom/ftdibaud.c` | Linux 6.12 `drivers/usb/serial/ftdi_sio.c`, commit `adc21867...`: the FTDI baud divisors | GPL-2.0-or-later | |
| `src/hid/absptr/absemu.py`, `aptest.c` | A report descriptor of QEMU 11.1.0 `hw/usb/dev-wacom.c` and `dev-hid.c`, "byte for byte as data" | "GPL-2.0-or-later; the descriptor MIT", "the vectors MIT" | For the maintainers' attention: MIT data in a test and a simulator |
| `src/generic/libusb0/src/driver/` (27 files), `src/common.rc` | libusb-win32 0.1.12.2 driver `LIBUSB0.SYS`, "Copyright (c) 2002-2005 Stephan Meyer"; `libusb_driver.c` and `driver_registry.c` changed | GPL-2.0-or-later (upstream: version 2 or any later version) | |
| `src/generic/libusb0/LIBUSB0.INF` | The INF template of libusb-win32 0.1.12.2's `inf_wizard.c` | GPL-2.0-or-later | |
| `src/generic/libusb0/src/*.c`, `*.h` (10 files), `libusb0.def`, `tests/testlibusb.c` | The libusb-win32 0.1.12.2 library, with the libusb-0.1 core "Copyright (c) 2000-2003 Johannes Erdfelt" | "LGPL ... recorded as LGPL-2.1-or-later" | For the maintainers' attention: LGPL |
| `src/generic/libusb0/AUTHORS.txt`, `COPYING_LGPL.txt` | libusb-win32's credits and LGPL text, unaltered | "as upstream" | For the maintainers' attention |
| `src/video/uvcdec/turbo/` (224 files) | libjpeg-turbo 3.2.0 from its release tarball (SHA-256 `6f30092cef9fb839779646608f4ee14ae3cbac989c47fa05e841b0841f09878e`); four files patched for MSVC 6.0 | IJG licence for the library, zlib for `turbo/simd/`, Modified BSD-3-Clause for parts not built | For the maintainers' attention: not GPL; 69,176 lines of C, headers and assembly |
| `src/video/uvcdec/jconfig.h`, `jconfigint.h`, `jversion.h` | libjpeg-turbo 3.2.0 templates filled in by hand | IJG licence | For the maintainers' attention |
| `docs/testing/libusb-kiso.patch` | libusb 1.0.30, commit `87a55632db62c9bdc58cd31d3ccfa673f1bb017f` | LGPL-2.1-or-later | For the maintainers' attention; test only |
| `docs/testing/qemu-kiso-status-test.ps1` | Extracts the LGPL libusb mapper; semantics from BSD-licensed libusbK | "GPL-2.0-or-later runner; extracted reference code retains its own licences" | For the maintainers' attention; test only |
| `docs/testing/qemu-iso.patch`, `qemu-iso-base.patch`, `qemu-poll.patch`, `qemu-wait.patch`, `qemu-orphan.patch`, `qemu-acct.patch`, `qemu-iso-test.py`, `qemu-wait-test.py` | QEMU 11.1.0, commit `84f07211cc5b4fc6a371559bf8a5de4fb068e648`, with MIT notices retained | "GPL-2.0-or-later with retained MIT notices" | For the maintainers' attention; test only |
| `docs/testing/qemu-ehci-acct.patch`, `qemu-smm-tlb.patch` | QEMU 11.1.0 `hw/usb/hcd-ehci.c`, `target/i386/tcg/system/smm_helper.c` | GPL-2.0-or-later local changes; the upstream files LGPL-2.1-or-later | For the maintainers' attention; test only |
| `docs/testing/qemu-usbnet-hs.patch`, `qemu-xhci-cancel.patch` | QEMU 11.1.0 `hw/usb/dev-network.c`, `hcd-xhci.c` | Local changes GPL-2.0-or-later; the upstream files' licence "not checked here" | For the maintainers' attention; test only |
| `docs/testing/qemu-printer.patch`, `qemu-mtp-win32.patch`, `qemu-nosymlink.patch` | QEMU 11.1.0 | GPL-2.0-or-later | Test only |

Not in `NOTICE.md` and in the tree, stated as found:

- **Export tables of Windows files:** 28 text files, "export table, names and ordinals only", read from Windows 98 SE and ME guest images with `DUMPBIN /EXPORTS`, each with the SHA-256 of the file read: `src/generic/libusb0/exports98/` (11), `src/print/usbprn/exports98/` (8), `src/video/uvcdec/exports98/` (2, "copied from `src/generic/libusb0/exports98/`"), `src/image/usbmtp/exports98/` (1), `docs/testing/exports/` (6: `ks`, `portcls` and `stream` of 98 SE and ME, by their names). For the maintainers' attention: data read from Microsoft's binaries.
- **Captured device data:** 35 `.bin` files under `testdata/` folders (`uac1` 3, `uac2` 20, `usbmidi` 4, `uvc98` 2, `ax88179` 4, `usbflop` 2), in folders named for devices (`sbx4`, `play2`, `brio100`, `mitsumi` and others): descriptors, by their names (`device.bin`, `config0.bin`); `LICENSE-docs.md` says captured device data is not covered by its documentation licence. For the maintainers' attention.
- **Built outputs**, which never come (`AGENTS.md`): under `free/`, 52 `.sys`, 6 `.dll`, 2 `.exe`, 1 `.vxd`, 1 `.lib`, 1 `.a`, with 67 INFs, 6 text files and a header; `SHA256.TXT` (137 lines) lists their hashes; `STAGE.TXT` says which INFs "may be staged" and is "Read by the xHCI98 installer".
- **Certificates:** `usb-wdm-free-test.cer` and `release/usb-wdm-free-test-sha1.cer`, the test-signing certificates of its x64 drivers (README, "Installing").
- **Test vectors:** 6 JPEG frames of a synthetic pattern with their generator (`src/video/uvcdec/vectors/`); the MTP case and hex vectors of `src/image/usbmtp`.

### 3.1 Which files come

Decided (maintainers: "Your own files and GPL-listed ones only") (roadmap question 23): the files the maintainers wrote and the files `NOTICE.md` lists under GPL-2.0-or-later come; the two Ethernet drivers whose notes cite Linux files stated to be GPL version 2 only or name a Linux source by a release tag only (`ax88772`, `sr9700`), the file with an upstream dual licence, libusb-win32 and libjpeg-turbo wait until the maintainers have looked at each.

The files that state no licence wait too (maintainers: "They wait, listed one by one"), put to the maintainers as: none comes for now; this record lists each with what it is; the export tables and import lists can be made again here by this project's own tools when they are needed, and test data is brought only when a test needs it and the maintainers have looked at it.

Below, every tracked file under usb-wdm-free's `src/` at `8f8ad83` (1,054), placed by what `NOTICE.md` and the file's own first 4 KiB say (a copyright line naming the maintainer, `SPDX-License-Identifier: GPL-2.0-or-later`, or nothing); nothing is concluded from what a file says. Paths are relative to `src/`. Built files under `free/` never come (`AGENTS.md`).

**Outside, by the network answer** (maintainers: "network drivers in wdm free are not copied over.") (182 files): every file of `net/ax88179` (47), `net/ax88772` (29), `net/cdcnet` (48), `net/rtl815x` (30) and `net/sr9700` (28), whatever their headers or `NOTICE.md` say, the shared Ethernet core's copies among them, but for one file: `net/cdcnet/CDCRNDIS.INF` comes (below). An earlier text of this section had 102 of them coming as the maintainer's own, 11 as listed under GPL-2.0-or-later, 3 as Markdown, 34 as shared-core copies, 23 waiting with `ax88772` and `sr9700`, and 10 waiting as stating no licence.

**An exception to the network answer** (maintainers: "Carry it as an exception (Recommended)"; roadmap question 77; 1 file): `net/cdcnet/CDCRNDIS.INF`, the INF that binds Windows' own RNDIS driver (`netrndis`, `usb8023`) to RNDIS devices on Windows XP to 7. It is an INF only and names the maintainer's copyright, so it comes with the INF-only packages of question 8; the rest of `net/cdcnet` stays excluded. It arrives as `src/inf/rdcurnds.inf`.

**Outside by roadmap question 3 (decided; section 5.1, its row for what is not a device-kind core)** (459 files): `video/uvcdec` (247, among them libjpeg-turbo's 224 under `turbo/` and its three configuration headers), `generic/libusb0` (66, libusb-win32's), `image/usbmtp` (125), and the test helpers: `generic/usbprobe` (13), `generic/wdmsmoke` (6), and the CamCheck preview, `video/uvc98/camcheck.c` with its `preview.cmd` (2).

Later decision (maintainers: "Viewer from CamCheck"): `camcheck.c` arrived directly as `src/class/video/rdcuview.c` (record 0075; task 8.6). `preview.cmd` stays outside.

**Outside by roadmap question 26, `audio/noaud`** (3 files: `NOAUD98.INF`, `README.TXT`, `release.ps1`; the INF and the script name the maintainer's copyright and GPL-2.0-or-later). Under the later maintainer answer at roadmap question 26 (quoted in section 7, question 8), the opt-in INF stays with usb-wdm-free. RDC release 1 does not carry or automatically stage it. Future inclusion and placement remain open.

**Come, the file names the maintainer's copyright or states GPL-2.0-or-later in its header** (311 files, with the one of the exception above): every file of these folders not named elsewhere in this section: `audio/common` 29, `audio/uac1` 12, `audio/uac2` 63, `audio/usbmidi` 25, `hid/absptr` 18, `hid/mediakeys` 3, `hid/xpad98` 17, `print/usbprn` 14, `serial/usbcom` 38, `storage/usbflop` 11, `video/uvc98` 80.

**Come, listed in `NOTICE.md` under GPL-2.0-or-later** (13 files): `audio/uac2/uacmix.c`, `uacmix.h`; `hid/xpad98/devtab.c`, `gip.c`, `xusb.c`, `xpcore.h`, `xp2k.inf`, `xp98me.inf`, `xpxpv.inf`, `xpad98.rc`; `print/usbprn/prncore.c`, `prncore.h`; `serial/usbcom/ftdibaud.c`.

**Come, Markdown, which `LICENSE-docs.md` states to be the project's own documentation** (12 files): the `.md` files of `audio/uac1` 1, `audio/uac2` 6, `audio/usbmidi` 2, `storage/usbflop` 1, `video/uvc98` 2.

**Wait, named by the answer to question 23** (2 files): `audio/usbmidi/umroland.c`, `umroland.h` (`NOTICE.md`: "GPL-2.0-or-later (upstream dual licence)"). libusb-win32 and libjpeg-turbo, also named, are outside by question 3; `ax88772` and `sr9700`, also named, are outside by the network answer.

**Wait, stating no licence of their own** (maintainers: "They wait, listed one by one") (72 files, one by one below): 70 files that are neither in `NOTICE.md` nor state anything in their first 4 KiB, and the two `absptr` test files `NOTICE.md` lists with MIT data inside, which were put to the maintainers with them. Of the 84 files first counted here, `generic/wdmsmoke`'s two import lists are outside by question 3 and the 10 of the network folders outside by the network answer. `LICENSE-docs.md` says "captured device data" is not covered by its documentation licence. The device names are the names of the folders.

| File (under `src/`) | What it is |
|---|---|
| `audio/uac1/imports-wdmx86.txt` | import list of the `wdmx86` build profile: the Windows names the binary may import |
| `audio/uac1/testdata/brio100.bin` | configuration descriptors, `brio100` |
| `audio/uac1/testdata/logi0a64.bin` | configuration descriptors, `logi0a64` |
| `audio/uac1/testdata/play2.bin` | configuration descriptors, `play2` |
| `audio/uac2/imports-wdm64.txt` | import list of the `wdm64` build profile: the Windows names the binary may import |
| `audio/uac2/imports-wdmx86.txt` | import list of the `wdmx86` build profile: the Windows names the binary may import |
| `audio/uac2/probe.manifest` | Win32 application manifest of the probe test program |
| `audio/uac2/testdata/alc4080/config0.bin` | configuration descriptor, `alc4080` |
| `audio/uac2/testdata/alc4080/device.bin` | device descriptor, `alc4080` |
| `audio/uac2/testdata/cx31993m/config0.bin` | configuration descriptor, `cx31993m` |
| `audio/uac2/testdata/cx31993m/device.bin` | device descriptor, `cx31993m` |
| `audio/uac2/testdata/levels/cx31993m-first.lvl` | level-trace file of a test run (`cx31993m-first`) |
| `audio/uac2/testdata/levels/cx31993m.lvl` | level-trace file of a test run (`cx31993m`) |
| `audio/uac2/testdata/levels/hs24-above0.lvl` | level-trace file of a test run (`hs24-above0`) |
| `audio/uac2/testdata/levels/hs24-channels.bin` | descriptor set of the `hs24-channels` level test |
| `audio/uac2/testdata/levels/hs24-channels.lvl` | level-trace file of a test run (`hs24-channels`) |
| `audio/uac2/testdata/levels/hs24-full.bin` | descriptor set of the `hs24-full` level test |
| `audio/uac2/testdata/levels/hs24-full.lvl` | level-trace file of a test run (`hs24-full`) |
| `audio/uac2/testdata/levels/hs24-master.bin` | descriptor set of the `hs24-master` level test |
| `audio/uac2/testdata/levels/hs24-master.lvl` | level-trace file of a test run (`hs24-master`) |
| `audio/uac2/testdata/levels/hs24-stall.lvl` | level-trace file of a test run (`hs24-stall`) |
| `audio/uac2/testdata/levels/x4full.lvl` | level-trace file of a test run (`x4full`) |
| `audio/uac2/testdata/logi0a64/CONFIG.BIN` | configuration descriptors, `CONFIG` |
| `audio/uac2/testdata/logi0a64/DEVICE.BIN` | device descriptor, `logi0a64` |
| `audio/uac2/testdata/logi0a64/HIDREPORT.BIN` | HID report descriptor, `logi0a64` |
| `audio/uac2/testdata/logi0a64/HUBDESC.TXT` | hub descriptor and port state as text, `logi0a64` |
| `audio/uac2/testdata/play2/config0.bin` | configuration descriptor, `play2` |
| `audio/uac2/testdata/play2/device.bin` | device descriptor, `play2` |
| `audio/uac2/testdata/play2/hidreport.bin` | HID report descriptor, `play2` |
| `audio/uac2/testdata/sbx1/config0.bin` | configuration descriptor, `sbx1` |
| `audio/uac2/testdata/sbx1/device.bin` | device descriptor, `sbx1` |
| `audio/uac2/testdata/sbx1/qualifier.bin` | device qualifier descriptor, `sbx1` |
| `audio/uac2/testdata/sbx1/strings.txt` | string descriptors as text, `sbx1` |
| `audio/uac2/testdata/sbx4/config0.bin` | configuration descriptor, `sbx4` |
| `audio/uac2/testdata/sbx4/config0.txt` | configuration descriptor decoded as text, `sbx4` |
| `audio/uac2/testdata/sbx4/device.bin` | device descriptor, `sbx4` |
| `audio/uac2/testdata/sbx4/qualifier.bin` | device qualifier descriptor, `sbx4` |
| `audio/uac2/testdata/sbx4/strings.txt` | string descriptors as text, `sbx4` |
| `audio/uac2/testdata/sbx4/xpconf.bin` | configuration descriptors, `xpconf` |
| `audio/uac2/uacci.def` | module definition of the test co-installer `UACCI.DLL` |
| `audio/uac2/uacco.def` | module definition of the shipped co-installer `UACCI1.DLL` |
| `audio/usbmidi/imports-wdm64.txt` | import list of the `wdm64` build profile: the Windows names the binary may import |
| `audio/usbmidi/imports-wdmx86.txt` | import list of the `wdmx86` build profile: the Windows names the binary may import |
| `audio/usbmidi/test.ps1` | host-test runner script |
| `audio/usbmidi/testdata/umone2/CONFIG.BIN` | configuration descriptors, `CONFIG` |
| `audio/usbmidi/testdata/umone2/DEVICE.BIN` | device descriptor, `umone2` |
| `audio/usbmidi/testdata/umone2/HUBDESC.TXT` | hub descriptor and port state as text, `umone2` |
| `audio/usbmidi/testdata/umtab/CONFIG.BIN` | configuration descriptors, `CONFIG` |
| `audio/usbmidi/testdata/umtab/DEVICE.BIN` | device descriptor, `umtab` |
| `hid/absptr/absemu.py` | test simulator; `NOTICE.md`: "GPL-2.0-or-later; the descriptor MIT" |
| `hid/absptr/aptest.c` | host test; `NOTICE.md`: "GPL-2.0-or-later; the vectors MIT" |
| `hid/absptr/imports-wdm64.txt` | import list of the `wdm64` build profile: the Windows names the binary may import |
| `hid/absptr/imports-wdmx86.txt` | import list of the `wdmx86` build profile: the Windows names the binary may import |
| `hid/xpad98/imports-wdm64.txt` | import list of the `wdm64` build profile: the Windows names the binary may import |
| `hid/xpad98/imports-wdmx86.txt` | import list of the `wdmx86` build profile: the Windows names the binary may import |
| `print/usbprn/exports98/advapi32-98.txt` | export table of `ADVAPI32` on Windows 98 SE, names and ordinals |
| `print/usbprn/exports98/advapi32-me.txt` | export table of `ADVAPI32` on Windows ME, names and ordinals |
| `print/usbprn/exports98/kernel32-98.txt` | export table of `KERNEL32` on Windows 98 SE, names and ordinals |
| `print/usbprn/exports98/kernel32-me.txt` | export table of `KERNEL32` on Windows ME, names and ordinals |
| `print/usbprn/exports98/user32-98.txt` | export table of `USER32` on Windows 98 SE, names and ordinals |
| `print/usbprn/exports98/user32-me.txt` | export table of `USER32` on Windows ME, names and ordinals |
| `print/usbprn/exports98/winspool-98.txt` | export table of `WINSPOOL` on Windows 98 SE, names and ordinals |
| `print/usbprn/exports98/winspool-me.txt` | export table of `WINSPOOL` on Windows ME, names and ordinals |
| `print/usbprn/imports-dll.txt` | import list of the `dll` build profile: the Windows names the binary may import |
| `print/usbprn/imports-sys.txt` | import list of the `sys` build profile: the Windows names the binary may import |
| `serial/usbcom/imports-wdmx86.txt` | import list of the `wdmx86` build profile: the Windows names the binary may import |
| `storage/usbflop/README.TXT` | the package readme text of `USBFLOP.INF` |
| `storage/usbflop/testdata/mitsumi/config0.bin` | configuration descriptor, `mitsumi` |
| `storage/usbflop/testdata/mitsumi/device.bin` | device descriptor, `mitsumi` |
| `video/uvc98/testdata/brio100/CONFIG.BIN` | configuration descriptors, `CONFIG` |
| `video/uvc98/testdata/brio100/DEVICE.BIN` | device descriptor, `brio100` |
| `video/uvc98/testdata/brio100/HUBDESC.TXT` | hub descriptor and port state as text, `brio100` |

Count: 644 outside (182 by the network answer, 459 by question 3, 3 by question 26), 336 that come (311, 13, 12), 74 waiting (2 and 72): the 1,054 tracked files of `src/`.

## 4. Overlap with the three parents, and the split of each driver

Extending record 0001, section 3.1. For each kind: what the parents have; what usb-wdm-free has; in it, the part that is device-kind logic (no operating system's or kit's header included, directly or through its own headers) and the part that is one system's glue, with lines; and whether the driver is already split that way. "OS-free" below means only that inclusion test.

### 4.1 Audio and MIDI

| | Systems | Files and lines | Upward |
|---|---|---|---|
| WINUSB | DOS, Windows 1 to 3, 95 | `uaudio.c` 916, the engine within `aeng.c` (1,556), `audio.h` 158, `srctab.h` 270, the synthesizer 927 | Its sound engine and drivers (record 0001) |
| WINUSB 1.4 | NT 3.1 to 4.0 | `usbaudio.c`, `usbaudio.h` 2,338 | A client table for another project's sound driver |
| usb-wdm-free `uac2`, `uac1` | 98 SE to 8 (`uac1` 98 SE) | OS-free 5,088 in `uac2` (`uacdesc` 591, `uacplan` 840, `uaccap` 873, `uaclevel` 643, `uacvol` 539, `uacstream.h` 525, `uacctl` 248, `uacusb.h` 182, `uactopo` 173, `uacrate` 164, `uacgate.h` 124, `uacwatch.h` 93, `uacconv.h` 93); `uac1` adds `uac1desc` 733, `uacfmt` 144, `uac1model` 113, `uacconv.c` 266. Glue: `uacwdm.cpp` 2,787 (PortCls, C++), `uacusb.c` 2,539 (the isochronous transport over URBs, with the feedback handling: 115 mentions of feedback or synchronisation), `uacco.c` 365 (a Win32 co-installer) | PortCls WaveCyclic and topology |
| usb-wdm-free `usbmidi` | 98 SE to 8 | OS-free 528 (`msdesc.c` 277, `umpkt.c` 99, `umcore.h` 108, `umusb.h` 44); glue `umusb.c` 971 (WDM bulk and interrupt), `usbmidi.cpp` 632 (PortCls, C++) | PortCls MIDI |

Already split in part: `src/audio/common` is "the driver core `uac2` shares" with `uac1` (`docs/status.md` line 119); its descriptor model, format plan, rate and feedback arithmetic, levels and volume are OS-free by their heads ("Plain C, no kernel calls", `uacalt.c`; "through UAC_LEVEL_OPS", `uaclevel.c`). Two cautions: `uactopo.c` is OS-free C but describes PortCls filter graphs; and the isochronous scheduling, which a DOS core also needs, sits inside `uacusb.c`, a WDM file, so the line between kind logic and glue runs through it. Neither parent's audio has USB Audio 2.0 controls, capture graphs or the co-installer's rule; WINUSB's has the mixing engine and synthesizer, which DOS needs and usb-wdm-free does not have.

### 4.2 Video

| | Systems | Files and lines | Upward |
|---|---|---|---|
| WINUSB | DOS, Windows 1 to 3, 95 | `uvc.c` 534 | A camera programming interface |
| WINUSB 1.4 | NT 3.1 to 4.0 | `usbvideo.c`, `usbvideo.h` 1,031 | Requests on its control device |
| usb-wdm-free `uvc98` | 98 SE, ME, 2000 | OS-free 1,726 (`uvcdesc` 446, `uvcflow` 320, `uvcown` 234, `uvcpay` 164, `uvciso` 150, `uvcctrl` 137, `uvcneg` 133, `workshim.h` 59, `uvcgen` 52, `uvctrace.h` 31). Glue 2,601: `uvcusb.c`, `uvcusb.h` 843 (WDM transport), `uvcwork` 614, `uvcm1.c` 320 and `uvcmini.c` 280 (the stream class minidriver), `uvcfmt` 250 (KS formats and the YUY2 to RGB conversion), `uvcport` 240, `uvcportn.c` 54 | Stream class, Video for Windows |
| usb-wdm-free `uvcdec` | 98 SE, ME, 2000 | `uvcjpeg.c`, `uvcjpeg.h` 522 OS-free over libjpeg-turbo; `uvcdec.c` 354 (VfW codec) | VfW codec |

Already split: descriptor parsing, probe and commit, the payload headers and frame assembly, isochronous accounting and request ownership are separate OS-free modules, each with its host test (`desctest.c`, `negtest.c`, `paytest.c`, `isotest.c`, `owntest.c`, `flowtest.c`).

### 4.3 HID: game pads, absolute pointers, keyboards and mice

| | Systems | Files and lines | Upward |
|---|---|---|---|
| WINUSB | DOS, Windows 1 to 3, 95 | `hid.c` 622, `ptp.c` 615 (keyboards, mice, tablets, touchpads) | Scan codes and mouse calls |
| WINUSB 1.4 | NT 3.1 to 4.0 | `usbhid.c`, `hidparse.c`, `usbinput.h` 1,814 (keyboards, mice, tablets, touch screens, pens) | Input events for NT's port devices |
| usb-wdm-free `xpad98` | 98 SE to Vista | OS-free 1,468 (`devtab.c` 369, `report.c` 332, `gip.c` 214, `xusb.c` 199, `xpcore.h` 195, `xpcfg.c` 159); glue 1,454 (`usbio.c` 717, `xpad98.c` 556, `xpad98.h` 181) | A HID minidriver with a synthesized report descriptor |
| usb-wdm-free `absptr` | 98 SE to 7 x64 | OS-free `apcore.c`, `apcore.h` 1,010 ("absptr portable core", its head); glue 1,609 (`usbio.c` 849, `absptr.c` 567, `absptr.h` 193) | A HID minidriver |

Game pads: no parent has them. Absolute pointers overlap WINUSB 1.4's parser (tablets, touch screens, pens) and WINUSB's tablets. Keyboards and mice are not in usb-wdm-free (Windows 98 SE carries `hidclass.sys`; its `mediakeys` is a design only). Both drivers are already split: their pad and pointer logic is OS-free; their USB sides share a shape (`absptr`'s `usbio.c` "Adapted from xpad98's usbio.c").

### 4.4 Storage

| | Systems | What |
|---|---|---|
| WINUSB 1.4 | NT 3.1 to 4.0; 2000, XP | CBI in `usbmsc.c` 576-624 (49 lines), Bulk-Only 279-575: floppy drives over both |
| WINUSB | DOS, Windows 1 to 3, 95 | UFI drives over Bulk-Only only |
| usb-wdm-free `usbflop` | 98 SE (on NUSB's storage driver), ME, 2000 to 8 | An INF that binds Windows' own `usbstor.sys` to UFI drives; no code |

No storage code to take. The INF serves the roadmap's Phase 11 row, "floppy drives on Windows' own storage driver".

### 4.5 Serial

| | Systems | Files and lines | Upward |
|---|---|---|---|
| The parents | | None | |
| usb-wdm-free `usbcom` | 98 SE, ME; 2000 to 8 by an INF for `usbser.sys` | OS-free 2,335 (`acmcore` 1,111 "operating-system-independent usbcom logic", its head; `chipcore` 995, "chip modules and CDC-ACM's control requests as one step generator"; `ucif.h` 139; `ftdibaud.c` 90). Glue: `usbcom.c` 1,321 and `ucio.c` 1,090 with `usbcom.h` 231 (WDM), `usbcomv.c` 1,470 (the VCOMM VxD) | VCOMM port driver on 98 SE and ME |

Already split, by its own words: the core is "operating-system-independent", the chip modules are a step generator, the VxD reaches the WDM side through a direct-call table. The VCOMM VxD is the "upper side on Windows 98" that `README.md` puts inside the class driver for serial.

### 4.6 Network

| | Systems | Files and lines | Upward |
|---|---|---|---|
| The parents | | None (xHCI98's `src/net` is Thunderbolt networking, not here) | |
| usb-wdm-free `cdcnet` | 98 SE to 7, x64 from XP | OS-free 825 (`cdcdesc.c` 251, `cdcproto.h` 175, `cdcrndis.c` 161, `cdcncm.c` 152, `cdcusb.h` 86); glue `cdcusb.c` 1,620 (WDM), `cdcnet.c` 951 (NDIS) | NDIS 5.0, and 5.1 on x64 |
| usb-wdm-free Ethernet core | as each driver | OS-free 517 (`netchip.h` 255, `netchip.c` 151, `netusb.h` 111); glue `netusb.c` 1,427 (WDM), `netcore.c` 1,358 (NDIS) | NDIS 5.0, and 5.1 on x64 |
| Chip cores | | `rtlchip` 2,777, `ax7chip` 969, `axchip` and `axframe` 860, `srchip` 334: all OS-free | Behind `netchip.h` |

Already split, the furthest of any kind: each chip core is register sequences and framing behind one chip interface (`netchip.h`), with no USB, kernel or NDIS call (`axctrl.c` head: "No USB, kernel, NDIS or allocation"); `rtl815x` "has a rewritten chip core" (README, release 0.1.2). The Ethernet core is held as four identical copies (`netcore.c`, `netusb.c`, `netchip.c`, `netchip.h`, `netusb.h`, `coretest.c`, the same blob in each of the four folders) and was "Derived from cdcnet's cdcnet.c" and "cdcusb.c" (their heads), so `cdcnet` and the Ethernet core are two branches of one NDIS and WDM edge. The NDIS 5.0 upper edge matches rdc-usb-windows's question 1 as proposed there (NDIS 5.0; roadmap task 10.2).

### 4.7 Printers and still image

| | Systems | Files and lines | Upward |
|---|---|---|---|
| The parents | | None | |
| usb-wdm-free `usbprn` | 98 SE; ME by an INF for ME's `usbprint.sys` | OS-free 556 (`prncore.c`, `prncore.h` 499, "the pure parts of usbprn"; `usbprn.h` 57); glue `usbprn.c` 1,601 (WDM), `usbprnmn.c` 698 (the spooler port monitor, Win32) | `IOCTL_USBPRINT_*`, port monitor |
| usb-wdm-free `usbmtp` | Not released | OS-free 1,799 (`slot.c`, `slot.h` 1,338, "Pure transition code: no kernel calls"; `cfgwalk` 327; `usbmtp.h` 134); glue `usbmtp.c` 2,160 | Its own requests; the library not written |

Already split: the printer's alternate choice, quirks and 1284 id are in `prncore.c`; MTP's request slots are a pure state machine with a host model check.

### 4.8 By kind, in short

| Kind | Parents | usb-wdm-free, OS-free / glue lines | Split already |
|---|---|---|---|
| Audio | WINUSB (DOS to 95), WINUSB 1.4 (NT) | `uac2` 5,088 / 5,691; `uac1` 6,344 / 5,326 (shared); `usbmidi` 528 / 1,603 | In part: `src/audio/common`; the isochronous part inside a WDM file |
| Video | WINUSB, WINUSB 1.4 | `uvc98` 1,726 / 2,601; `uvcdec` 522 / 354 and libjpeg-turbo | Yes, module by module |
| Game pads | none | `xpad98` 1,468 / 1,454 | Yes |
| Absolute pointers | WINUSB 1.4, WINUSB | `absptr` 1,010 / 1,609 | Yes |
| Floppy | WINUSB 1.4 (CBI) | `usbflop`: an INF | - |
| Serial | none | `usbcom` 2,335 / 4,112 | Yes, by its own words |
| Network | none | `cdcnet` 825 / 2,571; Ethernet core 517 / 2,785; chips 4,940 / 0 | Yes; the core copied four times |
| Printers | none | `usbprn` 556 / 2,299 | Yes |
| Still image | none | `usbmtp` 1,799 / 2,160, unreleased | Yes |

### 4.9 Video, feature by feature

Asked for by the answer to question 1 (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well."). Read from the code at the commits named: WINUSB `src/core/uvc.c` (`931b07f`), WINUSB 1.4 (its NT line, as it stood at 1.3) `src/usbvideo.c` with `src/usbntioc.h` (`bf571d2`), usb-wdm-free `src/video/uvc98` (`8f8ad83`), the lines named; each row is what the code shows, not a test.

| Feature | WINUSB `uvc.c` | WINUSB 1.4 `usbvideo.c` | usb-wdm-free `uvc98` |
|---|---|---|---|
| Uncompressed formats | YUY2 and NV12, by the first four bytes of the format GUID (60-61, 113-116); any other skipped | Any, its FourCC the first four bytes of the GUID with its bits per pixel (198-203); the head names YUY2, UYVY, NV12, I420, Y800 (5-6) | YUY2, NV12, I420 and M420, by the whole GUID and its bits per pixel (`uvcdesc.c` 187-192, 228-231) |
| MJPEG | Yes (118-121) | Yes, and an uncompressed format whose FourCC is `MJPG` is taken as MJPEG (199-201) | Yes (`uvcdesc.c` 227), decoded by the separate `uvcdec` codec |
| Frame-based and other formats | Passed over: frame-based, DV, MPEG-2 TS, stream-based (122-124) | Frame-based parsed with its frames (194, 210-215), its frame size taken as width x height x 2 (142) | Counted and skipped with their frames: MPEG-2 TS, DV, frame-based, stream-based, H.264, VP8 (`uvcdesc.c` 212-216) |
| UVC versions, probe size | 26, 34 or 48 bytes by `bcdUVC` (313), and 26 again when the longer probe is refused (322-326) | 26, 34 or 48 by `bcdUVC` (574), the probe read first (589); no shorter retry | 26, 34, 48 for exactly 1.00, 1.10, 1.50 (`uvcctrl.c` 17-19), the 1.1 and 1.5 fields kept (35-39, 58-63) |
| Isochronous | One payload per packet (268); the smallest alternate that carries the payload, else the largest (389-392); high-bandwidth and SuperSpeed companion sizes counted (97-103) | Per-packet status (440-444); the smallest alternate that carries the payload, else the largest (661-669); 6 transfers of 32 packets at High Speed, 16 at Full Speed (47-49) | Isochronous only (`uvcusb.c` 321, `URB_FUNCTION_ISOCH_TRANSFER`; no bulk path by search of `uvcusb.c` and `uvcdesc.c`) |
| Bulk | For bulk-only cameras, 2 transfers (11), a payload ended by a short transfer or at its size (284) | For bulk-only cameras, 6 transfers, a payload across transfers (386-403, 692-701) | None |
| Still image | None | None | The still method read from the input header (`uvcdesc.c` 205-206) and the payload header's still bit carried with each frame (`uvcpay.c` 96, 58); no still trigger |
| Controls | None | The processing unit: brightness, contrast, hue, saturation, sharpness, gamma, white balance temperature, gain, power-line frequency (`usbntioc.h` 239-247), read with GET_CUR, MIN, MAX, DEF, RES and set with SET_CUR (737-764); the values set are applied again after a device reset (975-983) | None found by search |
| Camera terminal, extension units | None | None | None |
| Resolutions and frame intervals | Up to 32 modes (8); a frame above 640 x 480 x 2 bytes is too large to keep (10, 83); the default interval only (80) | 8 formats of 12 frames of 8 intervals (`usbntioc.h` 208-210); continuous as minimum, default and maximum, discrete sorted fastest first (146-163); frames up to 16 MB (51, 627-639) | Up to 128 frames, 8 streaming interfaces, 128 alternates (`uvcdesc.h` 12-14); an interval checked against the discrete list or the continuous range and step (`uvcdesc.c` 131-144) |
| Error recovery | Lost packets and the header's error bit mark the frame damaged (273-274, 218); a halt cleared inside the bulk completion (305) | Damaged frames counted and dropped (353-367, 417, 443); a failed resubmit retried by the worker (455, 824-833); device-reset entries put the controls back and restart the stream (938-993) | The pipe aborted on stop (`uvcusb.c` 488); "a webcam stream starts again after a stall" (its README, release 0.1.10) |
| Upward | `WINF_CAM_*`: devices, modes, start, stop, the frame (`uvc_api`, 460); two buffers | `IOCTL_USBNT_VIDEO_*` on `\\.\UsbNt`; three buffers, the newest whole frame to the reader (head, 10-14) | A stream class minidriver for Video for Windows, YUY2 or RGB24 (`uvcfmt.c`), MJPEG through `uvcdec` |

**Proposed: the camera features the shared video core takes, and in what order.** The core starts from WINUSB's `uvc.c` for rdc-usb-dos's parity (roadmap question 10, adopted for the work), beside `uvc98` as the base of the WDM binary (question 1, decided); then, each as a recorded change with its host test:

1. From WINUSB 1.4, the frame-interval lists (continuous and discrete) and the larger frame limit: they decide which modes a camera offers at all, and WINUSB keeps one interval and nothing above 640 x 480.
2. From WINUSB 1.4, its error recovery: damaged frames dropped, a failed resubmit retried from work context in place of a halt cleared inside a completion (which record 0002's completion context does not allow), and the device-reset entries; and its bulk payloads across transfers.
3. From WINUSB 1.4, the processing-unit controls with their reapplication after a reset; the upward interface of section 5 of record 0002 gains controls.
4. From WINUSB 1.4, the formats: the FourCC taken from the GUID (UYVY, I420, Y800 beside YUY2 and NV12), then frame-based formats.
5. At the merge with `uvc98`: its stricter descriptor checks, M420, the still bit and its probe fields of UVC 1.1 and 1.5.

Not proposed, since none of the three has them: camera terminal controls, extension units, a still-image trigger.

**Replaced in part.** Steps 1 to 4 above are replaced by record 0014, section 4: the video base is now WINUSB 1.4-pre's `usbvideo.c` (maintainers: "usbvideo.c 1.4 (Recommended)"; roadmap question 10, reopened), which has those features already; `uvc.c`'s GET_DEF and its 48, 34 and 26-byte probe retry are carried in; step 5 stands.

## 5. Options, and a recommendation per kind

The three options, for a kind:

- **(a) usb-wdm-free's driver is the base** of the Windows WDM binary of that kind: it arrives, its OS-free part becomes the kind's core (behind the contract of record 0002 in place of URBs and the kernel), its glue becomes the WDM front end and upper side; the DOS and NT hosts are built on that core later. Cost: the lower edge rewritten from URBs to the contract's operations (the URB counts of section 2.2), the waits of section 2.2 brought under roadmap question 19, the kernel's locks and work items replaced by the contract's services, renaming (section 5.3), and for a kind a parent also has, the parent's behaviours carried into it for rdc-usb-dos's parity by recorded changes. With the aim "one set of cores shared by every system's driver": met, one core per kind. With parity-first: on Windows the measure for these kinds is the free pack itself (rdc-usb-windows's parity table), so the WDM binary starts at parity; where a parent is the DOS measure, rdc-usb-dos's parity waits for those recorded changes.
- **(b) Two bases for now:** usb-wdm-free's for the WDM binary, WINUSB's or WINUSB 1.4's for the DOS and NT hosts, merged into one core later. Cost: two codebases of the kind, each adapted to the contract, and a merge whose size is the overlap of section 4; until the merge, a fix is made twice. With "one set of cores": not met until the merge, which has to be scheduled as a task. With parity-first: each consumer starts from its own measure.
- **(c) usb-wdm-free stays a separate package,** and this repository does only the kinds the parents have. Cost here: none; elsewhere, rdc-usb-windows's parity rows for the free pack stay with an outside package, and Windows 95 and NT 3.1 to 4.0, which usb-wdm-free does not serve, get none of those kinds. With "one set of cores": met for what is here, the free pack's kinds outside it. With parity-first: parity on Windows is then met by xHCI98's free download as it is today.

### 5.1 Per kind

Decided (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well.") (roadmap question 3): as the table proposes. The camera features of WINUSB and WINUSB 1.4: section 4.9.

Network is taken out by a later answer (maintainers: "network drivers in wdm free are not copied over."), given with its reason (maintainers: "Network drivers are not copied over as there will be a universal network driver pack soon that user will install separately."): none of usb-wdm-free's network drivers comes into this repository (`cdcnet`, `rtl815x`, `ax88179`, `ax88772`, `sr9700`, and the shared Ethernet core they carry). So usb-wdm-free is the base for serial, printers and game pads, and beside WINUSB's for audio and video; USB network drivers are not part of rdc-usb-class-drivers, and a separate network driver pack, which the user installs separately, serves them. Nothing more about that pack is known here.

| Kind | Proposed | Why |
|---|---|---|
| Network (`cdcnet`, `rtl815x`, `ax88179`, `ax88772`, `sr9700`) | Not carried from usb-wdm-free (maintainers: "network drivers in wdm free are not copied over."); proposed before that answer: (a), the Ethernet core and `cdcnet`'s edges made one core edge, the four copies one | No parent has it; the chip cores (4,940 lines) are already OS-free behind one interface; NDIS 5.0 is the level proposed for the stand-in (task 10.2); the NDIS stand-in on 95 and NT is then the only new upper side |
| Serial (`usbcom`) | **(a)** | No parent has it; `acmcore` and `chipcore` are already OS-independent by their own words; the VCOMM VxD is the 98 and ME upper side `README.md` asks for |
| Printers (`usbprn`) | **(a)** | No parent has it; `prncore.c` is the core; the port monitor is the 98 SE upper side |
| Game pads (`xpad98`) | **(a)** | No parent has it; its pad logic is OS-free; what it presents is a HID minidriver, so on 95 and NT it sits on the HID class stand-in (Phase 6) |
| Absolute pointers (`absptr`) | **(b)**, then merged into the HID core | The decided HID base is WINUSB 1.4's parser (record 0001, question 6), which covers tablets, touch screens and pens; `absptr`'s `apcore.c` is compared and its devices carried by recorded changes; its minidriver serves 98 SE to 7 until then |
| Floppy (`usbflop`) | **(a)**, as an INF | No code; an INF for Windows' own storage driver, renamed; on 95 and NT floppy drives are the storage core's CBI (record 0001, question 3) |
| Audio and MIDI (`uac2`, `uac1`, `usbmidi`) | **(b)**, merged at the descriptor model and the rate and feedback arithmetic first | The first consumer of the audio core is rdc-usb-dos's Phase 8, whose parity is WINUSB's, with the engine and synthesizer usb-wdm-free lacks (record 0001, question 7); on Windows 98 SE and later the measure is the free pack, which has USB Audio 2.0 controls, capture graphs, the co-installer and its known-issue work that WINUSB's has not; audio's stand-ins on 95 and NT are not scheduled (maintainers), so the WDM binary serves only 98 SE and later meanwhile |
| Video (`uvc98`) | **(b)**, as audio | rdc-usb-dos's Phase 9 measures against WINUSB's `uvc.c` (record 0001, question 8); `uvc98` is the WDM measure, its OS-free modules the likely shape of the merged core |
| Still image (`usbmtp`) | **(c)** for now: kept in view | Not released; its library not written; read again when it is |
| `uvcdec`, `libusb0`, `noaud`, the test helpers | **(c)** | Not device-kind cores: a user-mode codec built on 69,176 lines of libjpeg-turbo; a third-party generic driver; an opt-in INF against a Windows driver's fault, left with usb-wdm-free (roadmap question 26) |

The original proposal, subject to the recorded answers and later changes: (a) for the kinds no parent has, (b) for audio and video, (c) for what is not a device-kind core. It keeps record 0001's rule for choosing a base (the parity measure of the kind's first consumer) and adds no kind to the parents' list of bases.

### 5.2 The relation to usb-wdm-free

Decided (maintainers: "rdc driver should not care about usb-wdm-free. Imagine it's not there.") (roadmap questions 20 and 21): the RDC drivers neither detect nor coordinate with usb-wdm-free's drivers. There is no installer check for them, no ranking arrangement and no hand-over, and usb-wdm-free's own future is not this repository's question.

What follows technically, stated and not remedied: where a usb-wdm-free driver and an RDC driver of the same kind are both offered on a system (98 SE to 8, x64 from XP), both packages' INFs may match the same device id, and Windows picks between them by its own ranking. The names differ throughout: usb-wdm-free's INFs give the provider `usb-wdm-free` (67 INFs) and names with "(wdm-free)" (its release 0.1.11); this repository's are `Retro Driver Consortium` and ` (RDC)`, files `rdcu` within 8.3, settings `RdcUsb` and the kind (`README.md`, "Names"). So every file name, service name, INF and setting of a driver changes on arrival, and usb-wdm-free's settings (`Uac2QueueMs`, `Uac2Realtime`, the Advanced-tab keywords) are not this repository's. A driver that arrives here is measured by this repository's test records (`AGENTS.md`, "Test records say what was read").

### 5.4 For the installer: what usb-wdm-free's staging manifest says

The installer is rdc-usb-windows's; this is what this repository needs from it, not a design of it. usb-wdm-free's release carries `STAGE.TXT` at its top: which INF may be offered to Windows automatically on which system (`STAGE`), which are copy-only with their reasons (`COPY`), and `EXCLUDES` and `COEXISTS` lines for packages that claim the same device id; it is "Read by the xHCI98 installer" (its head). The RDC drivers neither detect nor coordinate with usb-wdm-free's (maintainers: "rdc driver should not care about usb-wdm-free. Imagine it's not there."), so the manifest is not read by anything here; but the same facts apply to these drivers once they arrive under the RDC names, as input to this repository's own rule for what is installed automatically, which is decided by roadmap question 27 as (a): automatic offering requires a passing reading in this repository's own test records; every other INF is copy-only, and opt-in INFs are never offered. As `STAGE.TXT` says at `8f8ad83`, per driver and system (its notes shortened, their dates and record names left out):

| Driver | Offered automatically (`STAGE`) | Copy-only (`COPY`), with its reason |
|---|---|---|
| `uac2` | 98 SE, ME; XP; 7; XP x64 | 2000, XP, Vista, 7, 8 x86, XP x64, Vista to 8 x64: the co-installer `UACCI.INF`, "set up by hand (DefaultInstall)"; Vista, 7 and 8 x64: `uac2wdm.inf` "copy only", "test signing on". 2000, Vista x86 and 8 x86 have no `STAGE` line for `uac2wdm.inf` |
| `uac1` | none | 98 SE: "copy only: for testing 98 SE in QEMU" |
| `usbmidi` | 98 SE; 2000 ("UHCI, EHCI and xHCI98 legs passed") | ME: "by-hand INF (USBMIDI_BY_HAND only); Windows usbaudio serves the rest"; XP, Vista, 7, 8 x86: "by-hand INF"; XP x64: "by-hand INF ...; no x64 leg"; Vista to 8 x64: "no x64 leg; test-signed" |
| `uvc98` | 98 SE ("ME has no leg"); 2000 | |
| `usbcom` | 98 SE, ME (`USBCOM.INF`, `USBCOMP.INF`); 7 x64 (`USBCDC.INF`, "binds Windows usbser.sys") | `USBCDC.INF` on 2000 and XP: "copy only" (in the note of its `STAGE` line) |
| `cdcnet` (not carried) | `CDCNET.INF`: 98 SE, ME; 2000, XP; XP x64; 7 x64 | `CDCNET.INF` on Vista and 7 x86: "no leg on Vista or 7 x86"; `CDCRNDIS.INF` on XP, Vista, 7, XP x64, Vista and 7 x64: "binds Windows RNDIS driver; no passing data leg" |
| `rtl815x` (not carried) | 98 SE, ME; 2000; XP; XP x64 | Vista and 7, x86 and x64: "copy only ...: simulator legs only" |
| `ax88179` (not carried) | 98 SE, ME; 2000 | |
| `ax88772` (not carried) | 98 SE, ME; 2000; XP; 7 ("Vista x86 has no leg"); XP x64; Vista and 7 x64 | |
| `sr9700` (not carried) | 98 SE, ME; 2000; XP; 7 ("Vista x86 has no leg, so its line is 7 only"); XP x64; Vista and 7 x64 | |
| `xpad98` | 98 SE, ME; XP; Vista; XP x64; Vista x64 ("test-signed") | 2000: "copy only while it shares 045E:028F with the non-free x360wc staged on 2000" |
| `absptr` | 98 SE, ME; 2000, XP; XP x64, Vista x64, 7 x64 | |
| `usbflop` | 98 SE ("needs NUSB 3.3 USB storage installed"); ME; 2000, XP, XP x64, 7 x64 ("binds Windows USBSTOR") | |
| `usbprn` | 98 SE; ME (`USBPRNME.INF`, "binds Windows usbprint.sys") | |
| `noaud` | none | 98 SE: "opt-in ...: install by hand only if plugging a webcam freezes 98 SE; staged, it would take the microphone from usbaudio.sys for everyone" |
| `libusb0` (outside) | 98 SE ("ME has no leg") | |

The rows marked "not carried" are network drivers, which do not come (maintainers: "network drivers in wdm free are not copied over.")): they are kept only as a note of what usb-wdm-free's manifest says, not as input for any RDC driver; so are its lines on the free and non-free `rtl815x`, `ax88179` and `ax88772` below.

Its claims on shared device ids, as stated: `uac1` and `usbmidi` "EXCLUDES" on ME and every later system ("uac1 ... serves MIDI-only functions by class; usbmidi by its ids") and "COEXISTS" on 98 SE; `uac1` and `noaud`, and `uvc98` and `noaud`, "COEXISTS" on 98 SE; `xpad98` and the non-free `x360wc` "EXCLUDES" on every system ("both bind the Play and Charge Kit 045E:028F"); the free and non-free `rtl815x` "EXCLUDES" on 98 SE, ME, 2000, 8 and 10 and "COEXISTS" on XP to 7 ("disjoint ids"); the free and non-free `ax88179` "EXCLUDES" everywhere; `ax88772` and the non-free `ax88772b` "COEXISTS" on 2000 to 7 ("disjoint ids"); `xpad98` and the non-free `x360c` "COEXISTS" ("disjoint ids"). Where two packages of the RDC set or of another vendor claim one id, Windows picks by its own ranking (section 5.2); which pairs the RDC set carries is for this repository's rule to state.

### 5.3 What moving a driver costs, by kind

| Kind | Lower edge to rewrite (URB references, `IoCallDriver` sites) | Waits | Upper side kept | New upper sides for 95 and NT |
|---|---|---|---|---|
| Network (not carried, (maintainers: "network drivers in wdm free are not copied over.")) | `netusb.c` and `cdcusb.c`: 11 and 13, 2 and 2 | 5 and 5 | NDIS 5.0 miniport | The NDIS stand-in (Phase 10) |
| Serial | `usbcom.c`, `ucio.c`: 7 and 5 `UsbBuild*`, 7 | 8 | VCOMM VxD (98, ME) | A COM port on NT (task 17.1 of rdc-usb-windows) |
| Printers | `usbprn.c`: 10 and 5 `UsbBuild*`, 5 | 6 | Port monitor (98 SE) | Not scheduled |
| Game pads | `usbio.c`: 7, 4 | 5 | HID minidriver | The HID class stand-in (Phase 6) |
| Audio, MIDI | `uacusb.c`, `umusb.c`: 19 and 6, 4 and 3 | 35 and 15 | PortCls (C++) | Not scheduled (the stand-ins, Phase 13) |
| Video | `uvcusb.c`: 7, 2 | 13 | Stream class | Not scheduled |

## 6. What the contract (record 0002) would need

Record 0002 drafts the operations from the parents' calls. usb-wdm-free's drivers use the same WDM interface and need, by operation:

| Operation in 0002 | What usb-wdm-free's drivers do | Gap |
|---|---|---|
| `xfer_submit` (isochronous) | `uac2`, `uac1` and `uvc98` send `URB_FUNCTION_ISOCH_TRANSFER` and ask the frame number (`GET_CURRENT_FRAME_NUMBER`, 4 and 1); `uacusb.c` handles explicit feedback endpoints and synchronisation (115 mentions) with the rate arithmetic in `uacrate.c` ("USB2 feedback format facts") | No frame number query; no start frame or "as soon as possible" choice; no per-packet length and status in the completion; no pairing of a data pipe with its feedback pipe or rule for implicit feedback; no high-bandwidth (several transactions per microframe) endpoint, which `uvc98`'s 640x480 failure is recorded against (`docs/testing/hcd-matrix.md`, "FAIL for 640x480 (high bandwidth)"). 0002's open choice 2 names only the form |
| `xfer_submit` (bulk) | `usbcom`'s `ucio.c` names zero-length packets 7 times and short transfers (`USBD_SHORT_TRANSFER_OK`) 3 times; `usbprn.c` and `umusb.c` accept short transfers (2 and 1); WINUSB 1.4's video keeps 6 transfers in flight on a pipe (record 0001; `usbvideo.c` 47) | No transfer flags: a short IN accepted, a zero-length packet after an OUT of a whole number of packets (serial, printers, MIDI); no statement of how many transfers a pipe may hold or that they complete in order (video, audio). The network drivers' own needs moved to the next paragraph |
| `xfer_submit` (interrupt) | `xpad98` and `absptr` keep their interrupt IN "armed twice" (their `usbio.c` heads); `cdcnet` and `usbcom` read notifications on one | No rule that a completion may submit again on its pipe, in the context it runs in |
| `if_select` | `uac2`, `uvc98`, `usbmidi`, `cdcnet` select alternates (`SELECT_INTERFACE`) | No distinct failure for "no bandwidth", by which an audio or video core tries a smaller alternate; no rule that alternate 0 is selected on stop |
| `dev_control` | Class and vendor requests to device, interface, endpoint and other (`CLASS_*`, `VENDOR_*`, 6 forms), `GET_STATUS`, the HID report descriptor from the interface | Covered by a setup packet; the WDM front end maps the request type to the URB functions. None |
| `pipe_cancel`, `pipe_reset` | `ABORT_PIPE` in 8 drivers, `RESET_PIPE` up to 6 references | Covered; the drain rule (every transfer completed when `pipe_cancel` returns or later) to be stated |
| `cls_attach(dev, interface)` | `cdcnet` and `usbcom` claim a control and a data interface by the Union descriptor, with fallbacks (`acmcore.c` head: "no Union, Union reversed, combined interface"); `uac2` an audio control and its streaming interfaces; `uvc98` a video control and streaming; `xpad98` the receiver's slots; on 98 SE and ME some bind the whole device and split it (`usbcom.c` head: "acts as bus driver for one child PDO per function") | `cls_attach` takes one interface: a function of several interfaces (by an interface association or a class's union) is not expressible |
| Services | 4 to 35 waits per driver, spin locks, work items (section 2.2); `uac2`'s worker "at real-time priority (`Uac2Realtime`)" (README, release 0.1.8); settings read from the driver key (`Uac2QueueMs`, the network Advanced tab) | Waits are question 19; no priority for a core's work; `config_get` covers the settings once named `RdcUsb...` |
| Above (0002, section 5) | VCOMM port; spooler port monitor and `IOCTL_USBPRINT_*`; HID minidrivers with a synthesized report descriptor; PortCls render, capture and topology; stream class | 0002 has storage, HID input, audio and video: serial (line coding, control lines, break, flow; `ucif.h` and `acmcore.h` models), printers (1284 id, port status, soft reset, the data path; `prncore.h`), a HID device that is not keyboard or pointer (a report descriptor and input reports, as `xpad98` and `absptr` give `hidclass.sys`) and still image are missing; audio has no capture topology or several outputs per device |

**Needed by drivers outside this repository** (open technical points, not decisions). USB network drivers are not part of this repository (maintainers: "Network drivers are not copied over as there will be a universal network driver pack soon that user will install separately."), so no network core and no network upward interface is asked of the contract here. The separate network driver pack still has to reach USB through the interface Windows' network drivers use, the bus driver's URB interface, and what usb-wdm-free's network drivers do there is the measure of what it needs from the bus side (rdc-usb-windows, rdc-usb-core): large bulk transfers with a zero-length packet after an OUT of a whole number of packets and short IN transfers accepted (`netusb.c` and `cdcusb.c` name them 15 and 19 times); several receive transfers in flight on one pipe; interrupt IN for link status kept armed (`cdcnet`'s notifications). These are requirements on the bus side, kept here as found, for rdc-usb-windows and rdc-usb-core to carry.

## 7. Questions for the maintainers

Each is also a numbered question of `docs/roadmap.md`, "Open questions".

1. **usb-wdm-free as a source** (roadmap 3). usb-wdm-free has drivers for every kind of the free pack the parents lack, most already split into an OS-free part and its glue (section 4). (a) A fourth source, per kind as section 5.1 proposes: the base for network, serial, printers, game pads and the floppy INF; a second base beside WINUSB's for audio and video, merged later; not a source for the codec, libusb0 and the unreleased MTP driver; (b) every kind written new here, usb-wdm-free read as documentation; (c) left to usb-wdm-free, carried nothing of. **Recommended: (a), per kind as section 5.1**, because the Windows parity measure for these kinds is that package, and its kind logic is already separate from its WDM code. **Decided** (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well."): (a), per kind as section 5.1; the camera features: section 4.9.

   Network is taken out by a later answer (maintainers: "network drivers in wdm free are not copied over."), with its reason (maintainers: "Network drivers are not copied over as there will be a universal network driver pack soon that user will install separately."): the base for serial, printers and game pads, and beside WINUSB's for audio and video (section 5.1).
2. **usb-wdm-free itself** (roadmap 20). **Decided** (maintainers: "rdc driver should not care about usb-wdm-free. Imagine it's not there."): usb-wdm-free's own future is not this repository's question (section 5.2).
3. **Two packages for one device** (roadmap 21). **Decided** by the same answer (maintainers: "rdc driver should not care about usb-wdm-free. Imagine it's not there."): the RDC drivers and their installer neither detect nor coordinate with usb-wdm-free's; no check, no ranking arrangement, no hand-over. Two packages may both match a device id; Windows picks by its own ranking (section 5.2).
4. **Audio and video: two bases or one** (roadmap 22). (a) usb-wdm-free's for the WDM binary, WINUSB's for rdc-usb-dos (questions 9 and 10 as recommended), merged into one core later, the descriptor model and the rate and feedback arithmetic first; (b) usb-wdm-free's as the one base, WINUSB's engine, synthesizer and behaviours carried for rdc-usb-dos; (c) WINUSB's as the one base, usb-wdm-free read as documentation. **Recommended: (a)**: each consumer starts from its own measure; the cost is the merge, which is to be a scheduled task, not left open. **Decided** by the answer to question 1 (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well."): (a).

   Confirmed (maintainers: "Yes, two bases for now"): usb-wdm-free's driver for Windows WDM, WINUSB's code for DOS and the older Windows, merged into one shared core later.
5. **The third-party parts** (roadmap 23). (a) usb-wdm-free's own code and the files `NOTICE.md` lists as GPL-2.0-or-later arrive with their notices and provenance rows; libusb0, the codec with libjpeg-turbo, the QEMU and libusb patches and the files carrying QEMU code, the export tables and the captured device data stay out; (b) as (a), with the codec and libjpeg-turbo; (c) only usb-wdm-free's original code, the listed adaptations written new from facts. **Recommended: (a)**, with each row marked for attention in section 3 read by the maintainers before the file it names arrives. **Decided** (maintainers: "Your own files and GPL-listed ones only"): the maintainers' own files and the files `NOTICE.md` lists under GPL-2.0-or-later come; `ax88772`, `sr9700`, the file with an upstream dual licence, libusb-win32 and libjpeg-turbo wait until the maintainers have looked at each (section 3.1).
6. **C++ in the audio front ends** (roadmap 24). `AGENTS.md` says "C only. No C++ syntax"; usb-wdm-free's PortCls adapters are C++ (`uacwdm.cpp` 2,787, `usbmidi.cpp` 632). (a) Allowed as it stands, in the front-end files that implement PortCls's interfaces only, the cores in C (as arriving assembly is allowed, maintainers: "Allowed as it stands"); (b) rewritten in C with explicit interface tables on arrival; (c) as (a) until a front end is next rewritten, then (b). **Recommended: (a)**.

   **Decided** (maintainers: "Accept all three"), put to the maintainers as this question with two others: C++ is allowed as it stands in arriving code where Windows' audio framework requires it, like arriving assembly (`AGENTS.md`, "Coding style").
7. **The systems floor of an arriving driver** (roadmap 25). usb-wdm-free checks its imports against the Windows 98 SE DDK; this repository's front ends are at WDM 1.0, exported by Windows 98 first edition and Second Edition both (`AGENTS.md`). (a) Each arriving driver's imports checked against both by task 0.4's list, a gap fixed as a recorded change; (b) arriving drivers kept at 98 SE until a kind's own design record. **Recommended: (a)**.

   **Decided** (maintainers: "INFs come; check 98 first edition too"), put to the maintainers for questions 8 and 7 together: (a); each arriving driver's imports are checked against Windows 98 first edition as well as Second Edition, as rdc-usb-windows does for its bus driver (`AGENTS.md`).
8. **INF-only packages** (roadmap 26): `usbflop`, `usbcom`'s `USBCDC.INF`, `cdcnet`'s `CDCRNDIS.INF`, `usbprn`'s `USBPRNME.INF`, `noaud`. (a) Carried here as INFs with the RDC names, each with its kind; (b) left to usb-wdm-free; (c) carried by rdc-usb-windows's installer. **Originally recommended: (a)**, with `noaud` to be decided with audio.

   The original answer preceded the later decision on `NOAUD98.INF` below.

   **Decided** (maintainers: "INFs come; check 98 first edition too"): usb-wdm-free's INF-only packages come here, under the RDC names: `usbflop`, `USBCDC.INF`, `CDCRNDIS.INF`, `USBPRNME.INF`. Whether the opt-in `NOAUD98.INF` counts as one of them is an open point (section 3.1).

   **Decided** (maintainers: "Q26 (NOAUD98.INF), Q29 (storage core split, option (a)) and Q32: record the choices in use as decided."): the opt-in `NOAUD98.INF` stays with usb-wdm-free and is excluded from the RDC INF-only packages.

## 8. What changes, what stays, and how it will be tested

Question 1 is answered (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well."), and `docs/legal-provenance.md` records usb-wdm-free as a source; no file of it has arrived yet. For a kind whose base it is, its files arrive as `docs/legal-provenance.md` and roadmap question 16 say, each with its provenance row and the notices it carries, and are adapted by recorded changes; usb-wdm-free's host tests and simulators come with its core (roadmap question 18), and the first reading of an arrived driver is the same leg usb-wdm-free's own record reads, recorded in this repository's `docs/testing/` as single, on an emulator or on a machine, as it was.

## 9. How the counts were taken

With Git Bash and Python 3 in a clone of usb-wdm-free at `8f8ad83` (`git rev-parse HEAD`; its working tree clean), nothing in it run or written, the scripts kept outside every repository:

- Files and lines: `git ls-files`, and the newline count of each file (`wc -l`).
- A driver's files: its build script's module list (`set MODULES`, `set SOURCES`, the `cl` lines; `uvcm1.c` includes `uvcmini.c`), with the project headers its files include, followed through includes in the file's folder and `src/audio/common`. The Ethernet core's files are identical in the four folders by `git hash-object`.
- OS-free or glue: a file is glue if it, or a project header it includes, includes one of the headers of an operating system or kit (`wdm.h`, `ntddk.h`, `ndis.h`, `portcls.h`, `ks.h`, `ksmedia.h`, `strmini.h`, `usbdi.h`, `usbioctl.h`, `usbdlib.h`, `usb.h`, `usb100.h`, `hidclass.h`, `hidport.h`, `windows.h`, `vmm.h`, `vcomm.h`, `basedef.h`, `winsplp.h`, `winspool.h`, `setupapi.h`, `mmsystem.h`, `vfw.h` and kin).
- Seams: comments, string and character literals and preprocessor lines stripped, then the identifiers `URB_FUNCTION_*`, `IOCTL_*`, and the names `IoCallDriver`, `UsbBuild*`, `Ndis*`, `Pc*` and `Ks*`, `StreamClass*`, `HidRegisterMinidriver`, `VCOMM_*`, `KeWaitForSingleObject`, `KeWaitForMultipleObjects`, `KeDelayExecutionThread`, `NdisMSleep`, `KeAcquireSpinLock*`, `IoQueueWorkItem`, `ExQueueWorkItem`, `NdisScheduleWorkItem`, `PsCreateSystemThread` followed by `(` where they are calls. Counts are lexical: a macro is counted where it is named, not where it expands.
- Feedback and zero-length mentions: a case-insensitive count of lines matching `feedback|implicit|sync endpoint|explicit` in `uacusb.c`, and `zero.length|ZLP|SHORT_TRANSFER_OK` in `netusb.c` and `cdcusb.c`, comments included.
- Tests: the C files of a driver's folder named `*test*`, `*tst*`, `*model*`, `acmhost.c`, `hosttest.c`; the Python files named `*emu*`, `*sim*`, `*test*`; the test records by a case-insensitive match of the driver's name in their file names.
- Binaries: files with a NUL byte in their first 64 KiB, or with the extensions `.sys`, `.dll`, `.exe`, `.vxd`, `.lib`, `.a`, `.bin`, `.jpg`, `.cer`.
