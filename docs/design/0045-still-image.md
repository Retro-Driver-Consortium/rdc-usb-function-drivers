# 0045 - Still image in the first release: scanners and PTP cameras on Windows' own drivers

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The choices in roadmap questions 855 to 860 have recorded independent agreement.** Written before any code; questions 855 to 860 decided under the maintainers' standing instruction by their recommended options, recorded as delegated and not as the maintainers' pick; an independent review agreeing with all six. No code, INF or guest reading is part of this record.

**Roadmap:** task 11.1 (its still image part) and task 11.2 (one INF-only package added to its list); task 1.1 (the upward interface of still image); task 0.8 (the systems and readings of the kind); question 3 (usb-wdm-free's `usbmtp` kept in view).

## Decided before this record

- **Still image is kept in view, usb-wdm-free's `usbmtp` not released** (task 11.1; record 0003, section 5.1, its row for still image: "(c) for now: kept in view"; record 0017, section 2: "no library code" still). It is read again here at the same commit, `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`: its design document, `docs/design/mtp.md` lines 3 to 12, still reads "no package code" and "no library code".
- **No parent project has still-image class code** (record 0001, section 3.1: "'PTP' in WINUSB's and WINUSB 1.4's file names is the precision touchpad, not the Picture Transfer Protocol").
- **Detect, do not assume; no framework file of Windows is copied** (`AGENTS.md`, "The rules that define this repository" and "Third-party material and provenance").

### What was read

- **This repository** at `60e0461` (the branch this record is cut from): `AGENTS.md`; `docs/roadmap.md`, tasks 0.8, 1.1, 11.1 and 11.2, question 3; records 0001 (sections 3.1 and 3.2), 0002 (section 5, the coverage index), 0003 (sections 2.1, 4.7 and 5.1), 0011 (section 1), 0017 (section 2); `src/class/inf/README.md` and `rdcuprnm.inf`.
- **rdc-usb-windows** at `a073f54f` (`dev`): `docs/gap-analysis/facts.md` lines 82, 83 and 105; `docs/gap-analysis/frameworks.csv`, the rows of `usbscan.sys`; `docs/design/0024-usbd-sys.md`, section 2; `docs/media-and-kits.md`, the install media named below.
- **WINUSB 1.4-pre**, by reading, taken as it stands with no commit (question 214), searched whole for still-image code (the words still image, scanner, `usbscan`, PIMA, MTP, Picture Transfer): it has none. What it says of the kind: `MANUAL.md` (SHA-256 `906096e1b62d1b85173a3848491272240eb3367efcfc82df72b1ef86e123c12f`) lines 54 to 57, its WDM bridge on Windows 98 and ME, through which every other USB device, printers and scanners among them, gets its own Windows driver ("the manufacturer's Windows 98 / ME driver or Windows' class driver"), and line 434, "printers (USBPRINT), scanners (USBSCAN), modems"; `MANUAL-NT.md` (`d966bd100cd98760e1d6772806beacfe4879eabfb8f6b0c2971099208afcbf1f`) lines 418 to 424, its NT bus driver letting "scanners and vendor drivers work"; `docs/SPLIT-DESIGN.md` (`5601cc33c403e2b66e044ad79d20727c074d82da0621e22d3bd27dcd0f72728c`) lines 180 and 181, `usbscan` among Windows' own drivers of 98, 98 SE, ME and 2000; `src/nt/src/usbdi.c` (`f3a5fb43ebaee4361449ea809d1e299f3049785162a2fda62a875fd89a738043`) line 1996, the name "Still Image Device" it shows for class 06h, and no driver for it. So WINUSB 1.4-pre leaves the kind to Windows' own drivers and the makers', as this record does.
- **usb-wdm-free** at `8f8ad83`: `docs/design/mtp.md` lines 1 to 14; `src/image/usbmtp/USBMTP.INF` line 26, which binds `USB\Class_06&SubClass_01&Prot_01` to its own class `UsbMtpDevices` (line 10), not to Windows' still image class.
- **Windows' install media**, as data, nothing tracked (rdc-usb-windows `docs/media-and-kits.md` lists them); an INF read in the sections this record cites and otherwise searched for the words it names, the other files by name, size and import table only:
  - Windows 98 first edition, `win98fe-retail.iso`, `win98\PRECOPY1.CAB`: `sti.inf` (SHA-256 `c0cbd7f792700592351e5e3332f042448e587036b8b5aaf00cae995fe61a851d`).
  - Windows 98 Second Edition, `win98se-4.10.2222.iso`: `sti.inf` (`13ea63e0780a3c1f04f30830919b6cd877a14c3ef4c3594466bd7ae5605697ca`); `logiscan.inf` (`4372eadb07d6dc4dc2b75389157a65016695c628f2259b6647c5dfefa4686fb1`), its lines 25 to 75; `lghpscan.inf`, `hpscanms.inf`, `umaxusd.inf` and `kodak.inf`, the other INFs `sti.inf` installs, searched for `USB\`, `usbscan`, `NTMPDriver` and `Class_06` (`lghpscan.inf` names `usbscan.sys`, `hpscanms.inf` and `umaxusd.inf` name `scsiscan.sys`, `kodak.inf` none); `usbscan.sys` 8,944 bytes (`1593856c798d3714bdbb7f6e05107896ed008778d47c56f9be63a9b179fe23f3`, the hash rdc-usb-windows's `frameworks.csv` gives for 98 FE and 98 SE), its import table.
  - Windows ME, `winme-4.90.3000-oem.iso`: `sti.inf` (`e3b413f0796a11c482ab26e1e8ca514e9b4ecd93f5b3e8151acfa3795d260f64`); `kdk2x0.inf` (`20d120c4eec0fec8eb3b523135c90259310b76c5e776e516d2687597a24a69b8`); `usbscan.sys` 14,000 bytes (`42fd9337997cc8b21e04256cd90830d9782ede54bd8415ead29ae5cfa23e3e6b`, as `frameworks.csv`), its import table; `ptpusd.dll` (118,032 bytes, `8f931e955dfd2ac11534e4de3aeed1c783508fad066cf2f1a38e8dd500529a2b`), `ptpusb.dll` (21,264 bytes) and `wiaservc.dll` by name and size in the cabinet set that begins at `BASE2.CAB`; every INF of that set (178) and of `PRECOPY1.CAB` (389) searched for `Class_06` and for `Needs=STI`.
  - Windows 2000 Professional SP4, `win2k-pro-sp4.iso`: `I386\STI.IN_`, `IMAGE.IN_`, `STILLCAM.IN_` expanded, `sti.inf` (`bcf430fb8d61c75cf7b43df856c719f01a0b69d495a6dbc7365c27b92ad9986d`); `I386\DRIVER.CAB` and `SP4.CAB` listed: `usbscan.sys` in both, no file whose name holds `ptp`; no `PTPUSB.IN_` in `I386`.
  - Windows XP Professional SP3, `winxp-pro-sp3-vl-x86.iso`: `I386\PTPUSB.IN_` expanded, `ptpusb.inf` (`2c3e0c89f0e243a8dc110e6de392309441db3a38d658b22408afa0bfd9f0039c`); `I386\STI.IN_`, `sti.inf` (`a812d8f73fa3b43dd4258d0ca5c1802032373238c5b596207232419ef2664566`).
- **The Windows 98 DDK and the Windows XP DDK**, as data: the 98 DDK's `src/scancam` (its `inc/USBSCAN.H`, the head comment "Interface definition for USB still image driver"; its samples `dll/sampusd/SAMPUSD.INF` and `dll/hpsjusd/HPSCAN.INF`); the XP DDK's `inc/ddk/wxp/usbscan.h` and `ptpusd.h` by name, and `src/wdm/wia/wiacam/wiacam.inf`.

**Not read:** the USB still image class specification (not held; no request code of it is stated here); Windows 95's media for still image (rdc-usb-windows's `frameworks.csv` gives `usbscan.sys` absent on every 95 release, read there, not here); Windows NT 3.1 to 4.0's media; Windows XP x64 and Vista and later; QEMU's still-image models; any running system. No code of any source is taken by this record, and it states no legal conclusion.

## 1. What Windows itself has, by system

| System | Still image framework | `usbscan.sys` | A PTP driver of Windows' own | An INF of Windows' own that binds PTP cameras by class |
|---|---|---|---|---|
| 95, all releases; NT 3.1 to 4.0 | None read (no `sti.inf` sought; `frameworks.csv`: no `usbscan.sys` on 95) | No | No | No |
| 98 first edition, 98 SE | STI: `sti.inf` installs `sti.dll`, `stimon.exe` and the Image class (`sti_ci.dll`); no `STI.USBSection` or other install section for a bus | Yes, 4.10.0.1998, 8,944 bytes on both | No | No |
| ME | STI and WIA: `sti.inf` has `STI.USBSection` (`DevLoader` `*NTKERN`, `NTMPDriver` `usbscan.sys`) and `STI.PTPUSBSection` (`ptpusd.dll`, "PIMA15740 Cameras WIA USD", and `ptpusb.dll`, "PIMA15740 USB Transport", with `STI.USBSection`'s values; `Model=PIMA15740`) | Yes, 4.90.3000.0, 14,000 bytes | Yes: `ptpusd.dll`, `ptpusb.dll` | No: only `kdk2x0.inf` uses `STI.PTPUSBSection`, for three Kodak ids (`USB\VID_040A&PID_0140`, `0200`, `0121`) |
| 2000 SP4 | STI: `sti.inf` has `STI.USBSection` (the `usbscan` service) and no PTP section | Yes | No | No |
| XP SP3 | STI and WIA: `sti.inf` has `STI.USBSection` and `STI.PTPUSBSection` (`ptpusd.dll`) | Yes | Yes | Yes: `ptpusb.inf`, `[Generic]`: "Digital Still Camera", `USB\Class_06&SubClass_01&Prot_01`, by `Include=sti.inf`, `Needs=STI.PTPUSBSection` |

What the rows show of the two device kinds under this class:

- **Scanners** have no USB class of their own in any INF read: every USB scanner model in them is bound by its maker's vendor and product id (`logiscan.inf`: `USB\VID_046D&PID_040f`). `usbscan.sys` only carries the bytes; what makes a scanner scan is the maker's user-mode still image driver (its `USDClass`, a COM server) and its TWAIN data source, which the maker's INF installs beside `usbscan.sys` (`logiscan.inf`, `[AddReg.PageScan_USB]`: `HardwareConfig` 4, `DevLoader` `*NTKERN`, `NTMPDriver` `usbscan.sys`, `USDClass`; the 98 DDK's `SAMPUSD.INF` comments the same shape). On 98 the maker's INF names `usbscan.sys` itself; on ME, 2000 and XP it can use `Include=sti.inf` and `Needs=STI.USBSection`.
- **PTP cameras** report interface class 06h, subclass 01h, protocol 01h (`ptpusb.inf`'s generic id; `USBMTP.INF` binds the same). Windows' generic PTP support is `ptpusd.dll` over `usbscan.sys`; ME carries it and binds it to three ids; XP carries it and binds it to the class.
- **`usbscan.sys` is an ordinary WDM client of the USB stack:** its imports are `ntoskrnl.exe` and `usbd.sys` alone (98 SE's: 28 and 2, `USBD_CreateConfigurationRequest` and `USBD_ParseConfigurationDescriptor`, as rdc-usb-windows's record 0024, section 2, has it; ME's: 40 and 3, with `_USBD_ParseDescriptors@16`). It uses the standard Windows USB interfaces, as Windows' other class drivers do, so it is expected to run over this project's USB stack where that stack gives those interfaces; that is not read here. It needs nothing of this repository.

## 2. Scanners (question 855)

- **(a) Windows' own `usbscan.sys` and STI, bound by each scanner maker's INF, on every system that has them (98 first edition, 98 SE, ME, 2000, XP); this repository ships nothing for scanners**: no INF (there is no class id to bind, and an INF of ours could give a scanner only `usbscan.sys`, without the maker's user-mode driver that makes it scan), no driver and no core. The user documents of rdc-usb-windows's packages may say that USB scanners use their makers' drivers over this project's USB stack; their wording is the maintainers'.
- **(b)** An INF of ours that binds class 06h or chosen ids to `usbscan.sys` alone on 98.
- **(c)** A scanner core and driver of this repository's.

**Recommended: (a).** It is what WINUSB 1.4-pre does (its WDM bridge hands scanners to "the manufacturer's Windows 98 / ME driver or Windows' class driver", and its NT bus lets "scanners and vendor drivers work"); (b) gives a device node that does nothing a user can see; (c) duplicates `usbscan.sys` on systems that have it and still needs each maker's user-mode driver. **Decided under the maintainers' standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, not a pick of the maintainers, an independent review agreeing: (a).

## 3. PTP cameras on Windows ME (question 856)

ME carries Windows' whole generic PTP path (`ptpusd.dll`, `ptpusb.dll`, `usbscan.sys`, `STI.PTPUSBSection`) but no INF that binds it to the class, so a PTP camera other than three Kodak models gets no driver from Windows. The gap is the one `rdcuprnm.inf` fills for printers on ME (`src/class/inf/README.md`, its `rdcuprnm.inf` row: an ME-only INF that binds ME's own `usbprint.sys` to printer class interfaces; `rdcuprnm.inf`'s head comment gives the reason, that ME has the driver and no INF naming it for a printer).

- **(a) An INF-only package written here, `src/class/inf/rdcuptpm.inf`, for Windows ME:** it binds `USB\Class_06&SubClass_01&Prot_01` to ME's own `STI.PTPUSBSection` by `Include=sti.inf` and `Needs=`, the way ME's own `kdk2x0.inf` binds its Kodak PTP models (`[DC15740]`), carrying no file (its form, question 857); the files it installs are ME's, from ME's layout (`LayoutFile=Layout.inf, Layout1.inf, Layout2.inf`, as `kdk2x0.inf` has). In the first release.
- **(b)** Nothing on ME in the first release.
- **(c)** A PTP driver of this repository's own on ME.

**Recommended: (a).** It offers ME's existing PTP path to every interface reporting that compatible id, as Windows offers it to three models (how well a given camera works with ME's `ptpusd.dll` is not read), using only ME's own files, as `rdcuprnm.inf` does for printers, and it is the shape of XP's own `ptpusb.inf`; ME's own `kdk2x0.inf` shows that `Include`, `Needs` and these sections work on ME's setup (by its text; not read on a system). A camera whose maker's INF names its id still gets the maker's driver, since Windows ranks an id match above a class match (inferred from Windows' ranking rules, not read on ME). **Decided under the maintainers' standing instruction** (as question 855): the recommended option taken, not a pick of the maintainers, an independent review agreeing: (a).

## 4. The ME INF's form and names (question 857)

- **(a)** `rdcuptpm.inf`: signature `$CHICAGO$`, class `Image` with its class GUID `{6bdd1fc6-810f-11d0-bec7-08002be2092f}` (the class of `sti.inf` and `kdk2x0.inf`), provider `Retro Driver Consortium`, `DriverVer` with the placeholder of question 75 and version 0.1.0.0; one model, the class id alone; a model section shaped as `kdk2x0.inf`'s `[DC15740]`: `Include=sti.inf`, `Needs=STI.PTPUSBSection`, and in the section itself `SubClass=StillImage`, `DeviceType=2`, `Capabilities=0x35` and `DeviceData` and `Events` naming sections of its own that hold the values of ME's `[STI.PTPUSBDeviceData]` (`Model=PIMA15740`, `Server=local`, `UI DLL=sti.dll`, the `UI Class ID` and the `TransportCLSID` of `ptpusb.dll`) and `[STI.PTPUSBDeviceEvents]` (connected and disconnected); no `.Services` section: `kdk2x0.inf` has one (`[DC15740.Services]`, `Needs=STI.USBSection.Services`), but ME's `sti.inf` has no section of that name, and Windows 9x loads `usbscan.sys` by the `NTMPDriver` value `STI.USBSection` writes, not by a service; the name Windows shows `Digital still camera (PTP) (RDC)` and the two event names, approved by the maintainers in roadmap question 1333; no registry value of its own; its head comment says what it binds and why, as `rdcuprnm.inf`'s does; for ME alone, which system it is offered on being the installer's (task 11.3). `rdcuptpm` is not in rdc-usb-windows's `docs/names-to-avoid.md` (searched).
- **(b)** The model section of `Include` and `Needs` alone, the device's values left to come through `Needs` from `STI.PTPUSBSection`, which sets them too.
- **(c)** Another name.

**Recommended: (a).** `kdk2x0.inf` and XP's `ptpusb.inf` both set these values in their own model sections beside the `Needs`, and whether ME's setup takes them through `Needs` alone is not read; the values are ME's own, written as values, no file copied. The names follow `src/class/inf/README.md`, "The names". **Decided under the maintainers' standing instruction** (as question 855): the recommended option taken, not a pick of the maintainers, an independent review agreeing: (a).

## 5. Where Windows has no PTP support, and Windows 95 and NT 3.1 to 4.0 (question 858)

PTP cameras on 98 first edition, 98 SE and 2000 have no driver of Windows' to bind (section 1); on Windows 95 and NT 3.1 to 4.0 neither kind has one.

- **(a) Nothing in the first release:** PTP cameras are not served on 98 first edition, 98 SE or 2000 in the first release; neither kind is served on Windows 95 or NT 3.1 to 4.0; the release notes say so. Scanners on 98 and later remain as section 2 decides. usb-wdm-free's `usbmtp` (98 SE and ME, its own class and program, not STI; record 0003, section 4.7) stays in view as question 3 has it, read again when it is released. On XP, `ptpusb.inf` supplies the generic PTP binding and scanners use their makers' INFs; nothing of this repository's is needed there.
- **(b)** A PTP user-mode still image driver of this repository's for 98 and 2000 (a COM server under STI, with a TWAIN data source on 98, which has no WIA), and a `usbscan.sys` stand-in for 95 and NT 3.1 to 4.0.
- **(c)** ME's or XP's `ptpusd.dll` or `usbscan.sys` put on the other systems.

**Recommended: (a).** (b) is user-mode imaging code with no source among the parents and no class framework under it on 95 and NT, larger than the rest of Phase 11, for the later release if the maintainers want it; (c) copies files of Windows, which `AGENTS.md` forbids. **Decided under the maintainers' standing instruction** (as question 855): the recommended option taken, not a pick of the maintainers, an independent review agreeing: (a).

## 6. A still image core, and the kind's upward interface (question 859)

Task 1.1 asks for "the upward interface of each kind"; record 0002's coverage index points to record 0040 for printers and to this record for still image.

- **(a) No still image core in the first release, and no upward interface written in the contract:** the index's still image row says the kind is served by Windows' own drivers where the first release serves it (this record), which meets task 1.1 for still image. Should a core be written later (for `usbmtp`'s arrival, or (b) of question 858), its upward interface is decided by its own record, from the shape both `usbscan.sys` (98 DDK `USBSCAN.H`: the pipes `READ_DATA_PIPE`, `WRITE_DATA_PIPE` and `EVENT_PIPE`, and the requests `IOCTL_WAIT_ON_DEVICE_EVENT`, `IOCTL_READ_REGISTERS`, `IOCTL_WRITE_REGISTERS`, `IOCTL_GET_USB_DESCRIPTOR`, `IOCTL_RESET_PIPE` and `IOCTL_CANCEL_IO` among its nine) and `usbmtp` ("It moves bytes; the protocol is the library's", record 0003, section 2.1) already have: a byte transport with the protocol above it in user mode.
- **(b)** That byte-transport interface written into the contract now, with no core to use it.
- **(c)** The index left as it is.

**Recommended: (a).** An interface with no core and no consumer cannot be tested here (`AGENTS.md`: new logic comes with host tests); (c) leaves task 1.1 open for a kind the first release does not build. **Decided under the maintainers' standing instruction** (as question 855): the recommended option taken, not a pick of the maintainers, an independent review agreeing: (a).

## 7. How it is read (question 860)

- **(a)** `rdcuptpm.inf` checked on the build host as the other INF-only packages are (`docs/testing/inf-packages.md`: as text and by its section references, the sections it `Needs` named against ME's `sti.inf` as read here); no guest reading of it in the first release, so the INF is listed as not read in the release notes; a later reading is on ME with a PTP device (QEMU's `usb-mtp` model a candidate, its descriptors not read here), the camera's pictures listed by the Scanner and Camera Wizard.
- **(b)** A reading on ME now.
- **(c)** No host check either.

**Recommended: (a).** The INF carries no code of its own and names only ME's sections, which the host check resolves against ME's `sti.inf`; a guest reading needs a PTP device model not yet read here, and its result would not change the INF's text before a camera is read; the release notes keep it marked untested. Nothing of question 855 or 858 has anything of this repository's to read. **Decided under the maintainers' standing instruction** (as question 855): the recommended option taken, not a pick of the maintainers, an independent review agreeing: (a).

## 8. What changes, what stays, and how it will be tested

- **Changes here:** this record; questions 855 to 860 in `docs/roadmap.md`; task 11.1's still image part and task 11.2's list pointing here; task 1.1's note; record 0002's coverage index row for still image; `docs/testing/test-plan.md`'s line for still image. Later, by its own change: `src/class/inf/rdcuptpm.inf`, its row in `src/class/inf/README.md` and its check.
- **Stays:** record 0003's and record 0011's rows for still image (`usbmtp` kept in view); no file of Windows copied; no still image core, driver or contract change.
- **Tested by:** the host check of question 860 when the INF is written; no guest reading in the first release.

## 9. Questions

Each is also a numbered question of `docs/roadmap.md`, decided not by the maintainers' own choice but under their standing instruction, by its recommended option; an independent review agreeing with all six.

| Question | Section | Recommended | State |
|---|---|---|---|
| 855 Scanners | 2 | (a) Windows' own `usbscan.sys` and STI with the makers' INFs; nothing shipped here | Decided under the standing instruction |
| 856 PTP cameras on Windows ME | 3 | (a) `rdcuptpm.inf`, binding the class to ME's own PTP sections | Decided under the standing instruction |
| 857 The ME INF's form and names | 4 | (a) `Include` and `Needs` as `kdk2x0.inf`; `Digital still camera (PTP) (RDC)` approved in roadmap question 1333 | Decided under the standing instruction |
| 858 Where Windows has no support | 5 | (a) nothing in the first release; `usbmtp` in view | Decided under the standing instruction |
| 859 A core and the upward interface | 6 | (a) none in the first release; the contract's index says so | Decided under the standing instruction |
| 860 How it is read | 7 | (a) a host check; no guest reading in the first release | Decided under the standing instruction |
