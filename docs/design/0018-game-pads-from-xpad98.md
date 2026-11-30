# 0018 - Game pads: usb-wdm-free's xpad98 as rdcupad, a HID minidriver in the manufacturer set

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The Decided section records the maintainers' answer on the game pad driver's names and strings in roadmap question 332. The driver has arrived by it (section 8).** It brings in usb-wdm-free's `xpad98`, decided for game pads, as `rdcupad.sys`: where it goes, what it serves, how it arrives, its names, its build and its tests. Its questions are roadmap questions 330 to 338. 330, 331 and 333 to 336 are decided under the maintainers' standing instruction, each the recommended option, recorded as delegated and not as the maintainers' pick, an independent review agreeing. 332 and 337 are answered by the maintainers: 332 the recommended option, its names and strings accepted and no longer drafts; 337 option (b) on 98 SE, ME and 2000, after the guest readings. 338 is decided under the standing instruction, the recommended option. Nothing in it is a maintainers' decision unless it is quoted as one.

## Decided

- **The base of game pads:** usb-wdm-free's `xpad98` (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well."; question 3; roadmap task 11.1; record 0003, section 5.1).
- **That it comes now, and its name:** (maintainers: "I don't see other wdm drivers like xpad98, perhaps they can be transferred as well. maybe not called xpad98").
- **Which of its files come** (maintainers: "Your own files and GPL-listed ones only"; question 23): 17 of `xpad98`'s files state the maintainer's copyright and 8 are rows of usb-wdm-free's `NOTICE.md` under GPL-2.0-or-later (record 0003, section 3.1). Its two import lists state no licence and wait (maintainers: "They wait, listed one by one"); they are made again here.
- **Names** (`README.md`, "Names"): the provider `Retro Driver Consortium`; the suffix ` (RDC)`, on the manufacturer set too (question 85); output files `rdcu` within 8.3; settings `RdcUsb` and the kind.
- **The sets** (maintainers: "Three sets (Recommended)"; question 78) and the offer of the manufacturer set (maintainers: "(c) Both (Recommended)"; question 84): the drivers of the devices present listed by name, unticked, with one unticked box for the rest.
- **The relation to usb-wdm-free** (maintainers: "rdc driver should not care about usb-wdm-free. Imagine it's not there."; questions 20 and 21).
- **Imports checked against Windows 98 first edition as well** (maintainers: "INFs come; check 98 first edition too"; questions 25 and 26).
- **The names and strings** (maintainers: "Accept (Recommended)"; question 332): those of section 4, no longer drafts.
- **The ids and the systems** (maintainers: "Claim on 98, ME, 2000 (Recommended)"; question 337): the 25 ids of `x360c` and the receiver on 2000 as well, since nothing an RDC package carries serves them; XP and later unchanged. Section 1 has how it is done.
- **The standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name).

## What was read

usb-wdm-free at release 0.1.12 with the work set aside brought back, commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`: every file of `src/hid/xpad98`; `docs/design/gamepad.md` and section 6 of `docs/design/existing.md`; `docs/testing/<d>-xpad98-legs.md` (its date left out); `NOTICE.md`, `STAGE.TXT`, `docs/status.md` and `README.md` where they name it. Export tables and INFs of the systems as section 5 gives them. No code of Linux was read beside what the files carry. No legal conclusion is stated.

## 1. The driver, its place and what it serves

`xpad98` is a WDM HID minidriver (`HidRegisterMinidriver`) that binds an Xbox-protocol pad's whole USB device, starts it, and gives `hidclass.sys` a report descriptor it makes: one Game Pad collection a pad (four for the wireless receiver, report ids 1 to 4), X, Y, the triggers on Z and the right stick, a hat and 11 buttons by default. Windows' own joystick parts above it (VJoyD and `joyhid.vxd` on 98 SE and ME, DirectInput and WinMM everywhere) then serve it as any HID game controller. It has no output report: no rumble.

**Place (question 330, (a)).** The manufacturer set, since an id list is what binds it (question 83): `src/manufacturer/gamepad/rdcupad`, as record 0011, section 2.1, lays it out, with `src/manufacturer/README.md` and the folder's. The driver is taken whole: its portable files (parsers, device table, descriptor walk, report synthesis) include no system header and are what host tests build; its front end (`rdcupdmd.c`, `rdcupdub.c`) reaches the bus by URBs. It is not on the class-driver contract, which has no upward interface for a device that gives a report descriptor (record 0003, section 6); moving it there, and 95 and NT 3.1 to 4.0 on the HID class stand-in (Phase 6), are later changes of their own.

**What it binds (question 337, (b), answered by the maintainers; question 338):**

| INF | Systems | Ids |
|---|---|---|
| `rdcupad9.inf` | Windows 98 SE and ME | 157 Xbox 360-protocol wired pads, 3 of the wireless receiver, 81 Xbox One and Series pads |
| `rdcupad2.inf` | Windows 2000 | The same 157, 3 and 81 |
| `rdcupadx.inf` | Windows XP and Vista, x86 and x64 | The 81 Xbox One and Series pads |

The counts are the INF check's (section 6). `rdcupad9.inf`'s section is undecorated, so Windows 98 first edition would read it too; the first edition is not among its systems until it is read there. The packaging keeps each INF in its systems' folder, since XP reads `rdcupad2.inf`'s undecorated section and NT accepts `$CHICAGO$`. The start of a pad refuses a device with any interface outside vendor class FF, so a composite keyboard forced on it keeps its functions.

**Other drivers of the same pads.** The source leaves out the 25 ids of Masahiko Morii's `x360c`, and leaves the receiver on 2000 to his `x360wc`; both are non-free and no RDC package carries them. Here, by the maintainers' answer to question 337, both are claimed on 98 SE, ME and 2000, edits of the range map (section 8): of the 25, the 19 that have a row in the device table, each a row of the Xbox 360 wired family, the family the driver drives; the receiver's 3 ids in `rdcupad2.inf` as in `rdcupad9.inf`, with its string. The other six, `0738:A728`, `1BAD:F029`, `0F0D:000B`, `0F0D:000F`, `0F0D:0031` and `1BAD:F500`, have no row in Linux's table, so nothing read here shows what they are; they stay out of every INF (question 338). The driver derives a pad's family from its interfaces at the start (`XpUsbStart`); if a device-table row exists, its family must match, and the row supplies the flags. One of the six forced on by its INF folder would be started if it shows an interface of a family the driver drives and refused if not. `rdcupadx.inf` is unchanged: on XP and later the 360-protocol pads stay with Microsoft's own driver (the option the maintainers took: "XP and later stay with Microsoft's own pad driver, which users can install"). Where a user has `x360c` or `x360wc` installed, two packages name one id and Windows ranks them, as for `045E:028F` (the Play and Charge Kit), which `x360wc` also lists; usb-wdm-free makes its 2000 folder copy-only for that reason ("copy only while it shares 045E:028F with the non-free x360wc staged on 2000"); here nothing stages either, and no INF or code looks for another package. The ids `x360c` lists are taken from usb-wdm-free's own table at `8f8ad83` (`devtab.c`, here `rdcupddt.c`), which states where it came from; nothing of the non-free package is copied or read.

**For rdc-usb-windows (task 11.3):** per INF the systems above; offered as the manufacturer set is (question 84), matched by the INF's ids; an ordinary staged driver on each system, the x64 image needing that repository's signing where the system enforces it.

## 2. The files

Paths under usb-wdm-free's `src/hid/xpad98/`; lines by `wc -l`; SHA-256 of the blob at `8f8ad83`.

| File | Lines | SHA-256 | What it is | Here |
|---|---|---|---|---|
| `xpad98.c` | 556 | `d0ce38c07abe7753923d4e8c379f3d6b4d271f8c5f4267c8ed540a0e61bb3eb5` | The HID minidriver: `DriverEntry`, PnP, power, the HID requests, the settings | `src/manufacturer/gamepad/rdcupad/rdcupdmd.c` |
| `usbio.c` | 717 | `b5718ea7e852d6785993a4318dd0a6074445f9989de921539ce271f051476511` | The USB side over URBs | `src/manufacturer/gamepad/rdcupad/rdcupdub.c` |
| `xusb.c` | 199 | `e2bab1ede227e5bcaea95fa4850e8a53bd6dacc4e62a0cd46e3662d6d1de3fe7` | Xbox 360-protocol packets (Linux `xpad.c`) | `src/manufacturer/gamepad/rdcupad/rdcupdxu.c` |
| `gip.c` | 214 | `c8fa7f28d59f28066fb64cecad3f5904783f58b87ffa6369634bac237a63b8c4` | Xbox One and Series packets (Linux `xpad.c`) | `src/manufacturer/gamepad/rdcupad/rdcupdgi.c` |
| `devtab.c` | 369 | `011baf8e2a82288ddf49ed6c055b5f0d8fa96c74867491187be24b7169840a5a` | The device table (Linux `xpad.c`) | `src/manufacturer/gamepad/rdcupad/rdcupddt.c` |
| `xpcfg.c` | 159 | `03454ffae3f8ef5375a3ccd6f8b49a47d0a70673d3bba18f2cfd03b0f26215fa` | The configuration descriptor walk | `src/manufacturer/gamepad/rdcupad/rdcupdcf.c` |
| `report.c` | 332 | `ae87df32ee7237b4281188d4d97810fa2a896711fe54a41edbea369abaa6703d` | The options, the HID report descriptor and the reports | `src/manufacturer/gamepad/rdcupad/rdcupdrp.c` |
| `xpad98.h` | 181 | `3b01a21eff16977fabbc7d6c58292877f8f5815c3542f6f7701447bf0d1258d6` | The minidriver's definitions | `src/manufacturer/gamepad/rdcupad/rdcupdmd.h` |
| `xpcore.h` | 195 | `1a14d81c090586a21d1a287924a7db59ebe71631b95038027bbb50b8dae27f69` | The portable files' header (Linux `xpad.c`'s interface) | `src/manufacturer/gamepad/rdcupad/rdcupdco.h` |
| `xpad98.rc` | 31 | `9948646a70b5e1305bfdae55abfd3991fab8815b2a48b9ac7f7b67b06840ba35` | Version resource, 0.1.1.0 | `src/manufacturer/gamepad/rdcupad/rdcupad.rc` |
| `xp98me.inf` | 276 | `58b46362bbe85a353d29f106164e0e613d83a6f464279f10a4320be313a7ce19` | Windows 98 SE and ME | `src/manufacturer/gamepad/rdcupad/rdcupad9.inf` |
| `xp2k.inf` | 275 | `9e1196c47147ece9292d3f805f44596e0edee72ccddb2bbf90a4471007cddcd4` | Windows 2000 | `src/manufacturer/gamepad/rdcupad/rdcupad2.inf` |
| `xpxpv.inf` | 219 | `87b9db01cdefe157b884d4e46ccfe87b428f8ea6ee5d9c8cb9d6fa1008510822` | Windows XP and Vista, x86 and x64 | `src/manufacturer/gamepad/rdcupad/rdcupadx.inf` |
| `xptest.c` | 828 | `34ac1eb7f897e87a18c097068d2bff31191ff632f4e0a16e71c19b4b8199889f` | The host test | `tests/host/rdcupdts.c` |
| `xpademu.py` | 784 | `3343706c58ba0c3f9d02031278d020912772b64f80ca75848e169d48075ac92d` | The pad simulator (usbredir) | `tests/pads/rdcupdem.py` |
| `xpsimtest.py` | 414 | `56a2ff951f6a012e83fc9ecb34815ffc49366b3b018d780ab7a43e02c33530d8` | The simulator's host test | `tests/pads/rdcupdsm.py` |
| `joytest.c` | 202 | `ea11e1422ad4e42962765afbe99776ae931aa6b1a718b280554442af69e86ae8` | A guest tool: every WinMM joystick, polled | `tests/pads/joytest.c` |
| `hidtest.c` | 205 | `824e2732d8eb0c4c09e0af816767cd450a29283761778f09d12987539b10b3f0` | A guest tool: what the guest's HID parser reads | `tests/pads/hidtest.c` |
| `infchk.ps1` | 88 | `95a0bd2878b21e5524631a93979720c5b9fcfdb5130fb542f2e054d14797370d` | The INF check | `scripts/check-padinf.ps1` |
| `chkimp.ps1` | 91 | `9ee5de42635b7360e69be9ad7ee99d0b22df9e74e5e0e501a1761a9b21c6482c` | Its import gate | Candidate only |
| `test.ps1` | 32 | `1a035fd3da8a000b05ba8d8f3f7b7dec36a79963ed3e0d7dee0327a7a9996883` | Runs the host test | Candidate only |
| `simtest.ps1` | 32 | `45e84af9eb48aa3e19a46b66b5524f3d72aa4f81bdb4fe4c16805e3213dc5dcd` | Runs the simulator's test | Candidate only |
| `build.cmd` | 197 | `c7ae8b95d030f0ca775f848435004b59ecec2f4fa6ef54cb5e09b5054fa1d3bb` | The driver's build | Candidate only |
| `joytest.cmd` | 25 | `3b058c7674c0771253c545802136a7323f0ad3e6fa01352ac2b31de0690a8e24` | Builds `JOYTEST.EXE` | Candidate only |
| `hidtest.cmd` | 25 | `7638e0d00f1e423c8753fca7555551f832a7559ea02875e59532a67de83c2a09` | Builds `HIDTEST.EXE` | Candidate only |

25 files. `imports-wdmx86.txt` and `imports-wdm64.txt` do not come (above).

**Notices.** Every file states `SPDX-License-Identifier: GPL-2.0-or-later`; all but three carry `Copyright (C) 2026 Yeo Kheng Meng`. `xusb.c`, `gip.c` and `devtab.c` carry instead the notice of Linux `drivers/input/joystick/xpad.c` (commit `a804c5742bff224d4cb4d25dd383554d598be32b`: Marko Friedemann, Oliver Schwartz, Steven Toth, Franz Lehner, Ivan Hawkes, Dominic Cerquetti, Adam Buchbinder, Jan Kratochvil, Christoph Fritz) and "Changes for xpad98 (C) 2026 Yeo Kheng Meng". usb-wdm-free's `NOTICE.md` has rows for `xusb.c`, `gip.c`, `xpcore.h`, `devtab.c`, the three INFs and `xpad98.rc`, each GPL-2.0-or-later. Each is kept in the candidate and in the file here, the years in them being a notice's; the rows of `NOTICE.md` are carried into `docs/legal-provenance.md`.

## 3. How it arrives (question 331, (a))

By record 0015's method. The candidate, `candidate/usb-wdm-free/hid`, with its manifest: LF made CRLF, and 12 lines that carry a date rewritten (three are an INF's `DriverVer`, made the fixed placeholder; one names another driver's builds by their year), each pinned and listed in `scripts/arrival-pads/candidate-rewrites.json`. Then `scripts/arrival-pads/pads-ranges.json`: every line of every candidate file placed once, in a file here or left out with its place; renames; and pinned edits with their reasons. `pads_arrival.py check` holds the candidate to usb-wdm-free's blobs and each file here to the text the map builds, line for line. A change to a file here is made by an edit of the map.

The edits are names, the INFs' strings and settings, and head comments. Below the head comments the files cite usb-wdm-free's `gamepad.md` by section ("design 5.1"); that is usb-wdm-free's document, as the folder's README says.

## 4. Names, strings and settings (questions 332 to 334, (a))

The names and strings below are accepted by the maintainers (question 332; maintainers: "Accept (Recommended)"), and are no longer drafts.

| What | Name |
|---|---|
| Image, service | `rdcupad.sys`, `rdcupad` |
| INFs | `rdcupad9.inf`, `rdcupad2.inf`, `rdcupadx.inf` |
| Device Manager, wired pads of both families | "Game Pad (RDC)" |
| Device Manager, the receiver | "Wireless Game Pad Receiver (RDC)" |
| The service's display name, the file description | "USB game pad driver (RDC)" |
| The disk's name | "Retro Driver Consortium drivers" |
| The HID product string | "Game Pad (RDC)"; the receiver's pads "Wireless Game Pad (RDC)" |
| The HID manufacturer string, the provider | "Retro Driver Consortium" |

No name a user sees holds a trademark (question 333): the source's "Xbox 360 compatible pad (wdm-free)" and its like go, and the product string is the family's name where the source gave Linux's row ("Microsoft X-Box One S pad" and the like). The rows stay in the source as Linux's data. That string and the settings' names are the arrival's only changes to what the driver does (section 8 has those made since). Source files: `rdcupdmd.c` and `.h` (the minidriver), `rdcupdub.c` (USB), `rdcupdxu.c`, `rdcupdgi.c`, `rdcupddt.c`, `rdcupdcf.c`, `rdcupdrp.c`, `rdcupdco.h`, `rdcupad.rc`; identifiers inside them are kept. No `rdcupad` or `rdcupd` name is in rdc-usb-windows's `docs/names-to-avoid.md`.

Settings: `RdcUsbPadLayout`, `RdcUsbPadTriggerButtons`, `RdcUsbPadTriggerThreshold`, `RdcUsbPadTopUsage`, `RdcUsbPadGuideButton`, `RdcUsbPadDeadzone` (`docs/using/game-pad-driver.md`), the source's six under the project's names, written by every INF at their defaults and never over a value already there (question 334); the source's INFs wrote none. The driver takes a DWORD, or the four bytes a 9x INF writes.

`DriverVer` keeps 0.1.2.0 and the version resource 0.1.1.0, the source's, until packaging stamps them.

## 5. Build and imports (question 335, (a))

`scripts/build-pads.ps1`: x86 with MSVC 6.0 and the Windows 2000 DDK (`wdm.lib`, `hidclass.lib`), one image from 98 SE to Vista; amd64 with WDK 7.1's compiler and its Windows Server 2003 libraries, XP x64 and Vista x64; the flags and file order of `build.cmd`'s free builds. Unsigned. `-Trace` builds `XP_TRACE_E9` (x86, a trace to QEMU's debug console), never packaged; `-Tools` the guest tools.

The x86 image's 27 imports are in `scripts/imports/rdcupad.imports` and in both Windows 98 lists, which gain `hidclass.sys`'s one export, read for the first edition (4.10.0.1998) and known for Second Edition. The amd64 image's 22 are in `rdcupad.amd64.imports`, checked by `check-imports.ps1 -Amd64`, which reads no Windows 98 list. Read once against each system's files (`docs/testing/game-pad-driver.md`): no import is missing on 98 first edition, 98 SE, ME, 2000 SP4, XP SP3, Vista SP2 x86 or XP x64, with `hidclass.sys` itself not read on the last two and Vista x64 read only as WDK 7.1's import libraries. `input.inf` has `[HID_Inst.NT]`, which the NT INFs need, on 2000 SP4, XP SP3, XP x64 and Vista x86.

## 6. Tests (question 336, (a))

`scripts/test-pads.ps1`, also a step of `scripts/build.ps1`: the host test `tests/host/rdcupdts.c` (MSVC 6.0 `/Od` and `/O2`, Open Watcom 2); `scripts/check-padinf.ps1`, which holds each INF to the device table, and its own list of the ids `x360c` lists to the table's one by one, with the 19 of them claimed counted (question 338); the simulator's test, `tests/pads/rdcupdsm.py`, against the driver's parsers in a library WDK 7.1 builds (a line says so where it is not there); the front end's test `tests/host/rdcupdwt.c` (section 8); 25 altered copies of the sources and 5 of the INFs (an id taken out, the receiver taken out of `rdcupad2.inf`, an `x360c` id taken out, one of the six with no row put in, a 360-protocol id put in `rdcupadx.inf`). The arrival check is a step of `build.ps1` too.

**The tools for the readings to come** (`tests/pads`): `rdcupdem.py`, a usbredir pad for QEMU (profiles `x360`, `xone`, `series`, `receiver`, Full or High Speed, and two reference HID pads served by Windows' own `hidusb.sys`), whose log records what the driver sent; `JOYTEST.EXE` and `HIDTEST.EXE`.

## 7. What is not done, and how it will be tested

Read on 98 SE (under rdc-usb-windows's xHCI driver), ME, 2000 and XP (under Windows' UHCI) in QEMU: `docs/testing/game-pad-driver-guests.md`, whose last section lists what is left. Before the answer to question 337, `045E:028E` had no driver on 98 SE, 2000 and XP, from Windows or from here; on ME nothing bound by itself, and the search of the INF's folder was not completed. Read again after it, under Windows' UHCI on every system, single readings (the same file, "After question 337"): `045E:028E` installed from `rdcupad9.inf` on 98 SE and ME and from `rdcupad2.inf` on 2000, `JOYTEST` PASS on each; not bound on XP, as meant; the receiver on 2000, its two pads PASS. As first listed, to be read, each an emulator reading with the simulator unless a pad is at hand: install on each system from its INF, the settings written; `JOYTEST` on the `x360` and `xone` profiles on 98 SE, ME and 2000, `xone` on XP and Vista x86, XP x64 and Vista x64 (test-signed there); the receiver on 98 SE and ME; unplug while a program reads; standby; all under rdc-usb-windows's host controller drivers (usb-wdm-free's readings are under xHCI98, UHCI and EHCI drivers of others). Whether 98 SE's `hidclass.sys` is on a fresh system with no HID device. Then rdc-usb-windows's packaging and installer. Task 11.1 stays open, for this and for printers.

## 8. As it arrived

As sections 1 to 6. Beyond them: `check-imports.ps1` gained `-Amd64`, with two cases of its self-test; usb-wdm-free's question whether Vista's `input.inf` keeps `HID_Inst.NT` is answered for Vista x86 by reading it. Its known issues are in `docs/issues/game-pad-known-issues.md`.

**Changed after it arrived**, each an edit of the range map, found by an independent review; usb-wdm-free's `xpad98` at `8f8ad83` has all three defects, in the files named:

- **C1, power-down** (`xpad98.c`, `XpPower`; `rdcupdmd.c`, `rdcupdub.c`). The source marked the device powered down and sent the IRP on with the driver's own interrupt and control transfers still in the USB stack. Now no transfer starts, those outstanding are cancelled and the IRP goes down when none is left: waited for at PASSIVE_LEVEL, held for the last completion above it. A transfer whose cancel came before its IRP was set up is cancelled after it is sent, which closes the same gap in the stop. `Drop` counts under the lock, so that the waiter knows the last completion is done with the device. One import more, `KeGetCurrentIrql` (x86 only).
- **R21, the platform** (`xpad98.c`, `XpReadOptions` and `DriverEntry`; `rdcupdmd.c`). Whether Windows 9x's joystick driver reads the report descriptor was asked of `IoIsWdmVersionAvailable(1, 0x10)`; it is asked of the platform answer, `RdcuPlatInit` first in `DriverEntry` and `RdcuPlatIsVmm` in `XpReadOptions`, as design record 0021 specifies (section 2), with `src/common/rdcuplat.c` built into the image and `IoIsWdmVersionAvailable` out of both import lists (27 and 22 rows now). Three edits of the range map, each pinned. The host test of the front end reads Win9x under a path and selector of VMM's form (1), of NT's (0) and with no path (0), and one altered copy takes it from the WDM version again.
- **C2, a failed start** (`usbio.c`, `XpUsbStart`). A failure after `SELECT_CONFIGURATION` (an allocation, or a pipe missing) left the configuration selected and the handles set; now it is taken back.
- **C3, activation** (`xpad98.c`, the HID requests). `IOCTL_HID_DEACTIVATE_DEVICE` did nothing; now it cancels the interrupt IN transfers and completes the queued reads, a read while deactivated is refused, and `IOCTL_HID_ACTIVATE_DEVICE` resumes. A started device is active until told otherwise.

Their host test is `tests/host/rdcupdwt.c`, the front end on a small kernel of the test's own (`tests/host/padwdm`), with 11 altered copies.

**Changed after the maintainers' answer to question 337**, not a defect (`xp98me.inf`, `xp2k.inf`, `devtab.c`, `xptest.c`, `infchk.ps1`; `rdcupad9.inf`, `rdcupad2.inf`, `rdcupddt.c`, `tests/host/rdcupdts.c`, `scripts/check-padinf.ps1`): the 19 ids of section 1 in both INFs and the receiver in `rdcupad2.inf`, with its string; the INFs' head comments; the comment over the `x360c` list in `rdcupddt.c`, which the driver no longer leaves to that driver; the host test's `ids` no longer leaving them out, and printing the `x360c` list as `ids x360c`; the INF check without its refusal of an `x360c` id, with `rdcupad2.inf` held to the receiver too, and its own list compared with the table's. Six edits of the map more and one that takes the place of two, 71 now, and five others changed. No line of the driver's code changes.

**Changed after the reading on 2000**, a defect of the simulator, not of the driver (`xpademu.py`, `xpsimtest.py`; `tests/pads/rdcupdem.py`, `tests/pads/rdcupdsm.py`): the simulator dropped an interrupt IN packet sent while QEMU was not receiving on its endpoint, the receiver's answer to a presence inquiry among them, where a device keeps it until polled; on 2000 the driver asked before receiving started and slot 0's pad was lost. The receiver's status answers (presence, a pad joining or leaving) are now kept, the last per endpoint, and sent when receiving starts; input is not kept, as the current state is sent again then. A test of the simulator's own more. Nine edits of the map, 80 now. usb-wdm-free's `xpademu.py` at `8f8ad83` has it.

## 9. Questions

Each is also a numbered question of `docs/roadmap.md`, "Open questions", where its decision is recorded.

- **330. Where the game pad driver goes.** (a) The manufacturer set, `src/manufacturer/gamepad/rdcupad`, one driver taken whole, its portable files and its front end in one folder, on the URB interface it arrives with; (b) its portable files split at once into a game pad core on the contract, and a front end; (c) the class set. **Recommended: (a)**: record 0011 places it so, it is bound by ids, and the contract has no upward interface for a HID device with a report descriptor yet (record 0003, section 6).
- **331. How `xpad98` arrives.** (a) As `uac1`: the candidate `candidate/usb-wdm-free/hid`, its dated lines rewritten and listed, then a range map, `scripts/arrival-pads`, the edits limited to names, the INFs' strings and settings, and head comments; (b) straight into `src`; (c) written new. **Recommended: (a)**: the method of record 0015, checked the same way.
- **332. The driver's names.** (a) `rdcupad.sys`, `rdcupad9.inf`, `rdcupad2.inf`, `rdcupadx.inf`, the service `rdcupad`, source files `rdcupd..`, settings `RdcUsbPad...`, Device Manager "Game Pad (RDC)" and "Wireless Game Pad Receiver (RDC)", all drafts; identifiers inside the source kept; (b) the source file names kept, as the test set's; (c) `rdcuxpad.sys`. **Recommended: (a)**: the files stay here, so they take the names' rule (`AGENTS.md`, Names); the maintainers said "maybe not called xpad98". **Answered** (maintainers: "Accept (Recommended)"): (a), its names and strings no longer drafts; the question as put and the option's text are in `docs/roadmap.md`.
- **333. Product names in what a user sees.** (a) None: no trademark in an INF's strings, the version resource or the strings the driver gives HID, so the product string is the family's name ("Game Pad (RDC)") and no longer the device table's row; the table's names, Linux's data, stay in the source; (b) the table's names given to HID as at the source; (c) the table's names taken out of the source too. **Recommended: (a)**: a name a user sees is this project's; the cost is that two pads of different makes have one name in a program's list, told apart by their vendor and product ids.
- **334. The settings written by the INFs.** (a) All six written at their defaults, never over a value already there, `RdcUsbPadTriggerButtons` as FFFFFFFF, which the driver already reads as "not set" and so chooses by layout and pad; (b) documented and not written, as at the source; (c) five written, the sixth not. **Recommended: (a)**: `AGENTS.md` has every value a driver reads written by its installation file, and no code changes.
- **335. How it builds, and its imports.** (a) `scripts/build-pads.ps1` with the source's kits and flags, MSVC 6.0 and the Windows 2000 DDK for x86, WDK 7.1's Windows Server 2003 libraries for amd64; the x86 imports held to Windows 98 first edition and Second Edition, the amd64 ones to a list of their own by `check-imports.ps1 -Amd64`; a trace build for guests only; (b) WDK 7.1 for both; (c) x86 only. **Recommended: (a)**: each part keeps its source's toolchain, and XP x64 and Vista x64 are systems it is for.
- **336. The host tests and the simulator.** (a) They come with it: the host test with MSVC 6.0 and Open Watcom 2, the INF check, the simulator's test where WDK 7.1 is, altered copies; the simulator and the two guest tools in `tests/pads` for the guest readings to come; (b) the host test alone; (c) none of the guest tools until a guest reads them. **Recommended: (a)**: they are the maintainers' own files among those that come (record 0003, section 3.1), and the readings need them.
- **337. The ids, the systems, and other drivers of the same pads.** (a) As usb-wdm-free has them: 98 SE and ME every family, 2000 without the receiver, XP and Vista the Xbox One and Series pads alone; the 25 ids of Masahiko Morii's `x360c` left out, and `045E:028F`, which his `x360wc` also lists, kept on 98 SE, ME and 2000, with no copy-only rule for 2000 (usb-wdm-free's rule stands on a non-free package it stages beside it, which nothing here carries); (b) the 25 ids and the receiver on 2000 taken as well, since no RDC package serves them; (c) `045E:028F` left out on 2000. **Recommended: (a)**: the arrival changes no binding, and where two packages name one id Windows ranks them; (b) gives the common wired pad `045E:028E` a driver and is a question to put again once the driver has been read on a guest. **Answered** after the guest readings (maintainers: "Claim on 98, ME, 2000 (Recommended)"): (b) on 98 SE, ME and 2000, XP and later unchanged; the question as put and the option's text are in `docs/roadmap.md`. Before it, (a) had been taken under the maintainers' standing instruction, an independent review agreeing.
- **338. The six ids of `x360c`'s list with no row in the device table** (`0738:A728`, `1BAD:F029`, `0F0D:000B`, `0F0D:000F`, `0F0D:0031` and `1BAD:F500`; section 1). (a) Left out of every INF until a source that may be read shows each is a pad of a family the driver drives, then claimed by an edit of the map; (b) claimed now with the other 19, the start's check of the interfaces refusing one that is not; (c) a row of their own made for each in the table. **Recommended: (a)**: the INFs list the table's rows, Linux's data, and nothing read here says what these six are; the 19 already give `x360c`'s common pads, `045E:028E` among them, a driver, and (c) would be data of this project's own with no source. **Decided under the maintainers' standing instruction**: the recommended option taken, not a pick of the maintainers: (a).

## 10. Read the full configuration descriptor

The maintainer's release fix removes the 1,024-byte allocation limit. The
read order follows Linux's `usb_get_configuration` in
`drivers/usb/core/config.c` at commit `6c790212c588fddeb0d852f2790840753bb604b1`.
First read the nine-byte configuration header (USB 2.0 section 9.6.3,
table 9-10). Require all nine bytes, descriptor type 2 and `bLength`
from 9 through the little-endian `wTotalLength`. Allocate exactly that
16-bit length in the driver's existing nonpaged pool, then read that
many bytes. A failed read, incomplete reply or a change to any header
byte fails the start. The configuration walk uses the returned length.
The descriptor is held only during synchronous start and freed before
start returns. The interface and endpoint selection rules and the
imports stay as before.

The front-end host test exercises successful starts at 1,024, 1,025
and 65,535 bytes, and checks the requested transfer and allocation
sizes. It also covers `bLength` of 10 on a successful start, `bLength`
below 9 or above `wTotalLength`, short headers, failed reads, a short
full reply, a changed header and pool exhaustion. It checks release of
the descriptor after successful start and on failure. The source
changes are edits of the arrival map.

## How its counts were taken

Files, lines and hashes: `git ls-tree` and `git show` of usb-wdm-free at `8f8ad83`. Ids: `scripts/check-padinf.ps1`'s line. Imports: the images `scripts/build-pads.ps1` made, read from their import tables.
