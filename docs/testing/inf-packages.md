# The INF-only packages: what was read

Readings of `src/class/inf` (roadmap task 11.2). Two parts: the text and structure checks with the file lists, then the guest readings. The guest readings are emulator readings, and each is single.

## What was run: text, structure and file lists

- **Text and structure:** `scripts/check-text.ps1` over the tree (ASCII with CRLF); a one-off check that every section an `AddReg` or `CopyFiles` line names exists in its INF, every model's install section exists, and every `%string%` is defined. All six INFs passed.
- **File lists:** each INF's dependency files set against rdc-usb-windows's `docs/gap-analysis` (`frameworks.csv` and `facts.md`, F3) for Windows 98 first edition, Second Edition and ME.

## What was run: guests

**Machine.** The emulator machine rdc-usb-windows's 9x guest tools start (`-machine pc`, a Pentium III, 256 MiB, standard VGA, no network card), with the PIIX3 UHCI controller as the only USB controller, so each system used its own UHCI driver; no rdc-usb-windows driver was installed. One guest at a time, each on an overlay of a base image (the base read-only), the overlays removed afterwards. The INFs, the altered copies (below) and the guest scripts were on a medium made from a folder; the guest reported on COM1.

**Guests and devices.**

| System | Base image | Devices plugged |
|---|---|---|
| Windows 2000 Professional, Service Pack 3 | rdc-usb-windows's Windows 2000 base | `usb-net` (RNDIS), `usb-storage` |
| Windows XP Professional, Service Pack 3 | xHCI98's XP image | `usb-net` |
| Windows ME (4.90.3000) | xHCI98's stock ME base | `usb-storage` |
| Windows 98 Second Edition (4.10.2222), no NUSB | rdc-usb-windows's Windows 98 SE base with no USB stack | `usb-storage` |
| Windows 98 first edition | none held installed | none |

**What the emulator has and lacks.** `usb-net` presents RNDIS: its interface is class 02, subclass 02, protocol FF, the ids are `USB\VID_0525&PID_A4A2`. `usb-storage` presents a SCSI bulk-only disk (08/06/50). The emulator has no CDC-ACM device (`usb-serial` and `usb-braille` are FTDI-style vendor devices), no UFI floppy (08/04/00 or 08/04/01), no USB printer, and no device the vendor and product ids of `rdcucdc.inf` name. So:

- `rdcucdc.inf` and `rdcurnds.inf` were read on a device that matches them by class ids (the RNDIS device).
- `rdcuflpn.inf`, `rdcuflp9.inf`, `rdcuflpm.inf` and `rdcuprnm.inf` have no matching device. Each was read as an altered copy: a copy in the scratch area, not tracked, that differs from the INF by the one model line naming the class id (`USB\Class_08&SubClass_04&Prot_00`, or for the printer INF `USB\Class_07&SubClass_01&Prot_01`), replaced by `USB\Class_08&SubClass_06&Prot_50`, the stick's. Its sections, directives and strings are the INF's own. These readings say what Windows does with the INF's sections and values. They do not say that a UFI floppy or a printer works, and a bulk-only stick under a CBI or printer install is expected to fail to start, as it did.

## Observed

### rdcucdc.inf, Windows 2000 (original INF)

Given by the Found New Hardware wizard, from a folder holding the INFs of the build. Windows chose `rdcucdc.inf` for the RNDIS device through the compatible id `USB\Class_02&SubClass_02` (the Generic model). The wizard showed "Digital Signature Not Found" for "USB serial port (CDC-ACM) (RDC)"; after Yes it finished, with no restart.

- WMI: code 0, service `usbser`, name "USB serial port (CDC-ACM) (RDC) (COM3)", id `USB\VID_0525&PID_A4A2\...`.
- Registry: `Enum\USB\Vid_0525&Pid_a4a2\...` has `Class=Ports`, `Mfg=Retro Driver Consortium`, `Service=usbser`, `PortName=COM3`; `Services\usbser` exists after the install.
- Files: `usbser.sys` (22,768 bytes) was in the system's driver folder before the install; the file was already present, so whether the INF's copy request (`CopyFiles=FakeModemCopyFileSection` by the `Include` of `mdmcpq.inf`) copied or replaced anything was not read. One OEM INF copy was made.
- Limit: the device is an RNDIS device, not CDC-ACM; the binding was made on the class ids alone, and no data was passed over the port.

### rdcurnds.inf, Windows XP (original INF)

Given the same folder, Windows chose `rdcurnds.inf` (not `rdcucdc.inf`, which was beside it) for "RNDIS/QEMU USB Network Device": the log shows `USB\Class_02&SubClass_02&Prot_FF` found in it, section `Rndis5`, so the exact id wins over the generic class model. The wizard showed the logo-testing warning for "USB Ethernet (RNDIS, Windows driver) (RDC)"; after Continue the result was "Cannot Start this Hardware (Code 10)", and again at a second plug after a restart.

- The install ran: section `[Rndis5]` was selected and processed from the OEM copy; the service `usb_rndisx` was made with `usb8023x.sys` from XP's driver folder as its image, in group `NDIS`. XP's own `netrndis.inf` has `usb_rndis.ndi` as a section for others to Include (its model line is commented out), which is what the INF's `Needs` names, so the `Include` and `Needs` chain resolved. `rndismp.sys`, `rndismpx.sys`, `usb8023.sys` and `usb8023x.sys` are XP's.
- The device stays in problem code 10. Whether the cause is the INF, XP's RNDIS driver, or the emulator's RNDIS device was not isolated: XP has no INF with a model for this device to compare against (roadmap question 201).

### rdcurnds.inf, Windows XP (emulator model comparison)

The original SetupAPI reading selected Rndis5 from the RDC INF by class id,
installed the OEM copy and set up the usb_rndisx service. A later USB trace
shows a successful RNDIS initialize and then a QUERY for OID_GEN_SUPPORTED_LIST
with an empty information buffer at the end of the message. The model rejected
that offset. Earlier model code also stalled endpoint halt clears. Adding
the endpoint halt handling alone still left the device at code 10. See
[record 0069](../design/0069-xp-rndis-emulator-start.md) for the model source.

A single comparison reading on XP SP3, PIIX3 UHCI and WHPX with the model
corrected at 03e7fe3 passed all eight checks. The guest reported the RDC
provider, rdcurnds.inf, service usb_rndisx, problem code zero, a connected
adapter, DHCP address 10.0.2.15 and a reply from 10.0.2.2. The staged INF
differs from the tree only in its stamped DriverVer date. The reading
predates the host binding check of record 0069.

The device leg's host self-test passed 102 checks. Rechecking the saved
guest output with the new binding check gives four of eight checks
passing before the QUERY fix and eight of eight with the corrected model.
Both saved outputs identify the RDC INF.

### rdcurnds.inf, Windows XP (binding check)

Task 11.2-R passed in a single emulator reading on Windows XP SP3 over
PIIX3 UHCI with the corrected `usb-net` model (QEMU 11.1.2 build at
`7a1ff11`, carrying the model correction of `03e7fe3`). The packaged
`rdcurnds.inf` staged with exit code 0. WMI identified it as the INF
bound to "USB Ethernet (RNDIS, Windows driver) (RDC)". The device
started with problem code 0. Windows reported the named network adapter
with `NetConnectionStatus` 2 (connected). It got `10.0.2.15` by DHCP
and pinged `10.0.2.2` with exit code 0. The guest reported completion.
All eight checks passed.

### rdcuflpn.inf, Windows 2000 (altered copy)

From a folder holding only the altered copy, by Device Manager's Update Driver, "Display a list", Have Disk: the list showed the INF's two models (CB and CBI); the CBI model installed and Windows asked for a restart. After the restart and a plug: service `USBSTOR`, name "USB UFI floppy (CBI) (RDC)", code 31 (Windows cannot load the driver for the device): the CBI install of `usbstor.inf` on a bulk-only stick. `Include=usbstor.inf` with `Needs=USBSTOR_CBI.NT` resolved: a missing section stops an install, and this one did not stop. Not read: a UFI floppy.

A second finding, from the first attempt, which gave Windows 2000 a folder with all four altered copies: the list showed the models of the Windows 9x INFs beside the NT one, and for the CBI model Windows chose a Windows 9x INF (the altered copy of `rdcuflp9.inf`, signature `$CHICAGO$`, `DevLoader=*NTKERN`). It installed, and left the device in code 31 with service `USBSTOR`. Windows 2000 read and installed a `$CHICAGO$` INF here; that other 9x INFs, or other NT-family systems, do the same is an inference, not read. What would keep it away is the installer's gate (task 11.3), which has to offer an INF by system, not by the id alone.

### rdcuprnm.inf, Windows ME (altered copy)

ME's driver folder has `USBPRINT.SYS` (22,640 bytes), `USBSTOR.SYS`, `USBNTMAP.SYS`, `USBCCGP.SYS` and `HIDUSB.SYS`. By Update Driver on the stick, Have Disk, a folder holding the four altered copies: the list showed the printing model and three UFI models; the printing model installed with no file asked for, Windows asked for a restart, and the INF was copied under a shortened OEM name. The class key `Services\Class\USB\0002` held the INF's values `DevLoader=*ntkern` and `NTMPDriver=usbprint.sys`, with `InfSection=UsbPrint`, `ProviderName=Retro Driver Consortium` and `DriverDesc=USB printing support (RDC)`; it also held `DriverFlags` 1, which the INF does not set (present in the class key, source not read); the device's enumeration key took the name and the manufacturer. After the restart and a plug, the configuration manager's problem for the device was 0Ah (cannot start): `usbprint.sys` on a storage interface, as expected. Not read: a printer.

### rdcuflpm.inf, Windows ME (altered copy)

By Update Driver from a folder holding only the altered copy: one UFI model; Windows warned that the current driver might be a closer match (Yes); the install asked for no disk (`USBSTOR.SYS` and `USBNTMAP.SYS` by `LayoutFile` were already on ME) and asked for a restart. After the restart the guest's display was garbled, the guest took no input, and its serial reading did not run. The device was a bulk-only stick under a CBI install; this is not read further and is not shown to be the INF's fault.

### rdcuflp9.inf, Windows 98 Second Edition (altered copy, no storage pack)

The stick appeared in the Add New Hardware wizard as "QEMU USB HARDDRIVE" (the system has no USB storage driver). Given a folder holding only the altered copy, Windows named it, installed "USB UFI floppy (CBI) (RDC)" with no file asked for and no error, and finished. The class key `Services\Class\USB\0002` held the INF's values: `DevLoader=*NTKERN`, `NTMPDriver=USBSTOR.SYS`, `DriverFlags` 2, `InfSection=UFI_CBI`; the device's enumeration key had `upperfilters=USBNTMAP.SYS`. The system's driver folder held no `USBSTOR.SYS`, `USBNTMAP.SYS` or `USBMPHLP.PDR`, as the file lists said, and the configuration manager's problem for the device was 02h (the loader failed). So the INF installs without its files and the device does not start until a storage pack supplies them; question 76's rule, that the installer's gate tests the files and not the system alone, is what this shows. Not read: a storage pack's files with it.

### Windows 98 first edition, not read

No installed Windows 98 first edition image is held, and none was made for this reading. `rdcuflp9.inf` and the file lists for the first edition stay read from the gap analysis and the INF text only.

## Notes on the guests

- The Windows 2000 base showed "The Logon User Interface DLL msgina.dll failed to load" at every start whose emulator clock was earlier than the guest's own last shutdown time; starting the emulator with a later clock (`-rtc`) cleared it. Its base record already notes the message after a guest-made restart.
- The XP image takes a Dvorak keyboard layout; text typed for it was translated.
- Every install on Windows 2000 and ME that ended in a start failure (code 31, 0Ah, a hang) was on a bulk-only stick; none is read as a defect of an INF.
- No INF was changed.

## What the readings say

- `rdcucdc.inf` binds Windows' `usbser.sys` as a service and names the port, on Windows 2000, by its generic class model; read with an RNDIS device, not a CDC-ACM one.
- `rdcurnds.inf` is chosen over `rdcucdc.inf` for an RNDIS device on XP and its `Include` and `Needs` chain resolves; the original model stops at code 10, and the corrected model starts and passes traffic on the same controller kind.
- `rdcuflpn.inf` (Windows 2000), `rdcuflpm.inf` (ME), `rdcuprnm.inf` (ME) and `rdcuflp9.inf` (98 Second Edition) were read only as altered copies on a bulk-only stick: the values seen in the registry were the INFs' own (ME printer INF, 98 Second Edition floppy INF) and the Include chain of the Windows 2000 floppy INF resolved; the ME floppy INF's install ended in a hang and no CBI install was shown working; no UFI floppy and no printer was read.
- In one reading a Windows 9x INF was chosen and installed on Windows 2000 (an inference, not read, that any 9x INF would on the NT family); `rdcuflp9.inf` installs without its files on 98 Second Edition and the device then fails to load.

## What was not read

Windows 98 first edition; a CDC-ACM device; a UFI floppy; a USB printer; a storage pack with `rdcuflp9.inf`; the INFs on Windows versions later than 2000 and XP; the 64-bit models.

## File facts

The file facts of `src/class/inf/README.md`, "Windows 98 first edition and Second Edition", were read from the gap analysis and from the INF text. The Second Edition, ME, 2000 and XP rows are now also read in a guest: Second Edition has no `USBSTOR.SYS`, `USBNTMAP.SYS` or `USBMPHLP.PDR`; ME has `USBPRINT.SYS`, `USBSTOR.SYS` and `USBNTMAP.SYS`; Windows 2000 has `usbser.sys`; XP has `rndismp.sys`, `rndismpx.sys`, `usb8023.sys` and `usb8023x.sys`.
