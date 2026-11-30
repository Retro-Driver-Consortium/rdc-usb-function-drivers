# 0015 - The test set: drivers used to test, copied and never staged, and usb-wdm-free's uac1 as its first member

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The Decided section records the maintainers' request for a test set, with `uac1` as its first member. `uac1` has arrived by it (section 8). When it was written it was design only: no file of usb-wdm-free arrived with it, no folder was made and no script was written.** It proposes a fourth set beside record 0011's basic, class and manufacturer sets, for drivers used to test, which rdc-usb-windows's installer copies and never stages or binds; and usb-wdm-free's `uac1` (USB Audio Class 1.0 for Windows 98 SE) as its first member. Its questions are roadmap questions 227 to 236, all decided under the maintainers' standing instruction, each the recommended option, recorded as delegated and not as the maintainers' pick. Its matching change in rdc-usb-windows is an amendment of that repository's record 0012 (section 11.10 there), with its own question. Nothing in this record is a maintainers' decision unless it is quoted as one.

## Decided

The maintainers' request this record answers, verbatim:

- (maintainers: "Can add usb class drivers repo as some kind of test driver folder or one that is not staged?"), for drivers used to test, chiefly usb-wdm-free's `uac1`, which avoids the divide error of Windows 98 SE's own `usbaudio.sys` that rdc-usb-windows's issue 0019 describes.

Decided elsewhere and followed:

- **The three sets** (maintainers: "Three sets (Recommended)"; "basic/class/manufacturer, CD in basic (Recommended)"; questions 78, 79 and 81; record 0011, section 2.1), and how the installer treats each (record 0011, section 5): basic and class copied by default (maintainers: "Class are meant to be copied by default no? Only manufacturer ones not?"), the basic set staged only where the system has no driver of its own (maintainers: "Basic drivers will only be staged by installer if the existing system does not have it."), the manufacturer set offered unticked (maintainers: "(c) Both (Recommended)"; question 84). This record adds a set; it changes none of the three.
- **Bundling** (maintainers: "usb class drivers will always be brought along when installing usb windows drivers"): rdc-usb-windows bundles this repository's drivers into every package (its record 0012, section 11).
- **Names** (`README.md`, "Names"): the provider `Retro Driver Consortium`; the suffix ` (RDC)` in the name Device Manager shows; output files `rdcu` within 8.3; settings `RdcUsb` and the kind. A name that arrives is renamed by the change that adapts its file and stays a proposal until the maintainers decide it (`AGENTS.md`, "Names").
- **usb-wdm-free as a source** (maintainers: "agree as proposed. Also consider taking winusb or usbnt camera features as well."; question 3), and which of its files come (maintainers: "Your own files and GPL-listed ones only"; question 23): `audio/common` and `audio/uac1` are among the files that come (record 0003, section 3.1). Its files that state no licence, its captured device data among them, wait (maintainers: "They wait, listed one by one"), test data "brought only when a test needs it and the maintainers have looked at it" (record 0003, section 3.1).
- **Audio and video, two bases** (maintainers: "Yes, two bases for now"; question 22): usb-wdm-free's `uac2`, `uac1` and `usbmidi` the base of the WDM binary, merged later with the core; the core is WINUSB 1.4-pre's `usbaudio.c` (maintainers: "usbaudio.c 1.4 as core (Recommended)"; question 9 reopened; record 0014, section 3; roadmap task 7.5). This record leaves both as they are (section 5.8). Changed since for audio: one core from the start (maintainers: "One core from the start (Recommended)"; question 350; record 0017, section 4); the shared files here are its base, and `uac1` leaves the test set as section 5.8 says.
- **C++ in arriving audio code** (maintainers: "Accept all three"; question 24): usb-wdm-free's `uacwdm.cpp` allowed as it stands.
- **The relation to usb-wdm-free** (maintainers: "rdc driver should not care about usb-wdm-free. Imagine it's not there."; questions 20 and 21).
- **Every class driver's imports checked against Windows 98 first edition as well** (maintainers: "INFs come; check 98 first edition too"; questions 25 and 26; task 0.10).
- **In rdc-usb-windows:** no workaround in the host controller driver for `usbaudio.sys`'s divide error (its question 530, decided under the maintainers' standing instruction: "(a) None"); the three ways a class driver goes on a system, the second of which is "copied to the install folder only, neither staged nor bound" (its record 0012, section 11.5; its question 178).
- **The standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): questions 227 to 236 are decided by it.

## What this record is

The maintainers ask whether this repository can hold drivers used to test, in a folder of their own or as drivers that are not staged. This record:

1. defines the test set: what belongs there and what does not (section 1);
2. gives its folders (section 2);
3. says what this repository asks of rdc-usb-windows's installer for it: always copied where a member applies, never staged or bound, no box (section 3);
4. says how it is labelled to the user (section 4);
5. takes usb-wdm-free's `uac1` as its first member: the files, their provenance and licence notices, where they go and how they arrive, how they build, their tests, their known issues, and how the driver relates to Phase 7's audio driver (section 5);
6. puts the questions (section 7).

### What was read

- This repository at `01bc2e0`: `AGENTS.md`, `README.md`, `docs/roadmap.md` (Phase 7, questions 3, 9, 15, 16, 22 to 27), records 0003 (sections 2 to 4) and 0011, `docs/legal-provenance.md`.
- rdc-usb-windows at `59ffb08`: `AGENTS.md`; design record 0012, section 11; issue 0019; roadmap tasks 8.9 and 11.30, questions 178 and 530.
- xHCI98 3.6.0.0, commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`: `docs/contributing/design/26-windowed-installer.md`, sections 6.7.5 (the copy), 6.7.12 (the two pages and the packages staged again on 98 SE and ME) and 6.7.16 (a package no earlier release carried), and its paragraph on the `STAGE.TXT` format.
- usb-wdm-free at release 0.1.12 with the work set aside brought back, commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b` (`8f8ad83`), the commit record 0003 read: `README.md` (the driver table, "`uac1` is for testing in a virtual machine", "Known issues", the install notes), `docs/status.md` (the rows and notes of `uac1`), `docs/design/uac2.md` section 26 (26.1 to 26.11 in full, the heads of 26.12 to 26.14), `STAGE.TXT` (the lines of `audio/uac1`), `NOTICE.md`, `LICENSE`, `LICENSE-docs.md`, and under `src/audio`: `uac1/build.cmd`, `uac1/test.cmd`, `uac1/uac1wdm.inf`, and the head comments and `#include` lines of every file section 5.2 lists. Its release 0.1.10, commit `37dc5816a6ad19bceb17f1a808cc344e3e1e9a58`, for its `src/audio` file list and `uac1/build.cmd` only.

usb-wdm-free's own records carry dates; they are cited here by name with the date left out, as record 0003 does (`docs/testing/<d>-uac1-98se.md`). No code of another project is copied here; paths, line counts, hashes, settings and what documents say are given as facts. This record states no legal conclusion.

## 1. The test set: what belongs there

**What xHCI98 did.** xHCI98's installer reads usb-wdm-free's `STAGE.TXT`, whose lines are `STAGE` (an INF that may be staged on the systems it names) or `COPY` (an INF copied and never staged; "a `COPY` INF is never staged", section 6.7, its `STAGE.TXT` paragraph), with a `PACKAGE` line per package naming its kind (`CLASS` among them). `uac1` returned for Windows 98 SE as an opt-in `CLASS` package; from usb-wdm-free release 0.1.10 it is a `COPY` line on 98 SE, "for testing 98 SE in a virtual machine" (section 6.7.16), so the free page offers no box for it and the command line's staging switch naming it is refused with the set's reason (sections 6.7.12 and 6.7.16). At `8f8ad83` its line reads `COPY | W98SE | free/audio/uac1/w98se/uac1wdm.inf`, its note "copy only: for testing 98 SE in QEMU".

**Question 227, (a).** A fourth set, **test**, `src/test`, beside `src/basic`, `src/class` and `src/manufacturer`, for drivers and INFs whose purpose is testing: a driver that lets a reading be made that no driver of the other sets, and no driver of Windows', allows on that system, in an emulator or on a bench. It is the maintainers' "test driver folder", and every driver in it is "one that is not staged".

**What belongs there (question 228, (a)).**

- A driver goes into the test set by a recorded decision (a design record or a roadmap question) that names the reading it serves and the condition on which it leaves (for `uac1`, section 5.8). The set's `README.md` lists each member with both.
- A member is a driver taken whole, as it arrived and adapted only as section 5.4 says; it is not split into a core and a front end, and no driver of another set builds from its files. The rules of this repository otherwise hold for it as for every driver: provenance, notices, names, the text rule, the import check against Windows 98 first edition and Second Edition, and host tests where its source has them.
- Not in the test set: a driver of the other sets that has not yet been read on hardware (that is its test record's matter, not its set's); the test programs and probes of `tests/` (as `tests/vcomm-probe`), which are not installed by any installer; a stand-in.
- A member is never the driver this project offers for a device kind. Where a member and a driver of another set serve the same kind on the same system, the other set's driver is the one the installer treats as that kind's.

## 2. The folders

```
src/
  basic/  class/  manufacturer/     as record 0011, section 2.1
  test/
    README.md                       each member, the reading it serves, when it leaves
    audio/
      uac1/                         uac1's own files (section 5.4)
      common/                       the shared files uac1 builds (section 5.4)
```

Within the set, record 0011's rule holds: one folder per device kind, the driver's folder under it. `src/include`, `src/adapt` and `src/common` stay outside every set, and a member builds against none of them unless its own record says so (`uac1` builds against none). Its arrival's candidate stays under `candidate/<source>/<kind>`, as record 0011, section 2.6, keeps every candidate; its host tests join `tests/host` under the `rdcu` prefix, its build and arrival scripts `scripts/`.

## 3. How the installer treats the test set

The installer is rdc-usb-windows's; this is what this repository asks of it (question 229, (a)), written into that repository's record 0012 as its section 11.10.

- **Always copied where a member applies:** carried in every package that carries the class drivers, and copied to the system by every run on a system the member is for, with no box and no switch that leaves it out. On a system it is not for (its family, version or architecture), it is left out and nothing of it is copied: the first of record 0012's three ways.
- **Never staged and never bound:** on every system, whether or not Windows' own driver serves the kind, a member goes the second way of record 0012, section 11.5, "copied to the install folder only, neither staged nor bound", as xHCI98's `COPY` line. Its INF is never put where Windows' device installer finds it by itself (on 98 SE and ME the `DevicePath`), never preinstalled into the driver store, and no device is bound to it. The user who wants it points Update Driver at its folder.
- **No box and no switch:** the class drivers' page shows no box for it; the unattended mode and the script installer have no switch to stage it, and a switch that names it is refused before any change, with the reason, as xHCI98's installer refuses `/wdmfree:stage=audio/uac1`.
- **A folder of its own, apart from the family folders:** in the package and in the install folder, so that pointing the hardware wizard or Update Driver at a family folder never offers a member. Whether a search takes a folder's subfolders, on each system, is not read here; with the set's folder beside the family folders and not under one, the answer does not matter. Where exactly is rdc-usb-windows's (its question 593).
- **Updated and removed with the rest:** the install replaces an earlier copy of the set; the uninstall removes the set's folder, as it removes the other copied drivers (record 0012, section 11.5: "removes them at the uninstall"). A device the user bound to a member by hand is treated by the uninstall as any device whose driver names an INF the installer copied (rdc-usb-windows's rule, unchanged).

The other three sets are unchanged by this: the test set is copied by default too, so the maintainers' rule that the class drivers are always brought along holds for it; it differs from the class set only in never going the third way.

## 4. How it is labelled to the user

The maintainers approved the wording below in roadmap question 1333. Question 230 takes (a):

- **In Device Manager and in Update Driver's list:** the provider `Retro Driver Consortium`, as every driver here; the device's name carries the word for testing before the decided suffix, so that the suffix stays as decided and the user choosing between drivers sees which one is for testing. Approved name for `uac1`: "USB Audio 1.0 for testing (RDC)". Windows' own driver names the device "USB Audio Device", so the two are told apart in the list.
- **In the folder:** the folder is named `TEST` on the system (8.3); a readme beside each member says what it is for, the systems it is for, that the installer copied it and did not install it, how to install it by hand and how to go back to Windows' own driver (for `uac1`, as usb-wdm-free's install notes have it: Update Driver, then Windows' own USB audio driver from the list). Approved heading: "Drivers for testing. The installer copies them and does not install them."
- **On the installer's class drivers page and in its log and summary:** each member listed as copied for testing, not installed, with its folder. The page's report of the way each driver goes (rdc-usb-windows task 11.1) is where this line goes.

## 5. uac1, the first member

### 5.1 What it is, and why it is a test driver

usb-wdm-free's `uac1` is a WDM PortCls driver for USB Audio Class 1.0 functions on Windows 98 SE only: playback and recording with volume and mute, built from the driver core it shares with `uac2` (its `docs/status.md`, the row of `uac1`; `docs/design/uac2.md` 26.10 and 26.11). Its `README.md` says what it is for: "On a real PC, keep Windows 98 SE's own USB audio driver ... `uac1` is for running 98 SE in a virtual machine (QEMU), where Windows' driver stops Windows as soon as it plays to QEMU's emulated USB audio device and `uac1` plays it", and "On a real PC `uac1` has no advantage".

That is the reading rdc-usb-windows lacks. Its issue 0019 diagnoses why Windows 98 SE's `usbaudio.sys` stops the system on QEMU's `usb-audio`: it takes the synchronous OUT endpoint (`bmAttributes` 0x0D, `bSynchAddress` 0) for one with a feedback endpoint numbered 0, polls a pipe it never opened, reads a rate of 0 from its unfilled buffer and divides by it (`USBAUDIO(01) + 00002ED4`); and its question 530 decided that the host controller driver carries no workaround. So no USB audio reading of rdc-usb-windows's isochronous path on 98 SE can be made in QEMU with Windows' driver. The specifications read the sync type as a two-bit field (USB 2.0, section 9.6.6, Table 9-13) and give a feedback endpoint only to an asynchronous OUT endpoint (USB Audio 1.0, section 3.7.2.2), and usb-wdm-free records that `uac1` plays QEMU's device on 98 SE under xHCI98 (its `README.md`, above; its `docs/status.md`, `uac1` notes); how `uac1`'s code reads the sync type is read again with its arrival, and under rdc-usb-windows's driver it is not read yet. That is a test driver's purpose by section 1: a reading no other driver allows, never the driver offered for the kind.

### 5.2 The files

What `uac1/build.cmd` compiles and links at `8f8ad83` (its `cl` and `link` lines; the profile `wdmx86` only), with the headers those files include (`#include "..."`, followed through the headers), and its host test. Paths under usb-wdm-free's `src/audio/`; lines by `wc -l`; SHA-256 of the blob at `8f8ad83` (`git show 8f8ad83:src/audio/<path> | sha256sum`).

| File | Lines | SHA-256 | What it is (its head comment, in short) |
|---|---|---|---|
| `common/uacwdm.cpp` | 2,787 | `489cea4cd6970ac20fec33f02416b3e440eb187719cb13031e42f02e3d6a0f29` | The PortCls adapter, C++: WaveCyclic render and capture, topology; UAC 1.0 under `UAC_V1` |
| `common/uacusb.c` | 2,539 | `fbf65bf60ae5e95d82f3bc071d8daf1e41743f30bc16719b7c12e46e858bb901` | The isochronous transport over URBs, with the feedback handling |
| `common/uaccap.c` | 665 | `e4cd2c310e619e3349b1a42280242064d3747c03c2fd2c2d4f9fd6d16b5dd142` | Capture |
| `common/uaclevel.c` | 515 | `c4325f2f6f329f01831e57495bcab6cbe51702ff12cc3665d8198115ea7f6df7` | Playback levels |
| `common/uacplan.c` | 491 | `231069b70dbf9ce92e57706c866b939b1abf3a7ea6faecd68f95b24fc74684fc` | The format plan: the alternate for a format and rate |
| `common/uacdesc.c` | 448 | `8933ed33eb3d59a2dbebc57ef3f72b2af64a58c30e0f121f9779cd4e607dcd38` | The descriptor model |
| `common/uacvol.c` | 400 | `3e9b156ac14dc6520acdb952faf3806f995e26ea269eb59191175d6739d9d5d5` | Volume and the entity layouts |
| `common/uacconv.c` | 266 | `3b0db8f584b80ddf5cc8b6c9184e24e742c28108cf45d0c9bd5abc90c62c847e` | Sample format conversion |
| `common/uacctl.c` | 172 | `394c51cba4abbd1bb7b9951764f93571db22b31e8a73686c5f072d009002fed9` | Class control requests |
| `common/uacrate.c` | 93 | `38d1c7ab7bfc65e64668725216697b7a0829fa69121c3d131ba8e53e740d673a` | Rate and feedback arithmetic |
| `common/uactopo.c` | 93 | `3b9f405816a5c29489a547d4c94753bd92332121db7b3c88145b7733233858d3` | The KS filter graphs offered |
| `common/uacstream.h` | 525 | `61a7b85612dbeaf59d0f240dff450e1e059322b99e6228f5292f14b0f2168ee4` | Stream state |
| `common/uacplan.h` | 349 | `04dc917db12380389d15d2092db89911eb76b1a43f6903b147bc82da7f7dae1a` | |
| `common/uaccap.h` | 208 | `92a559ae07eb728067d788123b6ce07c15e6a7ca2ece96fe334858baf8d4d016` | |
| `common/uacusb.h` | 182 | `1d29778620e11330753c0457b27fccf982ec8c5eea29f1551bc72188d7fed742` | |
| `common/uacdesc.h` | 143 | `0158d4e256af8a87087eb87b8f0a8975ef9891e4fd42c8885069efce6e484585` | |
| `common/uacvol.h` | 139 | `9b9e0866080e0171cefd9804fec069e1ddad573a6b78bb7a8d93e91c106746c7` | |
| `common/uaclevel.h` | 128 | `e665e4547a30cad1640a1420c75e1d36004055ffc0183a4a791684924187c27d` | |
| `common/uacgate.h` | 124 | `a305992a4e571b4290022dbbf50a4174f1d05d0089f8cd7605eec8e59beaa2dd` | |
| `common/uacconv.h` | 93 | `8ea51d255cf0dc5e0088b0049c3ce912e78963e2486739a177f0450980d12931` | |
| `common/uacwatch.h` | 93 | `390807398fee62d80f7bbfdd4ce0e45c774784ec39b0914807bcd5f07d7199be` | The feedback watch's deadline |
| `common/uactopo.h` | 80 | `1836cb7ac8f4657a320aa7d7d1b40c280c86708e0d84ea8df4cd10a1d8c08c76` | |
| `common/uacctl.h` | 76 | `c1acd02ef8db20a8b6f39276c7bb0d71a4f9becc8b4fedf81227b0cdb388225c` | |
| `common/uacrate.h` | 71 | `aebca12403d6857a9981685b3d9e902c376192cb0bdc9d1ada25c72db1a21e4d` | |
| `common/punknown.h` | 5 | `4556fcfad2137649cdb56a03680ac474ebd85cb1c225227169471cb2ea6106f9` | `IUnknown` for the x86 build |
| `uac1/uac1desc.c` | 614 | `13f6f46c302ea0c9cfac1bbec7670e66dba1fc2575a1a7dc6c2d82d98f6a5444` | The UAC 1.0 parser |
| `uac1/uac1desc.h` | 119 | `6b2b5f4fa342befc51711648ce47c9c71930004079e10789f42436f4762d5f5b` | |
| `uac1/uac1model.c` | 113 | `9884caf3bf521cd7315f91669e82816aaaf99d527fe5cb5cf096b7ac245a9bd7` | The parse as the shared model |
| `uac1/uacfmt.c` | 75 | `59c2ada1667d4a256fcab7956636c7c28d9e814435beb96985ae9720a769eb8f` | Formats |
| `uac1/uacfmt.h` | 69 | `9672d58aba76f4af3eaead2d2a2c2ee21aee5da62528acb65f5e2d716cd84d07` | |
| `uac1/uac1wdm.rc` | 30 | `76a287ad32927ba7e6cae5e29ee86620bf5bafd9cb69085f075c661a053eec19` | Version resource, `uac1` 0.1.2.0 |
| `uac1/uac1wdm.inf` | 114 | `e6c9af8ac9a87c47084c7394021518a905f1b04522a0c0b767aece70da648d75` | The INF: undecorated `[Models]` by class, empty `NTx86` and `NTamd64` sections |
| `uac1/uac1test.c` | 777 | `ba0ab08e7e0f783d700fd013b352d1d20402cd3bfbf8ced3c930fd6531e9fcfe` | The host test of the parser and the model |
| `uac1/test.cmd` | 51 | `9f3577c7e3706d873e124ded98c920a741f200fe2eed6a89108c35f9add93405` | Builds and runs the host tests |
| `uac1/build.cmd` | 168 | `983c252c76dffeb1ce3cc0a99434072786e2c3974dba2bd2d3f90edd9187cec8` | The driver's build, read for its inputs and flags |

In all, 11,675 lines of C, C++ and headers (8,469 of the shared `.c` and `.cpp` files, 2,216 of the shared headers, 990 of `uac1`'s own), with the resource script and the INF. Record 0003, section 2.1, counts `uac1` at 11,670 lines over a slightly different set ("the same common files with `UAC_V1` defined, `uacconv.c`, and `src/audio/uac1`"). The shared folder has files `uac1` does not build: `uacalt.c`, `uacalt.h`, `uacroute.c`, `uacroute.h` (built by `uac2`'s tests only, record 0003, section 2.1); they do not come with `uac1`.

Not taken: `uac1/chkimp.ps1`, `record.ps1`, `imports-wdmx86.txt` (made again here by this repository's own tools, as record 0003, section 3.1, has it for import lists); the three captured descriptor files of `uac1/testdata` (section 5.6); `uac2`'s `leveltest.c` and `captest.c`, which `uac1/test.cmd` also builds, and which come with `uac2` when task 7.5 brings it; every built file under usb-wdm-free's `free/`, which never comes (record 0003, section 3).

At release 0.1.10 (`37dc581`, `uac1` 0.1.1.0, the release from which xHCI98 copies `uac1` only), the same two folders and the same build list but for `uaclevel.c` and `uaccap.c`, which `uac1/build.cmd` links from 0.1.12 on. This record takes `8f8ad83`, the commit this repository reads usb-wdm-free at.

### 5.3 Provenance and licence notices

Stated as the files and documents say it; nothing is concluded from it.

- Every file of section 5.2 but `punknown.h` carries `SPDX-License-Identifier: GPL-2.0-or-later` and `Copyright (C) 2026 Yeo Kheng Meng` in its head; `punknown.h` carries the same SPDX line and no copyright line. usb-wdm-free's `README.md` states GPL-2.0-or-later for its code; its `LICENSE` is the text of the GNU General Public License, version 2; this repository's statement is GPL-2.0-or-later (maintainers: "GPL-2.0-or-later + CC BY 4.0"; question 1).
- None of the files is a row of usb-wdm-free's `NOTICE.md`: its audio rows are `uac2/uacmix.c` and `uacmix.h` (built into `uac2`'s tests only) and `usbmidi/umroland.c` and `umroland.h` (waiting, question 23). Three files name Linux's `sound/usb/mixer.c` in a comment as the source of a behaviour (`uaclevel.c` lines 43-44, `uacvol.c` lines 234-235, `uacwdm.cpp` lines 518-519), and `uacplan.h` line 113 names the boards Linux's `sound/usb` lists: behaviours and facts, cited, with no code of Linux named as copied. The arrival reads each of those places again.
- GPL-2.0-only or GPL-2.0-or-later: usb-wdm-free's `docs/design/uac2.md` 26.2 says that the earlier, unmerged `uac1` of its branch `uac1-prior` carried GPL-2.0-only SPDX lines, that they "predate the relicensing", and that its files taken over "get this repository's line, the copyright holder being the same". At `8f8ad83` every file of section 5.2 carries GPL-2.0-or-later; no file states GPL-2.0-only. The `uac1-prior` files are not a source here.
- By record 0003, section 3.1, `audio/common` and `audio/uac1` are among the files that come ("the file names the maintainer's copyright or states GPL-2.0-or-later in its header"). Each arriving file keeps its notices; `docs/legal-provenance.md` gains a row per file when it arrives, as for the INF-only packages.

### 5.4 Where the files go, how they arrive, and their names

**Where (question 231 for the driver, question 232 for the shared files).** `uac1` comes, as source, into the test set, for Windows 98 SE only, as usb-wdm-free scopes it ("Scope: Windows 98 SE only", `uac2.md` 26.10; `STAGE.TXT`'s `COPY` line names `W98SE` alone): not on 98 first edition (never read there), ME (whose `usbaudio.sys` usb-wdm-free keeps; its `uac2.md` 26.10), or 2000 and later (its INF's decorated sections are empty, and 2000, which reads the undecorated section, is not a system it is for). Its own files into `src/test/audio/uac1`, the shared files it builds into `src/test/audio/common`, mirroring usb-wdm-free's `src/audio/uac1` and `src/audio/common`, so that the build's two include paths stay what they are. The shared files stay with `uac1` in the test set until the change that brings `uac2` (task 7.5) moves them into the class set's audio folder, with `uac1`'s build following them; until then they exist once, here, so no second copy of them is kept.

**How (question 233).** As question 16 recommends for a parent's files: the files of section 5.2 arrive unadapted in `candidate/usb-wdm-free/audio` (`common/` and `uac1/` beneath it), their line endings the only change, with a manifest naming each by its usb-wdm-free path, commit and SHA-256; then a range map, `scripts/arrival-test-uac1`, places every line once in `src/test/audio`, each edit pinned with its reason, and its arrival check compares the result with the candidate, as the UAS and CD and DVD arrivals do. The edits are limited to:

- names (approved by the maintainers; below);
- the INF's provider, device name and disk name, and its `DriverVer` a fixed placeholder, as the INF-only packages arrived (`docs/legal-provenance.md`, their rows);
- head comments: dates and the names of usb-wdm-free's documents and records left out or rewritten, as for the INF-only packages; the notices kept;
- the build stamp the driver reports (`Uac2Build`, which holds `uac1`'s build number) under the setting's new name.

No behaviour changes in the arrival. A change of behaviour is a later recorded change.

**Names (questions 233 and 1333, approved by the maintainers).** Source file names stay as they arrive: the driver is taken whole and leaves whole (section 1), and its files keep the names its shared core will carry into the class set. Output files: `rdcuuac1.sys` and `rdcuuac1.inf`, each checked against rdc-usb-windows's `docs/names-to-avoid.md` when chosen (task 0.7; the file names no `rdcuua` or `uac` name today). Settings: `uac1` reads the shared core's values under `uac2`'s names in its driver key, written by its INF (`Uac2QueueMs`, `Uac2Realtime`, `Uac2VolAboveZero`, `Uac2Level`) and writes four diagnostics (`Uac2M0Stage`, `Uac2M0Parse`, `Uac2UsbStats`, `Uac2Build`) (`uac2.md` 26.11): `RdcUsbAudioQueueMs`, `RdcUsbAudioRealtime`, `RdcUsbAudioVolAboveZero`, `RdcUsbAudioLevel`, `RdcUsbAudioM0Stage`, `RdcUsbAudioM0Parse`, `RdcUsbAudioUsbStats` and `RdcUsbAudioBuild`, each documented in `docs/using/` when it arrives (`AGENTS.md`). The Device Manager name is section 4's.

### 5.5 How it builds

**Question 234, (a).** With the toolchain it is built with at its source, which is one of this repository's (`AGENTS.md`, "Coding style": "Each part keeps its source project's toolchain"; MSVC 6.0 with the Windows 2000 DDK): `uac1/build.cmd`'s `wdmx86` profile, x86 only, `UAC_V1` defined, the free build's flags as it gives them (`CFREE`, `/RELEASE`), linked against the DDK's `wdm.lib` and `portcls.lib`, the C++ file compiled as it stands (question 24), by a script here, `scripts/build-test.ps1`, that finds the kits as `scripts/build.ps1` does and writes its outputs under `out\`. No amd64 build, no Open Watcom build (it is a PortCls driver, built on no other host), no build against the class-driver contract. The image's imports are listed here and checked against Windows 98 first edition and Second Edition by the check of tasks 0.4 and 0.10; a gap against first edition is recorded and not fixed, since the driver is not for that system (section 5.4), unless the maintainers ask for 98 first edition. rdc-usb-windows's packaging takes the image and its INF from this build at its pin (its record 0012, sections 11.2 and 11.4).

### 5.6 Host tests and their data

`uac1test.c` tests the parser and the model against three captured configuration descriptor sets (`brio100.bin`, `logi0a64.bin`, `play2.bin` under `uac1/testdata`) and its own built-in layouts (QEMU's, an asynchronous headset, a MIDI-only function, a mixed UAC 1.0 and 2.0 configuration, the unsupported layouts, hostile variants; `uac2.md` 26.11); `test.cmd` builds it with MSVC 6.0 against the shared files and runs it with the three files as arguments. The three captures are among the files that wait (record 0003, section 3.1: "captured device data" not covered by usb-wdm-free's documentation licence; test data "brought only when a test needs it and the maintainers have looked at it").

**Question 235, (a).** `uac1test.c` arrives with the driver as `tests/host/rdcuuac1t.c` (a proposed name), and its script reads the three captures from a usb-wdm-free checkout at `8f8ad83` named by an argument or an environment variable, holds each to its blob's SHA-256 before use, and fails if one is missing or differs; nothing of them is tracked here. The built-in layouts run without the checkout. When the maintainers have looked at the three files, bringing them is their decision and a change of its own. Altered copies of the test, each failing, as this repository's host tests have.

### 5.7 Known issues, as usb-wdm-free records them

From usb-wdm-free's `README.md` ("Known issues", "`uac1` is for testing in a virtual machine"), `docs/status.md` (its `uac1` row and notes) and `docs/design/uac2.md` 26.10 to 26.12, for `uac1` 0.1.2.0 on Windows 98 SE; none read here. The test set's readme and `docs/issues/` take them when the driver arrives, each as read there and then as read here.

1. **The first plug of a boot may freeze 98 SE** (its gate G2: 4 of 10 under 98 SE's own USB 1.1 driver), with Windows' own `usbaudio.sys` alike.
2. **Unplugging while it plays can stop Windows** (its gate G1: the real Logi USB Headset `046D:0A64` froze Windows at 2 of 5 unplugs while playing; `uac2` the same), with Windows' own driver too.
3. **A recording can stay stuck after an unplug**, the recording program not responding until a restart, with `uac2` and Windows' own driver too.
4. **Layouts it does not run:** "MaxPacketsOnly recording from an asynchronous device, or in 8-bit, A-law or mu-law"; such a device loads with no sound device, no hang (its `README.md`). A function with no alternate it runs, and a MIDI-only function, starts as a null function (`uac2.md` 26.10 and 26.11).
5. **When feedback stops on an asynchronous sink,** the stream ends at the feedback watch's deadline (`uacwatch.h`), as for UAC 2.0 (`uac2.md` 26.10, U4).
6. **The first WDM sound device on 98 SE** makes Windows set up its own audio components once and may ask for the Windows 98 Second Edition CD. The INF writes the device loader and uses the inbox KS and WDM audio registrations through AlsoInstall (record 0066).
7. **Readings it holds:** under xHCI98, the real Sound Blaster Play! 2 (`041E:323D`) on a real PC, and the real Logi headset and simulated devices in QEMU; under NUSB's EHCI in QEMU install, list and mixer only; "Under an EHCI stack ... not yet run on a real PC" (its `docs/status.md`). Under rdc-usb-windows's drivers: nothing yet. The device's speed comes from the bus's `USB_BUS_INTERFACE_USBDI_V1` where the bus driver answers it, else from the descriptors (`uac2.md` 26.11); whether rdc-usb-windows's drivers answer it is to be read with the driver.
8. **QEMU's `usb-audio` and its devices' settings:** usb-wdm-free's readings of the real Play! 2 passed through QEMU needed `usb-host`'s `isobsize=1` (its `docs/status.md`, `uac1` table); that setting, on a high-speed device, is the one under which the host itself stopped, so record 0017, section 5.1, and its rules are read first; the readings here name the QEMU settings they used.

### 5.8 How it relates to Phase 7's audio driver

**Question 236, (a).** `uac1` in the test set is a test vehicle, not the audio driver of this project, and changes no decision on audio:

- The audio core stays WINUSB 1.4-pre's `usbaudio.c` with WINUSB's engine and synthesizer (question 9; record 0014, section 8), and the WDM binary's base stays usb-wdm-free's `uac2`, `uac1` and `usbmidi`, merged with that core later (question 22; task 7.5). The shared files that arrive with `uac1` are part of that base; they move into the class set's audio folder when `uac2` comes (section 5.4), and the merge with `usbaudio.c` treats them as task 7.5 says.
- The class set's WDM audio driver, when it exists, is the driver this project offers for USB audio functions where it applies, and goes the installer's three ways as every class driver does.
- `uac1` leaves the test set by a recorded change when the class set's audio driver has played QEMU's `usb-audio` on Windows 98 SE under rdc-usb-windows's driver, recorded there, which is the reading `uac1` serves; or when the maintainers say so.
- WINUSB 1.4-pre's `uaudio.c` is not carried (question 218); nothing of `uac1` touches the arrival plan of task 7.1.

## 6. What changes, what stays, and how it will be tested

Nothing changes with this record but documents: this record, `docs/design/README.md`, `AGENTS.md`'s table of sets, and the roadmap (task 0.12, task 7.5's note, questions 227 to 236); in rdc-usb-windows, its record 0012's section 11.10 and its question 593.

What it plans, each a change of its own: `src/test/README.md` with `uac1`'s row; the candidate, the range map and its arrival check (question 233); `scripts/build-test.ps1` and the import list (question 234); the host test (question 235); the rows of `docs/legal-provenance.md`; the readme and the known issues (section 5.7); rdc-usb-windows's packaging row and its installer's handling (its record 0012, section 11.10).

How it will be tested: the arrival check of the range map against the candidate, and the candidate against usb-wdm-free's blobs by SHA-256; the build, with the import check against 98 first edition and Second Edition; the host test with MSVC 6.0, its altered copies failing; then, on Windows 98 SE in QEMU, under rdc-usb-windows's xHCI driver with QEMU's `usb-audio`: the install by hand from the copied folder, playback and recording, volume and mute, and the return to Windows' own driver, each a reading on an emulator, recorded in `docs/testing/`. On rdc-usb-windows's side: the packaging's checks of its section 11.4 with the test set's row, and the installer's run on 98 SE, ME and 2000 showing the set copied on 98 SE only, staged nowhere, no box shown and its switch refused (its record 0012, section 11.10).

## 7. Questions

Each is also a numbered question of `docs/roadmap.md`, "Open questions", where its decision is recorded.

- **227. A set for drivers used to test.** (a) A fourth set, `src/test`, beside basic, class and manufacturer; (b) a `test` folder inside each set; (c) no set: such a driver kept in its kind's set and marked "copied only" in a list the installer reads. **Recommended: (a)**.
- **228. What belongs to the test set.** (a) A driver whose purpose is a reading no other driver allows, by a recorded decision naming that reading and when it leaves; taken whole, built from by no other set, held to the repository's other rules; never the driver offered for its kind; (b) any driver not yet read on hardware; (c) any driver the maintainers name, with no rule. **Recommended: (a)**.
- **229. What this repository asks of the installer for the test set.** (a) Always copied where a member applies, left out elsewhere; never staged, never bound; no box and no switch, a switch naming it refused; in a folder apart from the family folders; updated and removed with the rest; (b) copied only when a switch asks; (c) offered unticked, as the manufacturer set. **Recommended: (a)**.
- **230. How the test set is labelled.** (a) The decided provider and suffix kept, the device's name carrying a word for testing before the suffix; a folder named `TEST` with a readme per member; a line per member on the installer's page and in its log; every string a draft for the maintainers; (b) the names as the class set's, only the folder saying it; (c) a different suffix. **Recommended: (a)**.
- **231. `uac1` as the first member.** (a) usb-wdm-free's `uac1` at `8f8ad83`, as source, into the test set, for Windows 98 SE only; (b) its built image from usb-wdm-free's `free/` carried as it is; (c) not carried, testers installing usb-wdm-free themselves. **Recommended: (a)**.
- **232. Where the shared files `uac1` builds go.** (a) With it in the test set, `src/test/audio/common`, moved into the class set's audio folder by the change that brings `uac2`; (b) into the class set's audio folder now, `uac1`'s own files alone in the test set; (c) a copy in each. **Recommended: (a)**.
- **233. How `uac1` arrives and what it is called.** (a) A candidate, `candidate/usb-wdm-free/audio`, then a range map into `src/test/audio`, the edits limited to names, the INF's provider and strings, head comments and the build stamp's setting name; source file names kept; output `rdcuuac1.sys` and `rdcuuac1.inf`, settings `RdcUsbAudio...`, all names proposed; (b) straight into `src/test/audio`, whole, as the INF-only packages; (c) as (a) with the source files renamed `rdcu...`. **Recommended: (a)**.
- **234. How `uac1` builds.** (a) MSVC 6.0 with the Windows 2000 DDK, x86 only, as at its source, by `scripts/build-test.ps1`; its imports listed and checked against 98 first edition and Second Edition, a first-edition gap recorded, not fixed; (b) also amd64; (c) with the Windows 98 DDK. **Recommended: (a)**.
- **235. `uac1`'s host test and its three captures.** (a) The test arrives; the captures read from a usb-wdm-free checkout at `8f8ad83`, each held to its SHA-256, nothing tracked, until the maintainers have looked at them; (b) the captures brought now; (c) no host test. **Recommended: (a)**.
- **236. `uac1` and Phase 7.** (a) A test vehicle only: questions 9 and 22 and task 7.5 unchanged; it leaves the test set when the class set's audio driver has played QEMU's `usb-audio` on 98 SE under rdc-usb-windows's driver, or when the maintainers say; (b) kept for good; (c) made the class set's UAC 1.0 driver on 98 SE. **Recommended: (a)**.

## How its counts were taken

usb-wdm-free at `8f8ad83`: the files of section 5.2 are those named by the `cl`, `rc` and `link` lines of `src/audio/uac1/build.cmd` and by its `test.cmd`, with every header reached by `#include "..."` from them; lines by `git show 8f8ad83:src/audio/<path> | wc -l`, SHA-256 by `git show 8f8ad83:src/audio/<path> | sha256sum` (the blob, before any line-ending change of a checkout); the notices by the first lines of each file. Release 0.1.10's list by `git ls-tree --name-only 37dc581 src/audio/ src/audio/uac1/` and its `build.cmd` by `git show 37dc581:src/audio/uac1/build.cmd`. Line numbers are those files' at that commit.

## 8. As it arrived

The change that brought `uac1` in (roadmap task 0.12) followed sections 5.2 to 5.6. What it did beyond them, or where they had not said (roadmap questions 250 to 254, decided under the maintainers' standing instruction):

- **The candidate** differs from usb-wdm-free's files by 17 dated lines as well as by line endings (question 250): `AGENTS.md`'s rule on dates holds for candidate files, and the UAS candidate's comments were rewritten the same way. One is the INF's `DriverVer`.
- **Comments below the head comments** keep their references to usb-wdm-free's `docs/design/uac2.md` by section, as section 5.4 limits the edits to head comments; `src/test/README.md` says whose document it is. The INF's comments, which go to the user, lost them.
- **The settings** are more than section 5.4's eight: every name of the shared core that begins `Uac2` is `RdcUsbAudio` and the rest (question 252), 20 in all (a pair's numbered forms counted with their names). Nine of them are counted strings whose lengths in bytes are written beside them, and two arrays hold a name; each was enlarged by an edit with its reason, and `scripts/build-test.ps1` checks the nine.
- **The name Windows shows for a stream** is the device's product string and a mark, `UAC_NAME_MARK`, which section 5.4 did not name: " (wdm-free)" became " test (RDC)" (question 251).
- **The host test** runs its built-in layouts with no argument (section 5.6), by an edit of its `main`.
- **The import lists** of Windows 98 first edition and Second Edition (`scripts/imports`) did not exist; they were made for the modules the driver imports from, from rdc-usb-windows's gap analysis and, for the first edition's `portcls.sys`, its export table read here (question 253). Section 5.5 expected a first-edition gap: there is none by name.
- **The versions** (question 254): `DriverVer` and the version resource keep the source's 0.1.2.0.

How `uac1` reads the sync type (section 5.1 asked): `uac1desc.c`, `Finish`, takes the two-bit field of `bmAttributes` (`(Attributes >> 2) & 3`), requires a feedback endpoint of an asynchronous OUT endpoint alone, and leaves an alternate out when a lone data endpoint names a synch address. QEMU's layout (`bmAttributes` 0x0D, `bSynchAddress` 0: synchronous, no feedback) is among the host test's, and the model it gives has no feedback endpoint. How it plays is a reading still to be made (section 6).
