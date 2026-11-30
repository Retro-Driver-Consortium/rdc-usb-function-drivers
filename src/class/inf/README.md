# src/class/inf

The INF-only packages of usb-wdm-free, carried here under the RDC names (roadmap task 11.2; maintainers: "INFs come; check 98 first edition too"; roadmap question 26; design record 0003, section 5.1), and one INF written here (record 0045). An INF here carries no driver binary: it binds a driver Windows already has (or a storage pack has put on Windows 98) to a device kind. `docs/legal-provenance.md`, "Code that has arrived", records each arrived file's source, blob and what changed.

| File | Source (usb-wdm-free `src/`, or written here) | Systems it is for | What it installs |
|---|---|---|---|
| `rdcuflp9.inf` | `storage/usbflop/9x/USBFLOP.INF` | Windows 98 first edition and Second Edition with a storage pack that supplies `USBSTOR.SYS`, `USBNTMAP.SYS` and `USBMPHLP.PDR` | No file: registry values naming `USBSTOR.SYS` under `*NTKERN` and `USBNTMAP.SYS` as an upper filter, for UFI floppy drives (08/04/00 and 08/04/01) |
| `rdcuflpm.inf` | `storage/usbflop/me/USBFLOP.INF` | Windows ME | The same, and copies ME's own `USBSTOR.SYS` and `USBNTMAP.SYS` from ME's layout and media |
| `rdcuflpn.inf` | `storage/usbflop/nt/USBFLOP.INF` | Windows 2000 and later, x86 and x64 | No file: the install sections of Windows' `usbstor.inf` by Include and Needs |
| `rdcuprnm.inf` | `print/usbprn/USBPRNME.INF` | Windows ME | No file: ME's own `usbprint.sys`, by registry values, for printer class interfaces |
| `rdcucdc.inf` | `serial/usbcom/USBCDC.INF` | Windows 2000 and later, x86 and x64 | Windows' `usbser.sys` as a service, and the in-box `mdmcpq.inf` sections by Include |
| `rdcurnds.inf` | `net/cdcnet/CDCRNDIS.INF` | Windows XP to 7, x86 and x64 | No file: the install sections of Windows' `netrndis.inf` by Include and Needs |
| `rdcuptpm.inf` | Written here (record 0045, question 857) | Windows ME | No file: ME's own PTP camera path, `ptpusd.dll` over `usbscan.sys`, by `Include=sti.inf` and `Needs=STI.PTPUSBSection`, for PTP camera class interfaces (06/01/01) |

`rdcucdc.inf`'s Windows 2000 ids of composite boards were split out by task 0.11 into `src/manufacturer/inf/rdcucdcm.inf` (design record 0011, section 1.1): this file keeps the single-function boards whole and a composite board's CDC-ACM function by its interface (`&MI_00`) where the board's descriptors fix that function at interface 0, the arduino-esp32 composite boards, whose descriptors compose the interfaces at run time, listed by neither; and `rdcucdcm.inf` holds the composite boards' whole-device bindings, offered by device name and not staged by default, on Windows 2000 alone.

## The names

Provider `Retro Driver Consortium`; every device name ends in ` (RDC)`; file names take the prefix `rdcu` within 8.3 and equal no name of rdc-usb-windows's `docs/names-to-avoid.md`. The names are proposals until the maintainers decide them (`AGENTS.md`, "Names"). `DriverVer` is `@DRIVERVER_DATE@` with the version 0.1.1.0: the INF file format requires a date, it is not a document's date, and packaging writes it in place of the token, one date for every INF of a release (roadmap question 75; `scripts/driverver.ps1`).

## What was changed from usb-wdm-free's files

The provider, the display strings, the `DriverVer` line, and the header comments: dates, names of its own documents and of its generator script left out, the facts kept. No section, directive, id or install-section name was changed on arrival; task 0.11 later split `rdcucdc.inf`'s Windows 2000 ids as the note after the table says.

## Windows 98 first edition and Second Edition

Read against rdc-usb-windows's `docs/gap-analysis` (`frameworks.csv` and `facts.md`, F3) for the file lists, and against the INF text.

- Neither edition has `usbstor.sys`, `usbntmap.sys`, `usbmphlp.pdr`, `usbprint.sys` or `usbccgp.sys`. Second Edition has `usbser.sys` (4.10.0.2222); the first edition has none. ME has all of them.
- `rdcuflp9.inf` is the one INF here that is built from what Windows 98 reads: signature `$CHICAGO$`, class `USB`, `AddReg` and `.HW` sections, `DevLoader`, `NTMPDriver`, `upperfilters` and `DriverFlags` as a DWORD. It installs no file and names `USBSTOR.SYS` and `USBNTMAP.SYS`, which neither edition carries: a storage pack must have put them there (record 0003, section 5.4; roadmap question 76).
- `rdcuprnm.inf` has a Windows 9x signature and would load on 98, but names `usbprint.sys`, which neither 98 edition has: it is for ME.
- `rdcuptpm.inf` has a Windows 9x signature but names no file; it binds onto ME's `STI.PTPUSBSection`, which neither 98 edition's `sti.inf` has: it is for ME. Its text and sections are checked by `scripts/check-ptpinf.py` (`docs/testing/ptp-inf.md`).
- `rdcucdc.inf`, `rdcurnds.inf` and `rdcuflpn.inf` have the signature `$Windows NT$` and decorated model sections: they are not for Windows 98.
- Every INF either names no file, names a file of Windows or of the system's storage pack, or (ME's `rdcuflpm.inf`) copies two ME system files by its `LayoutFile`; no binary of this repository is needed.

Which INF is offered on which system is the installer's (task 11.3; rdc-usb-windows tasks 11.9 and 13.5).
