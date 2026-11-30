# 0014 - WINUSB read again: WINUSB 1.4-pre against what this repository has, the audio and video bases reopened, and what arrives from it

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The Decided section records the maintainers' reopened choice of the video base in roadmap question 10. It records the maintainers' answers to roadmap questions 4, 9 and 10 reopened, 214 and 215, and four questions decided under the maintainers' standing instruction (210 to 213), each the recommended option, recorded as delegated, not as the maintainers' pick. The HID changes it names are designed in record 0005, section 10.9, and made by their own changes (questions 220 to 226); the storage change S7 in record 0009, section 5.6 (question 217). Its plan for the audio and video arrivals (section 8; questions 216, 218 and 219, decided under the standing instruction) is a plan only: no code, no candidate and no change of a core comes with it.**

## Decided

The maintainers' answers this record carries, each quoted as given:

- **The audio base, question 9, reopened.** The option put was "usbaudio.c 1.4 as core: USBNT-lineage usbaudio.c as the class core, WINUSB's engine and synthesizer under it". The maintainers' answer: (maintainers: "usbaudio.c 1.4 as core (Recommended)"). The source file is WINUSB 1.4-pre's `src/nt/src/usbaudio.c` (5,016 lines), which reaches its host through the `Os*` seam (section 3). **Changed since for audio** (question 350; record 0017, section 4): (maintainers: "One core from the start (Recommended)"), the audio core is one from the start, usb-wdm-free's pure files its base, this source's own parts added, UAC3 marked untested. So this answer no longer gives the core's base; the engine and the synthesizer stand.
- **The video base, question 10, reopened.** The option put was "usbvideo.c 1.4 as the base, with uvc.c's 48/34/26-byte probe retry and GET_DEF defaults carried in". The maintainers' answer: (maintainers: "usbvideo.c 1.4 (Recommended)"). It replaces record 0003, section 4.9, steps 1 to 4 (section 4).
- **Code from WINUSB 1.4-pre, which has no commit** (question 214). The maintainers' answer: (maintainers: "Just get the code from there, no need to cite or commit."). Code arrives from WINUSB 1.4-pre as it stands; records name it "WINUSB 1.4-pre"; a file's SHA-256 is kept wherever the arrival tooling needs it for its checks; no commit is required (section 1).
- **WINUSB's licence** (question 215). The maintainers' statement: (maintainers: "WINUSB license is actually GPL 2.0 or later"). Asked whether that statement also covers WINUSB 1.4 (its NT line, as it stood at 1.3) and WINUSB 1.4-pre's `src/nt`, though WINUSB 1.4's `README.md` says GPL-3.0, the maintainers chose (maintainers: "Yes, USBNT too (Recommended)"). Both are recorded in `docs/legal-provenance.md` beside the licence texts as read (section 2).
- **Where WINUSB 1.4's and WINUSB's NT upper sides go** (question 4, record 0001, question 2). The maintainers' answer: (maintainers: "Class repo (Recommended)"). As relayed with it: the NT upper sides of storage, keyboard and pointer for Windows NT 3.1 to 4.0 know a device kind, so they belong in this repository's NT upper sides (roadmap tasks 5.2 and 6.4), built against the class cores, and rdc-winwdm's `WDMHOST.SYS` hosts them; rdc-usb-windows's own NT host retires to rdc-winwdm (section 9).
- **The standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): questions 210 to 213, 216 to 219 and 220 to 226 are decided by it, each recorded as delegated.

What stands and is not changed: usb-wdm-free's `uac2`, `uac1` and `usbmidi` stay the base of the WDM binary for audio, and its `uvc98` for video (question 22, decided: "Yes, two bases for now"); the stand-ins for kernel streaming, the audio port layers and the stream class stay later, not scheduled (maintainers: "Stand-ins later, in the class drivers repository"); the General MIDI synthesizer comes with the sound work (maintainers: "Carried, with the sound work"); the author's grant (maintainers: "The author's permission, recorded"; "Proceed now") stays as an additional basis beside the licence statements of question 215.

## What this record is

A reading of WINUSB 1.4-pre against what this repository has, as `AGENTS.md`, "The parent projects", asks ("read again after their next update"), and the record of what follows from it: how WINUSB 1.4-pre is a source (section 1); its licence statements (section 2); the audio and video bases as the maintainers have now answered them, and how they relate to usb-wdm-free's bases (sections 3 and 4); the questions decided under the standing instruction for its Linux-derived content, serial, vendor cameras and WINAUDIO (section 5); where its HID and storage changes are designed (sections 6 and 7); the plan of the audio and video arrivals (section 8); the NT upper sides (section 9). The roadmap's questions 9, 10, 22 and 4 and its Phases 5, 7 and 8 are brought into line with it.

It is not the arrival of any audio or video file, a change of the contract, or a reading on a device.

### What was read

WINUSB 1.4-pre as it stands: a folder, not a git repository, with no commit (question 214). Its `src/nt` tree is WINUSB 1.4 carried on under the WINUSB name: its `src/nt/CHANGELOG.md` opens "History of the Windows NT part of WINUSB from the time it was a separate package with version numbers of its own (1.0 to 1.4)". The files read, by SHA-256 (`sha256sum`) and line count (`wc -l`):

| File | Lines | SHA-256 | Read for |
|---|---|---|---|
| `LICENSE` | 674 | `3972dc9744f6499f0f9b2dbf76696f2ae7ad8af9b23dde66d6af86c9dfb36986` | Section 2 |
| `src/nt/src/usbaudio.c` | 5,016 | `8602cc4890096b1f8198ad589657dd03fa4b0c186adab2a9a615e0f440e1aab0` | Sections 3, 8 |
| `src/nt/src/usbaudio.h` | 41 | `e86b6dfd977d63609b94e9765044a69c2c64189d9efa112439b566b137db4292` | Sections 3, 8 |
| `src/nt/src/winusbaud.h` | 168 | `c8ddab5580e440c3d09858307b63b1c55ae613c9e8ce512c57772e256e69aa7a` | Sections 3, 8 |
| `src/nt/src/usbvideo.c` | 1,326 | `c719df0d36da91bb19b897cf25e6a44f00764871d87d2808a58fc483cd26af78` | Sections 4, 8 |
| `src/nt/src/usbvideo.h` | 24 | `77dbc112492a001acfd0020e27f1590a2745a1b13150fdcf1075a8b53bded7b0` | Section 8 |
| `src/nt/src/genids_table.h` | 402 | `43932ae3fd1527ae7e3284fd9c769662589db91e5d47261922b7111c37fe9fe2` | Section 5 |
| `src/core/uvc.c` | 588 | `620ff88afe03b44034c4977f587ffacc160280fab6f85bae2dceea18946c4731` | Section 4 |
| `src/core/uaudio.c` | 4,114 | `79c6d221237d84b8b2f648a1ea66a021fba8930ef60f23a54d70ad18a9ee8a9c` | Section 3 |
| `src/core/aeng.c` | 1,723 | `dfbe87913d521f920bdd16063275f7e5ca937541745db129770865ad487d7297` | Sections 3, 5 |
| `src/core/synth.c` | 715 | `0a1f4ea75a305e0cd093067e7145b969429ff8aa84da38ae767e17baff2197ff` | Section 3 |
| `src/core/synthtab.h` | 172 | `37a61d7d4d68d7d6653a9b87fb5b257a905133f8f26b6e4c251b2976f1fb5660` | Section 8 |
| `src/core/srctab.h` | 270 | `cdb41c7aa09c5e457685f52243f780b551fe741db60913503ea9f806c96af0c9` | Section 8 |
| `src/core/audio.h` | 168 | `f40afafd1973d17e2d8ec834ffd477d42d97e06e8f163e758272489470d089b6` | Section 8 |
| `src/core/uaquirk.h` (the same bytes as `src/nt/src/uaquirk.h`) | 1,286 | `71abb773e1a617914a4ac23ab67756ff82df1161f036d2d5b1efb8b1c2255208` | Section 5 |
| `src/core/uavnd.h` (the same bytes as `src/nt/src/uavnd.h`) | 1,438 | `bd9c1f053b82e3725f0b656532699d78e42f4e6ce61eff0b093dacf312200756` | Section 5 |
| `src/core/serchip.h` | 673 | `dd2a959015072f778a1ef16c749c1beb8105336b70cc0b146d6576ead464bfcf` | Sections 2, 5 |
| `src/nt/src/serchip.h` | 673 | `df3d43869eb1966a9e25557eb384bb968bf3a56f94c841bd4c551c46df3ed518` | Sections 2, 5 |
| `src/core/userial.c` | 548 | `84fb25209e521af43dbf9c7acc53062b77df329f33b1dbf00149b8ee7b05656b` | Section 2 |
| `src/nt/src/ntserial.c` | 1,280 | `1dc2f18c8d7aac0d7b367b93150201b9151067a9fad7e34208d4d56d536e639a` | Sections 2, 5 |
| `src/nt/src/usbcls.c` | 31 | `99cfd74c224cb0b3d20eaa54a92acffab4081c0128b031893dbf6f2dd1b25228` | Section 2 |
| `src/vxd/ser9x.c` | 702 | `51ea22e5f385fc12067edaf3b6dae151675dd876f715766d69284ce3ad6f3b06` | Sections 2, 5 |
| `src/vxd/winucom.asm` | 63 | `a7c44a883f059f7ddf39981d0650d5fc5a79521c66ead40f8982171b4133b476` | Section 2 |
| `src/core/msc.c` | 563 | `9c48b78d418fc5331054ffc476580d8ff703f41c56ff595791271fce3c507714` | Section 7 |
| `src/core/ptp.c`, `src/nt/src/usbhid.c`, `src/nt/src/hidparse.c`, `src/nt/test/host/tptp.c`, `thiddigi.c` | | Record 0005, section 10.9 | Section 6 |

Compared with: WINUSB 1.2 at commit `931b07fed072d1234be0c9c70c0760d43a746722` and WINUSB 1.4 (its NT line, as it stood at 1.3) at commit `bf571d257a2d3527edfa154f171f9290072ec799`, rdc-usb-core's mirrors `external/WINUSB` and `external/USBNT`, by `git show <commit>:<path>` and a line comparison with carriage returns removed; this repository at `0dc333d`.

## 1. WINUSB 1.4-pre as a source

- **How it is named.** "WINUSB 1.4-pre", with no path of the machine it was read on, no commit and no date (`AGENTS.md`, "Commits and tracked text"). A file is identified by its path in that tree and its SHA-256; a line range is read from that file as it stands.
- **How its code arrives** (maintainers: "Just get the code from there, no need to cite or commit."). As it stands, by this repository's methods: a range map, a candidate with its manifest, or the text of a range map's edit. Where the arrival tooling compares against a source, the file's SHA-256 is the pin in place of a commit and blob (question 216, section 8.1). A row of `docs/legal-provenance.md` names the file and its SHA-256.
- **What it does to the "read again" rule.** WINUSB 1.2 and WINUSB 1.4 (its NT line, as it stood at 1.3) stay the commits the earlier records read and cite; a record that takes something from WINUSB 1.4-pre says so, with the file and its SHA-256. The arrived HID files keep their range maps at WINUSB 1.2's and WINUSB 1.4's commits, and each change from WINUSB 1.4-pre is an edit of the map whose reason names the 1.4-pre file and lines (record 0005, section 10.9).
- **What differs from 1.2 and 1.3 in the files this repository has taken from** (a line comparison, carriage returns removed): `src/core/ptp.c` (615 to 646 lines) and the NT tree's `usbhid.c` (1,011 to 1,225) and `hidparse.c` (639 to 697), record 0005, section 10.9; `src/core/msc.c` (560 to 563) in `msc_flush` alone, section 7; `src/core/hid.c` and `src/core/cdrom.c` are unchanged from 1.2's in what this repository took (`hid.c` 622 lines both, no difference; `cdrom.c` not read again here, its arrived part rests on 1.2's commit).

## 2. The licence statements

WINUSB 1.4-pre's `LICENSE` is the text of the GNU General Public License, version 3 (674 lines; its title "GNU GENERAL PUBLIC LICENSE", its version 3); its `MANUAL-NT.md`, "License", says "GPL-3.0, see [LICENSE](LICENSE).". The maintainers' statements (question 215) are recorded beside those texts in `docs/legal-provenance.md`, not in place of them, with nothing concluded from either:

- (maintainers: "WINUSB license is actually GPL 2.0 or later");
- (maintainers: "Yes, USBNT too (Recommended)"): the same statement for WINUSB 1.4 (its NT line, as it stood at 1.3) and for WINUSB 1.4-pre's `src/nt`.

Seven files that the records here read carry a notice "GPL-2.0-only" of their own: `src/core/serchip.h`, `src/core/userial.c`, `src/nt/src/serchip.h`, `src/nt/src/ntserial.c`, `src/nt/src/usbcls.c`, `src/vxd/ser9x.c` and `src/vxd/winucom.asm` (each "Copyright (C) 2026 ages2001. GPL-2.0-only." in its head comment). A file that arrives keeps its own notices (`AGENTS.md`). A search of the tree for the string finds it in further files no record here reads (`src/nt/split`: `mksplit.py`, `mp.c`, `portx.c`, `wuabsent.c`, `wumod.c`, `wusplit.h`; `src/tests/qemu`: `drvchk.c`, `drvlist.c`, `drvwatch.c`, `sertest.c`, `sertestw.c`, `tptest.c`, `tptestw.c`, `uatestw.c`, `wwchk.c`); they are listed in the provenance record as facts.

## 3. Audio: usbaudio.c 1.4 as the core

**Changed since for audio** (question 350; record 0017, section 4): (maintainers: "One core from the start (Recommended)"), the audio core is one from the start, usb-wdm-free's pure files its base, this source's own parts added, UAC3 marked untested. What follows is kept as it was read; where it speaks of the base, of two bases or of a later merge it is replaced by that record. It describes the source, its engine and its synthesizer, which stand.

**What the answer takes.** WINUSB 1.4-pre's `src/nt/src/usbaudio.c` is the audio core's base: USB Audio 1.0, 2.0 and 3.0 with the BADD profiles, the vendor devices of the Linux ALSA quirk table, and USB MIDI in and out (its head comment, lines 1-22). It reaches the device through WINUSB 1.4's device layer (`UsbControl` 17 calls, `UsbSetInterface` 22, `UsbOpenPipe` 11, `UsbSubmit` 3, `UsbTransfer` 7, by a count of the calls in the file) and its host through the `Os*` seam (`OsLock` 44, `OsUnlock` 63, `OsAlloc` 5, `OsFree` 16, `OsGetConfig` 4, `OsSleepMs` 15, `OsTimeMs` 10, `OsWakeWorker` 6, `OsInWorker` 2, `OsReadFile` 1, `OsEvent*` 4, `OsDma*` 2): the seam rdc-usb-core's interim seam is (record 0008, section 1), so it arrives on the same footing as the storage and HID cores. Its upward interface is `usbaudio.h`'s: `UaRegister` with a client (`UA_CLIENT`, `winusbaud.h`), `UaOpen` with stream operations that pull samples for playback and push them for capture (`UA_STREAM_OPS`), `UaStart`, `UaStop`, `UaSetVolume`, `UaSelectInput`, `UaGetStats`, the MIDI calls, and the four device-reset entries (`usbaudio.h` 17-38).

**WINUSB's engine and synthesizer under it.** `src/core/aeng.c` (the engine: streams in shared rings, mixing, sample rate conversion, capture; "Shared by WINAUDIO (HDA, AC'97) and WINUSB (USB Audio)", its line 2) and `src/core/synth.c` (the General MIDI synthesizer, 32 voices of two-operator FM) take their devices through `audio.h`'s `adev_register` (line 105). In WINUSB, `src/core/uaudio.c` registers a USB audio function as such a device. With `usbaudio.c` as the core, the engine and the synthesizer are its client on rdc-usb-dos's hosts: the stream operations of `winusbaud.h` feed the engine's mixing, and the synthesizer renders into it (question 218, section 8.2). `aeng.c`'s split is question 12's, unchanged: by responsibility, the engine's part to this repository.

**How it relates to usb-wdm-free's base (question 22).** Question 22 stands: usb-wdm-free's `uac2`, `uac1` and `usbmidi` are the base of the WDM binary on Windows 98 SE and later, and the two bases are merged into one core later. What changes is the other side of that merge: it was WINUSB's `uaudio.c`; it is now `usbaudio.c` 1.4. The merge keeps its proposed order (record 0003, section 5.1): the descriptor model and the rate and feedback arithmetic first, which `usbaudio.c` follows from Linux's `format.c`, `clock.c`, `endpoint.c` and `implicit.c` by its own words (lines 14-21), as the facts of question 210 allow. Until the merge, a fix that both need is made in both.

## 4. Video: usbvideo.c 1.4 as the base

**What the answer takes.** WINUSB 1.4-pre's `src/nt/src/usbvideo.c` is the video core's base: UVC 1.0, 1.1 and 1.5, the processing unit's controls, uncompressed YUY2, UYVY, NV12, I420 and Y800 and MJPEG, frame-based formats, isochronous alternates chosen by bandwidth or a bulk endpoint, frames put together from the payloads and kept triple-buffered (its head comment, lines 1-15); with the non-UVC cameras of the Linux gspca tables beside them (lines 59-141; question 212 holds those back).

**What is carried in from `uvc.c`** (the answer's own words): WINUSB 1.4-pre's `src/core/uvc.c` builds the probe from the camera's defaults, GET_DEF (request 87h) of the probe control, before setting format, frame and interval (`probe_commit`, lines 361-391, the GET_DEF at 368), and sends SET_CUR of the probe at 48, 34 and 26 bytes in turn until one is taken (`probe_set`, 346-359); `usbvideo.c` starts from GET_CUR (`StartNow`, 879) and sends the one length its `bcdUVC` names (856) with no shorter retry. Both are carried into the core as recorded changes on its arrival.

**What is not carried:** `uvc.c` clears a halt inside a transfer's completion (line 337, `usb_clear_halt` when the status is a stall); record 0002's completion context does not allow it, so a halt is cleared from work context only. `usbvideo.c` calls `UsbClearHalt` nowhere (a search of the file) and retries a failed resubmit from its worker (record 0003, section 4.9, the row "Error recovery").

**The camera features, in place of record 0003, section 4.9, steps 1 to 4.** Those steps took WINUSB 1.4's features into a core started from `uvc.c`. With `usbvideo.c` 1.4 as the base, the frame-interval lists and the larger frame limit (step 1), the error recovery, the device-reset entries and bulk payloads across transfers (step 2), the processing-unit controls with their reapplication (step 3) and the formats with frame-based ones (step 4) are in the base already, at 1.4-pre's state. The steps that follow the arrival instead:

1. From `uvc.c`: GET_DEF as the probe's starting values, and the 48, 34 and 26-byte retry (above).
2. The upward interface of record 0002, section 5, gains the controls the base has (step 3's change of the interface, kept).
3. Step 5 of section 4.9, at the merge with `uvc98`, is unchanged: its stricter descriptor checks, M420, the still bit, its probe fields of UVC 1.1 and 1.5.

**How it relates to usb-wdm-free's base (question 22).** As audio: `uvc98` stays the base of the WDM binary on Windows 98 SE and later, merged later; the other side of the merge is `usbvideo.c` 1.4.

## 5. Questions taken by the recommended option

Each decided under the maintainers' standing instruction, recorded as delegated, not as the maintainers' pick.

- **210. Linux-derived content.** `uaquirk.h` (its head: generated from the Linux ALSA USB audio driver's `quirks-table.h`, `quirks.c`, `implicit.c` and `mixer_maps.c`, at the Linux version it names), `uavnd.h` (the vendor sub-drivers of the same driver: device tables, packet layouts, firmware formats and the stream packers, "as plain C without the platform"), `serchip.h` (the request codes, register values, divisor calculations and device ids of Linux's `cdc-acm.c`, `ftdi_sio.c`, `pl2303.c`, `cp210x.c` and `ch341.c`, with their authors named), `genids_table.h` (393 non-UVC webcam ids from Linux's gspca tables), and the gspca de-framers of `usbvideo.c` (start-of-frame markers "taken from the matching Linux gspca driver", line 76). Taken: **(a)** device tables and constants arrive as facts, with their Linux origin recorded where they are used; function bodies derived from Linux (the stream packers of `uavnd.h`, the de-framers) wait for an exception recorded in `docs/legal-provenance.md` (`AGENTS.md`, "Other open-source stacks"). The other options were (b) every Linux-derived part waits, tables included, and (c) the parts arrive as the files stand.
- **211. Serial.** Taken: **(a)** usb-wdm-free's `usbcom` stays the decided base (question 3; record 0013). WINUSB 1.4-pre's `ntserial.c` is the correspondence model for `rdcusrnt.c`, the NT COM port upper side (record 0013, section 7); `ser9x.c` is evidence for record 0013, section 7.1 (the VCOMM registration from one binary); and a CH340 and CH341 bridge module is written from `serchip.h`'s constants (facts by question 210) in `src/manufacturer/serial/ch34x`, on the serial core's hook. This changes question 174's (a), which left CH34x uncarried, in that one part. The other options were (b) WINUSB 1.4-pre's serial code as a second base, and (c) none of it read.

  The module is written: `src/manufacturer/serial/ch34x/rdcusrcx.c` (`RdcuSrCh34x`), its constants and divisor arithmetic from `serchip.h` lines 372-564 and its status decode from lines 641-656, the id rows at lines 125-132, the file's SHA-256 `dd2a959015072f778a1ef16c749c1beb8105336b70cc0b146d6576ead464bfcf` cited beside them; its vectors are in `tests/host/rdcusrtv.c` and its broken copies in `scripts/test-serial.ps1`.
- **212. Vendor non-UVC cameras.** Taken: **(a)** later, in the manufacturer set (record 0011), after the video core; until then the gspca families and `genids_table.h` do not arrive. The other options were (b) with the video core, and (c) never.
- **213. WINAUDIO's split.** `aeng.c` names itself shared by WINAUDIO and WINUSB (line 2), and `usbaudio.c`'s client on NT is "the WINAUDIO sound driver" (`usbaudio.h` 3). The author's grant as recorded names WINUSB and WINUSB 1.4. Taken: **(a)** ask the author whether the grant covers WINAUDIO's USB audio code; recorded as an open item in `docs/legal-provenance.md`, and nothing of WINAUDIO's own (the parts of `aeng.c` under `WIN_AUDIO`, `sbemu.h`, the HDA and AC'97 devices) arrives until the answer. The other options were (b) the WINAUDIO parts left out without asking, and (c) the grant taken to cover them. **Answered since** (maintainers: "WINUSB's copy is covered (Recommended)", roadmap question 213): the maintainers state that the author's permission covers `aeng.c` as found in WINUSB's tree; the WINAUDIO-only blocks stay out as above, and the open item of asking the author is dropped.

## 6. HID

Designed in record 0005, section 10.9, and made by its own changes: from `core/ptp.c` the single tap's click held 300 ms, a clickpad's bottom sixth not counted as a second finger, `ptp_set_buttons` and `realbtn`, the event when only the buttons change (found already here); from the NT tree's `usbhid.c` and `hidparse.c`, where record 0010 had not brought them, a second digitizer of one interface, both layouts' buttons together, a touch screen's tap, drag and hold, a pen's own buttons, both layouts let go at a reset; the eraser left the right button. Questions 220 to 226.

## 7. Storage: S7, SYNCHRONIZE CACHE failed with NO SENSE

Designed and made in record 0009, section 5.6, with how it squares with record 0004, section 9 (question 217): of WINUSB 1.4-pre's wider tolerance only a failure with the sense key NO SENSE is taken as success; a transport failure, a timeout, sense that cannot be read and a fault stay failures, since nothing in them shows that no data waits in a cache.

## 8. The plan of the audio and video arrivals

**Changed since for audio** (question 350; record 0017, section 4): (maintainers: "One core from the start (Recommended)"), the audio core is one from the start, usb-wdm-free's pure files its base, this source's own parts added, UAC3 marked untested. The audio part of this section (the audio candidate and range map of 8.1, 8.2's hosts) is replaced by record 0017, section 4: no arrival of `usbaudio.c` as a core, its own parts as listed there, held ranges never; the engine, the synthesizer and the glue of question 218 stand, over the merged core's stream operations. The video part, 8.3 and 8.4 stand.

A plan, no code. The roadmap's tasks 7.1 to 7.5 and 8.1 to 8.3 carry it.

### 8.1 The form of the arrivals (question 216)

As storage and UAS arrived: a candidate first, then range maps into the core's folder.

- **What never arrives, fixed in the candidate itself.** A part held by question 210, 212 or 213 does not enter the candidate: the candidate's copy of a file is the WINUSB 1.4-pre file less the line ranges below, its line endings the only other change; its manifest names each file by its WINUSB 1.4-pre path and SHA-256, in place of a commit and blob (question 214), and lists each range left out with the SHA-1 of its text and the question that holds it, so that the check rebuilds the 1.4-pre file from the candidate and the listed ranges read from the source folder, and refuses a candidate holding any line of a held range. A held range enters only by a change of its own after its question is answered (an exception recorded for question 210, the manufacturer set's arrival for question 212, the author's answer for question 213). The ranges, by line numbers of the files whose SHA-256s section "What was read" gives; the change that makes the candidate checks each again against its file and records them in the manifest:
  - `src/core/aeng.c` (question 213, WINAUDIO's parts): lines 6-9 and 11 (the `WIN_AUDIO` branch of the Sound Blaster emulation's include and switch, leaving `SB_ON()` defined as 0), 589-591, 734-739, 744-749, 772-778, 821-823 and 831-833 (the `WIN_AUDIO` blocks: the emulation's producer, its MIDI input, its stop and the bridge's state, the default device and the MIDI path to WINAUDIO), and 1183-1515 (the sound bridge between WINAUDIO and WINUSB, both its sides);
  - `src/nt/src/usbvideo.c` (questions 210 and 212, the non-UVC cameras of Linux's gspca tables): lines 49-145 (their section: the de-frame families and start-of-frame markers, the chip table, the include of `genids_table.h`, the prototypes), 211-216 (the camera's chip and de-framing state), 408-507 (`VendorCamAttach`), 650 and 655 (the de-framer's calls in the completion; the lines after them, the UVC payload's calls, keep their `else`, which the range map's edit drops), 768 (the chip's stop requests), 782-851 (`GenSendReqs`, `GenPut`, `GenParse`), 869-875 (the chip's start in `StartNow`), 913 (its label), 1309-1313 and 1321-1326 (the vendor cameras' match and class table);
  - `uaquirk.h`, `uavnd.h` and `genids_table.h` do not enter at all: the tables and constants a core uses are written as facts by question 210.
- **Audio candidate**, `candidate/winusb-1.4-pre/audio`: `src/nt/src/usbaudio.c`, `usbaudio.h`, `winusbaud.h`; `src/core/aeng.c` less its held ranges, `synth.c`, `synthtab.h`, `srctab.h`, `audio.h` (the engine and synthesizer, question 12's split drawn by the change that moves them).
- **Video candidate**, `candidate/winusb-1.4-pre/video`: `src/nt/src/usbvideo.c` less its held ranges, `usbvideo.h`, and the part of `winusbioc.h` that declares the video requests; `src/core/uvc.c` as the source of the two carried changes.
- **The range maps**, `scripts/arrival-audio` and `scripts/arrival-video`, into `src/class/audio` and `src/class/video` (the class set, record 0011, section 2.1), each line placed once, with the edits each core needs and their reasons: the includes and the base types of rdc-usb-core's `rdcutypes.h`; the NT client's and the control device's parts left out (section 9); nothing of a held range, which is not in the candidate; in video, `uvc.c`'s GET_DEF and probe retry (section 4). The pin of a range is the SHA-1 of its lines' text, as now, and its source file is named by its SHA-256 in place of a commit; the check reads the files from a folder named by an environment variable, refuses a file whose SHA-256 differs, and needs either rdc-usb-core's `ranges.py` to take a folder or a reader of its own here (to be read before the arrival).

Taken: **(a)**, this form. The other options were (b) a range map straight from WINUSB 1.4-pre's folder with no candidate, and (c) a correspondence map over code written here.

### 8.2 The audio core and its hosts (question 218)

- **On rdc-usb-dos's hosts:** the engine and the synthesizer are the audio core's client. A glue written here presents a function of `usbaudio.c` to the engine as one of its devices (`audio.h`'s `adev`), with WINUSB's `uaudio.c`'s own registration as its correspondence model, never carried as code. Taken: **(a)**, this glue. The other options were (b) `uaudio.c`'s device code carried beside `usbaudio.c`, two descriptor models in one core, and (c) the engine rewritten onto `winusbaud.h` directly.
- **On Windows 98 and later:** usb-wdm-free's `uac2`, `uac1` and `usbmidi` stay the WDM binary's base (question 22), merged later.

### 8.3 What waits on isochronous transfers

- **rdc-usb-core:** its interim seam takes isochronous transfers on each controller kind that sets `IsoOk` (`usbxfer.c` 246 refuses an isochronous transfer on a controller without it; `UsbIsoSlotUframes`, 725); the controller cores' isochronous paths and contract 0.3's rows are rdc-usb-core's (its record 0047's transfer layer for xHCI among them). An isochronous start frame is not answered over the interim seam (record 0008, question 50).
- **The adapter of record 0008:** isochronous transfers are not in its slices yet (`src/adapt/rdcuclac.c` 1132); the packet copy is designed (record 0008, section 3.5, "Isochronous packets") and `rdcuclle.h` carries the packets and `RDCUCL_XF_ISO_ASAP` (lines 174, 242, 272-274). The audio and video cores cannot run over the lower edge until that slice is written and tested, with the fake lower edge's isochronous rows.
- **Until then:** the arrivals (8.1) and their host tests of the pure parts (descriptor parsing, format and rate choice, feedback arithmetic, payload assembly) can go ahead; streaming waits.

### 8.4 The NT audio and video upper sides (question 219)

`ntaudio.c` (76 lines) and the video requests of WINUSB 1.4's control device serve audio and video on Windows NT 3.1 to 4.0 without kernel streaming. They know a device kind, so by question 4's answer they would be this repository's; but audio, MIDI and video are for Windows 98 and later until their stand-ins exist (maintainers: "Stand-ins later, in the class drivers repository"). Taken: **(a)** kept in view with Phase 13, read again when the maintainers schedule the stand-ins or ask for NT audio and video apart from them; nothing of them arrives now. The other options were (b) carried now as an NT upper side apart from the stand-ins, and (c) left out for good.

## 9. The NT upper sides here

By question 4's answer (maintainers: "Class repo (Recommended)"): the NT upper sides of storage (WINUSB 1.4's `ntscsi.c`, the virtual SCSI port) and of keyboard and pointer (`ntinput.c`) are this repository's, built against the storage and HID cores, and hosted on Windows NT 3.1 to 4.0 by rdc-winwdm's `WDMHOST.SYS`; rdc-usb-windows's own NT host retires to rdc-winwdm. The roadmap's tasks 5.2 and 6.4 say so. The control device's requests split as question 4's adopted reading has it: each to the upper side of its kind, what is no kind's outside this repository. What `WDMHOST.SYS` gives an upper side is rdc-winwdm's to state; the tasks wait on it.

## 10. What changes, what stays, how it is tested

**Changes, by this record's commit:** this record; the roadmap's questions 4, 9, 10 and 22 (the answers and how they relate), questions 210 to 219, Phase 5's task 5.2 and Phase 6's task 6.4; `docs/legal-provenance.md` (WINUSB 1.4-pre's row, the statements of question 215, the seven files' notices, the open item of question 213); record 0003, section 4.9 (a note that steps 1 to 4 are replaced); `docs/design/README.md`. By the plan's commit: the roadmap's Phases 7 and 8. The HID changes and S7 are made by their own commits with their tests (records 0005 and 0009).

**Stays:** every decision listed in "Decided" as unchanged; the arrived cores; the contract.

**Tested:** nothing here is code. The text check holds this record to ASCII and CRLF; its SHA-256s and line counts can be taken again as "How its counts were taken" says.

## 11. Questions

Answered by the maintainers: 4, 9 and 10 (reopened), 214, 215, each quoted in "Decided". Decided under the maintainers' standing instruction, the recommended option taken, recorded as delegated: 210 to 213 (section 5), 216 (section 8.1), 217 (record 0009, section 5.6), 218 (section 8.2), 219 (section 8.4). Questions 220 to 226 are record 0005's, section 10.9. Each is also a question of `docs/roadmap.md`. For the maintainers still: question 213's open item, to be put to the author; and whether the GPL-2.0-only notices of section 2 change anything in how those files would arrive (question 211 takes `serchip.h`'s constants only, as facts).

## 12. The known issues of the code from WINUSB, read in WINUSB 1.4-pre

The maintainers asked, of issues in code that came from WINUSB, whether the new WINUSB has solved them (maintainers: "If the old winusb has issues, do also check the new winusb has solved that"). Read at this repository's `c6bc66c`: `docs/issues/`, the defects, gaps and limits that the records state, the failures of `docs/testing/` and the roadmap's open lines, for code that came from WINUSB 1.2 (`src/cdrom`, the touchpads) or from WINUSB 1.4 (its NT line, as it stood at 1.3: the storage and HID cores), as `legal-provenance.md` and the range maps place it; and, as to those issues alone, the audio, camera, HID and serial files of WINUSB 1.4-pre. What sections 1 to 9, record 0005's section 10.9 and record 0009's section 5.6 say is not repeated. Nothing was run; every "solved" is read in the source. It asks no question.

### 12.1 Storage

Files are those of `src/nt/src` unless a folder is named. Of `usbmsc.c`, WINUSB 1.4-pre changes the disk signature, two definitions moved, and the class table; every function below is otherwise the text of 1.3.

| Issue here (record) | WINUSB 1.4-pre: file, function (line) | State | Its fix and ours | Verdict |
|---|---|---|---|---|
| REQUEST SENSE answered past 18 bytes (0004, section 9) | `usbmsc.c`, the slot's REQUEST SENSE (1921 to 1934): the allocation length taken | Not solved | Record 0004 bounds the source | Already here |
| SYNCHRONIZE CACHE's answer unread before a slot is made ready for removal (0004, section 9; 0009, S5 and S7) | `usbmsc.c`, `UsbScsiEject` (2339): unread. `src/core/msc.c`, `msc_flush` (280 to 298): read, but every failure except a departed device is success | Not solved in the NT line; `msc.c` wrong the other way (section 7) | Record 0009, section 5.6, takes NO SENSE alone; record 0004, section 13, ILLEGAL REQUEST with 20h/00h and 24h/00h only. `msc_eject` (533) also marks the device ejected and logs that it is safe to remove after a failed flush: not taken | Already here |
| A short MODE SENSE(10) answer gives the bounce buffer's bytes (0004, section 9) | `ModeSense6As10` (1487): `len - 8` unsigned, unchanged | Not solved | Record 0004 | Already here |
| A CD drive's refused lock or eject hidden (0004, section 10) | The slot's pass-through (2011 on): ILLEGAL REQUEST as success on every type | Not solved | Record 0004 (MMC: the refusal is the drive's answer) | Already here |
| `UsbScsiGetSlot` outside the core's service (0004, section 11) | Unchanged | Not solved | Internal request 4 | Already here |
| CBI: no reset recovery, UFI's status read as a failure, a stall after the last data (0004, section 12) | `CbiCommand` (575 to 618): unchanged | Not solved | CBI 1.1, sections 2.2 and 2.3.2.4; UFI 1.0, section 4.11, as the record read them | Already here |
| UAS: a tag reused after a command that never completes (0004, section 8, question 1; roadmap question 28) | `UasCommandNoStreams` (857): `Tags[0]` for every command, unchanged; `UseUas` still 1 by default (2718) | Not solved | Off here, and taken out by task 3.7 | Already here by decision |
| S1, a medium put in later or changed: units polled only with a fixed-medium policy (0009) | `SlotPoll` (2161) unchanged; `src/core/msc.c`, `msc_tick`: as 1.2 | Not solved in the NT line | Record 0009, section 5.1 | Already here |
| S2 and S3, capacity read once at attach; write protection read once, by MODE SENSE(10) alone (0009) | `MscAttachLun` (2485 to 2507): unchanged, beside `SlotCapacity` (2125), which tries again and which the attach does not use | Not solved | Record 0009, sections 4.1 and 4.2 | Already here |
| S4, no unlock and eject at a safe removal (0009) | `UsbScsiEject`: none for a USB disk | Not solved | Record 0009, section 5.2 | Already here |
| S6, media past 2 TB (0009) | No READ CAPACITY(16) in `usbmsc.c`; `src/core/msc.c` has it, as 1.2 | Not solved in the NT line | Record 0009, section 5.3 | Already here |
| A split request that fails counts 0 bytes moved (`storage-winusb-parity.md`) | `CompleteFromDevice` (1266): 0 | Not solved | Corrected there | Already here |
| The first cut's gaps S1 to S10 of record 0004, section 4: one instance, the fixed time-outs, 18 bytes of sense, waits inside calls, `UsbPollAll` in the drains | Unchanged but that the class table gives the reset entries | Not solved | - | Design: the contract (task 1.2) |
| A CD's slot: never reused by another CD, or by a disk, once the table is frozen; the second, never-ready CD letter (rdc-usb-windows issues 0015 and 0013, the hypotheses) | `MscAttachLun` (2438 to 2460): identity, then a slot of the same fixed type, then none; unchanged | Not solved | - | **Design record** here, after the issue's log is read: candidate 2 |
| A medium with an MBR and no signature left removable (E9 of rdc-usb-windows' record 0021, on its branch) | `SynthSigPatch` (1208), `SlotScan` (1704 to 1717) | Solved | Right for what it is for; weak as E9 says: two rules for one medium in its two copies, and Windows writes the shown value with the sector. A READ(16) of block 0 is not patched | **Design record**: candidate 1 |
| NT's partition devices made once, 8 by default (a limit of the hosts) | `ntscsi.c` (100): 24 by default, the most | A larger default | - | Not wanted: the host's setting |

### 12.2 The CD and DVD command set

`src/core/cdrom.c` is the text of 1.2 that arrived (line endings set aside), so record 0007's changes are all "not solved" there: C1 (sense data taken by the transport), C2 (READ TOC past its 252 bytes, `read_toc`), C3 (answers parsed beyond the bytes received), C4 (a count the command block cannot carry, PLAY AUDIO MSF among them), C5 and C6 (the play state). MMC-4 as record 0007 cites it; already here, each.

### 12.3 HID and touchpads

| Issue here (record) | WINUSB 1.4-pre: file, function (line) | State | Its fix and ours | Verdict |
|---|---|---|---|---|
| Signed bytes through plain `char` (0005, section 9) | `usbhid.c`, `MouseReport` (466, 467); `hidparse.c`, `SignExtend` (58): unchanged | Not solved (right for GCC and MSVC, which it is built with) | `signed char` | Already here |
| The Surface and Button Switches' one report ID (0005, 10.6, finding 1) | `src/core/ptp.c`, `parse`: one `selid`, and `putbits` with no bound | Not solved: the same write past 16 bytes | Two IDs and a bound | Already here |
| Logical ranges that overflow (10.6, 2; 10.7, 1) | `ptp.c`, `parse` and `to_um`; `usbhid.c`, the relative touch pad (496): `* 1600` unchecked | Not solved | Ranges above 32,767 refused | Already here |
| Item counts walked one by one (10.6, 3) | `ptp.c`, the loop to `rcount`; `hidparse.c`, the walker's callback: unchanged | Not solved | Bounded before the walk | Already here |
| A release in a report of no contact lost (10.6, 4) | `ptp.c`: `if (!cnt && p->expect <= 0) return` | Not solved; its new `lastb` event (P-changes) helps only a frame that is read | A frame of no contact with its buttons | Already here |
| A pen with a barrel switch and an eraser (10.6, 5) | `hidparse.c` (314, 342): the eraser a field of its own | Solved; its eraser is the left button (`usbhid.c`, 405) | The eraser stays the right button here (section 6) | Already here |
| A report length of more than 65,535 bits wraps; a report size kept in a byte; the table of report IDs full (10.7, 2; 10.8) | `hidparse.c` (25, 131, 186 to 191, 218), `ptp.c` (`if (i == nro) i = 0`): unchanged | Not solved | Descriptor refused | Already here |
| A report shorter than the touchpad's layout ends a touch (10.7, 3) | `ptp.c`, the report's read: no length test | Not solved | Refused | Already here |
| The pointer events' order across contexts (10.9.6) | `usbhid.c`, `DigiTick` and `MouseReport`: each gives its own events with no common queue | Not solved: the fault that 10.9.6 found in the carried form is its own | `EvQ` | Already here |
| A digitizer slot taken by a report of buttons alone (10.9.7) | `hidparse.c`: two digitizers, the first that qualifies | Not solved | Three slots, complete layouts chosen | Already here |
| A device's removal against its tick (0005, 10.9.3) | `usbhid.c`, `HidDetach` (923): no lock against `DigiTick` | Not solved | Record 0005, D3 and 10.9.6 | Already here |
| The pipe opened through the controller's operations, `UsbPollAll` in the detach wait, the waits, one lock, file-scope tables (0005, section 8) | `HidRestoreDevice` (892), `HidQuiesce` (624), `HidService` (945): unchanged | Not solved | - | Design: the contract |
| One transfer for a touchpad where WINUSB queued eight (0005, 10.3; H3 of 0009; question 44) | `usbhid.c`: one; `src/core/hid.c`: eight, the same text as 1.2 | Not solved in the NT line | - | Waits on question 44's reading |
| A LED report that fails is not sent again (found reading `HidService`, 977 to 990: `LedSent` set whatever the answer, which 1.3 does too; no record here names it) | `usbhid.c` | Not solved | A device that stalls it once keeps wrong LEDs until the state changes; sent again on every pass it would be a storm | Not wanted; a fact |

### 12.4 Audio, cameras and serial, as to issues recorded here

Their bases are not WINUSB's for the Windows binaries (`uac1`, `uvc98` and `usbcom` are usb-wdm-free's), so every issue of `docs/issues/test-uac1-known-issues.md` is "not applicable" by provenance. What 1.4-pre's code does in the same place is a fact for the cores that start from it (sections 3 and 4):

| Issue here | WINUSB 1.4-pre: file, function (line) | What it does | Use |
|---|---|---|---|
| uac1, 1, 2, 3, 6 to 8: freezes and stuck recordings on 98 SE, Windows' own driver too | No driver of 1.4-pre runs there under Windows' port layer: its audio is its own stack. `usbaudio.c`, `AudioDetach` and `QuiesceStream` (3733): submissions and callbacks drained before a pipe or the client's context goes, the drain without a bound | Not comparable | The drain's order is a check for the core (record 0002); its unbounded wait is not to be taken |
| uac1, 4: MaxPacketsOnly, 8-bit, A-law, mu-law not run | `usbaudio.c`: PCM8, A-law and mu-law formats (1355, 1437 to 1440, ranked last); MaxPacketsOnly: no test of it found in the file | Formats there; MaxPacketsOnly not | The core's fact list |
| uac1, 5: the stream ends when feedback stops | `usbaudio.c` (3409 to 3415): the last good rate is kept for as long as the stream runs, with no deadline | The other choice: it plays on, and drifts | A decision of the core's record when the two bases merge; neither is the specification's, which names none |
| uac1, 9: an asynchronous sink with no feedback endpoint | `AddAlt` (1303 to 1306): implicit feedback by its table, else played at the nominal rate | Accepts what `uac1` refuses | The same record |
| rdc-usb-windows issue 0019: a synchronous endpoint taken as one with feedback, a zero rate | `usbaudio.c`: in a quirk path (1523 to 1526) a feedback endpoint only beside an asynchronous playback endpoint, while the ordinary parser (1380 to 1384) takes a second isochronous IN endpoint as feedback whatever the OUT endpoint's type and opens it (3842 to 3849); and (3409) a rate outside seven eighths to five quarters of nominal never taken | The rate's bound right (a feedback of zero refused, 3394); the endpoint's choice right in the quirk path only | A host test of the core: synchronous playback with a second isochronous endpoint present; feedback of zero bytes |
| Cameras that take a shorter probe, or not zero defaults (section 4) | `usbvideo.c`, `StartNow` (from 856): one length by `bcdUVC`, from GET_CUR; `src/core/uvc.c`, `probe_set` (346) and `probe_commit` (361) | Solved in `uvc.c` alone | Already decided (section 4) |
| A halt cleared inside a completion (section 4) | `uvc.c` (337), unchanged; `usbvideo.c` clears none, and its completion submits again (664) | Not solved in `uvc.c`; in `usbvideo.c` a stalled bulk pipe is never cleared: each completion submits again and stalls again, with no delay, and the worker retries only a submit that was refused | The halt cleared from the worker before the next submit: a recorded change of the arrival (task 8.1), candidate 3 |
| Serial, record 0013, unknown 4: the image gone while VCOMM holds its pointers | `src/vxd/winucom.asm`: a small dynamic VxD that only asks the static VxD to register; `src/vxd/ser9x.c`, the port functions and names (125) in the static one, which is never unloaded | Solved by its form, which a WDM image has not | The form `usbcom` has too; question 176 keeps the one binary |
| Serial, unknown 6: a port's device gone | `ser9x.c`, `p_write` (397) | A write to a port whose device is gone fails with error 31 (403 to 405); no close of its own | Agrees with question 185's reading |
| Serial, the two argument orders of `DriverControl` (record 0013, section 7.1) | `ser9x.c`, `driver_control` (681): one order, and any function but 0 ignored | Narrower | Not wanted |
| CH340 and CH341 uncarried (question 174, changed by 211) | `serchip.h` | Section 5 | Already decided |

### 12.5 Candidates, in order of value

No patch now.

1. **E9, the disk signature** (12.1), by a record of its own with the weak points answered: one rule for the value on every path, every form of READ answered alike, and the write of sector 0 read as Windows makes it. For 2000 and XP where this repository's storage driver serves the disk.
2. **The slot rule of rdc-usb-windows issues 0015 and 0013:** a record here once the log that issue 0015 asks for is read; WINUSB 1.4-pre has the same rule, so nothing comes from it.
3. **Video, at the arrival (task 8.1): a stalled bulk pipe cleared from the worker,** beside the two changes section 4 carries.
4. **Audio, at the arrival (tasks 7.1 and 7.2): two host tests** from issue 0019 (12.4), and the choice when feedback stops written as a question of the merge's record.

Everything else of 1.4-pre's storage, HID and CD code is either the text whose defects are fixed here or is carried already (record 0005, section 10.9).

### 12.6 Files read for this section, beyond "What was read"

| File of WINUSB 1.4-pre | SHA-256 |
|---|---|
| `src/nt/src/usbmsc.c` (the functions named) | `495758339f9777e0825abf49a2bb7420f41ad75b9246448b61517cc3c38ed799` |
| `src/nt/src/ntscsi.c` (its differences) | `c6b0ab4355135e5ef443f1e5fa49be530b368851db7a019911582b10e6d5fbea` |
| `src/nt/src/usbhid.c` (the functions named) | `2eccf42bafcae0193c1978ac0368c4b7fb06476780120db1016557619b73fc77` |
| `src/nt/src/hidparse.c` | `4c35d70b34985b0318fb804bfdd8094ae68c394a0e461dd4b2a08fb17fef8adb` |
| `src/core/ptp.c` | `6eeafde931239860078bebbe1f23039e43a027ff8ca4da8cf69113e3f35b7426` |
| `src/core/hid.c` (compared only) | `e0489ceb2b22007602bc318d1c26e01b3e8a8b17e098b8213051c6cff643c6d4` |
| `src/core/cdrom.c` (compared only) | `18d7363d931e9f777e19b51dd61e6345c4ab77ba9bc25cf00a69c930bf161ae4` |

`usbaudio.c`, `usbvideo.c`, `uvc.c`, `msc.c`, `ser9x.c`, `winucom.asm` and `serchip.h` by the table above. The specifications are those the named records cite; none was read again.

## How its counts were taken

WINUSB 1.4-pre: `sha256sum` and `wc -l` of each file named, in its folder as it stands; the comparison with WINUSB 1.2 and WINUSB 1.4 (its NT line, as it stood at 1.3) by `git show 931b07f:src/core/<file>` and `git show bf571d2:src/<file>` in rdc-usb-core's mirrors, carriage returns removed from the 1.4-pre file, then `diff`. The calls of `usbaudio.c` counted by matching `Os[A-Z][A-Za-z]*(` and `Usb[A-Z][A-Za-z]*(` on its lines, each name counted once per line. The files with a GPL-2.0-only notice found by `grep -rl "GPL-2.0-only"` over its `src`. Line numbers of this repository are at `0dc333d`.
