# 0013 - The serial core: usb-wdm-free's usbcom as the base of CDC-ACM and the USB serial bridges, and its upper sides for DOS and Windows

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). Sections 15 and 16 record independent agreement on roadmap questions 370 to 377 for the arrival and engine. Written as a design only; its first slice, the candidate and the pure part with the bridges' modules, has arrived since (section 15; questions 370 to 373, decided under the maintainers' standing instruction, an independent review agreeing), with no change of `src/include/rdcuclle.h`, of the fake lower edge or of any other core; its second, the engine, after it (section 16; questions 374 to 377, the same way, an independent review agreeing). Its questions 170 to 175 and 177 to 179 (section 14) are decided under the maintainers' standing instruction, the recommended option taken in each; an independent review agreed with 170 to 172, 174 and 177 to 179, and 173 and 175 are revised to its findings (section 5.1, the end of a session's callbacks and a close against `Detach`'s `Gone`; section 8, the BIOS and FOSSIL modes, 05h keeping DTR and 04h on an existing session). Question 176 is answered by the maintainers ("One binary (README rule)"): the VCOMM upper side is inside the one WDM binary, with no VxD of its own; how that binary registers its ports with VCOMM is section 7.1; its platform check is mandatory before any VxD call. The others are not picks of the maintainers, but the names of questions 176 to 178 and the switch `RdcUsbSerialVcomm` of section 7.1 are decided by the maintainers (maintainers: "Accept all (Recommended)"). Section 7.1's probe reading has been made on emulators (`docs/testing/serial-vcomm-probe.md`) and its findings recorded there and in section 7.1; the choices it needs are questions 180 to 189, decided under the maintainers' standing instruction, the recommended option taken in each; record 0038, section 10, records the VCOMM side as made.**

## Decided

What the maintainers have decided that binds this record:

- **Serial is here** (`README.md`, "What this repository holds"): everything that knows a device kind, serial among the kinds its first line names; a kind's logic written once, as a core more than one operating system's driver is built from (maintainers).
- **The upper side of serial is the class driver's own** (`README.md`; roadmap, "Decided"): serial has no class framework on Windows 98, so its upper side is part of the WDM class driver, needed on Windows 98 and ME as well as on the older systems; how one binary does that and also runs on NT is the open design question rdc-usb-windows's `docs/architecture.md` names ("The upper side on Windows 98 itself"), which the maintainers have answered for serial: the upper side inside the one binary (maintainers: "One binary (README rule)"; question 176; sections 7 and 7.1).
- **usb-wdm-free as a source, and the base of serial** (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well."; roadmap question 3; record 0003, section 5.1, serial (a)), kept by the later answer that took network out (maintainers: "network drivers in wdm free are not copied over."): usb-wdm-free is the base for serial. Roadmap task 9.1 names it: "usb-wdm-free's `usbcom`, its CDC-ACM core and chip modules, with its VCOMM port driver as the upper side on 98 SE and ME".
- **Which of its files come** (maintainers: "Your own files and GPL-listed ones only"; roadmap question 23; record 0003, section 3.1): of `src/serial/usbcom`'s 40 files, 39 come: each declares GPL-2.0-or-later, 37 of them with the maintainer's copyright notice (`ftdibaud.c` among them, beside the notices of the Linux file it adapts, and listed in `NOTICE.md`), and `boardids.txt` and `usbcomv.def` with the licence line and no copyright notice; `imports-wdmx86.txt`, which states no licence, waits (maintainers: "They wait, listed one by one").
- **The INF-only packages** (maintainers: "INFs come; check 98 first edition too"; roadmap questions 25 and 26): `USBCDC.INF` has arrived as `src/class/inf/rdcucdc.inf` (task 11.2), binding Windows' own `usbser.sys` on Windows 2000 and later; every class driver's imports are checked against Windows 98 first edition as well as Second Edition.
- **The relation to usb-wdm-free** (maintainers: "rdc driver should not care about usb-wdm-free. Imagine it's not there."): nothing here detects, names or coordinates with usb-wdm-free's drivers at run time.
- **The layout** (maintainers: "Three sets (Recommended)"; "basic/class/manufacturer, CD in basic (Recommended)"; roadmap questions 78, 79 and 81; record 0011, sections 1.1 and 2.1): the CDC-ACM core, its front end and its VCOMM upper side in `src/class/serial`; the FTDI, PL2303 and CP210x modules in `src/manufacturer/serial/<bridge>`, on the serial core's hook (record 0011's choice for the serial bridges, question 83).
- **The contract** (record 0002; maintainers: "Own contract + 2 adapters (Recommended)", "Core's parked stack (Recommended)", "All four, no 16-bit (Recommended)", "Split (c) (Recommended)"; roadmap questions 14, 19, 17 and 18): the core reaches the device only through `rdcuclle.h`, its host only through `rdcuclsv.h`, and is entered through `rdcuclen.h`'s class table; its waits are served by rdc-usb-core record 0007's parked stack on a host with no thread; it builds on the four toolchains, 32-bit on x86 and native on amd64; its host tests are here, each adapter's where the adapter is.
- **On DOS, work returns and resumes** (maintainers: "Return and resume"; rdc-usb-dos D34).
- **Names** (`README.md`, "Names"): the provider `Retro Driver Consortium`; ` (RDC)` in the name Device Manager shows; output files `rdcu` and within 8.3; settings `RdcUsb` and the kind. Each new name here was a proposal; the maintainers have decided the binary `rdcuser.sys`, the settings `RdcUsbSerialMinPort`, `RdcUsbSerialRxTransfers` and `RdcUsbSerialRxSize`, the file names and identifiers of question 178 and the 9x switch `RdcUsbSerialVcomm` (maintainers: "Accept all (Recommended)"); any other new name stays a proposal until the maintainers decide it.
- **The VCOMM upper side in the one binary** (maintainers: "One binary (README rule)"; question 176): on Windows 95, 98 and ME the upper side is inside the WDM class driver, as `README.md` says; there is no VCOMM port driver of its own beside it, so task 9.1's "VCOMM port driver as the upper side on 98 SE and ME" is carried as `usbcomv.c`'s code compiled into the one binary, not as a separate file.
- **The standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the questions of section 14 are decided by it.

Originally adopted for the work and followed here; current decisions are recorded at the corresponding roadmap questions: question 2 (a), a core calls no operating system; question 4's reading of the upper sides beside each core.

## What this record is

Roadmap tasks 9.1 and 9.2, begun as a design: how usb-wdm-free's `usbcom` becomes the serial core of this repository. It says what `usbcom` is and how it is already split (section 1); what arrives and by which method, range map or a correspondence map over code written here (section 2); where the line between the core and the systems' sides falls (section 3); the core's entries and its upper edge (sections 4 and 5); how it runs over the lower edge (section 6); the upper sides on Windows (section 7) and on DOS (section 8), with rdc-usb-windows and rdc-usb-dos as their consumers (section 9); the settings (section 10); the host tests on the fake host and the fake lower edge (section 11); the readings on an emulator (section 12); what the contract needs (section 13); and its questions (section 14).

It is not the code, the candidate, the URB adapter (task 1.4), rdc-usb-windows's shim on Windows 95 and NT 3.1 to 4.0 (its Phase 17), rdc-usb-dos's driver body, printers (Phase 11) or the INFs' user-visible strings, which are the maintainers'.

### What was read

usb-wdm-free at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b` (release 0.1.12; `usbcom` 0.1.6.0 by its `usbcom.rc`, record 0003, section 1), in a clone, nothing in it run or written. Whole: `src/serial/usbcom/acmcore.h` (372 lines, blob `65e6a24d8de89b2d93546f42190ef73b1a9b4c16`), `chipcore.h` (188, `44ae051d16851f3a69c79cda76c299715125529f`), `ucif.h` (139, `59d378b37255d9320169de265e7b67548fa1115c`), `usbcom.h` (231, `32150fc0849c4e6f92be9a2398fd05acb13656f1`). By their function lists and the parts cited: `acmcore.c` (739, `38c5172174017d7e57419ce85d9d074b430c820a`), `chipcore.c` (807, `93fa2687bc9b11ad9f98e0cfdd54cb68b72ed61e`), `ftdibaud.c` (90, `cbebf85dbe84f98b048d85cf12bb649a8b73f8a1`), `ucio.c` (1,090, `00ccb4c494568be40d0514394cb6487d0899c340`), `usbcom.c` (1,321, `e210818d0dfac0b40968834fe58d92fa0ad8225b`), `usbcomv.c` (1,470, `291ac74a055c0d7fe6f0f1f4fc72b46fef11972b`), `acmhost.c` (1,306, `dcf3f4a29598cb2fc4fdb44adc529822d675605d`), and the heads of `comtest.c`, `cdcprobe.c`, `acmemu.py` (519, `da86c24e470fd6c21d645c3fd884a00e0366a046`), `chipemu.py` (818, `a3c98fd0c5917362d1ef17bbf5ca3986fd9a0c14`), `hosttest.ps1`, `simhost.ps1`; the AddReg lines of `USBCOM.INF` and `USBCOMP.INF`. Its design `docs/design/serial.md` (1,521 lines), sections 2.2, 2.6, 5.1.2, 5.1.4, 6, 7 and 11. This repository at `427c03e`: `AGENTS.md`, the roadmap, records 0002, 0003, 0008, 0011 and 0012, `src/include`, `tests/host/rdcuclfl.h`, `src/class/inf/README.md`. rdc-usb-windows's `docs/architecture.md` ("The upper side, by device kind", "The upper side on Windows 98 itself") and its roadmap's Phase 17; rdc-usb-dos's roadmap task 13.1. Line numbers below are usb-wdm-free's at that commit.

## 1. usbcom, and how it is split already

`usbcom` serves CDC-ACM functions and three families of USB serial bridges as COM ports on Windows 98 SE and ME (`usbcom.c` head; record 0003, section 4.5); on Windows 2000 and later its `USBCDC.INF` binds Windows' own `usbser.sys`, which has arrived here as `rdcucdc.inf`. Its parts, by what each says of itself:

| Part | Lines | What it is |
|---|---|---|
| `acmcore.c`, `acmcore.h` | 739, 372 | "The operating-system-independent part of usbcom" (`acmcore.h` head): the descriptor walk with Linux's Union fallbacks (`AcFindFunctions` 185, `AcFindVendorPorts` 134, `AcListInterfaces` 94), line coding (`AcEncodeLineCoding` 313), the ring-0 DCB (`AcApplyDcb` 372, `AcDefaultDcb` 356, `AcDcbToLine` 325, `AcDcbFlow` 350, `AcCheckLine` 335, `AcMapBaud` 302), `SERIAL_STATE` (`AcNextNotify` 409, `AcParseNotify` 428) and the modem status (`AcStateToMsr` 438, `AcMsrToModemStatus` 473), the queue and flow logic on VCOMM's queue fields (`AcRxPut` 491, `AcRxGet` 542, `AcTxPut` 565, `AcTxPull` 581, `AcQueueClear` 608, `AcQueuePeek` 615), the COM number (`AcParsePortName` 625, `AcFormatPortName` 643, `AcChoosePort` 654), and a trace formatter (`AcFormat` 671). It "calls nothing" |
| `chipcore.c`, `chipcore.h` | 807, 188 | "The chip modules ... and CDC-ACM's own control requests, as one step generator the SYS runs one control transfer at a time" (`chipcore.h` head): the family table by ids (`AcChipFamily` 52, the table 28-50), each port's setup and limits (`AcChipSetup` 165), the steps of CDC (`StepCdc` 376), FTDI (`StepFtdi` 411), PL2303 (`StepPl` 505) and CP210x (`StepCp` 622) behind `AcChipStep` 716, the receive framing (`AcChipRx` 733, `AcChipStrip` 774) and notifications (`AcChipNotify` 790) |
| `ftdibaud.c` | 90 | The FTDI divisors, adapted from Linux's `ftdi_sio.c` under GPL-2.0-or-later with its notices (its head; record 0003, section 3.1) |
| `ucif.h` | 139 | The direct-call interface between the VCOMM port driver and the WDM driver: the operations (`UCOP_*`), the kicks (`UCK_*`), the callbacks (`UCIF_CALLBACKS`), the capabilities and limits (`UCIF_CAP_*`, `UCIF_LIMITS`), the table and its private request (`UCIF_TABLE`, `IOCTL_USBCOM_GET_INTERFACE`), and its calling rules |
| `ucio.c` | 1,090 | `USBCOM.SYS`'s port I/O: "the URB pump, the direct-call table the VxD uses, pipe resets and teardown" (its head): the pump `UcPump` 326-522, the completion `UcComplete` 523-652, the table's `UcAttach` 673, `UcDetach` 804, `UcKick` 830, `UcControl` 843, the reset worker 238-299, the poll 81-107 and 178-207, stop, start, suspend and resume 967-1090 |
| `usbcom.c`, `usbcom.h` | 1,321, 231 | `USBCOM.SYS`'s Plug and Play: the function driver of the device and bus driver of one child per port (`UcConfigure` 487-603, `UcCreatePdo` 625, `UcFdoStart` 730), the COM number's choice and its registry (`UcScanEnum` 266, `UcWriteNames` 398, `UcWriteSerialComm` 421), the quirk table, empty (34-35), power (1195-1321) |
| `usbcomv.c`, `usbcomv.def` | 1,470, 20 | `USBCOMV.VXD`, "the VCOMM port driver" (its head): `PortOpen` 1263 and the `_PORTFUNCTIONS` 686-1206, the settings turned into operations (`UvQueueLine` 394, `UvQueueFlow` 416, `UvSettingsOwed` 433, `UvQueueControl` 443, `UvCtsHold` 466), the callbacks 589-680, the global event 508 |

So the split the rule asks for (`AGENTS.md`: "A core is the one place a kind's logic is written") is half made already: `acmcore` and `chipcore` call nothing and are compiled into both binaries and the host tests. The other half is not: the pump, the queue of control operations, the restore after a resume, the poll of a CP210x's modem status, the generations that keep a stale status out and the pipe resets are serial logic written in `ucio.c` against IRPs, URBs, DPCs and spin locks, and the derivation of control operations from a changed DCB is in the VxD (`usbcomv.c` 394-479). A DOS host, an NT upper side and the VCOMM upper side all need those, so they move into the core (section 3).

The bridges covered are those usb-wdm-free's design found without a driver on 98 SE and ME (`serial.md` 2.6, 6.3): FTDI's FT-X, FT232H and FT4232H by the INF, and FT232AM, BM, R and FT2232 by the manual model only; PL2303 H to HXD, TA, TB and the G series; CP2105 and CP2108 by the INF, CP2101 to CP2104 and CP2102N by the manual model only. WCH's CH340 and CH341 are not covered: WCH's own driver serves 98 and ME (`serial.md` 2.2); CH9102 and CH343 present CDC-ACM and reach the core by class.

## 2. What arrives, and how

Two methods, as record 0012 used for the UAS engine (its question 127, decided the same way): the files that call nothing arrive by a **range map**, token for token with pinned edits; the code that names Windows' objects on nearly every line is **written here**, structured after the candidate function by function and held to it by a **correspondence map**. Question 170.

**The candidate,** `candidate/usb-wdm-free/usbcom`, made by `scripts/arrival-serial/serial_arrival.py make` with the plan `candidate-usbcom.json`, unadapted, as record 0006's candidate is (roadmap question 16; question 33's form): `acmcore.c`, `acmcore.h`, `chipcore.c`, `chipcore.h`, `ftdibaud.c`, `ucif.h`, `ucio.c`, `usbcom.c`, `usbcom.h`, `usbcomv.c`, `usbcomv.def`; the host test `acmhost.c`; the test tools `comtest.c` and `cdcprobe.c`; the simulators `acmemu.py` and `chipemu.py` with their tests `acmtest.py` and `chiptest.py`; `boardids.txt`, the boards' ids; with `ARRIVAL.tsv` (each file's source path, commit, blob, SHA-256 here, notices, what changed) and a `README.md`. 11,257 lines in 18 source files. Not brought: the build scripts (`build.cmd`, `build.ps1`, `build98.ps1`, `gate98.ps1`, `geninf.ps1`, `hosttest.ps1`, `simhost.ps1`, `test.ps1`, `test98.ps1`, `validate.ps1`, `boards.ps1`, `probe.cmd`, `probe64.cmd`, `comtest.cmd`), which this repository's scripts replace; the resource scripts and manifest (`usbcom.rc`, `cdcprobe.rc`, `cdcprobe.man`) and `USBCOM.INF` and `USBCOMP.INF`, written anew under the names of `README.md` with the maintainers' strings (section 7); `USBCDC.INF`, arrived already; `imports-wdmx86.txt`, which waits (Decided). The candidate is not built and nothing under `src/` includes it.

**The comment lines rewritten.** The candidate's files carry twenty-one comment or docstring lines with a date, each a guest reading's, a test record's, a decision's or a fetch's (`boardids.txt` 3, 23; `ucio.c` 740; `usbcom.c` 973, 990; `usbcomv.c` 1076, 1377, 1400, 1427; `usbcom.h` 54; `usbcomv.def` 8; `acmemu.py` 221, 438; `chipemu.py` 17, 21, 345, 347, 492; `chiptest.py` 231, 263, 283), some by a test record's file name, which carries the date. As record 0006 did (its question 34), each is rewritten on arrival with the date removed and the reasoning kept, listed in `scripts/arrival-serial/comment-rewrites.json` with its line, the SHA-1 of the source line and its reason; every other line as usb-wdm-free wrote it. The check compares the code tokens of every file with the source's and then the exact text with the listed lines rewritten. The word "audit" in `chipemu.py` 745 names the simulator's own state, not a review, and stays.

**By the range map,** `scripts/arrival-serial/serial-ranges.json`, in the form of rdc-usb-core's `scripts/arrival-usbnt/ranges.json` and checked by its tools loaded from the sibling checkout, never copied, as `scripts/arrival-uas` does: every line of `acmcore.c`, `acmcore.h`, `chipcore.c`, `chipcore.h`, `ftdibaud.c`, `ucif.h` and `acmhost.c` placed once, pinned by the SHA-1 of its LF text, as arriving (with its destination) or left out (with its reason):

| Here | From | Holds |
|---|---|---|
| `src/class/serial/rdcusrac.c`, `rdcusrac.h` | `acmcore.c`, `acmcore.h`, all but `AcFormat` (671-739 and its declaration), which the host's log replaces | The descriptor walk, line coding, the DCB, `SERIAL_STATE` and the modem status, the queue and flow logic, the COM number |
| `src/class/serial/rdcusrch.c`, `rdcusrch.h` | `chipcore.c`, `chipcore.h`: the frame of the step generator (`AcChipStep`, `AcChipRx`, `AcChipStrip`, `AcChipNotify`, `AcChipSetup`'s common part, the helpers 17-25 and 334-375) and CDC's steps (`StepCdc` 376-398) | The core's control requests and the hook (section 3) |
| `src/class/serial/rdcusrmd.h` | Written here, with the module type | The hook: one table per module (section 3) |
| `src/manufacturer/serial/ftdi/rdcusrft.c` | `chipcore.c`: the FTDI rows of the family table, `FtHigh`, `FtPart`, `AcFtdiDivisor`, `StepFtdi` 411-494, FTDI's framing in `AcChipRx` | The FTDI module |
| `src/manufacturer/serial/ftdi/rdcusrfb.c` | `ftdibaud.c` whole, its notices kept | The FTDI divisors |
| `src/manufacturer/serial/pl2303/rdcusrpl.c` | `chipcore.c`: the PL2303 rows, `PlLimits`, `PlPart`, `AcPl2303Rate`, `PlRead`, `PlWrite`, `StepPl` 495-597, the PL2303's notification | The PL2303 module |
| `src/manufacturer/serial/cp210x/rdcusrcp.c` | `chipcore.c`: the CP210x rows, `CpLimits`, `CpNoFlow`, `CpSetFlow`, `StepCp` 598-715 | The CP210x module |
| `src/class/serial/rdcusrif.h` | `ucif.h`: the kicks, operations, the close's flag and `UCIF_OP` (41-66), the capabilities, flow bits and `UCIF_LIMITS` (87-112), and the callbacks (68-85) with their calling convention removed by an edit; the version, the request, the table, the reply and the device prefix (29-39, 114-137) left out for the Windows front end (section 7) | The core's upper edge (section 5) |
| `tests/host/rdcusrtv.c` | `acmhost.c`, its vectors | The pure parts' vectors (section 11) |

The edits, each pinned to its source line with its reason, are of three kinds only: includes (`acmcore.h`'s `#include "ucif.h"` to `rdcusrif.h`, `acmhost.c`'s `<windows.h>` guard page kept behind the test's own switch so that Open Watcom builds it too); names of files; and the hook, where `AcChipStep`'s and `AcChipSetup`'s switches on the family (716-732 and inside 165-202) become a look-up in the table of modules built in, and the module code reaches the core's helpers through `rdcusrch.h`. The identifiers that arrive keep usb-wdm-free's names (`Ac`, `AC_`); what is written here takes `RdcuSr` and `RDCUSR_` (question 178). The rename map is empty: `usbcom` reads no setting by a name of its own (section 10).

**Written here, by the correspondence map** `scripts/arrival-serial/serial-engine-map.json`: every function of `ucio.c`, `usbcom.c` and `usbcomv.c` placed once, as core (with the function here that carries it), front end (with the file), upper side (with the file), replaced (by which operation of `rdcuclle.h` or service of `rdcuclsv.h`) or left out (with the reason); `serial_arrival.py check` holds every candidate function placed once, every named destination function present in its file, and each placement's class matching section 3's table, as `uas_arrival.py` does for record 0012's map. The candidate stays the comparison base until each of these files is written; a later change of a candidate file is a change of the map.

## 3. The line between the core and the systems' sides

| Class | What | Where from | Where to |
|---|---|---|---|
| Core, pure | The walk, line coding, DCB, `SERIAL_STATE`, the modem status, the queue and flow logic, the COM number; CDC's control requests and the step generator's frame | `acmcore`, `chipcore` | `rdcusrac.c`, `rdcusrch.c`, by the range map |
| Core, modules | FTDI, PL2303, CP210x | `chipcore.c`, `ftdibaud.c` | `src/manufacturer/serial/<bridge>`, by the range map, on the hook |
| Core, modules | CH340 and CH341, written here | `serchip.h`'s constants (question 211) | `src/manufacturer/serial/ch34x`, on the hook |
| Core, engine | The function's ports found at attach; the pipes and their transfers; the queue of control operations in call order, never coalesced, with the places a close keeps; the opens and closes of a port with the chip's open and close; the poll of a CP210x and FTDI's wait for a fresh status; the generations; the pipe resets; suspend and resume with the line state sent again; detach and the end of every callback; the settings turned into operations | `ucio.c` 25-1090 but the IRP plumbing; `usbcom.c` 447-603 and 693-800 in part; `usbcomv.c` 394-479 | `rdcusrpt.c` (the port engine) and `rdcusrcl.c` (the class table and its entries), by the correspondence map |
| Front end (Windows) | Plug and Play of the device and its ports on 95, 98 and ME; the configuration's selection; the COM number's registry, `PortName`, `FriendlyName`, `SERIALCOMM`; power IRPs | `usbcom.c`; `ucio.c`'s table entries, which become direct calls; `ucif.h` 29-39, 114-137 (the table and its request) left out, no VxD needing them | `rdcusrwd.c` (section 7) |
| Upper side, VCOMM | `PortOpen`, the `_PORTFUNCTIONS`, VCOMM's queues, events and callbacks | `usbcomv.c` but 394-479 | `rdcusrvx.c`, compiled into `rdcuser.sys` (question 176; sections 7 and 7.1) |
| Upper side, NT | A COM port device by name with `IOCTL_SERIAL_*` | None in `usbcom` (`serial.md` 7.1 describes it) | `rdcusrnt.c`, written new (section 7) |
| Upper side, DOS | INT 14h and FOSSIL | None | rdc-usb-dos (section 8) |
| Left out | The trace formatter and its port 0xE9 flavour (`acmcore.c` 671; `usbcom.h` 23-45), replaced by the host's log; the test flavour that splits a cancel (`ucio.c` 744-803), a probe of xHCI98's ring | | |

Question 171. The rule behind each row: a function goes to the core when a second host would need it as it is (the DOS front end and the NT upper side need everything in the engine row, VCOMM's side included: which operations a changed line setting owes is the same question whether the change came from `PortSetCommState`, `IOCTL_SERIAL_SET_BAUD_RATE` or INT 14h function 00h); it stays with a system's side when it is that system's interface.

**The settings form.** The queue and flow logic reads the ring-0 DCB's fields (`BitMask`'s `fOutX`, `fInX`, `fNullStrip`, `fBinary`; `XonChar`, `XoffChar`, `EvtChar1`, `EofChar`, `XonLim`, `XoffLim`; `acmcore.c` 491-562), and the line and flow come from it (`AcDcbToLine`, `AcDcbFlow`). Those members are the same in the Win32 DCB, VCOMM's `_DCB` and NT's `SERIAL_LINE_CONTROL`, `SERIAL_CHARS` and `SERIAL_HANDFLOW` taken together, and are what INT 14h and FOSSIL set. The core keeps `AC_DCB` (`acmcore.h` 98-119) as its settings form, a plain C structure with the values `acmcore.h` gives, including no header of any system; VCOMM's upper side hands it VCOMM's own `_DCB`, the NT upper side keeps one per port and translates each `IOCTL_SERIAL_SET_*` into it, the DOS front end fills it from INT 14h and FOSSIL. Question 172.

**The hook.** `rdcusrmd.h` declares one constant table per module: its family number, its rows of vendor and product ids, and its functions as `chipcore.c` has them per family (the part and limits at setup, its ports, its step function, its receive framing, its notification, whether it polls, its flow capabilities, whether it resets its pipes at each open, its break, its rate). The core holds a list of the modules a binary is built with, made by that binary's build; `AcChipFamily` answers from it, CDC when none claims the ids. A binary built with no module serves CDC-ACM alone. The family numbers stay `chipcore.h`'s (`AC_FAM_*`). Question 174.

## 4. The core's entries

One class table, `RdcuSrClass` (`RDCUCL_CLASS`, record 0002, section 11; question 138), in `rdcusrcl.c`:

- **Match rows:** interface class 02h subclass 02h (CDC Abstract Control Model), its data interface (class 0Ah) taken with it as one function; and each module's id rows, from the list of modules built in. Which rows a host uses is the host's (on Windows the INF matches, section 7).
- **Settings:** section 10's three.
- **`Attach(host, dev, interface, &inst)`,** work: `RdcuClDevInfo`; the quirks by ids from the core's table (`usbcom.c` 34-35, empty, carried empty; `AC_Q_*`, `acmcore.h` 35-41); the family by the modules (`usbcom.c` 521-525); the ports by `AcFindFunctions` or the module's port walk, within the interfaces the host gave (draft 0.2's interface set, section 13), at most `AC_MAX_FUNCS` (4) ports an instance; a data interface at a non-zero alternate selected with `RdcuClIfSelect`, the others left as the host selected them (`usbcom.c` 544-582 chose them in its select-configuration request); for each port its pipes opened with the transfers it keeps in flight stated (section 6); the chip's `AC_OP_INIT` run to its end, step by step, before `Attach` returns (`chipcore.h` 58, "FDO start, synchronous"). Any failure closes what was opened and returns it; nothing is left. No port runs transfers until it is opened (`ucio.c` 452, the pump's `live` test).
- **`Detach(inst)`,** work: every port marked gone, `Gone` delivered once to each open session and every run of callbacks waited out (section 5.1), every pipe closed (each close drains, `rdcuclle.h`'s drain rule), the timer withdrawn by the counted arming record 0012 uses (its section 4.5); when it returns no callback runs and no transfer is held; a port block with a session still open lives on until that session closes (section 5.1). A pipe whose close answers `RDCUCL_E_KEPT` (draft 0.2, item 6) keeps its slots' memory with the adapter as record 0008, section 4.1, has it; the core frees nothing a kept transfer may still reach.
- **`Work(inst, &not_before)`,** work: the queue of control operations, one step at a time through `RdcuClDevControl` (with an OUT data stage for `SET_LINE_CODING` and the modules' writes), each step's result fed to the next as `AcChipStep` expects (`chipcore.h` 126-140); the pipe resets owed, up to `UC_RESET_TRIES` (3) each before a pipe is left halted (`usbcom.h` 74; `ucio.c` 238-289); a port close's last steps (section 5). Returns `RDCUCL_WORK_IDLE` when nothing is owed.
- **`Deferred(inst)`,** deferred, on `RdcuClTimerAt`: the CP210x's modem status poll every `UC_POLL_MS` (100 ms) while a port is open and FTDI's count of periods without a status (`UC_STATUS_TICKS`, 2) (`usbcom.h` 75-77; `ucio.c` 178-207); it adds the operation and asks for work, as `UcPollDpc` queued its DPC.
- **`ResetBegin`, `ResetRestore`, `ResetEnd`:** after a device reset (record 0008, section 3.8) the restore selects the data alternate again, reopens the pipes and queues, ahead of everything, the line state last sent (`UC_RS_*`, `usbcom.h` 70-73), as a resume does.
- **`Suspend(inst)`, `Resume(inst)`,** work: as `UcPortSuspend` and `UcPortResume` (`ucio.c` 1040-1090) and `serial.md` 7.10: at suspend every pipe cancelled and the generation advanced, so that a transfer from before carries no status (`AcChipStrip`); at resume the open, line coding, flow and control lines restored in that order, from the operations last sent, repeated resumes coalesced (`usbcom.h` 68-73), then the reads and the notification submitted again. A device that came back as another is the host's removal and arrival.

The completions run in a context that does not wait (deferred, or a host's stall and poll; draft 0.2, item 5), outside the core's lock, as `rdcuclle.h` has them. Every decision is taken under `cls_lock` and every effect after it, the act pattern record 0012 carries from xHCI98 (its section 3): under the lock a section collects what to submit, cancel and call upward; after it the calls are made. `ucio.c`'s spin lock and DPC already work so (`UcPump` 326-522: lists gathered under the lock, submitted and cancelled after it).

## 5. The upper edge

`rdcusrif.h`: what the core presents for each port to whatever serves it upward, from `ucif.h`'s table, which was already the boundary between the serial logic and a system's side in `usbcom` (question 173). Bound at link time, as the contract's own edges are (record 0002, section 10).

| Entry or callback | Meaning | From `ucif.h` |
|---|---|---|
| `RdcuSrPortCount(inst)`, `RdcuSrPortInfo(inst, n, *info)` | The ports of an instance: capabilities (`UCIF_CAP_*`), limits (`UCIF_LIMITS`), the interface number, the family, and an identity a host keeps a name by (vendor, product, serial number or the location, as `usbcom.c` 353-397 remembers a COM number by) | `UCIF_TABLE.Caps`, `Limits`, `PortNumber` |
| `RdcuSrOpen(port, callbacks, ctx)` | A session begins (section 5.1): a reference on the port taken, the chip's `AC_OP_OPEN` queued ahead of this session's settings, the reads started once it has run (`ucio.c` 673-743). Never waits: `RDCUSR_E_BUSY` while a session is open or the previous session's close is still running, `RDCUCL_E_GONE` after `Gone` or detach | `Attach`, which waited up to two seconds for the previous session's I/O (`ucio.c` 653-672); the wait becomes the upper side's |
| `RdcuSrClose(port, run)` | The session ends: the close's operations taken in order (`UCOP_F_CLOSING`, `ucif.h` 47-56), DTR and RTS dropped after the bounded drain in section 16.5, the chip's `AC_OP_CLOSE`; `run` is the token of the callback it is called from, or `RDCUSR_RUN_NONE`; no callback of the session starts after it returns, and, called from outside a callback, none is still running (section 5.1); the session's reference dropped | `Detach` |
| `RdcuSrKick(port, flags)` | `UCK_TX`, `UCK_RX`, `UCK_PURGE_TX`, `UCK_PURGE_RX` | `Kick` |
| `RdcuSrControl(port, op)` | One operation: control lines, break, flow (`UCOP_*`), queued in call order and never coalesced (`serial.md` 7.2: esptool's reset sequence depends on the order); `RDCUSR_E_FULL` when the queue is full, the operation kept by the caller | `Control` |
| `RdcuSrSetState(port, dcb, mask)` | The settings changed: `AcApplyDcb` checks them against the port's limits, and the operations they owe are queued in order, line coding first, then flow, then control lines | New: the VxD's `UvQueueLine`, `UvQueueFlow`, `UvSettingsOwed`, `UvQueueControl` (`usbcomv.c` 394-465) |
| `Rx(ctx, run, data, len)` callback | Received bytes; returns how many were taken; the rest stays with the core, its transfer not resubmitted, until `UCK_RX` (lossless, the device sees NAKs: `serial.md` 6.2, 7.3) | `RxData` |
| `TxPull(ctx, run, buf, max)` callback | Bytes to send | `TxPull` |
| `TxDone(ctx, run, sent, idle)` callback | Sent; `idle` when no OUT transfer is in flight | `TxDone` |
| `State(ctx, run, state)` callback | A `SERIAL_STATE`, with the modules' CTS bit 15 (`acmcore.h` 211-213) | `SerialState` |
| `Gone(ctx, run)` callback | The device is gone; delivered once per open session; after it the upper side calls nothing of the port but `RdcuSrClose` | `Gone` |

The rules, from `ucif.h` 9-20 restated in the contract's words: the entries are called in work or deferred context (question 136's "any"), never with the core's lock held; all but `RdcuSrClose` called from outside a callback never wait (section 5.1); they take the core's lock, record, and submit or ask for work; they never call a callback themselves, so an upper side may call them holding a lock of its own, except a waiting `RdcuSrClose`, which it calls holding none. The callbacks are called in deferred context or from a work entry, never under the core's lock, and may call the entries, `RdcuSrOpen` of their own port answering `RDCUSR_E_BUSY`; a callback never calls `Detach` or any entry of the class table. The queue and flow functions of `rdcusrac.c` are pure and may be called by an upper side in any context, on queue memory the upper side owns (VCOMM's `_PortData` queues; the NT upper side's and the DOS front end's own rings).

### 5.1 Sessions, callbacks and their end

`rdcuclen.h` lets an instance's `Deferred` and its completions run beside a work entry on a host with a thread (its head comment: "on a host with a thread it may run while a work entry runs"), and the callbacks run outside the core's lock. So "no callback after `RdcuSrClose` returns" needs a rule of its own; `ucif.h` had it from the Windows side only (the SYS "calls none of them after Detach has returned", `ucif.h` 14-19, kept by `ucio.c`'s `Busy` count and `Drained` event). The rule here, after rdc-usb-core's record 0041, question 203 (a run of callbacks counted, and a stop that waits for the runs it did not start from):

- **The port and its references.** A port is a block of the core's own, made at `Attach`, holding one reference for the instance and one for an open session. `Detach` drops the instance's; `RdcuSrClose` drops the session's; the block is freed by whichever drops the last (`RdcuClMemFree`, work or deferred). So a handle stays valid after `Gone` and after `Detach` has returned for as long as a session is open on it; after `Detach` every entry but `RdcuSrClose` answers `RDCUCL_E_GONE`, and that close sends nothing, waits for nothing and frees the block. A front end keeps the binary loaded while a port block lives (on 95, 98 and ME, a port registered with VCOMM holds it, section 7.1; `ucif.h` 17-19 had the VxD's open session hold `USBCOM.SYS`).
- **Sessions.** Each `RdcuSrOpen` gives the session a number; every delivery the core makes carries the number it was owed to and is dropped under the lock if that session is no longer open, so a late completion of one session never reaches the next session's context.
- **One run at a time.** The core calls a session's callbacks in runs: a run is taken under the lock (the session open, not closing, no run of it in progress), counted, and the run's token (`run`, a number of the session and the run) handed to each callback it makes; before each callback the run takes the lock again and checks that the session is still open and not closing, and if it is closing it makes no more callbacks, drops what was owed to that session and ends; after the run's last callback has returned the count is dropped under the lock. A delivery owed while a run is in progress is left with that run, which looks again before it ends, or with `Work`; so the callbacks of one session never run beside each other, on any host.
- **Close from a callback.** `RdcuSrClose(port, run)` with the token of the run it is called from marks the session closing under the lock, so no run starts after it, and does not wait: the only run in progress is the caller's own, which ends when the caller returns from its callback. The close's operations then run in `Work`.
- **Close from outside a callback.** With `RDCUSR_RUN_NONE` (or a token of another session or of a run already ended, which is read as none) it marks the session closing and then, in work context, waits with `RdcuClSleep` until no run of the session is counted; on a host with no thread that wait parks (question 19). Called so in deferred context, it is refused `RDCUCL_E_PARAM` and the fake host records it: an upper side that must close at the deferred level does it from a callback or hands it to its own work.
- **`Gone` and `Detach`.** `Detach` marks every port gone under the lock and owes `Gone` to each session that is open and not closing at that moment; a session already closing is owed none. It waits until no run of any session is counted before it drains the pipes; a callback never calls `Detach`, so the wait never includes its caller. `Gone` is delivered as a run, and like every delivery it is rechecked under the lock before its callback: **a close wins over a `Gone` not yet begun.** So a `Detach` that lands while an `Rx` run is in its callback, followed by that `Rx` calling `RdcuSrClose` with its token, ends with the session closing and no `Gone` made: the close marks it closing under the lock, the run's next check finds it closing and drops the owed `Gone`. Once the `Gone` callback has begun, a close from inside it (its token, no wait) or from outside (waiting for that run) ends the session as usual. Either way an open session sees exactly one end, its own close or `Gone` followed by its close, and never a callback after its close has returned. After `Detach` returns no callback runs and none starts.

**The interleavings tested** (section 11): a close from inside `Rx`, `TxDone`, `State` and `Gone`; a close from work context while a run is inside a callback on the deferred side, which returns only after that callback has; a close from deferred context outside a callback, refused; a delivery owed during a run, made by that run or by `Work`, never beside it; a close while a delivery of the session is owed, the delivery dropped; a stale token read as none; `Gone` during a waiting close, and a close during `Gone`; a `Detach` landing while an `Rx` run is in its callback, then that `Rx` closing with its token: no `Gone` made, the session closed once; a `Detach` landing while a run is between two callbacks of a session another thread is closing: the run's check ends it, no `Gone`; a session closing before `Detach`: owed no `Gone`; `Detach` while a run is in a callback, waiting for it, `Gone` delivered once; a close after `Detach` has returned, freeing the block with no wait; an open from a callback of its own port, refused busy; an open right after a close whose operations still run, refused busy, then accepted, the old session's late completions never reaching the new context; a callback calling `RdcuSrKick`, `RdcuSrControl` and `RdcuSrSetState`, accepted; a callback calling `Detach`, recorded by the fake host. Broken copies of the core (a run not counted, a token ignored, a delivery made after the session's close, a run not rechecking before each callback, `Gone` owed to a closing session, the block freed with a session open) each caught.

## 6. Over the lower edge

Per port, as `ucio.c` runs them (`usbcom.h` 47-77), with the transfers each pipe keeps in flight stated at `RdcuClPipeOpen` (draft 0.2, item 1):

- **Bulk IN:** `RdcuSrRxTransfers` transfers (8 by default) of `RdcuSrRxSize` bytes (4,096), `RDCUCL_XF_SHORT_OK`, one only with `AC_Q_SINGLE_RX_URB` (`ucio.c` 456); delivered in completion order (`UC_PORT.RxOrder`, `usbcom.h` 147-148); a transfer whose bytes the upper side did not all take is held, not resubmitted, until `UCK_RX` (`UcDeliverRx`, `ucio.c` 309-325); a module's framing stripped first (`AcChipRx`), a transfer of an earlier generation stripped with no status taken (`AcChipStrip`).
- **Bulk OUT:** one transfer in flight of up to 4,096 bytes (`UC_OUT_URBS` 1: with several, an OUT reached a device twice under NUSB's EHCI driver on QEMU, `usbcom.h` 50-60); `RDCUCL_XF_ZERO_PACKET` with `AC_Q_SEND_ZERO_PACKET` (`ucio.c` 469-488); no OUT while a line setting is still being sent (`UcConfigPending`, `ucio.c` 108-122) or, for a chip, before its open has run and, for FTDI, before a fresh status after it (`usbcom.h` 134, 160).
- **Interrupt IN:** one transfer of 64 bytes (`UC_NOTIFY_SIZE`), resubmitted from its completion, which `rdcuclle.h` allows; `AcChipNotify` reads it.
- **Control:** `RdcuClDevControl`, work, from `Work` alone; each step with a timeout of its own, 1,000 ms, since draft 0.2 refuses 0 (item 4).
- **Halts:** a stalled pipe is marked and reset from `Work` with `RdcuClPipeReset`, up to three times, then left halted and the session told by an error state (`ucio.c` 238-289).
- **Purge:** `UCK_PURGE_TX` cancels the OUT in flight with `RdcuClPipeCancel` from `Work`; `UCK_PURGE_RX` drops held data only (`ucio.c` 339-344).
- **Refusals:** a refused submit runs no completion (`rdcuclle.h`); the engine takes it as that transfer's end at once, `RDCUCL_E_GONE` marking the instance gone, as record 0012 does (its section 3). A kept completion (`RDCUCL_E_KEPT`) leaves its buffer alone until the pipe's close.

The waits are those of the lower edge's work operations (`RdcuClDevControl`, `RdcuClIfSelect`, `RdcuClPipeOpen`, `RdcuClPipeClose`, `RdcuClPipeCancel`, `RdcuClPipeReset`), each in a work entry; on a host with no thread each parks (question 19). Between two waits the engine does one step of one operation and one pass over at most four ports' transfers, so the stretch is short; whether it fits a DOS budget is measured by rdc-usb-dos's host (record 0002, section 4).

## 7. The upper sides on Windows

**The binaries** (question 176, answered: maintainers: "One binary (README rule)"): one file, `rdcuser.sys`, a WDM 1.0 driver holding the core, the modules, the front end, the NT upper side and the VCOMM upper side, its name decided by the maintainers (maintainers: "Accept all (Recommended)"). There is no VCOMM port driver beside it: `usbcomv.c`'s port functions arrive by the correspondence map as `rdcusrvx.c`, compiled into the same image, and call the core's entries directly, with no direct-call table and no private request (`ucif.h`'s table, magic, version and request code are left out). The core's queue and flow functions are compiled once. On NT the VCOMM side is never entered (section 7.1).

**Windows 98 and ME** (and 98 first edition, its imports checked, `AGENTS.md`): `rdcuser.sys` is the function driver of the device, as `usbcom`'s `USBCOM.SYS` is (route B of `serial.md` 5.1.2 for the device side); it chooses each port's COM number, the lowest free one at or above `RdcUsbSerialMinPort` (section 10), remembered by the port's identity, and writes `PortName`, `FriendlyName` and `SERIALCOMM` (`usbcom.c` 266-446; `serial.md` 5.1.4); it registers its ports with VCOMM itself and serves VCOMM's calls (section 7.1). Whether each port still has a child devnode of class `Ports`, and what that devnode's loader is when no `PortDriver` file exists, is part of section 7.1's reading. The VCOMM side calls `RdcuSrOpen`, `RdcuSrKick`, `RdcuSrControl`, `RdcuSrSetState` and `RdcuSrClose` only from `PortOpen`, `PortClose` or its global-event callback, never at interrupt time, as `usbcomv.c` called `USBCOM.SYS`'s table (its head; `ucif.h` 9-20). The device's INF (from `USBCOM.INF`) lists the CDC class, the bootloader ids of the boards (`boardids.txt`) and only those bridge ids no maker's driver serves on 98 and ME (section 1), so no device is taken from a maker's driver; the others are reached by a manual model only, as in `usbcom` (record 0011, question 83).

**Windows 95,** on rdc-usb-windows's shim: as on 98, VCOMM being there; what the image needs to reach VMM's and VCOMM's services when the shim, not NTKERN, has loaded it is asked of the shim (sections 7.1 and 9).

**Windows NT 3.1 to 4.0,** on the shim: the NT upper side, `rdcusrnt.c`, written new. One device object per port, named `\Device\RdcuSerial<n>` (a draft; never `\Device\Serial<n>`, which is `serial.sys`'s), the link `\DosDevices\COM<n>`, the value under `HARDWARE\DEVICEMAP\SERIALCOMM`; reads and writes with `serial.sys`'s timeout semantics (`SERIAL_TIMEOUTS`, the four cases of `serial.md` 7.1) on timers and cancel-safe queues; the `IOCTL_SERIAL_*` set Win32's communications functions use (baud rate, line control, characters, handflow, DTR and RTS, break, wait mask and wait on mask, modem status, purge, queue size, properties, comm status), each turned into `RdcuSrSetState` or `RdcuSrControl`; a removal completing pending requests and leaving the device until the last handle closes. The timeout calculator and the IOCTL-to-DCB translation are pure functions of their own (`rdcusrnt.c`'s first part), host-tested (section 11). The ioctl codes and structures come from the kits' `ntddser.h` as facts, cited by section; ReactOS's serial driver is a cross-check only (`serial.md` 7.1).

**Windows 2000 and later:** CDC-ACM stays with Windows' own `usbser.sys` through `rdcucdc.inf` (task 11.2; "Detect, do not assume": Windows' driver is used where it is). `rdcuser.sys` loads there too, being WDM 1.0, and serves a bridge only through a manufacturer INF for ids no maker's driver serves on that system; none is listed by default. Whether any such id exists on 2000 is unverified in `serial.md` 2.6 and is read before an INF lists it.

### 7.1 How `rdcuser.sys` registers its ports with VCOMM (Windows 95, 98 and ME)

**Made** as record 0038's step 2 (its section 10; questions 727 to 734): `rdcusrvx.c`, `rdcusrvp.c` and `rdcusrvw.c`, with questions 180 to 186 as decided below; the child devnode of question 182 and the COM number remembered by the port's identity are the front end's registry part on 98, not made. Built and host-tested. Record 0038, sections 10.9 and 10.10, records the emulator readings of removal under a waiting read.

**Read on emulators.** The probe determined how the image registers ports directly with VCOMM, while `usbcom` and the makers' drivers of `serial.md` 2.1 and 2.3 use a VCOMM port driver VxD. `docs/testing/serial-vcomm-probe.md` records the probe, the fixes from its independent review and the follow-up reading. The six probe findings are recorded below. The resulting choices are roadmap questions 180 to 189 (section 14), decided under the maintainers' standing instruction. Record 0038, section 10, records the implementation.

**The entry points it must supply,** as a VCOMM port driver does (98 DDK, "Communications Port Drivers", `comm_0t4m.htm` to `comm_12uo.htm`, cited by `serial.md` 5.1.2; `usbcomv.c` as the working model):

- `DriverControl`, given to `_VCOMM_Register_Port_Driver`; VCOMM calls it with `DC_Initialize`, the devnode, its reference data and the port's name (the two argument orders of the DDK, `usbcomv.c` 1359-1366), and the driver answers with `_VCOMM_Add_Port(RefData, PortOpen, name)`. In `usbcom` VCOMM drops a port at its last close and the port must be added again at the next `DC_Initialize` (`usbcomv.c` 1390-1393), and VCOMM keeps the name pointer it was given (1424-1432). **Read** (unknown 1): for the one binary VCOMM calls `DriverControl` once, from inside `_VCOMM_Register_Port_Driver`, with devnode 0 and reference data but no port, and never again; the image adds each port itself with that reference data, and VCOMM keeps the port across closes (question 181).
- `PortOpen(name, VM, *error)`, in the calling thread's context, returning the port's `_PortData` with its `_PORTFUNCTIONS` (`usbcomv.c` 1263).
- The `_PORTFUNCTIONS`, in `usbcomv.c`'s order (1196-1202): `PortSetCommState`, `PortGetCommState`, `PortSetup`, `PortTransmitChar`, `PortClose`, `PortGetQueueStatus`, `PortClearError`, `PortSetModemStatusShadow`, `PortGetProperties`, `PortEscapeFunction`, `PortPurge`, `PortSetEventMask`, `PortGetEventMask`, `PortWrite`, `PortRead`, `PortEnableNotification`, `PortSetReadCallBack`, `PortSetWriteCallBack`, `PortGetModemStatus`, `PortGetCommConfig`, `PortSetCommConfig`, `PortGetError`, `PortDeviceIOCtl`. Several are "callable at interrupt time" (`serial.md` 5.1.2): they touch only the port's own state, with interrupts disabled around a queue update, and schedule a global event, whose callback is the only place the core's entries are called (`usbcomv.c` head). Their code and data are not pageable.

**The services it must reach:** of VCOMM, `_VCOMM_Register_Port_Driver`, `_VCOMM_Add_Port`, `VCOMM_Map_Win32DCB_To_Ring0` and `VCOMM_Map_Ring0DCB_To_Win32`; of VMM, `_HeapAllocate`, `_HeapFree`, `Get_System_Time`, `Schedule_Global_Event`, `Cancel_Global_Event`, `Set_Global_Time_Out`, `Cancel_Time_Out` (the `VxDCall` and `VMMCall` sites of `usbcomv.c`, 114-215); the probe called `Get_VMM_Version`, `Schedule_Global_Event`, `Cancel_Global_Event`, both registration services and both mapping services from the image (the mapping services through HyperTerminal's settings on 98 SE). `usbcomv.c`'s three NTKERN file services are not needed: the core is in the same image.

**How a WDM image reaches them.** A VxD service is called with `int 20h` and a service number, which VMM patches into a direct call at the first call (the 98 DDK's `VxDCall` and `VMMCall`). Such a call is no import of the image, so the import check of Windows 98 first edition and Second Edition is not touched by it. The probe and the VCOMM side hold those call sites in a part of its own, entered only on 9x, as `usbcomv.c`'s wrappers 114-215 are written. **Read:** the probe holds them in `rdcuvpx.c`, compiled apart from the WDM side (the 98 DDK's `vmm.h` and `wdm.h` do not mix in one file) and called only after the check; on 98 first edition, 98 SE and ME the first call's six bytes `cd 20 00 00 01 00` read `ff 15` and a VMM address after it: VMM patched the image's code, and every later call ran. On 98 and ME the image is loaded by NTKERN in VMM's flat ring-0 space; on 95 by rdc-usb-windows's shim, which must load it so that the same calls work there.

**How the image knows it is on 9x.** An `int 20h` on NT faults, so no VxD call is made, and no code that makes one is entered, until a **platform check** has said the system is VMM's. The check is mandatory and safe: it reads only what the loader gave the driver or answers through a call that exists on every system the image loads on, and never executes `int 20h`, or any other 9x-only instruction or service, to find out. "Detect, do not assume" (`AGENTS.md`) rules out the Windows version alone, and the WDM version a system reports overlaps between the 9x and NT families. Candidates for the reading, one chosen by it: what NTKERN gives the driver at load on 98 and ME and NT never does (the form of the registry path `DriverEntry` is given, NTKERN pointing it into 9x's class keys if the reading confirms that; or a device object or service only NTKERN provides, reached through a call NT also exports, such as `IoGetDeviceObjectPointer` on a name only NTKERN creates); and on 95, a flag rdc-usb-windows's shim gives its drivers at load (section 9). The INF's sections for 95, 98 and ME, which NT does not read, also write a value the driver reads at start (`RdcUsbSerialVcomm`, 1, its name decided by the maintainers (maintainers: "Accept all (Recommended)"); documented in `docs/using/` with the code), kept only as an **additional switch**: the VCOMM side is entered only when the platform check says 9x and the value is 1; when the check says NT, the value is ignored, whatever it holds, and a line of the log says so; when the check says 9x and the value is absent, the VCOMM side stays off and the log says so. The decision is a pure function of the check's answer and the value, host-tested (section 11). **Read** (unknown 3): NTKERN gives `DriverEntry` the driver key as `System\CurrentControlSet\Services\Class\Ports\<nnnn>`, with no `\REGISTRY\MACHINE` in front, on 98 first edition, 98 SE and ME, and 2000 and XP give `\REGISTRY\MACHINE\SYSTEM\ControlSet001\Services\rdcuser`; the code selector is 0x0028 on the three 9x systems and 0x0008 on 2000 and XP; `IoIsWdmVersionAvailable` answered 1.00 alone on all three 9x systems as tested (WKW120 can raise the reported level); `Services\VxD\VCOMM` opens on 9x only. The check chosen is question 180: both the registry path's form and the code selector must say VMM.

**What was not known,** each read before code, with what was read (`docs/testing/serial-vcomm-probe.md`, emulator readings, most of them single):

1. Whether VCOMM calls the image's `DriverControl` with `DC_Initialize` for a port whose devnode names no `PortDriver` file, or names `rdcuser.sys`, or whether the image must add its ports with `_VCOMM_Add_Port` without one; and whether a port so added is opened by name and re-added at each open as in `usbcom` (`serial.md` 5.1.4 names a static VxD that registers its ports itself as a fallback, not read). **Read:** VCOMM called `DriverControl` for no devnode in these readings: only once, inside `_VCOMM_Register_Port_Driver`, with devnode 0 and reference data 0x0000000C, and not for a child of class Ports with `DevLoader` `*vcomm` and no `PortDriver` (its opens failed, error 2, while the image added no port); the image adds its ports itself with that reference data (an add with reference data of its own faulted VCOMM), each port opened by name five times in a row with one add, not added again at each open (question 181). A `PortDriver` naming `rdcuser.sys` was not read.
2. Whether each port keeps a child devnode of class `Ports` (for Device Manager, `serialui.dll`'s pages and programs that enumerate `PortName`), what its `DevLoader` is, and whether VCOMM accepts it with no port driver file. **Read:** the child installed with no wizard once the INF was installed, `DevLoader` `*vcomm`, no `PortDriver`, started with problem 0, `PortName` written into its hardware key by the parent during its enumeration; VCOMM accepts it and calls nothing of the image for it; opens do not depend on it; HyperTerminal on 98 SE lists COM1 to COM4 only, with or without it, and opened a port named COM3 three times (questions 182 and 187).
3. Which platform check is safe and certain on every system the image loads on (98 first edition, 98 SE, ME, 95 under the shim; NT 3.1 to 4.0 under the shim, 2000, XP and later), and that it answers NT on each NT system. Then whether `int 20h` calls from an image NTKERN loaded are patched and run on 98 first edition, 98 SE and ME (the patch writes the image's code), and the same under rdc-usb-windows's shim on 95. **Read:** above, "How the image knows it is on 9x" and "How a WDM image reaches them"; under the shims not read (questions 180, 188, 189).
4. Whether `rdcuser.sys` stays loaded while VCOMM holds its `PortOpen` and name pointers: `usbcomv.c` refuses its own unload for that reason (1424-1432); here the image must not be unloaded while a port is registered, by a driver unload routine left unset on 9x or otherwise, and whether NTKERN and the shim honour that is read. **Read:** leaving the unload routine unset is not enough: NTKERN ran `DriverEntry` again at another address after the device's removal and the root's next enumeration, the new copy added the port again, and the next open faulted VCOMM (98 SE, ME); a named device object of the driver's own, made at `DriverEntry` on 9x and never deleted, kept the image: one `DriverEntry`, the next device's `AddDevice` in the same image, the port still registered, opens passing (98 first edition, 98 SE, ME; question 183).
5. The IRQL the global-event callback runs at in NTKERN's model when it calls the core's entries, which take the instance's spin lock: `usbcomv.c` called `USBCOM.SYS`'s table entries, which take spin locks, from that callback on 98 SE guests (`ucio.c` 673-876 under `usbcomv.c` 508-561), which is the fact to read again in one image. **Read:** IRQL 0 in the global-event callback and in `PortOpen`, 2 while an NT spin lock is held there, on all three 9x systems; in `PortClose` the same on 98 SE only, single (question 186).
6. A removal while a port is open: VCOMM's side of a removed port (`serial.md` 7.9: "unverified"), now with the port's code in the image whose device is going. **Read:** VCOMM does not close the port for the program; writes fail, reads return nothing, and an open is refused (error 31 from `IE_HARDWARE`) until the device returns; `PortClose` comes from the program's close (question 185). A read with no time-outs did not end at the removal; record 0038, section 10.9 (question 1250), ends it.

**Emulator readings** (`docs/testing/serial-vcomm-probe.md`): on 98 first edition, 98 SE and ME, by name from a Win32 program and on 98 SE from HyperTerminal, with the removal while open; on 2000 and XP as a kernel service with the value absent, 1 and 0, the VCOMM side never entered. Not read: the CDC simulator (with the core's code), Windows 95 under the shim (it loads no WDM driver yet; question 189), NT 4.0 under the shim (its loader refuses the probe for four imports; question 188).

**Amended by record 0038, section 11** (questions 1462 to 1465): the maintainers answered question 1462 with a separate stub VxD, `rdcusrpd.vxd`, which revises the answer to question 176 for VCOMM alone (the lines of this record that say there is no port driver file beside the image, here and in the status line, are read with that answer; all serial logic stays in `rdcuser.sys`). The ports are registered through the stub, named by each port's Ports-class devnode, with the number chosen against the system's own ports, in place of the one registration with devnode 0 read in unknowns 1 and 2 above; a port is added at every initialisation VCOMM makes (question 184 amended). Question 1469 gives the stub the HKLM callback entry and its page, probe, identity and boot tag checks (record 0038, section 11.2).

**Windows 3.x** in 386 enhanced mode (Phase 12) and the Win16 `COMM.DRV` path are not designed here.

## 8. The upper side on DOS

**Amended by record 0038, section 11.5** (task 9.6): the decode of the BIOS and FOSSIL functions into register values, and the function table, are one pure dispatcher in `src/class/serial`, shared by this handler and by the INT 14h hook of the Windows 9x DOS boxes; rdc-usb-dos keeps its front end, its rings and its compatibility tests, and calls the dispatcher. A BIOS-only program reaches COM1 to COM4 only (DX 0 to 3), as the BIOS has it; the FOSSIL numbers go further.

In rdc-usb-dos, as its HID and storage front ends are (its `src/dos`), building the core with the adapter over rdc-usb-core (record 0008) (question 175): one **INT 14h** handler serving the BIOS functions and the **FOSSIL** functions of revision 5 (FidoNet document FSC-0015) on the same vector, for the port numbers (DX) the BIOS data area does not claim (its four UART bases at 40:00h), every other port number passed to the handler that was there before, in both modes. Each port of the handler is in one of two modes, as FSC-0015 sets them:

- **Detection.** The handler's entry carries FSC-0015's signature: the word 1954h at offset 6 from the INT 14h entry point and the highest function number it supports at offset 8, so that a program finds a FOSSIL before calling it; function 04h answers AX = 1954h, BL the highest function and BH the revision, 5.
- **BIOS mode,** a port's mode until it is initialised by function 04h and again after function 05h: functions 00h to 03h as the IBM PC BIOS defines them. 00h sets the rate from AL bits 7 to 5 as the BIOS's table (110, 150, 300, 600, 1200, 2400, 4800, 9600), the data bits, stop bits and parity from the rest; 01h sends one byte, waiting for room at most the port's BIOS timeout (the byte at 40:7Ch and on), AH bit 7 set when it runs out; 02h waits for a byte at most that timeout, AH bit 7 set when none came; 03h answers AH the line status and AL the modem status in the 8250's layout, which `AcStateToMsr` already produces, delta bits included.
- **FOSSIL mode,** from function 04h until function 05h: 00h takes the rate codes 000 and 001 of AL bits 7 to 5 as 19200 and 38400 in place of the BIOS's 110 and 150, the other codes as the BIOS's; 01h waits until the byte is queued; 02h waits until a byte is there, as the specification has it, with no timeout of its own (a removal ends the wait with AH bit 7 set); 03h answers AH the line status with the specification's queue bits and AL the modem status with bit 3 always set, as FSC-0015 requires of a FOSSIL; and the FOSSIL functions: DTR (06h), flush (08h), purge output and input (09h, 0Ah), transmit without waiting (0Bh), peek (0Ch), flow control (0Fh), block read and write (18h, 19h), break (1Ah), driver information (1Bh), and the others FSC-0015 lists, each as written there; a function the handler does not support is answered as the specification says for one not supported.

Each function maps onto the upper edge: 00h, 04h and the FOSSIL line functions to `RdcuSrSetState` with a DCB filled from the call, DTR and break to `RdcuSrControl`, send and receive to the queue functions on the front end's own rings, flush to a wait for `TxDone` with `idle`.

**Sessions on DOS.** A port's session (`RdcuSrOpen`) is opened by its first call, a BIOS-mode call or 04h, and kept until a removal or the driver's unload; then it is closed with `RdcuSrClose` from outside a callback (the parked wait of section 5.1), which drops DTR and RTS as on Windows. Neither 04h nor 05h opens or closes it:

- **04h on a port with no session** opens one, then initialises it as below.
- **04h on a port with a session,** opened by an earlier BIOS call or an earlier 04h, never answers busy: it initialises the session in place. Both rings are emptied (`RdcuSrKick` with `UCK_PURGE_TX` and `UCK_PURGE_RX`, and the front end's own ring pointers), the flow state reset (the front end's `AC_FLOW` zeroed, so no XOFF hold or owed XON or XOFF is left), DTR raised with RTS as it was (`RdcuSrControl`), the rate, data bits, parity and stop bits kept as they are (no `RdcuSrSetState` of the line), and AX = 1954h, BL and BH answered; the port is in FOSSIL mode after it.
- **05h** returns the port to BIOS mode and leaves the session open and the lines as they are: FSC-0015 has 05h leave DTR unaffected, so no `RdcuSrClose` and no `RdcuSrControl` is made, and nothing is sent to the device; FOSSIL-only state (the flow-control setting of 0Fh among it) is cleared for the next 04h, and the receive ring keeps filling, read by BIOS calls. A wait polls with the host's stall and poll running the deferred entries meanwhile (record 0002, section 4). A program that drives a UART's registers at 3F8h itself is not served: a virtual UART by trapping port I/O is not proposed here.

**Compatibility tests,** where the front end lives (question 18: in rdc-usb-dos), on its dispatcher as a pure function of the registers in and out against a fake of the upper edge: the signature and highest function at the entry's offsets 6 and 8; 04h's answer, and AX not 1954h on a port the handler chains; each rate code in BIOS mode, codes 000 and 001 as 110 and 150 before 04h, as 19200 and 38400 after it, and as 110 and 150 again after 05h; 02h in BIOS mode returning AH bit 7 when the BIOS timeout runs out with no byte, and in FOSSIL mode waiting until one is fed; 01h with a full queue in both modes; 03h's AL in BIOS mode (the modem status with its deltas) and in FOSSIL mode (bit 3 always set), and AH's bits in each; a BIOS-claimed port number passed untouched to the previous handler in both modes; block read and write across the ring's wrap; an unsupported function's answer; a removal during a waiting 02h; **the sessions**: a BIOS call then 04h (04h answers 1954h, not busy, the rings emptied, the flow state reset, DTR raised, the rate the BIOS call set kept), 04h then 04h (the same, the rate the first set kept), 04h, 05h, 04h; 05h leaving DTR and RTS asserted, no close or control operation reaching the upper edge's fake and no byte reaching the device, then a BIOS call working on the same session; a removal closing the session once, DTR dropped by that close. Readings with a BIOS-only program and with a FOSSIL program, each on MS-DOS and on FreeDOS (section 12).

rdc-usb-dos's roadmap keeps serial in view (its task 13.1); this record is what that task builds on. Building serial would make rdc-usb-dos the first consumer to pin a class-set folder (`src/class/serial`) and a manufacturer folder, which record 0011, section 2.2, reason 1, reads as "today" none.

## 9. The consumers

**rdc-usb-windows** (its Phase 17, task 17.1, "the serial drivers of rdc-usb-class-drivers load and run on both shims"; its packaging): packages `rdcuser.sys` and its INF for 95, 98 and ME with the class drivers (its parity table, "serial"), and `rdcucdc.inf` for 2000 and later as now; on Windows 95, its shim loads `rdcuser.sys` so that the image reaches VMM's and VCOMM's services as on 98 and keeps it loaded while a port is registered (section 7.1), decided there with its reading; on NT 3.1 to 4.0, its shim supplies named device objects, symbolic links in `\DosDevices`, the device map's `SERIALCOMM` key and the timers and cancel routines the NT upper side uses, each in its gap analysis. Its readings are recorded there.

**rdc-usb-dos:** builds `src/class/serial` and the modules it chooses into its driver with the adapter of record 0008, writes the INT 14h and FOSSIL front end, and pins the folders; its readings are recorded there.

**The URB adapter** (task 1.4) is the core's lower edge in `rdcuser.sys`; serial on Windows waits for it.

## 10. The settings

Question 177. `usbcom` reads no setting of its own: only `PortName` (`usbcom.c` 242, 413) and its remembered choice (353-397), and the VCOMM `DCB` default `USBCOMP.INF` writes (34). The core's class table lists three (record 0002, question 139: the whole name, default, least, greatest), each written by the INF and documented in `docs/using/` when its code lands (`AGENTS.md`), the names decided by the maintainers (maintainers: "Accept all (Recommended)"):

| Setting | Default | Range | Meaning | From |
|---|---|---|---|---|
| `RdcUsbSerialMinPort` | 3 | 1 to 255 | The lowest COM number a port is given | `usbcom.c` 632, 648 (3; 5 when the Enum key cannot be read) |
| `RdcUsbSerialRxTransfers` | 8 | 1 to 16 | Bulk IN transfers in flight per port | `UC_IN_URBS` (`usbcom.h` 47); Linux keeps 16 (`serial.md` 6.2) |
| `RdcUsbSerialRxSize` | 4096 | 64 to 16384 | Bytes of each | `UC_IN_SIZE` (`usbcom.h` 48) |

The OUT count stays 1, a constant (section 6). The quirks stay a compiled table by ids, as `usbcom`'s, not a setting. On DOS the host reads them from its command line by rdc-usb-dos's switch rules.

## 11. How it will be tested

**Host suites** (question 18: here; MSVC 6.0 and Open Watcom 2; a new `scripts/test-serial.ps1`, a step of `scripts/build.ps1`):

- `tests/host/rdcusrtv.c`: `acmhost.c`'s vectors as they arrive (315 `CHECK` sites in the source, counted lexically): the descriptor walks on Uno-like, Pico-like IAD and dual-CDC shapes and the Union fallbacks, every walk with its buffer ending at a no-access page, line coding, the DCB's checks, `SERIAL_STATE` and the modem status, the queues and flow, the COM numbers, and the modules' steps, framing and rates (with each module's file linked).
- `tests/host/rdcusrfd.c`, `rdcusrfd.h`: **fake serial devices** on the fake lower edge: a CDC-ACM function in the three shapes of `acmemu.py` (`uno`, `pico`, `dual`; its head), an FTDI part, a PL2303 and a CP210x after `chipemu.py`'s behaviour (its head: the vendor requests answered, the rate and framing decoded and recorded, the bytes echoed with the part's framing, outputs looped back DTR to DSR, RTS to DCD and CTS, a sent break returned), written here in C from those facts, nothing of the Python copied.
- `tests/host/rdcusrte.c`, **the engine** on the fake devices, over the fake lower edge and the fake host (`rdcuclfl.c`, `rdcuclfh.c`): attach on each shape and its failures, nothing left; a port opened and closed, the chip's open and close in place; reads in flight as set, short reads, held reads and `UCK_RX`; one OUT, the zero-length packet with the quirk; the operations in call order with none coalesced, the 1200-baud touch's order (line coding, then the DTR drop at close), break only with the capability; `SERIAL_STATE` to `State`; a halt reset three times then left; purges; the CP210x poll and FTDI's wait for status through the timer; suspend and resume restoring the line state, repeated resumes coalesced; a device reset's three steps; detach with a port open, `Gone` once and no callback after; the drain rule with a resubmitting interrupt completion; a refused submit; a kept completion; every service called in its allowed context and lock state, the fake host recording none forbidden.
- The platform decision of section 7.1: each answer of the check against the value absent, 0 and 1, the VCOMM side entered only for 9x with 1; a broken copy entering it on the value alone caught.
- `tests/host/rdcusrtn.c`: the NT upper side's pure part: the four read timeout cases and the write timeout of `serial.md` 7.1, and each `IOCTL_SERIAL_SET_*` turned into its DCB fields.
- The sessions and callbacks of section 5.1: every interleaving listed there, on the fake host with a deferred run placed inside a work entry's wait by its hook, and the broken copies listed there.
- On a fake host with no thread once task 2.1 has one: every wait parks, a waiting `RdcuSrClose` and `Detach` among them.
- Deliberately broken copies of the engine and of the modules' hook (an operation coalesced, a held read resubmitted, a callback after `Gone`, a stale status taken), each caught, as `scripts/test-adapt.ps1` does for the adapter.
- **The fake lower edge** gains what serial needs (question 179): a device and configuration descriptor given by the test, its own device kept as the default; a script of control answers per request, so that a chip's init sequence is answered step by step; each with its own checks in `rdcucltl.c`.
- **The arrival:** `serial_arrival.py check` and `self-test` at 0 failures; the other arrival checks unchanged.
- **The simulators' own tests,** `acmtest.py` and `chiptest.py`, run against `acmemu.py` and `chipemu.py` on the build host before they serve a reading.

**The adapters' tests** (question 18): the URB adapter's with task 1.4; rdc-usb-dos's front end's there, its BIOS and FOSSIL compatibility tests of section 8 among them.

## 12. The readings

On an emulator, each called that, each with how many times it was read, a single reading called single (`AGENTS.md`), recorded in `docs/testing/` here or in the consumer's repository; none is made by this record.

- **QEMU's `usb-serial`**, an FTDI FT232BM at `0403:6001` (`hw/usb/dev-serial.c`), with a character device behind it for an echo: the FTDI module through the manual model on Windows, and directly through rdc-usb-dos's front end.
- **CDC-ACM:** QEMU has no CDC-ACM device model (`serial.md` 11, from `qemu-system-i386 -device help`). The CDC readings use `acmemu.py` from the candidate, a CDC-ACM echo device exported to QEMU over usbredir on the local host (its head), in its three profiles; the bridges QEMU lacks (the other FTDI parts, PL2303, CP210x) use `chipemu.py` the same way. Both log the line settings, control lines and breaks they were given, so the order of operations is read from their logs.
- **Where:** rdc-usb-dos's driver on MS-DOS and on FreeDOS, on QEMU's UHCI, OHCI, EHCI and xHCI controllers, with a BIOS-only test program and a FOSSIL test program; Windows 98 first edition, 98 SE and ME with `rdcuser.sys`, after section 7.1's probe reading, under the in-box stack, NUSB and rdc-usb-windows's controller drivers, with `comtest.c` from the candidate (its battery: rates and framing, echo sizes up to 64 KiB, timeouts, DTR and RTS, events, break, purge, `TransmitCommChar`, open and close) and HyperTerminal; Windows 95 and NT 3.1 to 4.0 on the shim (rdc-usb-windows task 17.1); Windows 2000 and later with `rdcucdc.inf` and `usbser.sys`, against `acmemu.py`.
- **What is read:** a port opened by name and its COM number kept across a replug; settings reaching the device; echoes with a checksum; DTR and RTS in order; modem status events; break both ways; purge; removal while a port is open; suspend and resume where the system does them.

Not readable on an emulator: a real board's reset by DTR (an Uno R3), the 1200-baud touch's re-enumeration (a Pico), a real bridge's rates; those are readings on machines (task 0.8).

## 13. What the contract needs

From draft 0.2 of `rdcuclle.h` (record 0008, section 6), relied on as that record has them: item 1 (the transfers in flight stated at `RdcuClPipeOpen`), item 4 (`RdcuClDevControl`'s timeout not 0), item 5 (the completion's context), item 6 (kept transfers), item 7 (the function's interfaces as a set, for an IAD function and for a device whole). Nothing more: no new operation, no new query, no new status. `RDCUCL_XF_SHORT_OK` and `RDCUCL_XF_ZERO_PACKET` are in draft 0.1 already, as record 0002, section 1, asked for serial. The core's own statuses `RDCUSR_E_BUSY` and `RDCUSR_E_FULL` are of its upper edge, not of the contract.

## 14. Questions

Each is a question of `docs/roadmap.md` with the same number. All but 176 are decided under the maintainers' standing instruction (Decided): the recommended option taken, not a pick of the maintainers; an independent review agreed with 170 to 172, 174 and 177 to 179, and 173 and 175 incorporate its findings. 176 is answered by the maintainers.

- **170. How usbcom arrives** (section 2). (a) A candidate, `candidate/usb-wdm-free/usbcom`, of its sources, host test, test tools and simulators, twenty-one dated comment lines rewritten and listed; the pure files by a range map into `src/class/serial`, the modules and `tests/host`; the engine, front end and upper sides written here, held to the candidate by a correspondence map; (b) range maps only, the front end and the VCOMM code taken token for token with every changed line an edit, no candidate; (c) everything written new, `usbcom` read as documentation. **Recommended: (a)**: it is record 0012's method for the same shape of source (question 127), keeps the comparison base whole for tasks 9.1 and 9.2's later slices, and (b) would make most lines of `ucio.c`, `usbcom.c` and `usbcomv.c` edits checking nothing, while (c) loses the trace parity is measured by. **Decided under the maintainers' standing instruction** (Decided): (a).
- **171. The line between the core and the systems' sides** (section 3). (a) The pure parts, the modules and the port engine (the pump, the queue of operations, opens and closes, the poll, the generations, resets, suspend and resume, the settings turned into operations) in the core; the front end, VCOMM, NT and DOS sides holding only their system's interface; (b) only `acmcore` and `chipcore` in the core, each system's side running its own pump as `ucio.c` does; (c) the core as (a) without the settings-to-operations step, left in each upper side. **Recommended: (a)**: every row of the engine is needed as it is by the DOS front end and the NT upper side, and `AGENTS.md` puts device-kind logic in the core and none in a front end; (b) writes the pump three times, (c) the derivation three times. **Decided under the maintainers' standing instruction** (Decided): (a).
- **172. The core's settings form** (section 3). (a) `acmcore`'s `AC_DCB`, the ring-0 DCB's layout and values, kept as the core's settings, with `AcApplyDcb`'s checks; each upper side fills it or hands its own; (b) a settings structure of the core's own, every upper side translating into it, VCOMM's included; (c) the queue and flow logic taken out of the core into each upper side, the core keeping only the line. **Recommended: (a)**: its members are those of the Win32 DCB, VCOMM's `_DCB` and NT's serial structures together and what INT 14h sets, it includes no system header, the arrived code stays token for token, and VCOMM's side hands VCOMM's own structure with no copy at interrupt time; (b) adds a translation on the one side that needs none; (c) writes XON and XOFF three times. **Decided under the maintainers' standing instruction** (Decided): (a).
- **173. The core's upper edge** (section 5). (a) `ucif.h`'s shape as link-time functions of `rdcusrif.h`: open with callbacks, close, kick, one control operation, the settings, and the callbacks received bytes, bytes to send, sent, state and gone, with `ucif.h`'s rules in the contract's contexts and section 5.1's end of a session: the port a block of the core's with a reference for the instance and one for an open session, valid after `Gone` and `Detach` until the session's close, which then frees it; deliveries tagged by session; a session's callbacks in counted runs, one at a time, each with a token; a close from a callback (its token) marking the session closing with no wait, a close from outside a callback waiting in work context until no run is counted, refused in deferred context; `Detach` owing `Gone` only to sessions open and not closing, each run rechecking under the lock before every callback, so a close wins over a `Gone` not yet begun, and waiting for every run; no table between the VCOMM side and the core, both in one image (question 176); (b) a read and write interface with the queues inside the core; (c) an interface per system. **Recommended: (a)**: it is the boundary `usbcom` already runs on 98 SE and ME, lossless by withholding reads, VCOMM's queues staying VCOMM's; the counted runs are rdc-usb-core's answer to the same problem (its record 0041, question 203), and serialising a session's runs lets a close from a callback promise no callback after it without waiting for itself. **Decided under the maintainers' standing instruction** (Decided): (a), revised to the independent review's findings (the end of the callbacks; a close against `Detach`'s `Gone`).
- **174. The bridges** (section 3). (a) FTDI, PL2303 and CP210x as modules in `src/manufacturer/serial/<bridge>` on a hook of constant tables, CDC-ACM's requests in the core, the modules a binary has chosen by its build; WCH's CH340 and CH341 not carried, their maker's driver serving 98 and ME; (b) the bridges kept inside the core's step generator as `chipcore.c` has them; (c) as (a), with a CH34x module written now. **Recommended: (a)**: record 0011 has chosen the hook and modules for these bridges (question 83), the split is along `chipcore.c`'s own family switch, and a CH34x module has no gap to fill on the systems this serves; one can be added on the same hook. **Decided under the maintainers' standing instruction** (Decided): (a).
- **175. The DOS upper side** (section 8). (a) One INT 14h handler with FSC-0015's entry signature, in rdc-usb-dos, serving each port in BIOS mode (functions 00h to 03h as the BIOS has them, with its rate table and its timeouts) until FOSSIL function 04h and after 05h, and in FOSSIL mode between (00h's codes 000 and 001 as 19200 and 38400, 02h waiting, 03h's AL bit 3 set, the FOSSIL functions), for the port numbers the BIOS does not claim, others chained in both modes; a port's session opened by its first call and kept until a removal, 04h on an existing session initialising it in place (rings emptied, flow state reset, DTR raised, the line kept, 1954h answered, never busy), 05h returning to BIOS mode with DTR and the session left as they are; compatibility tests of both modes there; a program driving a UART's registers itself not served; (b) INT 14h only; (c) a virtual UART by trapping port I/O as well. **Recommended: (a)**: FOSSIL is how DOS communications software reaches a port it does not own, and FSC-0015's two modes keep a BIOS-only program working on the same vector; (b) leaves block transfers and flow control out; (c) needs an I/O-trapping monitor under every memory manager rdc-usb-dos supports, a design of its own. **Decided under the maintainers' standing instruction** (Decided): (a), revised to the independent review's findings (the modes before and after initialisation; 05h keeping DTR; 04h on an existing session). Amended: see the note at the head of section 8 (the dispatcher is shared with the Windows 9x DOS boxes, record 0038, section 11.5).
- **176. The Windows binaries and upper sides** (section 7). `README.md` (its line 16) puts serial's upper side "part of the WDM class driver itself, in the one binary"; roadmap task 9.1 names `usbcom`'s VCOMM port driver, a separate VxD, as the upper side on 98 SE and ME; an independent review found this record's first proposal, the VxD, in conflict with the rule. (a) A separate VCOMM VxD beside `rdcuser.sys`, as `usbcom` has it; (b) the upper side inside the one WDM binary as `README.md` says. **Answered** (maintainers: "One binary (README rule)"): (b); the other option was the separate VxD. `rdcuser.sys` holds the core, modules, front end, the NT upper side for NT 3.1 to 4.0 and the VCOMM upper side for 95, 98 and ME; how it registers its ports with VCOMM is section 7.1; on 2000 and later CDC stays with `usbser.sys` through `rdcucdc.inf`, bridges only by a manufacturer INF for ids no maker serves. The file name is decided by the maintainers (maintainers: "Accept all (Recommended)") (`AGENTS.md`, "Names").
- **177. The settings** (section 10). (a) `RdcUsbSerialMinPort` (3, 1 to 255), `RdcUsbSerialRxTransfers` (8, 1 to 16), `RdcUsbSerialRxSize` (4,096, 64 to 16,384) in the class table; the OUT count and the quirks fixed; (b) none, every value a constant; (c) as (a), with the quirks as a setting by ids. **Recommended: (a)**: the lowest COM number is a user's choice where other ports use COM3 and COM4, and the reads were the value a controller's behaviour moved (`usbcom.h` 50-60 for the OUT); (c) puts a table of ids in the registry for no device that needs one (`usbcom.c` 34-35 is empty). **Decided under the maintainers' standing instruction** (Decided): (a); the names then decided by the maintainers (maintainers: "Accept all (Recommended)").
- **178. The names** (sections 2, 3, 7, 11). (a) `rdcu` + `sr` + two letters, within 8.3: `rdcusrac.c` and `.h`, `rdcusrch.c` and `.h`, `rdcusrmd.h`, `rdcusrif.h`, `rdcusrpt.c`, `rdcusrcl.c`, `rdcusrwd.c`, `rdcusrvx.c` (compiled into `rdcuser.sys`), `rdcusrnt.c`; the modules `rdcusrft.c`, `rdcusrfb.c`, `rdcusrpl.c`, `rdcusrcp.c`; the tests `rdcusrtv.c`, `rdcusrfd.c` and `.h`, `rdcusrte.c`, `rdcusrtn.c`; the arrived identifiers kept (`Ac`, `AC_`), new ones `RdcuSr` and `RDCUSR_`; (b) `usbcom`'s file names kept; (c) as (a), the arrived identifiers renamed as well. **Recommended: (a)**: the form the maintainers chose for question 36, one role per file; keeping the identifiers keeps the range map token for token, and none collides with the contract's `RdcuCl` names. **Decided under the maintainers' standing instruction** (Decided): (a); the names then decided by the maintainers (maintainers: "Accept all (Recommended)").
- **179. The fake lower edge for serial** (section 11). (a) The shared fake gains a device and configuration given by the test and a script of control answers, its own device the default, each with checks in `rdcucltl.c`; (b) a fake of serial's own beside it; (c) the engine tested only through its pure parts. **Recommended: (a)**: one fake keeps the contract's rules (contexts, the drain rule, kept transfers) checked in one place for every core, and the UAS engine asks the same extension (record 0012, section 12); (b) splits the rules, (c) leaves the engine untested off a guest. **Decided under the maintainers' standing instruction** (Decided): (a).

Questions 180 to 189 come from section 7.1's probe reading (`docs/testing/serial-vcomm-probe.md`). Each is decided under the maintainers' standing instruction (Decided), the recommended option taken, not a pick of the maintainers.

- **180. The platform check** (section 7.1, unknown 3). (a) VMM only when both say so: the registry path `DriverEntry` is given does not begin with `\REGISTRY\` (NTKERN gives `System\CurrentControlSet\Services\Class\...`; 2000 and XP `\REGISTRY\MACHINE\SYSTEM\...`), and the code selector the image runs under is not NT's kernel selector 0x0008 (0x0028 on the three 9x systems); when they disagree the VCOMM side stays off and the log says which said what; (b) the registry path's form alone; (c) the code selector alone; (d) the key `Services\VxD\VCOMM`. **Recommended: (a)**: the path is what the loader gave the driver, as section 7.1 asks, and the selector is read by an instruction every processor executes with no fault; each was right on all five systems read, and requiring both means a shim that gives an unexpected path, or a system with an unexpected selector, ends with the VCOMM side off rather than an `int 20h` on NT; (c) alone is not "what the loader gave", (d) is a registry key any system could carry, and `IoIsWdmVersionAvailable` answered 1.00 alone on all three 9x systems. **Decided under the maintainers' standing instruction** (Decided): (a).
- **181. How the image registers its ports with VCOMM** (unknown 1). (a) Once, at the first device's start on VMM with the switch 1: `_VCOMM_Register_Port_Driver` with the image's `DriverControl`; the reference data of the devnode-0 `DC_Initialize` call VCOMM makes from inside it kept, its later arguments not read; each port added with `_VCOMM_Add_Port(that reference data, PortOpen, name)`, the name in memory that lives as long as the image; no `PortDriver` anywhere; a registration that answers 0 or brings no devnode-0 call leaves the VCOMM side off and logs it; (b) register and wait for a `DC_Initialize` with a devnode, adding then; (c) a port driver file named by `PortDriver`. **Recommended: (a)**: it is what worked on 98 first edition, 98 SE and ME; (b) never came in any reading, with or without a child devnode; (c) is the separate file the maintainers' answer to question 176 rules out; reference data of the image's own faulted VCOMM. **Decided under the maintainers' standing instruction** (Decided): (a).
- **182. A child devnode of class Ports for each port** (unknown 2). (a) Kept, as `usbcom` has it: the function driver makes a child `RDCUSER\COMPORT` (the identifiers are proposals) with `DevLoader` `*vcomm`, no `PortDriver`, `PortSubClass` 01, `Contention` `*vcd` and `serialui.dll`'s pages, its `PortName` and `FriendlyName` written into its hardware key by the parent; the port's add to VCOMM does not wait for it; (b) no child, the port known to VCOMM alone. **Recommended: (a)**: the child installed with no wizard once the INF was installed and started with problem 0 on all three systems, and it is what Device Manager, the property pages and programs that read `PortName` see; opens did not depend on it, so it costs nothing on the path that matters. **Decided under the maintainers' standing instruction** (Decided): (a).
- **183. Keeping the image loaded while VCOMM holds its pointers** (unknown 4). (a) On VMM, a named device object of the driver's own, made at `DriverEntry` and never deleted, with no unload routine; (b) no unload routine alone; (c) the name and the port functions moved out of the image. **Recommended: (a)**: (b) was read not to keep the image (NTKERN loaded a second copy, and VCOMM faulted at the next open on 98 SE and ME), (a) kept it on all three systems, and (c) cannot move code. **Decided under the maintainers' standing instruction** (Decided): (a).
- **184. A port's life in VCOMM** (unknown 1, 4). (a) Each port name added once for the life of the system and never removed (VCOMM has no service that takes a port away, and keeps it across closes); a later device that gets the same port name is served by the port already added; `PortOpen` refuses with `IE_HARDWARE` while no device is behind the name; (b) an add at each device's start. **Recommended: (a)**: it is the behaviour read after a removal and the device's return; whether a second add of one name is harmless was not read, and the only second add read (question 183's (b), the first copy's memory gone) ended in a fault. **Decided under the maintainers' standing instruction** (Decided): (a).
- **185. A removal while a port is open** (unknown 6). (a) The session ends with `Gone` (section 5.1); `PortWrite` answers `IE_HARDWARE`, `PortRead` what is left, events report the lines dropped, and the port's memory stays until VCOMM's `PortClose`, which comes from the program's close; opens refused until a device is back; (b) the port closed for the program. **Recommended: (a)**: VCOMM was read not to close the port, and the program's later close is the only `PortClose`, so (b) has no call to hang on. **Decided under the maintainers' standing instruction** (Decided): (a). Amended by record 0038, section 10.9 (question 1250): a read VCOMM holds waiting is woken by the read notification at `Gone`, and `PortRead`, once the queue is empty, answers `IE_HARDWARE`, so that the read ends with an error.
- **186. Where the core's entries are called on VMM** (unknown 5). (a) From `PortOpen`, `PortClose` and the global-event callback only, as section 7.1 has it, the instance's spin lock taken there as anywhere; (b) from the port functions directly. **Recommended: (a)**: the callback and `PortOpen` ran at IRQL 0 with an NT spin lock taken and released on all three systems, and `PortClose` at IRQL 0 with the lock taken and released on 98 SE (the reading after the review's fixes, single; on 98 first edition and ME `PortClose` is not read and stays unresolved there), and the port functions VCOMM may call at interrupt time stay out of the core. **Decided under the maintainers' standing instruction** (Decided): (a).
- **187. COM numbers and programs that list only COM1 to COM4** (unknown 2). (a) `RdcUsbSerialMinPort` stays 3 (question 177), and the user document says that 98's HyperTerminal offers COM1 to COM4 only, so a port above COM4 is reached there through a program that opens it by name; (b) a default that packs ports below COM5. **Recommended: (a)**: HyperTerminal's list was read to hold COM1 to COM4 whatever the devnodes, the default of 3 already puts the first ports there when COM3 and COM4 are free, and packing below COM5 cannot be promised where the board's own ports hold them. **Decided under the maintainers' standing instruction** (Decided): (a).
- **188. `rdcuser.sys` on NT 3.1 to 4.0 under rdc-usb-windows's shim.** (a) The shim's calls table gains `ZwOpenKey`, `ZwQueryValueKey`, `memcpy` and `memset` as the system's own (NT 3.1 to 4.0 export them), offered to rdc-usb-windows with this record; (b) the image avoids them. **Recommended: (a)**: the shim's loader refused the probe for these four alone; the driver needs registry values at `DriverEntry` and the compiler emits `memcpy` and `memset` for structure copies, and the four rows pass the system's functions through. **Decided under the maintainers' standing instruction** (Decided): (a). **Superseded in its target** (rdc-usb-windows's hosts for NT 3.1 to 4.0 and Windows 95 are retired and go to rdc-winwdm, rdc-usb-windows's Phase 25, merged on its dev): 188 now targets rdc-winwdm's `WDMHOST.SYS`. Read in its source at dev `4e8187a`, not run: `memset` and `memcpy` are rows of its own table (`src/host/hkernel.c`), and `ZwOpenKey` and `ZwQueryValueKey` are resolved from the system's `ntoskrnl.exe` exports (`src/host/hload.c`); what remains is to read the probe under `WDMHOST.SYS` on NT 3.1 to 4.0 guests. The loader result above, rdc-usb-windows's shim refusing the probe for the four imports, stays as history.
- **189. `rdcuser.sys` on Windows 95 under the shim** (not read: the shim loads no WDM driver yet). (a) The shim gives `DriverEntry` a registry path of NTKERN's form (the driver key under `Services\Class`, no `\REGISTRY\` in front), lets VMM patch the image's `int 20h` as NTKERN's loading does, and keeps a driver loaded while it has a device object, so the same check and question 183's device object work unchanged; read on its guests when the shim loads WDM drivers; (b) a flag of the shim's own that the driver reads. **Recommended: (a)**: one check for every 9x system, with nothing in the driver that knows which loader it is under. **Decided under the maintainers' standing instruction** (Decided): (a). **Superseded in its target** (as 188): 189 now targets rdc-winwdm's `WINWDM.386`, stage 2, built on its branch `wt/vxd2`: the requirement named there is that it give `DriverEntry` NTKERN's registry path form (the driver key under `Services\Class`, no `\REGISTRY\` in front), leave the image's `int 20h` sites where VMM can patch them (as NTKERN's loading does, the image's code writable), and keep a driver loaded while it has a device object (question 183), each verified on a Windows 95 guest under it with this probe.

## 15. The first slice: the candidate, the pure part and the modules

Roadmap task 9.1. Questions 370 to 373, each a question of `docs/roadmap.md` with the same number.

### 15.1 What arrived

- **The candidate,** `candidate/usb-wdm-free/usbcom`: the 19 files of section 2, 11,458 lines (the 11,257 of section 2 and `boardids.txt`'s 201), unadapted, with its manifest. Twenty-two lines rewritten, not twenty-one: the twenty-one of section 2, and `boardids.txt` 30, which gives the version of a list as a date; the list's SHA-256 on the same line stays. Two test record names whose date was the file's stand as `<d>-...`.
- **The pure part,** by `scripts/arrival-serial/serial-ranges.json` (6 source files, 62 ranges, 74 edits): `rdcusrac.c` and `.h`, `rdcusrch.c` and `.h`, `rdcusrmd.h`, `rdcusrif.h` in `src/class/serial`; `rdcusrft.c` and `rdcusrfb.c`, `rdcusrpl.c`, `rdcusrcp.c` in `src/manufacturer/serial/<bridge>`. Left out: `AcFormat` and its declaration, and `ucif.h`'s table, as section 2 has it. The edits are of section 2's three kinds (includes and file names; the calling convention; the hook) and of two more, the queues' pointer width (15.3) and the guard of S9 (15.4).
- **The vectors,** `tests/host/rdcusrtv.c`, by a map of their own, `serial-test-ranges.json` (3 ranges, 5 edits): the test's helpers have names the core uses for other things (`If`, `Limits`, `Step`), which the linkage rule of rdc-usb-core's `ranges.py` reads by name alone. `<windows.h>` stays as it is: Open Watcom has it, so section 2's switch is not needed. Beside them, written here, `rdcusrtm.c` (the list of the three modules) and `rdcusrth.c` (the hook, below).
- **The check,** `scripts/arrival-serial/serial_arrival.py`: the candidate compared line for line and, its C files, token for token with rdc-usb-core's `compare_c`; the two maps by rdc-usb-core's `ranges.py`. Section 2's `apply_renames.py` is not used: the candidate holds Python files and a module definition whose comment lines change, which that tool's C comparison does not read.

Not in this slice: the engine (`rdcusrpt.c`, `rdcusrcl.c`) with its correspondence map, the upper edge's entries and section 5.1, the front end, the upper sides, the fake lower edge's extension (question 179), the settings, the INFs, the bridge module for CH340 and CH341 (question 211). The entries in `rdcusrif.h` come with the engine; until then its callbacks stand as `ucif.h` had them, with no run token.

### 15.2 The hook as written

`rdcusrmd.h`: one `RDCUSR_MODULE` a bridge (`RdcuSrFtdi`, `RdcuSrPl2303`, `RdcuSrCp210x`), and `RdcuSrModules[]`, the list ended by 0 that each binary defines. `AcChipFamily` walks the rows of the modules built in; every other entry of `rdcusrch.h` looks its family's module up and, when there is none, behaves as CDC-ACM did. `Rx`, `Strip`, `Notify`, `FlowCaps`, `ResetsPipes`, `Break` and `Rate` may be 0, each with the answer the family switch gave a family that had no arm. A rate is brought within the limits by the core before the module's function is asked, as before. The nine helpers the modules call (`Send`, `Lc`, `Limits` and the rest) are external functions now; `rdcusrmd.h` gives each a prefixed outside name (`AcChipSend` and so on) so that the arrived code keeps its tokens and the linked image no short global name (question 371).

### 15.3 Pointer width

`acmcore.h`'s `AC_QUEUE` holds a queue's memory address as a 32-bit number (`AC_U32 *Addr`, 288), VCOMM's own field; `acmcore.c` casts it to a pointer in five places (499, 550, 572, 598, 619). On amd64, one of the toolchains of question 17, that drops the upper half of the address (WDK 7.1's compiler says so: C4306 at those five lines). The address is now `AC_UPTR`, pointer wide: on x86 the same type as before, so VCOMM's upper side still hands its own field (question 372). `rdcusrth.c` reads it with a queue above 4 GB.

### 15.4 What the arrived code has wrong or lacks, and WINUSB 1.4-pre

Read in the source, nothing run. WINUSB 1.4-pre's serial files: `src/core/serchip.h` (SHA-256 `dd2a959015072f778a1ef16c749c1beb8105336b70cc0b146d6576ead464bfcf`), `src/nt/src/serchip.h` (`df3d43869eb1966a9e25557eb384bb968bf3a56f94c841bd4c551c46df3ed518`), `src/core/userial.c` (`84fb25209e521af43dbf9c7acc53062b77df329f33b1dbf00149b8ee7b05656b`), `src/nt/src/ntserial.c` (`1dc2f18c8d7aac0d7b367b93150201b9151067a9fad7e34208d4d56d536e639a`), `src/vxd/ser9x.c` (`51ea22e5f385fc12067edaf3b6dae151675dd876f715766d69284ce3ad6f3b06`). They carry "GPL-2.0-only" notices; nothing of them is taken here (questions 210 and 211).

| # | In the arrived code (usb-wdm-free's lines) | WINUSB 1.4-pre | State here |
|---|---|---|---|
| S1 | A queue's address 32 bits wide (`acmcore.h` 288; 15.3) | Not affected: `ntserial.c` keeps its rings as arrays indexed by counters (`SER_PORT`, 368, 461), `userial.c` and `ser9x.c` as offsets | Fixed (question 372) |
| S2 | XON owed only when the queue's count is below `XonLim` (`AcRxGet`, `acmcore.c` 556): with `XonLim` 0 never, so a sender stopped by XOFF stays stopped | Not solved: it has no XON/XOFF of its own for a chip that has none. `sc_set_flow` hands it to FTDI, PL2303 and CP210x and does nothing for CDC-ACM; `IOCTL_SERIAL_SET_XON` and `SET_XOFF` answer success and do nothing (`ntserial.c` 1101-1106) | Fixed with the engine (16.3; question 376) |
| S3 | A CDC-ACM notification read with a 64-byte transfer whatever the endpoint's packet (`ucio.c` 495-500; the PL2303's is one packet): a 10-byte notification on an endpoint of exactly 10 bytes ends with no short packet, so it is delivered only when the buffer fills, where the seventh packet does not fit | Partly: the transfer is one packet (`ntserial.c` 524, `userial.c` 492), right for a packet of 10 bytes or more; but `sc_int_status` takes a notification only whole (10 bytes) and does not join packets, so on an 8-byte endpoint every `SERIAL_STATE` is dropped, which the arrived code reads | Fixed: the engine reads one packet a transfer and joins a notification's packets (16.3) |
| S4 | The walk refuses a configuration with more than 32 alternate settings (`AcScan`, `acmcore.c` 65) and reads four endpoints of each (81), so a port of a large composite device is not found | Not affected: `ser_probe` and `SerialAttach` walk the descriptors with no table. They do not follow a Union that names the pair reversed, Call Management's data interface, or one interface with both, which the arrived walk does | Fixed: bounded without refusing (16.3; question 376) |
| S5 | A CP210x's receive errors and received breaks are not reported (no `GET_COMM_STATUS`, no embedded events) | Poll `GET_COMM_STATUS` and report the error word alongside modem state (section 16.5) | Fixed in the core |
| S6 | A CP2102N's flow control is never used, its early firmware reading the block wrongly (`chipcore.c` 213-218) | Not solved: `cp_set_flow` writes it to every part, the firmware not asked | Open, a limit; the safer of the two kept |
| S7 | The ids of the bridges: 8U232AM's alternative 6006h, FT4232HA 6048h, the rebadged PL2303s, CP210x EA61h, EA63h, EA7Ah, EA7Bh, EA80h, 80A9h not in the table | Listed (`serchip.h`, `sc_ids`) | Facts for the INFs and modules (questions 174, 210); none added, an id being taken only where no maker's driver serves it (section 1) |
| S9 | The FTDI framing given no room for a state (`max` 0) reads and writes the one before the first (`AcChipRx`, `chipcore.c` 763-766) | Not affected: `sc_rx_strip` (`serchip.h` 657-671) stores one modem and one line status, with no list | Fixed: with no room nothing is stored. No caller gives 0 (`ucio.c` 544 gives 64) |
| S8 | CH340 and CH341 not covered | Covered (`serchip.h` 372-460) | Question 211's module, `src/manufacturer/serial/ch34x/rdcusrcx.c`, written here |

Where the two differ the other way, WINUSB 1.4-pre sends a vendor and product's fixed PL2303 type with no TA, TB or HXD told apart (`sc_pl_type`), so it divides the rate wrongly for a TA or TB; an FT232AM with the BM's divisor; and an FT-X, whose `wIndex` the arrived code gives the channel, with 0. None is a defect here.

### 15.5 Questions

- **370. How far the first slice goes** (15.1). (a) The candidate, the pure part, the modules and the vectors; the engine, the front end and the upper sides each a later slice; (b) the candidate alone; (c) the engine with them. **Recommended: (a)**: the pure files are proved by their own vectors with nothing but a compiler, the hook is settled before the engine is written against it, and the engine waits for question 179's fake lower edge. **Decided under the maintainers' standing instruction** (Decided): (a), an independent review agreeing.
- **371. The hook's form** (15.2). (a) A constant table a module, the list defined by the binary at link time, absent members 0, the helpers external under prefixed outside names given by `rdcusrmd.h`; (b) modules registered at run time; (c) as (a), the helpers renamed in the arrived code. **Recommended: (a)**: nothing is written at run time and no lock is needed, a binary's list is its build's (question 174), and the arrived tokens stay; (b) adds an order and a lock, (c) makes some sixty call sites edits. **Decided under the maintainers' standing instruction** (Decided): (a), an independent review agreeing.
- **372. The queues' pointer width** (15.3). (a) `AC_QUEUE.Addr` points at a pointer-wide number; (b) as arrived, the queues x86 only; (c) a pointer type, VCOMM's field cast by its upper side. **Recommended: (a)**: the NT upper side and amd64 use the queues, and on x86 nothing changes for VCOMM, whose field is 32 bits; (c) needs a cast of a pointer to a pointer for the one user there is. **Decided under the maintainers' standing instruction** (Decided): (a), an independent review agreeing.
- **373. The defects S2 and S3** (15.4). (a) Arrive as they stand, recorded (`docs/issues/serial-core-arrival.md`), each fixed by the engine's slice with its vectors; (b) fixed by this slice; (c) left. **Recommended: (a)**: an arrival changes no behaviour, S2's change moves vectors that arrived with it and its exact rule is to be read in the 98 DDK's and NT's documents first, and S3 is in code not yet written here. **Decided under the maintainers' standing instruction** (Decided): (a), an independent review agreeing.

## 16. The second slice: the engine

Roadmap tasks 9.1 and 9.2. Questions 374 to 377, each a question of `docs/roadmap.md` with the same number.

### 16.1 What is written

- **`src/class/serial/rdcusrpt.c` and `.h`,** the port engine, and **`rdcusrcl.c`,** the class table `RdcuSrClass` with its entries and section 10's three settings; `rdcusrif.h` gains the entries of section 5 and each callback its run's token. The host answers which bridges it matches by the ids it installs; the table's match row is CDC-ACM's.
- **`scripts/arrival-serial/serial-engine-map.json`,** the correspondence map of section 2: the 161 functions of `ucio.c` (39), `usbcom.c` (49) and `usbcomv.c` (73), each placed once; `serial_arrival.py check` holds it, and its self-test shows a missing, doubled or wrongly placed one found. The front end's and the VCOMM side's files are named, not written.
- **`tests/host/rdcusrfd.c` and `.h`,** fake serial devices, and **`rdcusrte.c`,** the engine's suite, with thirty-four altered copies beside the pure part's, two of them for draft 0.3 (16.4) and two for the wait of a suspend and a reset (16.2).

Nothing of rdc-usb-core, of the contract or of the fake lower edge is changed.

### 16.2 How it differs from sections 4 to 6

- **Callbacks** are made outside the lock in the runs of section 5.1. A kick asks for the deferred entry (`RdcuClTimerAt(0)`), which makes the run; a completion and `Work` make one themselves.
- **Every control transfer and pipe reset** runs in `Work`, so none needs a transfer, a lock across a wait or a busy mark of its own. `RdcuClPipeReset` ends what is on the pipe, so `UcResetPipe`'s abort and wait are gone.
- **A purge** cancels the OUT by `RdcuClXferCancel`, which any context may call, not by `RdcuClPipeCancel` from `Work`.
- **A close in deferred context outside a callback** cannot be told from one in work context: no service answers the context. The caller says so, with `RDCUSR_RUN_DEFERRED` as its token, and is refused (question 375). The rule is otherwise section 5.1's.
- **The host's lock ends with Detach.** An entry of the upper edge in progress is counted and waited for; one that has read the port's let-go mark and not yet taken the lock cannot be, and the lock it would take is the host's, valid until Detach returns. So a host calls Detach only once every entry it let begin has returned, and lets none begin from then until Detach has returned, but from inside one of the core's callbacks (question 375): such an entry runs inside a run the core counts, or inside Detach's own `Gone`, and Detach lets the port go only after the run has ended. An entry reads the mark again under the lock, for a callback's entry that reaches it after the port was let go. The port is let go whole under the lock (its instance cleared, its reference dropped, then the mark), the host read before it, so Detach touches the block after the unlock only when its reference was the last. After Detach every entry answers `RDCUCL_E_GONE`, and a close frees the block.
- **Waits inside Detach.** `RdcuClSleep` answers cancelled at once there (rdcuclsv.h), so Detach, and a close that overlaps it, stall (`RdcuClStall`) for what another processor is in the middle of: a run or a submit, neither of which waits. On one processor there is nothing to stall for.
- **`Deferred` after a detach has begun** is not relied on and not guarded against by a counted arming: none is entered (draft 0.3; 16.4).
- **A suspend and a device reset** mark every port suspended, then wait (`RdcuClStall`) until no submit prepared before is still on its way, before the pipes are cancelled (suspend) or before `ResetBegin` returns (reset), so that none is accepted after the cancels or names a pipe the reset has closed. A transfer may be submitted again from its own `Complete` (rdcuclle.h: a completion "may submit again", and a transfer stops counting when its `Complete` starts).
- **The buffers** are ordinary memory in the port's one block (rdcuclle.h: "an ordinary address of the core's"); a kept transfer keeps the block for ever.
- **An open** is refused busy while the last session's close is queued or its transfers are not yet ended, rather than queued behind it.
- **A pipe left halted** after three resets is told as a state with the overrun bit (IN), or as an OUT that sent nothing.
- **A submit refused:** an OUT's bytes are lost and said so (`TxDone` with 0), the pipe taken for halted, so that no more are pulled until the reset.

### 16.3 S2, S3 and S4

- **S2:** `AcRxGet` owes the XON also when the queue is empty, so a limit of 0 works. The other limits are as they were, the arrived vectors unchanged. Whether a queue of exactly `XonLim` bytes should owe it was not read in the 98 DDK's or NT's documents.
- **S3:** the notification is read one packet a transfer, and the packets joined until a notification is whole; a short packet ends what was not whole, and what is not a notification is dropped. Read with endpoints of 8, 10, 16 and 64 bytes. An endpoint above 64 bytes is read 64 at a time.
- **S4:** the walk checks the whole configuration first, as before. The table keeps its 32 places; when it is full the alternates no port can be found in give up theirs, and past 32 useful ones the rest is left out, not refused. Of an alternate's endpoints the first usable bulk or interrupt one of each direction is kept. `AcListInterfaces` walks without the table.

### 16.4 The fake lower edge, and draft 0.3

Question 179 has the shared fake gain a device and configuration given by the test and control answers. The shared fake's files were being changed by the contract's draft 0.3 at the same time, so `scripts/test-serial.ps1` makes the copy it needs under its output, six fragments of `rdcuclfl.c` and `.h` replaced (the device, the configuration, the number of interfaces, a hook in `RdcuClDevControl`), each held to be found exactly once. Every rule of the contract stays the shared fake's, and a change of it reaches the suite. Draft 0.3 is now in, and the six fragments are found in its fake as they were; the fold into the shared fake waits again, as the UAS engine's slice (record 0012, section 14, step 4) changes the same lines of `rdcuclfl.c` and `.h` (`FakeLe.Config` and `ConfigLength`) on its own branch, and goes in by a change after both (question 374).

The engine is on draft 0.3 (record 0016, section 13): `RDCUCL_PIPE_CAPS.Interval` is 0 at every open, the descriptor's own; `Attach` asks no timer; and `Deferred` has no test of a detach, none being entered from the moment one begins. What that lets go is the armed poll and the callbacks a kick asked for; the one callback still owed, `Gone`, is made by Detach. Two altered copies of `scripts/test-serial.ps1` hold the first two: an interval asked other than the descriptor's (`interval-asked`), and a deferred run asked inside an attach (`attach-timer`).

### 16.5 Not in this slice

The front end, the VCOMM and NT upper sides, the INFs, `docs/using/` for the settings (with the front end that reads them), the CH340 and CH341 module, the platform decision's test, a host with no thread's parks of a waiting close (the fake executor of record 0002, section 12, is there to read it with), real threads: the suite has one, so a run in progress elsewhere is simulated by its mark.

### 16.6 Questions

- **374. The fake lower edge for this slice** (16.4). (a) A copy derived by the suite's script, folded into the shared fake after draft 0.3; (b) the shared fake changed now; (c) a fake of serial's own. **Recommended: (a)**: two branches do not edit one file, and the rules stay in one place; (c) is question 179's refused (b). **Decided under the maintainers' standing instruction** (Decided): (a), an independent review agreeing.
- **375. A close's context, and an entry against Detach's return** (16.2). (a) The caller states the deferred context by its token and is refused; a host calls Detach only once every entry it let begin has returned and lets none begin until Detach has returned but from inside a callback of the core, and an entry reads the port's let-go mark again under the lock; (b) a service of the contract that answers the context, and the lock kept past Detach; (c) neither stated. **Recommended: (a)**: no change of the contract, and the one race left is the host's own call order. **Decided under the maintainers' standing instruction** (Decided): (a), an independent review agreeing.
- **376. S2 and S4** (16.3). (a) The least change: an empty queue owes the XON; the table compacted, the rest left out; (b) S2 as `<=` with the arrived vectors changed, S4 with a table sized by the descriptor; (c) left. **Recommended: (a)**: no arrived vector moves and the stack stays bounded. **Decided under the maintainers' standing instruction** (Decided): (a), an independent review agreeing.
- **377. The buffers** (16.2). (a) Ordinary memory in the port's block; (b) `RdcuClDmaAlloc` for each. **Recommended: (a)**: draft 0.2 gives an adapter that needs device addresses the copy, and a transfer carries no device address to use. **Decided under the maintainers' standing instruction** (Decided): (a), an independent review agreeing.

## 17. Additional serial bridge bindings and revisions

Questions 1466 and 1467 record the maintainers' decision to bind the three
formerly manual ids and the additional bridge ids on Windows 98 and ME.
The maintainers later added the CH340 and CH341 module's seven ids to the
9x INF, which until then reached the module through the manual model only
(question 211 wrote the module; section 2 left the chips to their maker's
driver). `scripts/check-serinf.py` holds the INF to that module's table.
The 9x INF uses the same model strings. The NT INF retains the manual model
and the CDC board lists retain their CDC ids. The CP2110 at 10C4:EA80
uses HID to reach its UART and is left for the HID driver. The CP210x
table in Linux 6.12 drivers/usb/serial/cp210x.c also omits it.
The 10C4:80A9 binding is removed. Its only source was USBWIN 1.3's
`serchip.h` (`sc_ids`), a snapshot of an id list without a primary
source for this entry. Linux 6.12, Linux master and FreeBSD omit the id
from their CP210x tables.

The FT8U100AX uses the SIO part below bcdDevice 0200h. Its SET_BAUD_RATE
value has ten fixed codes from 300 to 115200 baud, with an intermediate
request using the next supported rate, as in USBWIN 1.3's serchip.h
(ft_set_line). Its line setting permits seven or eight data bits. The FTDI
HP and FT4232HA revisions use the high-speed divisor and interface channel.
Linux 6.12 drivers/usb/serial/ftdi_sio_ids.h lists the six HP factory ids
6040h through 6045h and identifies 6006h as the 8U232AM alternate id.
The SIO and FT232AM skip the open-time latency timer request, as in
write_latency_timer in Linux 6.12 drivers/usb/serial/ftdi_sio.c.

On SIO, every bulk OUT packet begins with a byte holding the payload size
in bits 7:2 and bit 0 set (Linux 6.12 drivers/usb/serial/ftdi_sio.c,
ftdi_prepare_write_buffer). A module can supply a fixed-size header for
each OUT packet. The core reserves header room before pulling data and
counts only completed payload bytes toward the upper side. The host
vectors check 4, 63, 64 and 200 payload bytes and partial completions.
For unknown FTDI revisions, a multi-interface configuration selects the
interface channel and a single-interface configuration uses channel zero.

The PL2303 descriptors with bcdUSB 0200h and bcdDevice 0905h or 1005h
select the G requests directly. Other unrecognised revisions at bcdUSB
0200h probe register 8080h before choosing the legacy HX or G requests.
The same probe still distinguishes TA and TB from G.

The host vectors check the new ids, the SIO baud codes, high-speed
divisors, interface channels and PL2303 requests for each probe outcome.
The serial INF check compares the 9x model set against the module tables
and verifies the NT manual model and CDC board lists.

### Overlapping adapter resets

The URB adapter keeps the old pipe draining from device ResetBegin until
the reset closes it, even if an earlier pipe reset returns during
ResetBegin. Otherwise a completion or deferred entry can submit to the
old pipe. The adapter host test overlaps the two resets and checks that a
submit after the old pipe reset returns is still refused.

## How its counts were taken

Line numbers and blobs are usb-wdm-free's at `8f8ad83`, read with `git rev-parse 8f8ad83:src/serial/usbcom/<file>` and `git show` in a clone. Lines are `wc -l` of each file. The candidate's 11,257 lines are the sum over its 18 source files (`acmcore.c` 739, `acmcore.h` 372, `chipcore.c` 807, `chipcore.h` 188, `ftdibaud.c` 90, `ucif.h` 139, `ucio.c` 1,090, `usbcom.c` 1,321, `usbcom.h` 231, `usbcomv.c` 1,470, `usbcomv.def` 20, `acmhost.c` 1,306, `comtest.c` 1,048, `cdcprobe.c` 266, `acmemu.py` 519, `acmtest.py` 487, `chipemu.py` 818, `chiptest.py` 346); `boardids.txt` (201 lines) is listed apart. Functions are the lines at column 0 that begin a definition (a type or `static`, a name and `(`) whose header does not end in `;`. The dated lines are those matching a four-digit year, a hyphen and two digits, in those files and `boardids.txt`; the copyright notices those matching `Copyright` and the licence lines those matching `GPL-2.0-or-later`, over the 40 files; "audit" and "review" were searched case-insensitively. The `CHECK` sites of `acmhost.c` are the lines matching `CHECK(`. The 40 files of the folder are `git ls-tree` of `src/serial/usbcom` at the commit.

### 16.5. Serial session corrections

Close outside the session's callback gives an outstanding bulk OUT transfer
one character frame per submitted byte at the configured line rate, rounded up
to milliseconds and capped at one second. This bound needs no setting. The
core accepts no more bytes from the upper side during this drain. It waits for
the USB completion or requests cancellation at expiry before dropping the
lines. A close from a callback may cancel at once. USB completion reports bridge
acceptance, which does not establish that the last byte left the UART.

Resume restores an indefinite break after line coding, flow and modem control.
Raw line coding follows the same limits as DCB changes and retains the literal
baud rate for subsequent settings. The receive queue is owned by the upper
side. Where that size is available, the queue-aware DCB check rejects XON and
XOFF thresholds greater than the queue before applying a setting.
Software transmit flow
control examines the retained tail of a delivered span even if data cannot be
queued. CDC open applies the device's bulk halt quirk before any bulk I/O.
FTDI opens request a four-millisecond latency. CP210x polls the communication
error word as well as modem status. Failed bridge flow reads must still leave
a path to the line write. On a restricted CH34x, a break emits a single NUL
at 46 baud in 8N1 once prior OUT data is idle. The core holds its transmit
queue through the pulse and restores the prior coding. Nine low bit times
round up to 196 ms after bulk completion. A stalled pulse transfer is
cancelled after one second before coding is restored. This produces a finite
pulse because the restricted part cannot hold its hardware break indefinitely.
Host vectors exercise the request sequences, full queue flow control, close
ordering and the drain deadline.

### Receive backpressure and restricted CH34x break

An upper side that opts in can consume XON and XOFF from held receive
spans in completion order, including completions behind the full head.
It removes those bytes in place. Ordinary data stays queued in order,
and the existing callback still serves hosts that use the original
interface. Host vectors cover an XON in a later completion and SET_XON
followed by a retry of data that arrived with XOFF.

On a restricted CH34x, a timeout requests cancellation of the break
byte. Normal line coding resumes after the OUT completion, including
an asynchronous cancellation completion. The host holds cancellation
pending and checks the control request order. It also completes the NUL
before the cancel is serviced and checks that normal coding resumes
after the pulse.

## 18. MCT U232, Belkin and Peracom, ARK3116 and OTi6858

Question 1468 adds these bridges as serial core modules. The Windows front
end uses the same port interface. The Windows 98 and ME INF binds them by ID.

| Module | IDs | Interface source |
|---|---|---|
| MCT U232 | 0711:0210, 0711:0230, 0711:0200, 050D:0109 | Linux 6.12 drivers/usb/serial/mct_u232.c and mct_u232.h |
| Belkin and Peracom | 050D:0103, 056C:8007, 0565:0001, 0921:1000, 0921:1200, 050D:1203 | Linux 6.12 drivers/usb/serial/belkin_sa.c and belkin_sa.h |
| ARK3116 | 6547:0232, 18EC:3118 | Linux 6.12 drivers/usb/serial/ark3116.c |
| OTi6858 | 0EA0:6858 | Linux 6.12 drivers/usb/serial/oti6858.c |

MCT uses the first interrupt IN endpoint for modem and line status and the
second for data, including two-byte payloads. The port finder can require this layout. A module can impose an OUT
transfer limit below the endpoint maximum, as the U232-P25 requires.
Its CTS gate follows the baud request and the engine can ask the module to
change RTS as receive backpressure starts and ends. A failed RTS request
is retried while the receive state is unchanged. ARK3116 ends a line change
if DMA cannot be disabled. It restores the normal register bank on a failed
divisor sequence, and stops the port if the recovery write fails. Bridges
with a shared UART stop selector accept 1.5 stop bits with 5 data bits or
2 stop bits with 6 through 8 data bits. ARK3116 and Belkin require the
interrupt endpoint and a successful pipe open so that modem transitions
are observable after the initial state.

OTi6858 advertises receive readiness through a status packet. The engine
can consume one receive grant per status and stage one transmit packet
while a module checks device buffer space by a control request. A denial
holds the staged bytes for a later status. A newer poll can revoke the
transmit grant, and software XOFF holds staged application data until XON.
Automatic outgoing XON and XOFF have separate admission for one byte, so
a local XON can reach a stopped peer while the application packet waits.
The upper side supplies that byte independently of the outstanding pull
and still observes the CTS policy. If a purge changes the transmit epoch
between pull and staging, the engine returns the byte to the upper side
for another pull. The upper side keeps any newer flow byte already owed.
A host fixture purges inside the flow pull and checks that the original
byte reaches bulk OUT once.

OTi6858, Belkin revision 0x0206 and Fintek F81232 do not offer receive RTS
handshake. A bridge that implements paired hardware flow rejects a request
for receive RTS handshake alone.
OTi6858 reports active-high CTS, DSR, RI and DCD, as Linux tiocmget
interprets them. The first physical reading confirmed the polarity. The
module retains the requested line settings across polls and waits for the
device to report them before granting a write. Close, purge and suspend discard the staged transfer through the
same session rules as the other transfers.

Host vectors check the request sequences, rate encodings, revision and
endpoint selection, handshake settings and status parsing. The front-end
build checks the imports of the resulting image.

## 19. Fintek F81232, MosChip and Exar

Question 1468 adds these bridges through the existing serial module hook.

| Module | IDs | Interface source |
|---|---|---|
| Fintek F81232 | 1934:0706 | Linux 6.12 drivers/usb/serial/f81232.c |
| MosChip MCS7840 and MCS7820 | 9710:7840, 9710:7820 | Linux 6.12 drivers/usb/serial/mos7840.c |
| MosChip MCS7720 and MCS7715 | 9710:7720, 9710:7715 | Linux 6.12 drivers/usb/serial/mos7720.c |
| Exar | 04E2:1400, 04E2:1401, 04E2:1402, 04E2:1403, 04E2:1410, 04E2:1411, 04E2:1412, 04E2:1414, 04E2:1420, 04E2:1422, 04E2:1424 | Linux 6.12 drivers/usb/serial/xr_serial.c |

The F81534A UART and global control IDs are in separate Linux driver
tables. The F81232 module reads the UART modem register on status
interrupts and strips the line status byte preceding each received byte.
A module can request an immediate status poll from its interrupt parser.
The core schedules the control read on its worker. A clock-register read
must return one byte before a line change proceeds. A short read fails the
line operation. Per character, break takes precedence over parity, and
parity over framing. Overrun is independent.

The port finder ordinarily makes one bridge port per USB interface.
MosChip parts place multiple bulk pairs on one interface. These modules
serve the first serial port only. A port selection flag chooses the
second pair on the MCS7715 to skip its parallel port. The MCS7720 and
MCS7715 use the documented divisor path up to 115200 baud. The Linux
high-rate path marks its own clock programming as incorrect.
OPEN writes SP1 on both parts and SP2 on the MCS7720. The shared Linux
routine writes both, but its register table identifies SP2 as MCS7720-only.
All four MosChip parts reset the two serial bulk pipes on OPEN, as the
Linux mos7720 and mos7840 open paths do. The host vectors check both
resets on each part. MosChip OUT transfers use the shared engine's limit
of 4096 bytes. The host sends 33 bytes through one transfer. Linux's 32-byte allocation describes its own
buffering.

Exar reuses CDC Union pairing with its vendor register operations. Its
register interface supplies line and break capabilities. The
XR21V141x uses a fractional divisor and clock masks. The other three
register maps use CDC line coding and vendor UART, FIFO and modem
control. Port selection, control transfers, status and framing are
checked on the host.

## 20. MosChip channels on one USB interface

Amendment to section 19, approved by the maintainers. Serve all four
MCS7840 serial ports and both MCS7820 serial ports through the core.
The MCS7720 also has two serial ports. The MCS7715 has one serial port
and one parallel port. Linux 6.12 drivers/usb/serial/mos7720.c,
`mos77xx_calc_num_ports` and `get_reg_value`, put the parallel port on
the first bulk pair of the MCS7715 and the UART on the second. There is
no parallel pair on the MCS7720. Keep the existing bindings and line
capabilities. The parallel port remains outside the serial driver.

### 20.1 Channel description and discovery

Keep one serial core instance on one lower-edge device binding and one
Windows USB parent stack. For these parts the instance yields N ports on
the same interface and alternate setting. Each `AC_FUNC` carries its
own `BulkIn`, `BulkOut`, `InMax` and `OutMax`, a zero-based
`PortIndex` in physical connector order, and a UART register selector.
Keep `CommIf`, `DataIf` and their alternate settings as USB interface
coordinates. Give each function the common interrupt endpoint address,
interval and maximum packet size in the existing notify fields, with an
explicit shared-notify flag. These fields describe the endpoint. The
instance owns its pipe, transfer and buffer and is also the sole owner
of endpoint-zero control sequences. Each port owns its chip state,
bulk pipes, queues, line settings and session. Deriving identity from
the interface would make all sibling ports identical. Duplicating the
USB binding for each UART would give each sibling its own view of
configuration, power and shared pipe lifetime.

| Part | PortIndex | UART selector in high byte of wValue | SP, control and DCR base offsets (hex) |
|---|---|---|---|
| MCS7840 | 0, 1, 2, 3 | 1, 2, 3, 4 | 00/01/04, 08/09/16, 0A/0B/19, 0C/0D/1C |
| MCS7820 | 0, 1 | 1, 3 | 00/01/04, 0A/0B/19 |
| MCS7720 | 0, 1 | 2, 3 | SP1 at 01, SP2 at 02, shared control at 08 |
| MCS7715 | 0 | 2 | SP1 at 01, shared control at 08 |

Linux 6.12 drivers/usb/serial/mos7840.c, `mos7840_port_probe` and the
UART register accessors, distinguish the one-based `port_num` from
the physical UART number. The second MCS7820 connector uses UART 3,
including its SP, control, DCR and ZLP registers. The module derives
these offsets from the selected UART and uses selector zero for
device-register access. Select the MCS78 clock path by family. The
current test on selector 1 would give the other MCS78 UARTs the MCS77
divisor path. Use the selected offsets for FIFO reset, receiver control
and baud clock programming. On MCS77, shared SP control updates must
preserve the other UART's bits.

Add an optional module layout callback to the section 15 hook.
`AcChipFindPorts` supplies device identity as well as the configuration
so the common MCS78 family can distinguish 7840 from 7820. The common
bounded descriptor walker supplies the alternate-zero endpoint lists.
The callback declares the expected count and maps directions, pairs
and selectors within that interface. For 7840 and 7720 take the bulk
IN and OUT lists in descriptor order within each direction. For 7715
take only their second entries. In the 7820 paths that build the bulk
IN request in `mos7840_open` and the bulk OUT request in
`mos7840_write`, Linux adds 2 to the second assigned endpoint
address in each direction. Resolve that remap against real endpoint
descriptors of the same alternate and take the packet sizes from the
resolved descriptors. Accept the MCS7820 and MCS7840 bulk ordering in
Linux 6.12 mos7840.c (maintainers), with the shared interrupt IN and
the endpoint validation below. Log a refusal if the mapping fails,
including when a remap target is missing or aliases the lead channel.
Counting endpoints alone would include the 7715 parallel pair and
would miss the 7820 remap. Remove `AC_PORT_FIRST_ONLY` and the
MosChip use of `AC_PORT_SECOND_BULK`. Modules without a layout
callback keep the current interface walk and CDC Union behavior.

For a MosChip binding, `AcChipFindPorts` returns the full channel list
in ascending `PortIndex`, or no usable list on malformed, incomplete
or ambiguous input. A short output array fails the whole list. Validate
the single matching interface, endpoint types and directions, nonzero
packet sizes, unique bulk assignments and one shared interrupt IN
endpoint before emitting the list. Bind only if the interface belongs
to this instance. Complete shared and per-channel setup before exposing
any ports and unwind the group if setup fails. Partial success would make
the set of connectors depend on caller capacity or attach order.
rdc-usb-dos can enumerate the same list and obtain the bound ports in
that order through `RdcuSrPortCount` and `RdcuSrPortInfo`. Enumerate once
per successfully attached instance. For each index from zero through
the count minus one, `RdcuSrPortInfo` returns the bound port and its
`PortIndex`, the channel index within the adapter. Use `PortIndex` as
the identity suffix. The `Interface` field is the USB interface number,
which the siblings share. Global DOS port numbers belong to the DOS
host.

The MCS7843 uses the first three MCS7840 UARTs and three descriptor-
ordered bulk pairs, with the same registers and selectors. ATEN UC2324
(0557:2011) uses the MCS7840 layout. ATEN UC2322 (0557:7820) and Moxa
UPort 2210 (110A:2210) use the MCS7820 layout, including UART 3 and the
remapped second bulk pair. The mos7840 id table selects only the port
count for these parts. Both bridge INFs list these four new IDs. The
native NT INF also retains its manual model and its Ports child model.

The MCS7810 (9710:7810) has one bulk pair and UART 1, with a separate
MCS_LED flag. It allocates a control transfer and request for the LED
and writes 0x0301 and 0x0300 to the modem control register index through
endpoint zero for activity and off, with separate on and cooldown
timers. The other MCS78 layouts lack this one-UART setup and LED
sequence, so the MCS7810 stays unbound.

### 20.2 Shared status, control and lifetime

Run one interrupt IN transfer for the group while any port is open.
Demultiplex MCS7720's four-byte packet using byte offsets 3 and 2 for
channels 0 and 1, respectively. Test the pending bit of each IIR
independently, so an idle sibling cannot suppress a pending channel.
For MCS7715 use byte 0 and ignore the parallel status at byte 2.
These offsets come from the reads in `mos7720_interrupt_callback`
and `mos7715_interrupt_callback`. Discard malformed frames and keep
the reader running. IIR bytes are reasons to read UART status, so the
worker reads MSR or LSR as indicated and delivers the state or error
only to that UART's current session.

The Linux 6.12 MCS78 file calls out the common endpoint but has no
interrupt decoder. Until a packet layout is verified, treat each
nonempty successful MCS78 completion as a hint to read MSR and LSR
from each open channel, using its selector, and split the resulting
status by channel. Coalesce pending reads per channel and retain the
bounded periodic status poll for initial state and recovery. Do not
assign bytes to channels based on packet length or the 7720 format.
One reader avoids competing consumers and still works with channel
zero closed. Polling all ports on every worker pass would add control
traffic even without a status indication. Snapshot the eligible sessions at submission so
a packet already in flight cannot report status into a later session.
The MosChip status reasons are coalesced per channel. A periodic poll
reads both registers, even in the absence of an interrupt. MCS7720
hardware flow enables the channel's SP bit in device register 08,
using 02 for channel 0 and 01 for channel 1, and preserves the other
bits. These values follow `change_port_settings` in `mos7720.c`.

Use the instance host lock for short updates to shared admission,
pending bits and generations. Interrupt completion only records work.
A single instance worker owns endpoint zero for an entire module
operation, including register read/modify/write, DLAB restoration and
failure cleanup. Route attach initialization, open, close, status
polls, line and flow changes and resume replay through the same
ownership rule. Run shared initialization once before per-UART setup
and once again after device state is lost. Preserve each port's
operation order and service siblings fairly between whole sequences.
Serializing individual requests could still interleave the read and
write of a shared register. If close starts a bulk OUT drain while a
UART operation is in flight, finish that operation before honoring the
drain. The close's control sequences run after the drain. Release the host lock before issuing
lower-edge calls, waiting or invoking upper callbacks. Snapshot work
under the lock and validate the instance and port generations before
committing results. Never nest the upper side's locks with the core
lock.

On first open arm the reader after the opening UART is ready. Opening
or closing a sibling resets or drains only that UART's bulk pipes and
operations. The last close retires the shared generation, drains the
reader and control work, and clears pending status, retry state and
volatile shared shadows before admitting a new first open. This is a
software reset, with no USB device reset on close. A halt on the shared
interrupt pipe has one reset owner and one retry budget. Suspend and
removal bar new work and drain shared and per-port transfers before
releasing their owners. On resume restore shared state before
per-channel settings and rearm only for live sessions. Keep the owner
or adapter-owned transfer storage alive until the lower edge's drain
or kept-transfer rules permit release. Otherwise an old completion
could reach a new session or a sibling could lose live I/O. A permanent
keep retains the shared storage. A provisional keep retains it until
the handback callback returns ownership and port teardown is complete,
in either order. The kept pipe stays disabled until replaced. Live
UARTs use the periodic poll while that pipe is disabled.

### 20.3 Windows port objects and numbers

`rdcusrwd.c` already walks the core's port list under one USB FDO.
Pass the channel identity along with each port and use one serial
object with its own admission and queues per function on NT. Keep the
existing named objects from `rdcusrnt.c` on the NT 3.1 to 4.0 shim.
On NT with PnP child enumeration, report one serial child PDO per
function under the USB parent and bind one serial FDO to each PDO,
backed by the existing NT port logic (maintainers). Use stable channel
instance IDs. Child start or stop changes that channel's publication.
On native NT, a started and named child vetoes the parent's query-stop,
even with no open file. A parent restart alone does not restart its
children. An accepted parent stop or removal withdraws all children
and drains the shared binding once. Persist the COM number in the channel instance's
`PortName` (maintainers). Reuse it when available, check live link
collisions, and after a collision allocate the lowest free number at or
above `RdcUsbSerialMinPort`. A link error other than a name collision
fails child START and leaves the saved number available for retry.
On x86 NT, the native PnP path uses WDM 1.10 and the native service
key supplied to the image. WDMHOST supplies a hosted driver key under
its Drivers branch and keeps the named-object path even when the shim
reports WDM 1.10 or higher. A child FDO attaches to the serial PDO and owns its COM link. The link is created
when the child starts, and its number is written to the PDO's hardware
key before opening CREATE admission. If the key write fails, START
withdraws the provisional link with admission still closed.
Stop closes the child's admission and session. Queued requests
end, and an open file retains its queue state until close. START can
republish the FDO while that file is outstanding. The retired file
cannot perform I/O, and exclusive open prevents a new session until
it closes. A CREATE that drops admission to wait after a busy core
open keeps its exclusive reservation while it waits. Each retry
checks the original binding generation under the admission lock.
A retry on a retired generation fails and releases that reservation. An accepted NT query-stop or query-remove blocks creates
on that child until the matching cancel or a successful START. The
number lock protects publication and child state. A child transition
drops it before completing requests or draining a session. The USB
parent retires the children before stopping the shared binding. The
USB parent reads the adapter identity once, before publishing any
child, so a sibling cannot open during the USB string requests. A
failed serial-string read is retried once on native NT and VCOMM. If
both reads fail, the parent logs and uses the serial-less identity of
record 0038, section 11.10: VID, PID and one source alone, the qualified
bus route or else the adapter's own devnode instance. Without either,
both sides use an identity allocated once for the parent device and
never recycled after PDO removal. The COM assignment is for the
session. On native NT,
allocate the whole set of child PDOs before reporting any to PnP.
A PDO allocation failure fails parent START with the allocation
status, withdraws any reclaimed children and deletes the unreported
PDOs before releasing the core binding. A subsequent START can try
again. A PDO reserves its
instance until it leaves the child list, including after its parent
has withdrawn it from BusRelations.

On VCOMM use one Ports child per serial channel on the child-devnode
path of record 0038, section 11.4. Keep the prior serial-byte hash and
communication-interface suffix for single-channel adapters, including
MosChip channel zero. Include VID and PID in the serial identity of
MosChip multi-channel adapters and in location identities. A MosChip
multi-channel suffix is the two-digit channel index. Other adapters
use the communication interface number.
Use the existing per-child `PortName` policy under the side-wide
allocation lock, reusing a saved number when available and otherwise
choosing the lowest free one, accounting for other claims. A serial
identity follows the adapter to another socket. A serial-less identity
follows its source in record 0038, section 11.10: the socket, or on
Windows' own 98 SE and ME hub driver the number Windows gives the
adapter. A sibling cannot take another sibling's reservation
or reuse a slot with an outstanding session. Each named child reserves
its own slot, and an open child vetoes its own orderly removal. Surprise
removal defers that child's open session to the USB parent's detach.
A Ports PDO creation failure is logged on VCOMM. The direct registration
path depended on an unverified VCOMM initialize callback with devnode
zero and is removed.

The VCOMM Ports path keeps the previous release's single-channel
instance key byte for byte so adapters with readable serial numbers
keep their saved PortName on upgrade. A known limit is that two
single-channel adapters with different VID/PID pairs but the same
serial-number string and communication interface number share one
saved COM-number key. Concurrent matching children get distinct
instances through the collision suffix. When one adapter is removed,
the other can take the first adapter's saved number if it is free.

### 20.4 Host checks to add with the implementation

| Host vector | Checks | Altered copy that must fail |
|---|---|---|
| `MosChannelList` in `rdcusrtv.c` | All eight bound IDs, both endpoint addresses and packet sizes for every channel, 7820 remap and missing targets in otherwise valid descriptors, 7715 parallel exclusion, short output, missing pair, duplicate endpoint and wrong alternate. Keep a one-port module and CDC Union fixture. | `mos-first-channel-only`, `mos7820-unremapped-pair`, `mos7820-accepts-missing-remap`, `mos7715-parallel-pair` |
| `MosChannelRegisters` in `rdcusrtv.c` | Every selector and MCS78 offset, separate shared initialization and per-port initialization, high-rate setup on a non-lead MCS78 UART, and both MCS7720 flow selectors with other SP bits set. | `mos7820-second-uart`, `mos78-lead-clock-only`, `mos77-clear-sibling-sp`, `mos7720-flow-selects-other-channel` |
| `MosSharedNotify` in `rdcusrte.c` | One reader with channel zero closed, independent 7720 pending bits, 7715 byte selection, and MCS78 status readback with distinct lines and errors on all four channels. Include malformed frames and halt recovery. | `mos-notify-per-port`, `mos7720-idle-suppresses-peer`, `mos-status-to-lead` |
| `MosSharedControlAndClose`, `MosSharedLiveControl` and `MosSharedSuspendAndRemove` in `rdcusrte.c` | Overlapping opens, queued baud and flow changes, failed divisor write and DLAB restoration, live sibling through close, last-close completion racing a reopen, suspend, surprise removal and retained shared transfer storage. | `mos-control-release-between-requests`, `mos-divisor-failure-skips-dlab-restore`, `mos-close-cancels-peer`, `mos-notify-old-generation`, `mos-shared-kept-reports-quiet`, `mos-shared-kept-frees-owner` |
| `MosPortPublication`, `MosNtChildren`, `MosNtLocation` and `TestMosVcomm` in `rdcusrwt.c` | Four arrivals per parent, distinct identities and COM numbers for two active adapters, child and parent restart with old files open, query admission and cancellation, identity read retry and failure, same-socket and moved replug, overlapping PDO removal and arrival, and removal with an outstanding open. | `serial-child-shares-adapter-index`, `mos-vcomm-ignores-live-com`, `mos-nt-accepts-live-com-link`, `serial-child-restart-rejects-retired-file`, `serial-child-drains-under-number-lock`, `serial-child-query-keeps-admission-open`, `serial-child-identity-skips-retry`, `serial-child-reuses-retired-instance` |

The close-during-control vector inserts a close into the first UART's
SP read with both UARTs transmitting and checks that both flow bits
survive. Its altered copy is mos-close-splits-control. The lost-state
vector reads the MCS7820 physical UART ZLP writes and shared setup
before checking distinct divisors and the shared reader after replay.
The altered copies use the logical UART for ZLP, skip shared setup
and skip the sibling's replay.

Native NT allocation tests fail the sole PDO and the second of four,
then retry START. The CREATE retry test inserts child STOP and START
during the busy wait. Each has an altered copy that bypasses the
respective error or generation check. The VCOMM test keeps both
four-port adapters open and makes the allocator rely on live claims.
The NT test requests a sibling's active COM link.

Host vectors compute the pre-upgrade child ID from fixed serial bytes
and the communication interface, including a single-channel MosChip
adapter. They seed the existing hardware key and verify that VCOMM
uses its saved number. They also cover an unreadable serial string and
absent location data, sequential and simultaneous arrivals, reboot
and equal-time collisions on native NT and VCOMM, and registration
attempts during repeated Ports PDO allocation failures. Stock Windows 98
SE and ME upgrade readings remain owed. On native Windows 2000 and XP,
read single-port installation and child prompts, the parent's Ports
class and COM claim, the child's ComDB and PortName agreement, replug,
surprise removal with an open handle, and the query-remove veto.

### 20.5 Open questions

- Obtain descriptor and interrupt captures for 7820 and 7840 to read the
  supported mapping on a device and determine whether the MCS78 interrupt
  format can be decoded per UART. Until then use per-UART control readback.
- Read the NT PnP and VCOMM child paths on the loaders that support them.

## 21. Bulk receive request length and order

An adapter can send a full bulk IN packet and then NAK every poll until
more data is available. A larger request stays pending in that case, so
the serial read waits even though the adapter sent data. With QEMU's CH341
model on Windows 98 Second Edition, bursts of 32, 64, 96, 128 and 256 bytes
reached the reader only after a later short packet, and other lengths at
once. The length of a request is therefore:

| Family | Windows 95, 98 and ME | Every NT system: NT 3.1 to 4.0, 2000, XP and x64 |
|---|---|---|
| CDC-ACM | One endpoint packet | One endpoint packet (2000 and XP give CDC-ACM to usbser.sys) |
| FTDI | RdcUsbSerialRxSize | RdcUsbSerialRxSize |
| Every other bridge | One endpoint packet | RdcUsbSerialRxSize |

The FTDI chip puts two status bytes at the start of every packet and sends
them alone when its latency timer ends (the driver sets 4 ms; the SIO and
AM keep their fixed timer), so each burst ends with a short packet.

The host sets `RdcuSrLongBridgeRx` (`rdcusrpt.h`) before the first attach:
`rdcusrwd.c` sets it from `RdcuPlatIsNt` in DriverEntry, so every NT
system takes the long request. A host that does not set it, rdc-usb-dos
included, gets one packet a request.

**Why NT keeps the long request.** On a Windows XP guest with two
processors and Windows' UHCI driver, one-packet requests gave two adjacent
32-byte CH341 packets swapped in a megabyte stream, already swapped in the
data Windows returned with the transfers, below this driver. The same
stream with 4096-byte requests read clean. Not settled whether XP's UHCI
driver or QEMU's UHCI model swaps them; the cause is below this driver but
not proven. No reading with one processor was made, and the other NT
controllers were not read with one-packet requests. So a bridge on NT keeps the long
request and its known limit: a burst of whole packets followed by NAKs
waits in the host controller until the adapter sends more, as in earlier
releases.

The length is the endpoint's own maximum. The descriptor scan masks it to
its 11 bits and takes no endpoint whose maximum is zero, for the bridges,
the CDC functions and the MosChip pairs alike.

**What one packet a request costs on 95, 98 and ME.** A megabyte echoed by the models, with 8 requests:

| Windows 98 Second Edition | One packet a request | RdcUsbSerialRxSize |
|---|---|---|
| Windows' UHCI driver, CH341 (32 bytes) | 63 s, 17 kB/s | 15 s |
| Windows' UHCI driver, PL2303 (64 bytes) | 33 s, 32 kB/s | 3 s |
| Windows' UHCI driver, CDC-ACM (64 bytes) | 32 s, 32 kB/s | not read |
| rdc-usb-windows 0.1.8.0 on xHCI, CH341 | 20 s, 53 kB/s | not read |
| rdc-usb-windows 0.1.8.0 on xHCI, PL2303, CDC-ACM | 9 s and 8 s, about 120 kB/s | not read |

Windows' UHCI driver finishes about one request every 2 ms, and 16 requests
instead of 8 change nothing. On Windows' USB 1.1 drivers a CH340 or CH341
therefore carries about 115200 baud (11.5 kB/s with 8N1) and the
64-byte adapters about 230400 (23 kB/s); above that an adapter without
flow control can overrun its own buffer and lose data. Known limit. With
the rdc-usb-windows xHCI driver a megabyte took 12.7 s on a CH341 and 7.5 s
on a PL2303 with one-packet requests, about 80 and 140 kB/s, enough for 460800 baud
on both. The models do not pace, so these rates are lower bounds for real
chips.

**One submitter at a time.** `UcPump` runs in one context at a time;
another one that finds it running asks it to look again. The adapter layer
hands a completed transfer back only when its submit call has returned
(`AwQueue`, `rdcuclaw.c`). With two contexts submitting, a transfer sent
later could pass one whose submit had not returned yet. On a Windows XP
guest with two processors a megabyte with one-packet requests came back
with one packet handed over after the seven that followed it. The long
requests had the same hole and seldom met it. The rule holds on every
system.

**The slots follow the request.** One rule, `UcRxOnePacket` in
`rdcusrpt.c`, decides from the family and `RdcuSrLongBridgeRx` whether a
port reads one packet a request, the table above. `UcPortCreate` applies it
when it lays out the port: a port that reads one packet a request gets
receive slots of one endpoint packet and opens its bulk IN pipe with that
as its transfer limit, as the MCT and OTi parts already did by their own
rule; an FTDI port, and a bridge on NT, gets slots of RdcUsbSerialRxSize,
rounded down to whole endpoint packets with a minimum of one packet. The
pump then asks for the whole slot, so no slot holds more than its request
and the memory of a one-packet port is one packet a slot instead of the
setting. The FTDI's and the Fintek's per-packet records are counted from
the same slot size, and completions are clamped to it. RdcUsbSerialRxSize
therefore reaches only FTDI ports and the bridges on NT. The upper sides
keep their own receive rings. RdcUsbSerialRxTransfers still sets the
number of receive slots and the existing single-request quirk still
applies. The core replenishes requests as the upper side accepts the
completed data. Windows 95, 98 first edition, 98 Second Edition and ME
reach the core through VCOMM, Windows NT 3.1 to 4.0 through its NT side.
Windows 2000 and XP use the core for bridges and give CDC-ACM to
usbser.sys.

The host cases send full-packet bursts at 8-, 16-, 64- and 512-byte
packet sizes, as well as short-ending bursts. Wherever the length of the
requests is checked, the slot size, the bulk IN pipe's opened limit and the
spacing of the slots in the port's allocation are checked to be the same
length: one packet for CDC-ACM and the bridges under the 95, 98 and ME
rule, 4096 bytes for FTDI and the NT bridges, and with RdcUsbSerialRxSize
set to 1000, 960 bytes for an FTDI and an NT PL2303 and one packet for
CDC-ACM and a 98 PL2303. A bulk IN descriptor
with a zero maximum packet size must be rejected before any bulk IN
request is submitted. The device sends no extra
packet when a burst ends. Check the bytes in order and the restored
queue depth. Each bridge family with bulk receive requests gets bursts of
one to four full packets under the 95, 98 and ME rule. The CH341, PL2303,
CDC-ACM and FTDI parts have every queued request checked at the opening
rate and at 921600 baud under both rules, and CDC-ACM bursts run under the
NT rule too. A completion inside a submit checks that no second submit is
made meanwhile. The MCT and OTi parts read one packet at a time by their
own rule. Altered copies that must fail: the rule giving CDC the long
request on NT, the bridges the long request on 95, 98 and ME, FTDI one
packet, and the bridges one packet on NT; the port layout alone giving
CDC-ACM slots of RdcUsbSerialRxSize, a bridge on 95, 98 or ME slots of
RdcUsbSerialRxSize, FTDI slots of one packet, and a bridge on NT slots of
one packet; and two submitters.
