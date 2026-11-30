# 0001 - The class-driver code of xHCI98, WINUSB and WINUSB 1.4, and a base for each device kind

**Status: Agreed by the maintainers** (task 0.6; maintainers: "Confirm all (Recommended)"). It decides nothing itself. The proposals below retain their original wording; their current decisions follow the roadmap's answers and later changes; the questions at the end are the maintainers' (each is also a numbered question of `docs/roadmap.md`, "Open questions", given as "(roadmap n)"). Answered by the maintainers, each quoted where it is recorded: questions 1 and 11; questions 2 to 10, first adopted for the work, confirmed by the maintainers as adopted, those with an answer of their own as that answer records (roadmap question 2's entry; maintainers: "Confirm all (Recommended)").

## What this record is

Roadmap task 0.6 asks for the class-driver code of the three parent projects to be mapped before any of it arrives: what each parent has for each device kind, for which systems, how large it is, what it calls below (the seam a class-driver contract must cover), what it presents upward, and which parent each kind's core would start from. The controller cores, the common foundation and the host contract are rdc-usb-core's (its records 0002 to 0007); the hosts and front ends of DOS, Windows 1 to 3 and rdc-usb-dos's Windows 95 driver are rdc-usb-dos's (its record 0001, which maps WINUSB file by file and sends its device-kind files here); the host controller drivers and the shim are rdc-usb-windows's. This record takes the files those records send here, and the class code of xHCI98 and WINUSB 1.4 that no record has placed yet.

It rests on:

- `README.md`, the maintainers' decisions for this repository: cores that more than one system's driver is built from; thin WDM front ends at WDM 1.0 beside them; rdc-usb-dos building the same cores; the upper side of a kind with no class framework on Windows 98 inside the class driver; stand-ins for the HID class and NDIS planned, those for kernel streaming, the audio port layers and the stream class later, not scheduled; no framework file of Windows copied.
- rdc-usb-windows: `docs/architecture.md` (the upper side by device kind, class frameworks, the streams interface: maintainers: "Windows 8 shape + extension"), `docs/roadmap.md` (the phases that need class drivers, the feature-parity table, the order of the shim's work), `docs/gap-analysis/facts.md` F3 and F5 (what Windows 98, 98 SE and ME carry).
- rdc-usb-core: record 0005, section 5 (class binding by name kept out of the foundation, "The embedder and rdc-usb-class-drivers: a registry of classes in place of the names"), record 0006 ("Device-kind upcalls ... belong to the device-kind code of rdc-usb-class-drivers and its own contract"), record 0007 (a draft), `candidate/usbnt/README.md` (WINUSB 1.4's 10 class files held back as belonging here).
- rdc-usb-dos: record 0001 (sections 2.2, 3.2 and 4: WINUSB's device-kind files and the split files' class parts sent here) and `candidate/winusb/README.md` ("Not here"), with its decision D37 on the synthesizer (maintainers: "Carried, with the sound work").

See `docs/legal-provenance.md` for the current snapshot evidence. This historical inventory read xHCI98 3.6.0.0, commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5` (`044021d`), https://github.com/yeokm1/xhci98; WINUSB 1.2, commit `931b07fed072d1234be0c9c70c0760d43a746722` (`931b07f`), https://github.com/ages2001/WINUSB; WINUSB 1.4 (its NT line, as it stood at 1.3), commit `bf571d257a2d3527edfa154f171f9290072ec799` (`bf571d2`), https://github.com/ages2001/USBNT. No code of theirs is in this repository and none is copied here: file paths, routine and structure names, request codes, line counts and described behaviour are given as facts. Paths are relative to each project's root. This record states no legal conclusion.

## 1. What was read

| Read | Files |
|---|---|
| In full | None of the parents' files in full. |
| Head comment, function list, and the lines named | xHCI98: `src/uas/uas.h` 1-50, `uas_iu.c` 1-25, `uas_xport.c` 1-12, `src/hcd_bot.c` 1-30, `src/xhci_bot.c` 1-25, `src/xhci98_streams.h` 1-12, `src/xhci98_xfer.h` 1-15, `test/test_uas.c` 1-12, and its `README.md` (searched). WINUSB: the head comments of `src/core/hid.c`, `ptp.c`, `msc.c` (with 1-30 and 328-380), `uaudio.c`, `uvc.c`, `synth.c`; the function list of `aeng.c`. WINUSB 1.4: the head comments of every file named in section 2.3, and `src/usbcore.c` 857-926 (`BindInterfaces`); the declarations of `src/usbnt.h`, `usbos.h`, `usbinput.h`, `usbscsi.h`, `usbaudio.h`, `usbvideo.h`, and the function list of `usbmsc.c`, `usbhid.c`, `usbaudio.c`. |
| Counted by script only (section 8) | Every file of sections 2.1 to 2.3: their lines, and the names each calls that it does not define, comments and strings stripped. |
| Not read | The bodies of the class files beyond the lines named; xHCI98's `src/net`, `src/pfw`, `src/vsd`, `src/stor98` beyond their file lists; WINUSB 1.4's Windows 2000 and XP side (`usbdi.c`, `wdmbus.c`, `wdmflt.c`, `wdmmain.c`, `wdmtree.c`, `wdmps2.c`) beyond their head comments; every parent's documents beyond what is cited; usb-wdm-free beyond its `README.md` lines 1-70 and its file list (section 6). |

So every count here is a count of names in code, not a reading of what the code does; every statement of behaviour is the parent's own head comment, cited.

## 2. The class code of each parent

"Lines" is `wc -l`. The last column records the original proposals (section 5); current decisions follow the roadmap's answers and later changes.

### 2.1 xHCI98

xHCI98's bus driver presents each USB device or function as a device object for Windows' own class drivers and for its own; its one class driver of its own is the UAS driver. Its other folders under `src` are not class drivers: `src/cm` the Thunderbolt and USB4 connection manager, `src/net` Thunderbolt networking, `src/hlpr` the x86 helper, `src/pfw` and `src/vsd` the memory-window and Stor98 helpers, `src/stor98` Stor98.

| File | Lines | What it is (its head comment) | Proposed |
|---|---|---|---|
| `src/uas/uas.h` | 565 | "xhciuas.sys, the project's USB Attached SCSI class driver": the stack, transports, locking | Split: the shared declarations to the UAS core; the WDM device objects to the UAS front end |
| `src/uas/uas_iu.c` | 1,906 | "the pure core of xhciuas.sys": information units, tags, the configuration walk, sense and pass-through folds; "IRQL: any; no function here takes a lock or touches the DDK" | The UAS core, whole |
| `src/uas/uas_iu.h` | 766 | Its declarations | The UAS core, whole |
| `src/uas/uas_xport.c` | 4,088 | "the UAS transport engine": the request queue, tags, the information units on the four pipes in both transports, timeouts, task management and reset recovery | The UAS core, adapted behind the contract (its IRPs and spin lock become the contract's operations and lock) |
| `src/uas/uas_fdo.c` | 981 | The function device: Plug and Play, power, the pipes | The UAS WDM front end |
| `src/uas/uas_pdo.c` | 1,263 | One device per logical unit, with the storage ids the class INFs match; SRBs | The UAS WDM front end (its upper side) |
| `src/uas/uas_entry.c` | 256 | The driver's entry and dispatch | The UAS WDM front end |
| `src/uas/uas_mem.c` | 162 | Memory helpers | The UAS WDM front end, or the contract's memory service |
| `src/uas/uas_streams.c`, `uas_streams.h` | 192, 55 | The client side of the bus's private streams interface | The UAS front end, rewritten to the decided streams interface (maintainers: "Windows 8 shape + extension"; rdc-usb-windows task 2.1) |
| `src/uas/xhciuas.inf`, `xhciuas-amd64.inf`, `xhciuas.rc`, `sources`, `makefile` | 130, 87, 42, 64, 4 | Its installation files, resources and build | The UAS front end, renamed (`rdcu` prefix, `RdcUsbUas...` settings, the provider and suffix: `README.md`, "Names") |
| `test/test_uas.c` | 2,301 | "host vectors for the pure core of xhciuas.sys" | `tests`, with the UAS core |
| `src/xhci98_streams.h`, `src/xhci98_xfer.h` | 153, 293 | The bus's private streams and transfer-size interfaces, for the UAS driver | Not here: they arrived in rdc-usb-core's `candidate/xhci98` (as `rdcu_streams.h`) and rdc-usb-windows's `src/include` (as `rdcu_xfer.h`); the UAS driver here is their client. The streams header now lives at rdc-usb-core's `src/xhci/rdcu_streams.h` |
| `src/hcd_bot.c`, `src/xhci_bot.c`, `src/xhci_bot.h`, `test/test_bot.c` | 842, 616, 235, 747 | "the resume keep of a Bulk-Only drive, the bus's half": the bus's own medium check (TEST UNIT READY, REQUEST SENSE, READ CAPACITY) while `usbstor.sys` is the class driver | Not here: bus-side, in rdc-usb-windows (`rdcu_hcd_bot.c`) and rdc-usb-core (`src/xhci/xhci_bot.*`), "Beside xHCI first, shared later" (maintainers; rdc-usb-core record 0006) |
| `src/net` (15 C files and headers) | 6,188 | Thunderbolt networking, NDIS 5 and NDIS 6.20 miniports | Not here: USB4 networking stays with the TB/USB4 host side (rdc-usb-windows `docs/architecture.md`), its operating-system-independent parts in rdc-usb-core |

The UAS driver's C and headers: 10,234 lines in 10 files.

### 2.2 WINUSB

WINUSB's device-kind files, as rdc-usb-dos's record 0001 (section 2.2) and `candidate/winusb/README.md` ("Not here") send them here, with the class parts of its split files.

| File | Lines | What it is (its head comment) | Proposed |
|---|---|---|---|
| `src/core/msc.c` | 560 | "USB mass storage: Bulk-Only Transport and USB Attached SCSI (with and without streams)"; accepts subclasses 02, 04, 05 and 06 over Bulk-Only (line 374) and the UAS alternate (372) | Compared with the storage and UAS bases (section 5); its behaviour carried into them by recorded changes where rdc-usb-dos's parity needs it |
| `src/core/cdrom.c` 1-308 | 308 of 694 | The MMC command set and medium tracking (rdc-usb-dos record 0001, section 4) | The CD and DVD command set here (question 9); 309-694, the MSCDEX requests, to rdc-usb-dos |
| `src/core/hid.c` | 622 | "USB HID keyboard and mouse (boot and report protocol, wheel, tilt), tablets, precision touchpads (ptp.c)"; the usage to PC set-1 scan code table (from line 5) | Compared with the HID base; the scan code table as rdc-usb-dos's question 18 decides |
| `src/core/ptp.c` | 615 | "precision touchpads (HID digitizer "Touch Pad" collection) over USB and I2C, and the gesture engine" of PS/2 and SMBus pads | The HID core's touchpad part, its USB path; the I2C, PS/2 and SMBus entries left out (not USB) |
| `src/core/uaudio.c` | 916 | "USB Audio Class 1.0 and 2.0 (playback, recording, volume, record source) and USB MIDI output, on top of the sound engine (aeng.c)" | The audio and MIDI core (question 7) |
| `src/core/aeng.c`, the engine | part of 1,556 | Mixing, rate conversion, capture (within 1-918 and `aeng_tick`, 1131-1148); the rings shared with `WINSOUND.DRV`, DirectSound (919-1121), the bridge to WINAUDIO (1149-1360) and the API (1362-1556) are rdc-usb-dos's or left out | The engine to the audio core; where the engine ends and the rings begin is rdc-usb-dos's question 19 (its record 0001, question 3) |
| `src/core/audio.h` | 158 | The engine's declarations | Split with `aeng.c` |
| `src/core/srctab.h`, `src/buildtools/gensrc.py` | 270, 28 | Resampling filter tables and their generator | The audio core |
| `src/core/synth.c`, `synthtab.h`, `src/buildtools/gensynth.py` | 715, 172, 40 | "General MIDI synthesizer: 32 voices of two-operator FM" and its tables | The audio core (maintainers: "Carried, with the sound work"; rdc-usb-dos D37) |
| `src/core/uvc.c` | 534 | "USB Video Class 1.0 - 1.5 cameras"; frames "to applications through WINF_CAM_*" | The video core (question 8); `uvc_api` (460-534) to rdc-usb-dos |
| `src/core/hub.c` | 176 | The hub class | Not here: hubs are rdc-usb-core's |
| `src/core/usbwdm.c` | 665 | The WDM bridge of Windows 98 and ME | Not here: not carried by rdc-usb-dos (its D20) |

The device-kind files whole (`hid.c`, `ptp.c`, `msc.c`, `uaudio.c`, `uvc.c`, `synth.c`, `synthtab.h`, `srctab.h`, `gensrc.py`, `gensynth.py`): 4,472 lines; with the class parts of `cdrom.c`, `aeng.c` and `audio.h`, about 5,900.

### 2.3 WINUSB 1.4

WINUSB 1.4's class files, which the former rdc-usb-core candidate inventory set aside for this repository, with their Windows NT sides and the vendor card reader.

| File | Lines | What it is (its head comment) | Proposed |
|---|---|---|---|
| `src/usbmsc.c` | 3,018 | "USB mass storage (Bulk-Only, CBI and UAS transports) and the removable disk slots presented to the operating system as SCSI targets": Bulk-Only 279-575, CBI 576-624, UAS 625-1067, the disk slots and SCSI request interface 1585-2034 and 2239-2336, the vendor block targets 2890-2997 | Split: the transports to the storage core (Bulk-Only and CBI: question 3); the slots and SCSI request interface to the storage driver's shared upper part; the UAS path compared with xHCI98's (question 4) |
| `src/usbscsi.h` | 103 | "SCSI request interface between the USB mass storage code and the operating system side (virtual SCSI adapter)" | The storage core's upward interface, as a model for the contract (record 0002) |
| `src/usbblk.h` | 39 | Block devices that are not USB mass storage "appear in the same disk slots as the USB disks" | With the card readers (question 11) |
| `src/usbhid.c` | 1,011 | "HID keyboard (boot protocol) and mouse / tablet (report protocol with boot protocol fallback) driver" | The HID core (question 6) |
| `src/hidparse.c` | 639 | "small HID report descriptor parser": mice, pointers, touch screens, pens, touch pads, keyboards, the boot report | The HID core |
| `src/usbinput.h` | 164 | "keyboard and mouse events delivered by the HID driver. Flag values match the NT KEYBOARD_INPUT_DATA / MOUSE_INPUT_DATA ones." | The HID core's upward interface, as a model for the contract |
| `src/usbaudio.c`, `usbaudio.h` | 2,299, 39 | "USB Audio Class 1.0 and 2.0 streaming and USB MIDI output"; an interface "for clients (the AUDIONT sound driver on NT, the test kernel)" | Compared with WINUSB's (question 7); `usbaudio.h` as a model for the audio core's upward interface |
| `src/usbvideo.c`, `usbvideo.h` | 1,008, 23 | "USB Video Class (UVC 1.0 / 1.1 / 1.5) cameras"; YUY2, UYVY, NV12, I420, Y800, MJPEG; reached through `\\.\UsbNt` | Compared with WINUSB's (question 8) |
| `src/ntscsi.c` | 690 | "virtual SCSI port (\Device\ScsiPortN) through which disk.sys and cdrom.sys see the USB mass storage slots" | The storage driver's upper side on Windows NT 3.1 to 4.0 (question 2) |
| `src/ntinput.c` | 1,420 | "keyboard and pointer port devices for kbdclass/mouclass and the \\.\UsbNt control device (wheel channel for NT 3.x, slot control)" | Split (question 2): the port devices to the HID upper side on NT; the control device to rdc-usb-windows |
| `src/ntaudio.c`, `usbntaud.h` | 74, 154 | "\Device\UsbNtAudio: hands the USB audio class interface ... to other kernel drivers such as the AUDIONT sound driver" | With the audio stand-ins, later, not scheduled (maintainers) (question 2) |
| `src/rtsxusb.c`, `sdcard.c`, `sdcard.h` | 854, 571, 82 | "Realtek USB card readers with the vendor specific protocol"; SD and MMC cards behind a card reader host, as removable disks | Question 11 |
| `src/ptp.c`, `ptp.h` | 431, 92 | The touch pad gesture engine; its callers at `bf571d2` are the I2C, PS/2 and SMBus pads (`usbhid.c` calls none of it) | Left out with its callers: not USB ("Left out of the RDC USB repositories", maintainers) |
| `src/usbcore.c` 857-926 | 70 of 2,292 | `BindInterfaces`: class binding by interface class (hub, mass storage, HID, audio, video, vendor) | Not code here: replaced by a registry of classes (rdc-usb-core record 0005, section 5); its rules are the contract's (record 0002) |
| `src/usbdi.c`, `wdmbus.c`, `wdmflt.c` | 2,694, 1,565, 423 | Windows 2000 and XP: devices given to Windows' own class drivers; WINUSB 1.4's device bus presenting keyboards, mice and disks; a lower filter of `disk.sys` on `usbstor.sys`'s disks | Not here: WINUSB 1.4's 2000 and XP build is not named as coming (rdc-usb-windows `docs/roadmap.md`, "Learned from WINUSB and USBNT"); read only for the facts cited |
| `src/usbhub.c` | 411 | The hub class | Not here: arrived in rdc-usb-core (maintainers: "Yes, bring it") |

The 10 class files of rdc-usb-core's list (`usbmsc.c`, `usbhid.c`, `hidparse.c`, `usbaudio.c`, `usbaudio.h`, `usbvideo.c`, `usbvideo.h`, `usbscsi.h`, `usbblk.h`, `usbinput.h`): 8,343 lines. The NT sides (`ntscsi.c`, `ntinput.c`, `ntaudio.c`, `usbntaud.h`): 2,338. The card reader (`rtsxusb.c`, `sdcard.c`, `sdcard.h`): 1,507.

## 3. By device kind

### 3.1 What each parent has

Systems are those each parent builds for: xHCI98 Windows 98 SE, ME, 2000, XP, Server 2003, Vista, 7, 8, 8.1 and 10, in 32 and 64 bits where it has an amd64 INF; WINUSB DOS, Windows 1 to 3, 95, 98 and ME (of which the RDC repositories carry DOS, Windows 1 to 3 and 95: rdc-usb-dos D20); WINUSB 1.4 Windows NT 3.1 to 4.0 in one binary, and 2000, XP and Server 2003 in builds of their own. "Calls below" counts the calls of section 4.

| Kind | Parent and files | Lines | Systems | Calls below | Presents upward |
|---|---|---|---|---|---|
| Mass storage, Bulk-Only | WINUSB `msc.c` (with UAS) | 560 | DOS, Win 1-3, 95 | 38 (the whole file) | The host's block layer (`blk_register`, `cd_register`: 4 calls), behind which WINUSB's DOS driver gives DOS units and the BIOS disk calls, and its Windows 95 port driver the I/O supervisor (rdc-usb-dos record 0001, sections 2.4 and 2.6) |
| | WINUSB 1.4 `usbmsc.c` 279-575 | 297 of 3,018 | NT 3.1-4.0; 2000, XP | 76, and 5 to the DMA pool (the whole file) | A SCSI request interface (`usbscsi.h`), behind which `ntscsi.c` is a virtual SCSI port for NT's `disk.sys` and `cdrom.sys` |
| | xHCI98 | none | | | Windows' `usbstor.sys`, or NUSB's on 98 SE (its `README.md`, "SuperSpeed and UAS"); the bus keeps a Bulk-Only drive across a resume (`hcd_bot.c`, not here) |
| Mass storage, CBI (floppy drives) | WINUSB 1.4 `usbmsc.c` 576-624 | 49 | as above | (in the 76) | as above |
| | WINUSB | none: UFI drives over Bulk-Only only (`msc.c` 374) | | | |
| UAS | xHCI98 `src/uas` | 10,234 | 98 SE to 10 | 12 `IoCallDriver` sites: 4 URB functions, 3 internal requests, 5 private requests of its bus | One device per logical unit taking SRBs: `disk.sys` and `classpnp` on 2000 and later, NUSB's `usbntmap` on 98 SE (`uas.h` 4-12) |
| | WINUSB 1.4 `usbmsc.c` 625-1067 | 443 | NT 3.1-4.0; 2000, XP | (in the 76; 3 `UsbOpenStreams`) | as Bulk-Only |
| | WINUSB `msc.c` | (in the 560) | DOS, Win 1-3, 95 | (in the 38) | as Bulk-Only |
| CD and DVD commands | WINUSB `cdrom.c` 1-308 | 308 | DOS, Win 1-3, 95 | none: through `msc.c` | The block layer (`blk_register`, `blk_unregister`: 2 calls), behind which MSCDEX's device requests (309-694, rdc-usb-dos) and the port driver's CD calls |
| | WINUSB 1.4, xHCI98 | none | | | NT's `cdrom.sys` above the SCSI port; Windows' CD class drivers above `usbstor.sys` or the UAS driver |
| HID keyboard, mouse, tablet | WINUSB `hid.c` | 622 | DOS, Win 1-3, 95 | 17 | `plat_key` (PC set-1 scan codes), `plat_kbd_leds`, `plat_mouse`, `plat_mouse_abs`: 7 upcalls |
| | WINUSB 1.4 `usbhid.c`, `hidparse.c`, `usbinput.h` | 1,814 | NT 3.1-4.0; 2000, XP | 12, and 2 calls straight into the controller's operations (`usbhid.c` 704, 706) | `OsKbdInput`, `OsMouseInput` (NT's input record flags): 7 upcalls, behind which `ntinput.c`'s port devices for `kbdclass` and `mouclass` |
| | xHCI98 | none | | | Windows' HID class on 98 and later |
| HID precision touchpad | WINUSB `ptp.c` | 615 | DOS, Win 1-3, 95 | none: called by `hid.c` (6 calls) | Through `hid.c`'s mouse upcalls |
| HID, other (game pads and the rest) | none of the parents | | | | |
| Audio, USB Audio 1.0 and 2.0 | WINUSB `uaudio.c` and the engine of `aeng.c`, `audio.h`, `srctab.h` | 916 and part of 1,556, 158, 270 | DOS, Win 1-3, 95 | 19 (4 isochronous start and stop) | The engine (`adev_register`, `adev_unregister`, `aeng_att_cdb`, `aeng_poll`: 5 calls), behind which `WINSOUND.DRV`, DirectSound on 95 and the DOS programming interface (rdc-usb-dos) |
| | WINUSB 1.4 `usbaudio.c`, `usbaudio.h` | 2,338 | NT 3.1-4.0 | 32 | A client function table (`UaRegister`, `UaOpen`, `UaStart`, `UaMidiOut` and kin; callbacks to produce and consume samples), handed by `ntaudio.c` to the AUDIONT sound driver, another project |
| MIDI output | WINUSB `uaudio.c`; WINUSB 1.4 `usbaudio.c` (`UaMidiOut`) | (in the above) | as above | | as above |
| General MIDI synthesizer | WINUSB `synth.c`, `synthtab.h`, `gensynth.py` | 927 | DOS, Win 1-3, 95 | none | Renders into the engine (`aeng.c` calls `synth_*` 8 times) |
| Video, UVC | WINUSB `uvc.c` | 534 | DOS, Win 1-3, 95 | 18 | A camera programming interface (`WINF_CAM_*`, `uvc_api`) |
| | WINUSB 1.4 `usbvideo.c`, `usbvideo.h` | 1,031 | NT 3.1-4.0 | 14 | `IOCTL_USBNT_VIDEO_*` on `\\.\UsbNt` (through `ntinput.c`'s control device) |
| Vendor card readers (Realtek) | WINUSB 1.4 `rtsxusb.c`, `sdcard.c`, `sdcard.h` | 1,507 | NT 3.1-4.0 | 21 | Block targets in `usbmsc.c`'s disk slots (`MscVirtAttach`) |
| Network (CDC, vendor) | none of the parents (xHCI98's `src/net` is Thunderbolt networking, not here) | | | | |
| Serial, printers, still image (PTP, MTP) | none of the parents | | | | |
| Hubs | not here (rdc-usb-core) | | | | |

"PTP" in WINUSB's and WINUSB 1.4's file names is the precision touchpad, not the Picture Transfer Protocol: no parent has still-image class code.

### 3.2 Where Windows' own class drivers serve

A class driver here is needed on Windows only where the system lacks one, or where parity asks for this project's own (rdc-usb-windows `docs/architecture.md`, "Coexist both ways"; "Who serves a device where both could is for the design record of each device kind").

| System | What it carries, as read | Source |
|---|---|---|
| Windows 95 | No class framework; the OSR 2.1 USB supplement adds `ntkern.vxd`, four USB drivers and `usbcamd.sys` | rdc-usb-windows `docs/gap-analysis/facts.md`, F5 |
| Windows NT 3.1 to 4.0 | Nothing for USB: every upper side is supplied (rdc-usb-windows Phases 15 to 17, from this repository) | rdc-usb-windows `docs/roadmap.md`, "WDM shim: order of work" |
| Windows 98, first edition | `hidclass.sys`, `hidparse.sys`, `hidusb.sys`, `usbaudio.sys`, `usbcamd.sys`, `usbscan.sys`, `ks.sys`, `portcls.sys`, `stream.sys`, NDIS as `ndis.vxd`; no `usbstor.sys`, `usbser.sys`, `usbprint.sys` or `usbccgp.sys` | F3, F5 |
| Windows 98 SE | The same, with `usbser.sys`; no mass storage driver unless NUSB is installed, which adds `usbstor.sys` | F3, F5 |
| Windows ME | The 98 SE files with `usbstor.sys`, `usbprint.sys` and `usbccgp.sys` | F3, F5 |
| Windows 2000 and later | HID, `usbstor.sys`, USB audio and the rest, which the bus driver serves as xHCI98's does (task 2.5); Windows' own UAS driver from Windows 8 (task 5.7) | rdc-usb-windows `docs/roadmap.md` |

What this leaves to this repository on Windows, by kind: **mass storage** on Windows 95, NT 3.1 to 4.0, and 98 and 98 SE where NUSB is absent (rdc-usb-windows task 11.21); **UAS** everywhere before Windows 8 (xHCI98's parity), and on 8 to 10 as offered; **HID** on Windows 95 and NT 3.1 to 4.0, through the HID class stand-in (`README.md`); **serial** on 95, NT, and 98 first edition; **network** through the NDIS stand-in on 95 and NT, and the drivers themselves on every system; **audio, MIDI and video** on Windows 98 and later only, until their stand-ins exist (`README.md`); which devices there need a driver of this project beside `usbaudio.sys` and `usbcamd.sys` is not read here. In rdc-usb-dos every kind is built in, with no class driver of Windows below or beside it.

## 4. The seam: what the class code calls

Counted by script (section 8): names followed by `(` in each file's code, comments, strings and preprocessor lines left out, the names the file defines not counted. A macro called like a function is counted as a call.

### 4.1 Below: the USB layer

| Parent | Operation | Calls |
|---|---|---|
| WINUSB (`hid.c` 17, `msc.c` 38, `uaudio.c` 19, `uvc.c` 18: 92) | `usb_control` | 19 |
| | `usb_pipe_open`, `usb_pipe_close` | 9, 13 |
| | `usb_submit`, `usb_cancel` | 10, 9 |
| | `usb_xfer_sync`, `usb_wait` (synchronous: spin on the poll) | 6, 4 |
| | `usb_clear_halt` | 6 |
| | `usb_set_interface` | 5 |
| | `usb_find_desc` | 5 |
| | `usb_iso_start`, `usb_iso_stop` | 3, 3 |
| | Bound by `struct usb_class` (name, probe, detach, poll), five classes in `usb.c` line 12; `struct usb_dev` fields read directly | |
| WINUSB 1.4 (`usbmsc.c` 76, `usbhid.c` 12, `usbaudio.c` 32, `usbvideo.c` 14, `rtsxusb.c` 21: 155) | `UsbCancelPipe` | 24 |
| | `UsbClosePipe`, `UsbOpenPipe` | 25, 19 |
| | `UsbControl`, `UsbGetDescriptor` | 13, 1 |
| | `UsbSetInterface` | 13 |
| | `UsbClearHalt` | 13 |
| | `UsbTransfer`, `UsbTransferPages` (synchronous) | 12, 1 |
| | `UsbSubmit` (asynchronous, callback) | 9 |
| | `UsbNextDesc`, `UsbFindDesc` | 13, 3 |
| | `UsbPollAll` (the class code runs the core's poll itself) | 6 |
| | `UsbOpenStreams` | 3 |
| | `UsbDmaAlloc`, `UsbDmaFree` (the DMA pool of the foundation) | 5, 7 |
| | Straight into the controller's operations: `Dev->Hc->Ops->PipeOpen`, `PipeClose` (`usbhid.c` 704, 706) | 2 |
| | Bound by `BindInterfaces` (`usbcore.c` 857-926) by interface class; each class exports Attach, Detach, Service and, for some, Tick and the four device-reset entries (`MscResetInterfaces`, `MscBeginDeviceReset`, `MscRestoreDevice`, `MscEndDeviceReset` and their kin) | |
| xHCI98 UAS (WDM requests to its bus's device object) | `IoCallDriver` sites | 12 |
| | URB functions: `SELECT_CONFIGURATION`, `GET_DESCRIPTOR_FROM_DEVICE`, `BULK_OR_INTERRUPT_TRANSFER`, `RESET_PIPE` | 1 each, by code |
| | Internal requests: `IOCTL_INTERNAL_USB_SUBMIT_URB`, `RESET_PORT`, `CYCLE_PORT` | 3, 1, 2 |
| | Private requests of its bus: `IOCTL_XHCI98_OPEN_STREAMS`, `CLOSE_STREAMS`, `RESUME_STATE`, `TELEMETRY`, `TRANSFER_POLICY` | 1, 1, 2, 1, 1 |
| | Bound by Plug and Play: its INF matches a device or function of class 08, subclass 06, protocol 62 (`uas.h` 5-7) | |

So the three parents need the same short list from below: open and close a pipe, a control transfer, an asynchronous bulk, interrupt or isochronous transfer with a completion, a synchronous form of both, cancel a pipe's transfers, clear a halt or reset a pipe, select an interface's alternate setting, read and walk descriptors, open and close streams on a bulk endpoint, and reset or cycle the port; and they are bound to a device by its interface class. Record 0002 drafts the contract from it.

### 4.2 Beside: the host's services

| Parent | Service | Calls |
|---|---|---|
| WINUSB (the device-kind files with `aeng.c` and `cdrom.c`) | Memory: `kmalloc`, `kmalloc_align`, `kfree` | 17, 6, 32 |
| | Time: `plat_ms`, `plat_us`, `mdelay` | 16, 2, 3 |
| | Log: `kprintf` (and `DBG2`) | 47 (10) |
| | CPU: `irq_save`, `irq_restore` (`ptp.c`), `cpu_clflush`, `cpu_features`, `cpu_wbinvd` (`aeng.c`) | 1, 1, 1, 1, 1 |
| | Real-mode addresses: `plat_rm` (`cdrom.c`, the MSCDEX half), `plat_sysrm` (`aeng.c`) | 4, 1 |
| WINUSB 1.4 (the class files, the card reader and the NT sides) | Lock: `OsLock`, `OsUnlock` | 82, 102 |
| | Memory: `OsAlloc`, `OsFree`; `OsDmaAlloc`, `OsDmaFree` | 16, 27; 8, 11 |
| | Time: `OsTimeMs`, `OsStallUs` | 33, 2 |
| | Waits: `OsSleepMs`, `OsEventWait` | 23, 11 |
| | Events: `OsEventInit`, `OsEventSet`, `OsEventReset` | 7, 14, 6 |
| | Worker: `OsWakeWorker`, `OsInWorker` | 20, 3 |
| | Settings: `OsGetConfig` | 18 |
| | Log: `UsbLog`, `UsbFormat` | 82, 6 |
| xHCI98 UAS | The kernel itself: spin locks (`KeAcquireSpinLock` 78, `KeReleaseSpinLock` 93), events and waits (`UasWaitEvent` 13 sites over `KeWaitForSingleObject` and `KeDelayExecutionThread`), work items (`ExQueueWorkItem` 7), pool, MDLs, timers and DPCs, the registry (`RtlQueryRegistryValues` 2) | as listed |

The waits that a host with no thread cannot take as they stand (rdc-usb-core record 0007, a draft): WINUSB 1.4's class files 34 (`OsSleepMs` 23 and `OsEventWait` 11: `usbmsc.c` 10, `usbhid.c` 3, `usbaudio.c` 7, `usbvideo.c` 6, `rtsxusb.c` 1, `sdcard.c` 7); WINUSB's 13 (`usb_xfer_sync` 6, `usb_wait` 4, `mdelay` 3), which its DOS host takes as spins with interrupts off; the UAS driver's 13 `UasWaitEvent` sites.

### 4.3 Above: what each presents

| Parent | Kind | Upward calls | Count |
|---|---|---|---|
| WINUSB | HID | `plat_key`, `plat_kbd_leds`, `plat_mouse`, `plat_mouse_abs` | 3, 2, 1, 1 |
| | Storage, CD | `blk_register`, `blk_unregister`, `cd_register`, `cd_unregister` | 2, 2, 1, 1 |
| | Audio | `adev_register`, `adev_unregister`, `aeng_att_cdb`, `aeng_poll` | 2, 1, 1, 1 |
| | Engine (`aeng.c`) | `plat_bridge_*` (the WINAUDIO bridge, left out), `plat_vol_saved` | 7, 1 |
| WINUSB 1.4 | HID | `OsKbdInput`, `OsMouseInput` (`usbinput.h`); `ntinput.c` calls back `HidSetLeds`, `HidSetTypematic`, `HidMouseButtons`, `HidMouseHasWheel` | 3, 4; 4 |
| | Storage | `OsScsiMediaChange`, `UsbNotifyChange`; `ntscsi.c` calls `UsbScsiQueue`, `UsbScsiGetSlot`, `UsbScsiFreeze`, `UsbScsiPlaceholder` | 6, 6; 3, 1, 1, 1 |
| | Video | `ntinput.c` calls `UvcList`, `UvcStart`, `UvcStop`, `UvcControl`, `UvcGetFrame` | 1 each |
| | Audio | `ntaudio.c` hands a table of 11 `Ua*` functions with its version and size (`ntaudio.c` 11-25) | 11 functions |
| xHCI98 UAS | Storage | SRB functions handled by its logical-unit devices (`uas_pdo.c`): 15 kinds; `IOCTL_SCSI_PASS_THROUGH`, `_DIRECT`, `IOCTL_SCSI_MINIPORT`, `IOCTL_SCSI_GET_ADDRESS`, `IOCTL_STORAGE_QUERY_PROPERTY` | 15 kinds; 6 sites |

## 5. A base for each device kind

**Original proposals; current decisions follow the roadmap's answers and later changes.** The rule this record proposes for choosing: a kind's core starts from the parent whose behaviour is the measure of parity for the kind's first consumer (xHCI98 on Windows, rdc-usb-windows "The goal"; WINUSB on DOS and Windows 1 to 3, rdc-usb-dos D2), unless another parent's code fits rdc-usb-core's foundation, which is WINUSB 1.4's (maintainers; rdc-usb-core record 0005), with clearly less adaptation; and the behaviours of the other parents that a consumer's parity needs are carried into it as recorded changes, as rdc-usb-core carries WINUSB's BIOS hand-back beside WINUSB 1.4's controllers (rdc-usb-dos D30).

| Kind | Proposed base | Reasons | Compared, not the base |
|---|---|---|---|
| UAS | xHCI98's `src/uas`: `uas_iu.c` and `uas_iu.h` as the core whole (2,672 lines, already free of the kernel and host-tested by `test_uas.c`), `uas_xport.c`'s engine adapted into the core behind the contract, the rest the WDM front end | It is the measure of parity on Windows, and rdc-usb-windows's Phase 5 depends on "the UAS driver (xHCI98's `src/uas`)"; the streams interface it sits on is decided (maintainers: "Windows 8 shape + extension"); its pure part needs no adaptation | WINUSB 1.4's and WINUSB's UAS paths: their behaviours read against it for rdc-usb-dos's parity |
| Mass storage, Bulk-Only and CBI | WINUSB 1.4's `usbmsc.c` transports (279-624), with its SCSI request interface and disk slots (`usbscsi.h`; 1585-2034, 2239-2336) as the storage driver's shared upper part | It covers CBI, which floppy drives need (`README.md` lists Floppy) and WINUSB lacks; it is written against the foundation's calls (`UsbControl`, `UsbTransfer`, `UsbSubmit`, `UsbOpenPipe`); rdc-usb-windows's step 3 names WINUSB 1.4's code as the starting point for NT's storage upper side; xHCI98 has no Bulk-Only class driver | WINUSB's `msc.c`, for rdc-usb-dos's parity (its medium checks and the subclasses it takes) |
| CD and DVD commands | WINUSB's `cdrom.c` 1-308 | Only rdc-usb-dos's hosts need it: Windows has CD class drivers above a SCSI upper side; rdc-usb-dos record 0001 sends it here | None |
| HID keyboard, mouse, tablet | WINUSB 1.4's `hidparse.c` and `usbhid.c`, its event records (`usbinput.h`) as the core's upward interface; WINUSB's `ptp.c` for USB precision touchpads | WINUSB 1.4's parser covers report protocol, tablets, touch screens and pens, and its events are not tied to a PC scan-code set; rdc-usb-windows's step 3 names WINUSB 1.4's code for NT's keyboard and mouse; WINUSB 1.4's own gesture engine serves no USB device at `bf571d2` | WINUSB's `hid.c`, for rdc-usb-dos's parity (wheel, tilt, its keyboards); its usage to scan-code table to the DOS host as rdc-usb-dos's question 18 decides |
| Audio and MIDI, with the synthesizer | WINUSB's `uaudio.c`, the engine of `aeng.c`, `srctab.h`, `synth.c` and `synthtab.h` | The first consumer is rdc-usb-dos's Phase 8, whose parity is WINUSB's; on Windows, audio is for 98 and later only until the stand-ins exist, which are not scheduled (maintainers); the synthesizer comes with the sound work (maintainers: "Carried, with the sound work") | WINUSB 1.4's `usbaudio.c`, whose client table (`usbaudio.h`) is a model for the core's upward interface (record 0002) |
| Video | WINUSB's `uvc.c`, without `uvc_api` | The first consumer is rdc-usb-dos's Phase 9 (WINUSB's parity); no parent has a WDM video driver | WINUSB 1.4's `usbvideo.c`: the frame-based formats WINUSB's `uvc.c` passes over (`uvc.c` 122-124 set no type; `usbvideo.c` 193-194 parse them) and its further formats, as improvements after parity. UVC 1.5 is not among them: WINUSB's `uvc.c` already sends the 48-byte probe of UVC 1.5 (313) |
| Network, serial, printers, still image, game pads, other HID | No parent has one (section 3.1) | | usb-wdm-free (question 1, decided), for serial, printers and game pads; network not carried from it (maintainers: "network drivers in wdm free are not copied over."): USB network drivers are not part of this repository (record 0003, section 5.1) |
| Vendor card readers | Not scheduled (question 11) | | WINUSB 1.4's `rtsxusb.c` and `sdcard.c` |

The original proposals for the upper sides on Windows, subject to the roadmap's answers and later changes: on NT 3.1 to 4.0, WINUSB 1.4's `ntscsi.c` for storage and the port devices of `ntinput.c` for the HID stand-in's side (question 2); on Windows 95, the storage upper side to the I/O supervisor, starting from WINUSB's code as rdc-usb-windows's step 4 says, its port driver being in rdc-usb-dos's candidate (`pdr/`); on Windows 98 and ME, the open design question of `README.md`, and on 98 SE with NUSB rdc-usb-windows's question 3.

## 6. Not in the parents

The kinds `README.md` lists that no parent implements: serial (CDC-ACM), printers, network (CDC-ECM, CDC-NCM, RNDIS, vendor Ethernet), still image, HID devices other than keyboards, mice, tablets and touchpads. rdc-usb-windows's feature-parity table gives "The class drivers xHCI98's downloads carry from its free pack: audio, MIDI, webcams, serial, network, game pads, floppy drives, printing" to this repository ("rdc-usb-class-drivers (the drivers)"), and xHCI98's `README.md` names that pack, usb-wdm-free, "free USB class drivers with their source (GPL-2.0-or-later; exceptions are in its NOTICE)".

usb-wdm-free was sampled, not read: at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, https://github.com/yeokm1/usb-wdm-free, its `README.md` lists `uac1`, `uac2`, `usbmidi`, `uvc98`, `usbcom` (CDC-ACM), `cdcnet` (CDC-ECM, CDC-NCM, RNDIS), four vendor Ethernet drivers, `xpad98` (game pads), `usbflop` (an INF for `usbstor.sys`), `usbprn`, `libusb0` and `noaud`, for Windows 98 SE to 8; its file list has C files and headers under `src/audio` (72 files, 21,755 lines), `src/video` (214; 55,129), `src/net` (92; 42,091), `src/image` (14; 11,135, among them `usbmtp`), `src/serial` (13; 9,067), `src/hid` (21; 8,087), `src/generic` (44; 8,561), `src/print` (6; 3,124) and `src/storage` (1; 95). These are WDM drivers for Windows 98 SE and later, not cores; none of it is read further here. Record 0003 inventories it; question 1 is answered (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well.").

## 7. Questions for the maintainers

Each is also a numbered question of `docs/roadmap.md`, "Open questions", given as "(roadmap n)".

1. **usb-wdm-free as a source** (roadmap 3). rdc-usb-windows's parity table gives the drivers of xHCI98's free pack to this repository, and none of the three parents has network, serial, printer, still-image or game-pad code (section 6). Its repository is under the same account as xHCI98's, and its `README.md` states GPL-2.0-or-later. (a) Make it a fourth source: recorded in `docs/legal-provenance.md` at a commit, inventoried kind by kind in a record of its own, as this one does for the parents, and its drivers' cores taken out where a kind has no parent; (b) write those kinds new here, the pack read as feature documentation only; (c) leave those kinds to the pack as it is, offered beside this repository's drivers as rdc-usb-external-drivers' are, and carry nothing of it here. **Recommended: (a)**, because parity on Windows names those drivers and no parent has the kinds; its drivers are WDM drivers, not cores, so a core is still made from each. **Decided** (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well."): (a), per kind as record 0003, section 5.1, with the camera features of WINUSB and WINUSB 1.4 compared in its section 4.9.
2. **Where WINUSB 1.4's NT upper sides go** (roadmap 4). rdc-usb-core's `candidate/usbnt/README.md` says `ntscsi.c`, `ntinput.c` and `ntaudio.c` "belong to rdc-usb-windows's `src/nt`, a later task there"; this repository's `README.md` puts the upper side of storage inside the class driver, and rdc-usb-windows's "WDM shim: order of work", step 3, puts NT's upper side "for keyboard and mouse, as the HID class stand-in, and for mass storage, in the driver itself" here, "USBNT ... its code is the starting point where it fits". (a) Here: `ntscsi.c` as the storage driver's NT upper side, `ntinput.c`'s keyboard and pointer port devices as the HID side on NT, `ntaudio.c` with the audio stand-ins, later; `ntinput.c`'s control device (`\\.\UsbNt`, its wheel channel and slot control) to rdc-usb-windows; (b) all three to rdc-usb-windows's `src/nt` as rdc-usb-core's README says, the drivers here reaching them through an interface of their own; (c) as (a), with `ntaudio.c` not carried, since it serves another project's sound driver. **Recommended: (a)**, which follows `README.md` and the agreed order of the shim's work; rdc-usb-core's README is brought in line by its own change. Originally adopted for the work; current decision and later changes are recorded at the corresponding roadmap question: (a), with `ntaudio.c` provisionally included and the control device split finer. Facts (WINUSB 1.4 (its NT line, as it stood at 1.3) `bf571d2`): `ntscsi.c` 442-443 put an SRB into a request and 467 passes it to `UsbScsiQueue`; `ntinput.c` 273 (`OsKbdInput`) gives the HID core's events upward, and 825 and 840 pass typematic and LED requests down (`HidSetTypematic`, `HidSetLeds`); `ntaudio.c` 11 and 55 publish the `Ua*` table on `IOCTL_USBNT_AUDIO_INTERFACE`. The control device in `ntinput.c` is not one kind's: it also calls video operations (`UvcList` 1281, `UvcStart` 1296) and reads the storage slots (`UsbScsiGetSlot` 1403), so each of its requests goes to the upper side of its kind, and what is no kind's to rdc-usb-windows. rdc-usb-core's `candidate/usbnt/README.md` placed these files in rdc-usb-windows's `src/nt` ("What did not come, and why", line 43: "They belong to rdc-usb-windows's `src/nt`, a later task there"), and none of them has arrived anywhere (rdc-usb-core's arrival of WINUSB 1.4 left them out, as that table says; rdc-usb-windows's `src/nt` holds only its README); the documents to bring into line, each by its own repository's change: rdc-usb-core `candidate/usbnt/README.md` line 43; rdc-usb-windows `src/nt/README.md`, which names no file yet, when its Phase 15 work places the NT side (its tasks 15.2 and 15.5).
3. **The base of Bulk-Only and CBI storage** (roadmap 5). (a) WINUSB 1.4's `usbmsc.c` transports with its SCSI request interface and slots, WINUSB's behaviours carried by recorded changes for rdc-usb-dos; (b) WINUSB's `msc.c` (smaller, Bulk-Only and UAS in one file, no CBI), CBI written new; (c) written new from the specification, both read as documentation. **Recommended: (a)** (section 5). Originally adopted for the work; current decision and later changes are recorded at the corresponding roadmap question: (a), on a condition: the transports are separated from NT's slot policy, and `usbscsi.h` is a model, not adopted whole as the contract for every host. Facts (WINUSB 1.4 (its NT line, as it stood at 1.3) `bf571d2`, WINUSB `931b07f`): the CBI path, `usbmsc.c` 576 (`CbiCommand`); stall and reset recovery, 279 (`BotResetRecovery`) and 310 (`BotReadCsw`, "retries once after a stall"); a transfer owned until its callback has stopped using it, 414, and the queue drained, 462 (`BotQDrain`); WINUSB's binding looks only for the Bulk-Only and UAS alternates, `msc.c` 369, and has no CBI branch.
4. **The base of UAS** (roadmap 6). (a) xHCI98's `src/uas`, its pure part as the core, its engine adapted into the core, the rest the WDM front end; (b) WINUSB 1.4's UAS path in `usbmsc.c`; (c) WINUSB's in `msc.c`. **Recommended: (a)**: it is the parity measure on Windows and is already split into a pure, tested part. Originally adopted for the work; current decision and later changes are recorded at the corresponding roadmap question: (a). Facts (xHCI98 `044021d`): a freed tag is not handed out again at once (`src/uas/uas_iu.c` 32), exercised by `test/test_uas.c` 41; the last-resort recovery ends everything in flight and resets the port "only once every transfer has come back" (`uas_xport.c` 1808-1815, `uasAbortAll` 1825). Cost: its IRPs, MDLs and worker adapted to the contract, and the decided streams interface (maintainers: "Windows 8 shape + extension").
5. **One storage driver on Windows, or two** (roadmap 7). xHCI98 ships a UAS driver and leaves Bulk-Only to `usbstor.sys` (or NUSB's on 98 SE). (a) Two binaries: the UAS driver everywhere, and a Bulk-Only and CBI driver installed only where Windows has no mass storage driver (95, NT 3.1 to 4.0, and 98 and 98 SE without NUSB, as task 11.21 detects), both built from the one storage core; (b) one driver serving Bulk-Only, CBI and UAS, installed for UAS everywhere and for Bulk-Only only where Windows has none; (c) as (b), and also taking Bulk-Only where Windows has a driver. **Recommended: (a)**: it keeps xHCI98's split where parity is measured, and the upper side each binary carries is the same. Originally adopted for the work; current decision and later changes are recorded at the corresponding roadmap question: (a), the two binaries sharing the CDB and logical-unit layer. Facts: UAS is bound by its own protocol identity (xHCI98 `src/uas/uas_iu.h` 72-75: class 08, subclass 06, protocol 62); rdc-usb-windows's roadmap leaves Bulk-Only to the storage path already there (`usbstor.sys`, on 98 SE the path its task 11.21 selects: its task 5.3, `docs/roadmap.md` line 226) and has NUSB detected and respected (its tasks 11.21 and 11.22, lines 364 and 365). The packaging, and what is offered in place of a system's driver, stay the maintainers'.
6. **The base of HID** (roadmap 8). (a) WINUSB 1.4's `hidparse.c` and `usbhid.c`, with WINUSB's `ptp.c` for USB touchpads and WINUSB's behaviours carried for rdc-usb-dos; (b) WINUSB's `hid.c` and `ptp.c` whole; (c) written new from both. **Recommended: (a)** (section 5). Originally adopted for the work; current decision and later changes are recorded at the corresponding roadmap question: (a). Facts (WINUSB 1.4 (its NT line, as it stood at 1.3) `bf571d2`, WINUSB `931b07f`): WINUSB 1.4's parser keeps report ids and the global item stack (`hidparse.c` 126, the global items: report id 132, PUSH 134, POP 135); `usbhid.c` 507-531 takes a boot keyboard in boot protocol and otherwise parses the report descriptor for a mouse or a keyboard, with the boot mouse as the fallback; WINUSB's USB touchpad path builds from the report descriptor (`ptp.c` 321, `ptp_new`) and assembles frames (373, `frame`). WINUSB 1.4's driver translates usages to scan codes itself (`usbhid.c` 82, `MapUsage`), which rdc-usb-dos's choice for its question 18 ("Adopted for the work, open to the maintainers" there: the HID core emits usages, key transitions and motion, and the set-1 translation stays in the DOS host layer) does not allow in the core: `MapUsage` and its tables leave the core for each host that needs set-1 codes (DOS, and NT's port devices).
7. **The base of audio and MIDI** (roadmap 9). (a) WINUSB's `uaudio.c`, its engine and the synthesizer, WINUSB 1.4's client table as the model of the upward interface; (b) WINUSB 1.4's `usbaudio.c` as the class code, WINUSB's engine and synthesizer above it; (c) written new. **Recommended: (a)**: its first consumer is rdc-usb-dos, whose parity is WINUSB's. Originally adopted for the work; current decision and later changes are recorded at the corresponding roadmap question: (a), WINUSB 1.4's client interface kept as the model of the upward interface. Facts (WINUSB `931b07f`, WINUSB 1.4 (its NT line, as it stood at 1.3) `bf571d2`): WINUSB's isochronous stream with fill and done callbacks, `uaudio.c` 444 (`iso_fill`) and 467 (`iso_done`), implicit feedback 570, its operations handed to the engine 864 (`u->a.ops`); WINUSB 1.4's stream callbacks, "called at dispatch level", `usbntaud.h` 107-112 (`UA_STREAM_OPS`), with `UA_CLIENT` at 115-119 (`usbaudio.h` declares the functions, `UaRegister` 18, not these types). usb-wdm-free's audio drivers beside it: record 0003, question 4.
8. **The base of video** (roadmap 10). (a) WINUSB's `uvc.c`, WINUSB 1.4's frame-based and further formats as improvements after parity; (b) WINUSB 1.4's `usbvideo.c`; (c) written new. **Recommended: (a)**, for the same reason as question 7. Originally adopted for the work; current decision and later changes are recorded at the corresponding roadmap question: (a), for first parity. Facts (WINUSB `931b07f`, WINUSB 1.4 (its NT line, as it stood at 1.3) `bf571d2`): WINUSB's isochronous path takes one payload per packet (`uvc.c` 268) and its bulk path completes a payload on a short transfer or at the largest size (284); it already sends the 48-byte probe of UVC 1.5 (313), so UVC 1.5 is not an improvement to come from WINUSB 1.4, as this question said before; WINUSB 1.4 parses frame-based formats (`usbvideo.c` 193-194) that WINUSB passes over (`uvc.c` 122-124 set no type); `uvc_api` (460) stays with rdc-usb-dos; WINUSB clears a halt inside its bulk completion (`uvc.c` 305), which the contract's completion context does not allow (record 0002, section 1, "Gaps to close"): it moves to work context.
9. **The CD and DVD command set** (roadmap 11). (a) Here, as a core rdc-usb-dos builds, as its record 0001 proposes; (b) in rdc-usb-dos with the MSCDEX half, since only its hosts use it. **Recommended: (a)**: it is device-kind logic, and a Windows 95 upper side here may want it. Originally adopted for the work; current decision and later changes are recorded at the corresponding roadmap question: (a). Facts (WINUSB `931b07f`): the command set reaches the device only through a packet function given to it (`cdrom.c` 72, `cmd`; 81, `cd->packet`), keeps the medium state itself (108, `cd_ready`), and the DOS requests begin at 307.
10. **WINUSB's split files** (roadmap 12, with rdc-usb-dos's question 19): the class part of `aeng.c` (the engine within 1-918 and 1131-1148, apart from the rings shared with `WINSOUND.DRV`), of `cdrom.c` (1-308) and of `audio.h`. (a) The lines rdc-usb-dos's record 0001, section 4, draws, the engine's edge drawn by the change that moves it, with both repositories' records updated together; (b) the files whole to one repository, the other building them from there. **Recommended: (a)**. Originally adopted for the work; current decision and later changes are recorded at the corresponding roadmap question: the split is drawn by responsibility; the line ranges of rdc-usb-dos's record 0001 are landmarks only. Facts (WINUSB `931b07f`): inside the engine's range, `aeng.c` 131-133 translate a real-mode ring address (`ringp`, `plat_sysrm`), which is the host's; inside the DOS half of `cdrom.c`, 337 (`start_stop`), 347 (`lock_door`) and 359 (`read_toc`) are MMC commands, which are the command set's.
11. **WINUSB 1.4's Realtek card readers** (roadmap 13). They are USB devices with a vendor protocol (`rtsxusb.c`), the card logic shared with WINUSB 1.4's PCI readers (`sdcard.c`), which are left out ("SD card readers on PCI"). (a) Carried with the storage work; (b) left out; (c) kept in view, not scheduled, since no parity table names them. **Recommended: (c)**. **Decided** (maintainers: "Accept all three"), put to the maintainers with two other items: (c), kept in view, not scheduled. The constraints, for when it is scheduled: the reader speaks a vendor protocol in register command packets on the bulk pipes (WINUSB 1.4 `rtsxusb.c` 7) and installs an SD protocol instance of its own (`SdAttach`, 759), which needs the SD layer's host interface (`sdcard.h` 42, `SD_HOST_OPS`) without the PCI readers, which are left out.

## 8. How the counts were taken

With Git Bash and Python 3, in the clones named above at their commits, nothing in them run or written:

- Lines: `wc -l` of each file (`git show <commit>:<path> | wc -l` for xHCI98, read from `git archive` of `src/uas`, `src/net` and the two headers into a scratch folder outside every repository).
- Calls: a script that strips comments, string and character literals and preprocessor lines from a C file, finds the functions it defines (a name at the start of a line followed by `(` and then `{` before `;`), and counts every other name followed by optional spaces and `(`, keywords left out. It was run per file over the files of sections 2.1 to 2.3; the tables of section 4 sum its output by name. The WINUSB totals agree with rdc-usb-dos's record 0001, section 2.6 (113 calls of the device-kind files into `usb.h`, of which `hid.c` 17, `msc.c` 38, `uaudio.c` 19 and `uvc.c` 18; the rest `hub.c` and `usbwdm.c`, not here).
- Request codes of the UAS driver: the same stripping, then the identifiers matching `URB_FUNCTION_*`, `IOCTL_INTERNAL_USB_*`, `IOCTL_XHCI98_*`, `IRP_MN_*`, `SRB_FUNCTION_*`, `IOCTL_SCSI_*`, `IOCTL_STORAGE_*`, counted per file.
- usb-wdm-free: `git ls-files src/<folder>` filtered to `.c` and `.h`, their count and `wc -l` of their contents.
- The call counts are lexical, and preprocessor lines are left out: a call inside a macro's body is not counted. One more `UsbControl` sits inside the `RD` macro of WINUSB 1.4's `usbvideo.c` (753), beside the 13 counted. The totals of section 4.1 (WINUSB 92, WINUSB 1.4 155, the UAS driver's 12 `IoCallDriver` sites) were taken again by the same method when the questions of section 7 were adopted for the work, with the same result.
