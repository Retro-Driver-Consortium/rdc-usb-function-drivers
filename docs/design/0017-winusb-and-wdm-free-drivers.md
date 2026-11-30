# 0017 - The USB drivers of WINUSB 1.4-pre and of usb-wdm-free judged for this repository, audio and MIDI side by side, and a merged audio core

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). Roadmap question 350 records the maintainers' choice of one audio core from the start. Documents only: no code, no candidate and no change of a core comes with it, and nothing was built or run for it.** It asks eleven questions (roadmap 350 to 360). Four were the maintainers' and are answered (350, 354, 356 and 358; section 7, each quoted); seven are decided under the maintainers' standing instruction (351 to 353, 355, 357, 359 and 360), each the recommended option, recorded as delegated and not as the maintainers' pick; an independent review agreeing. Open with the maintainers: the captured sets left to a later choice and each real-device session (section 5.1). Nothing here is a maintainers' decision unless it is quoted as one.

## Decided

The maintainers' words this record answers, verbatim:

- (maintainers: "The latest WINUSB should have a lot of new USB drivers, can consider which can be given to class repo?"): section 1.
- (maintainers: "I don't see other wdm drivers like xpad98, perhaps they can be transferred as well. maybe not called xpad98"): section 2. The game pads, their name included, are being brought in by a change of their own and are not judged here.
- (maintainers: "WinUSB audio and midi drivers have they been compared with wdm free to see which is better? WDMFree UAC2 may be more more well tested"): section 3.
- (maintainers: "For UAC, if WINUSB has UAC 3 even if untested, if wdmfree uac2 and 1 is better, can consider taking best parts of each"): section 4.

The maintainers' answers to the questions this record put to them, each option as section 7 lists it:

- **350, one audio core or two:** (maintainers: "One core from the start (Recommended)").
- **354, the Realtek USB card readers:** (maintainers: "Schedule it (Recommended)").
- **356, captured descriptors and devices:** (maintainers: "I look first (Recommended)"); then, asked which sets come in, (maintainers: "cx31993 had a bsod issue before. What about the rest, let's connect the most useful ones."), and asked which real devices can be attached, (maintainers: "UAC2 device with feedback"), (maintainers: "UAC1 headset or sound card"), (maintainers: "USB MIDI interface"), models not named, then (maintainers: "I can connect the 4 devices later. the cx31993 BSOD happened on the host machine itself due to rapid requests.") (section 5.1).
- **358, the order of what is left of usb-wdm-free:** (maintainers: "Serial, printer, audio/MIDI, UAC2, webcam, tablet (Recommended)").

Decided elsewhere and not decided again here: usb-wdm-free as a source, per kind (question 3), its files that come and wait (question 23), its network drivers left out; the audio base `usbaudio.c` 1.4 (question 9) and two bases for now (question 22), both changed for audio by question 350, the video base (question 10) and its two bases (question 22, unchanged for video); question 12 (the engine's split); the card readers kept in view (question 13, changed by question 354); questions 210 (Linux-derived parts), 211 (serial), 212 (vendor cameras), 213, 216, 218 and 219; the sets (questions 78 and 79); parts that are not USB "Left out of the RDC USB repositories" (maintainers; `AGENTS.md`); the test set and `uac1` (record 0015); what comes of WINUSB 1.4-pre's HID and storage (records 0005, section 10.9; 0009, section 5.6; 0014, section 12).

### What was read

- **WINUSB 1.4-pre** as it stands (record 0014, section 1): `src/nt/src/usbaudio.c` nearly whole (its vendor sub-drivers, lines 2459-3286, by their function heads only); `rtsxusb.c` and `sdcard.c` nearly whole; the head comments of the other files of section 1; `MANUAL.md` (USB audio, "Tests", the limits), `src/nt/RELEASE-1.4-STATUS.md`, `src/nt/CHANGELOG.md`, `src/tests/qemu/README.TXT`, and the heads of the test files named. Files not hashed in record 0014 are hashed at the end.
- **usb-wdm-free** at `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, its HEAD and the commit record 0003 read, its working tree clean. Under `src/audio`, whole: `common/uacdesc.c`, `uacdesc.h`, `uacplan.c`, `uacrate.c`, `uacrate.h`, `uacwatch.h`, `uacgate.h`, `usbmidi/umcore.h`; in part: `common/uacusb.c` (clock walk, rates, `SetClock`, `EndpointRate`, the function list), `uacplan.h`, `uacvol.c`, `usbmidi/msdesc.c`, `umpkt.c`, `umusb.c`; head comments: `uaclevel.h`, `uaccap.h`, `uacconv.h`, `uacalt.h`, `uacroute.h`. `docs/status.md`, `docs/testing/open-items.md`, `hcd-matrix.md` and `docs/design/uac2-features.md` in part. Its records carry dates and are cited by name with the date left out.
- **xHCI98** 3.6.0.0, commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`: the folders of its `src` (no class driver but `uas`, as record 0001, section 2.1, says). **rdc-usb-external-drivers** at `828eb10`: a `README.md` and nothing else; no driver to take.
- This repository at `7594035`.

No code is copied here; names, line numbers, counts and what files say of themselves are facts. The record states no legal conclusion.

**How sure each statement is.** A statement about code is a reading of the source; a statement about a test is what that project's own document says it ran, unless a record of this repository is named. Nothing was run here, so no defect below is the reading of a failure.

## 1. WINUSB 1.4-pre's USB drivers, file by file

Lines by `wc -l`. "Notice" is the file's own; "none" means the file carries none, and the tree's `LICENSE` and the maintainers' statement of question 215 stand beside it (record 0014, section 2). "Linux" is what the file says follows Linux.

| Kind and files (lines) | Systems there; upper interface | Tests it has | Quality, read in source | Notice; Linux | Verdict; set |
|---|---|---|---|---|---|
| **Audio, NT line:** `src/nt/src/usbaudio.c` (5,016), `usbaudio.h` (41), `winusbaud.h` (168); `ntaudio.c` (76) | NT 3.1 to 4.0; a client table, pull for playback, push for capture | Host: `tuaopen.c`, `tuacrundown.c` (rundown schedules); bare-metal harness `audio.c`, `tuac.py`, `tuacreset.py`; NT guests with QEMU's `usb-audio`. No real device | Section 3 | None; much (section 3.8) | **Taken in parts** (question 350): UAC3, BADD, implicit-feedback pairing, capture inputs, the device reset; class. `ntaudio.c`: question 219 |
| **Audio, engine side:** `src/core/uaudio.c` (4,114) | DOS, Windows 3.x and 9x; a device of the engine | `uatest.py`: DOS and Windows 3.1 over the models | The same design as `usbaudio.c` kept as a second copy | None; as above | **Not carried** (decided, question 218); its tests are evidence for the pair |
| **Engine and synthesizer:** `aeng.c` (1,723), `synth.c` (715), `audio.h` (168), `synthtab.h` (172), `srctab.h` (270) | DOS, 3.x, 9x | `uatest.py`, `audtest.c` | Record 0014, section 3 | None | Decided (questions 9, 12, 213, 218); class |
| **MIDI** inside both | as audio | `uatest.py` (`mcable`, `ump`, `ump2`, `umpgtb`) | Section 3.6 | None; the MIDI 2.0 bodies, `uavnd.h` from 1154, name Linux | MIDI 1.0 not the base; MIDI 2.0 written new (question 357); class |
| **Vendor audio:** `uavnd.h` (1,438), `uaquirk.h` (1,286), `usbaudio.c` 2459-3286 | as audio | `dev-uavnd.c` (1,533), written from the Linux drivers it names, with test firmware of the right form | Models and code come from one reading of Linux, so a pass shows agreement with Linux and not with a device (their own words, `MANUAL.md`) | None; whole | **Held** (question 210; the bodies, question 353); then manufacturer, last, as modules on the core's hook |
| **Mixer quirks:** `usbaudio.c` 2000-2222 (Scarlett, US-16x08, 1810c and others) | as audio | `uatest.py` `mx*` | Bounded requests, acknowledged where the protocol has it | None; names `mixer_quirks.c` and others | Held as above; manufacturer |
| **Video:** `src/nt/src/usbvideo.c` (1,326), `usbvideo.h` (24) | NT; requests on the control device | Host `tuvcrundown.c`, `tuvcreset.py`; `tuvc.py`, `ntcam.py`, `w5cam.py` on guests | Record 0014, sections 4 and 12.4: no halt cleared, one probe length | None; gspca parts | Decided base (question 10); class |
| **Video:** `src/core/uvc.c` (588) | DOS, 3.x, 9x | QEMU's camera model | Probe retry right; a halt cleared in a completion | None | Decided: two things carried; class |
| **Vendor cameras:** gspca parts of `usbvideo.c`, `genids_table.h` (402) | NT | `dev-vendorcam-model.c`, one model | Chip families by table | None; whole | Decided, later (212); manufacturer |
| **Video for Windows driver:** `src/nt/tools/winucap.c` (935) | NT 3.51 and later, 2000, XP | `captest.c`, `ntcamgui.py` | Reads the control device only | None | **Not now:** it sits on the requests that question 219 keeps in view; read with them |
| **Serial:** `src/core/userial.c` (548), `serchip.h` (673, twice, different bytes), `src/nt/src/ntserial.c` (1,280), `src/vxd/ser9x.c` (702), `winucom.asm` (63) | DOS to NT 4.0, 2000, XP; FOSSIL, VCOMM, COM port | `dev-userial.c` (five chips), `sertest.py` with DOS, 3.x, 98 and NT 4.0 programs: the widest serial test read here | Receive queued only when the ring has room; CDC, FTDI, PL2303, CP210x, CH34x | "GPL-2.0-only" in each; constants from Linux | Decided (211): constants as facts, the CH34x module. **New here:** `dev-userial.c` as a test model (question 359), which has the CH340 no simulator of usb-wdm-free has; class, CH34x manufacturer |
| **Realtek USB card readers:** `rtsxusb.c` (868), `sdcard.c` (573), `sdcard.h` (82), `usbblk.h` (39) | NT, 2000, XP; a SCSI block target | `trtsx.py` (harness; UHCI, EHCI, xHCI) over a QEMU model `usb-rtsx`; `trtsxreset.py`; `trtsx.py` covers read, write, remove, insert. No real reader | Section 1.1: good | None; `rtsxusb.c` 9-11 names Linux's `rtsx_usb` | **Scheduled** (question 354; roadmap task 13.1): after the storage unit core; manufacturer |
| **PCI card readers:** `sdhci.c` (377), `rtsxpci.c` (2,034) | NT | QEMU models | - | None | Not USB: out |
| **HID:** `usbhid.c` (1,225), `hidparse.c` (697), `core/hid.c` (622), `core/ptp.c` (646) | all | many host tests | Records 0005, 10.9, and 0014, 12.3 | None | Carried already; basic |
| **Touch pads:** `src/nt/src/ptp.c` (499) | NT over I2C, PS/2, SMBus ("later USB", its head) | `tptp.c`, 17 gestures | A second gesture engine; `usbhid.c` does not call it (`i2chid.c` does, 1347) | None | **Not carried:** not a USB driver there, and `core/ptp.c`'s engine is here; basic if ever |
| **Storage, CD:** `usbmsc.c` (3,069), `msc.c` (563), `cdrom.c` (694) | all | many | Record 0014, 12.1 and 12.2 | None | Carried or decided; basic |
| **Generic:** `usbgen.c` (525), `ntcli.c` (888), `winusbcli.h` (180) | DOS to 9x; NT | `usbxfer.c`, `tusbxfer.sh`, `dev-bulkperf.c` | A way in for programs and other drivers | `ntcli.c` and `winusbcli.h`: "Copyright (C) 2026 ages2001" | **Not here:** knows no device kind (`AGENTS.md`); rdc-usb-dos's and rdc-usb-windows's to judge |
| **Bridges:** `usbwdm.c` (769), `winusbw.c` (1,079), `wdm/usbd.c` (159), `usbdi.c` (2,834) | 98, ME; 2000, XP | `upwdm.c`, `w5usbdi.py` | - | None | Not here: the URB interface is rdc-usb-windows's |
| **Windows 3.x and 9x programs and drivers:** `winsound.c` (2,055), `winmix.c`, `wincam.c`, `wincomm.c`, `winbeep.c`, `winwheel.c` | 3.x, 9x | `uatestw.c`, `sert16.c` | - | None | Not here: the bodies of Windows 1 to 3 are rdc-usb-dos's (`README.md`) |
| **Tools:** `usbcam`, `usbtree`, `usbmon`, `usbinst` | - | - | - | - | Not drivers |
| **Not USB:** `i2chid.c`, `smbtp*.c`, `smbus.c`, `ps2pad.c`, `ntps2.c`, the NVMe, Thunderbolt, PCI relocation, GPIO, ACPI and AML files | - | - | - | - | Left out (decided) |
| **Host controllers and hubs:** `hc*.c`, `usbhub.c`, `usbcore.c` | - | - | - | - | rdc-usb-core's |

Printers, still image, network and game pads: no class driver of that kind is among its files. So its USB drivers that belong here and are not decided already come to two: the **card readers**, and the parts of **audio** of section 4. Everything else is decided, carried, not a device kind, or not USB.

### 1.1 The card readers

`rtsxusb.c` serves 0BDA:0129, 0139 and 0140 (`RtsxUsbAttach`). It speaks the vendor's command packets ("RTCR") over a bulk pair, moves blocks through the reader's ring buffer in pieces of up to 64 KB, and answers as an SD host (`SD_HOST_OPS`: status, set-up, request). `sdcard.c` brings a card up as the SD specification has it (CMD0, CMD8, ACMD41, CMD2, CMD3, CMD9, CMD7, 4 bits, high speed by CMD6), retries a data command up to three times, and answers SCSI block commands. All card requests are made from one worker.

Good: every transfer has a time-out; an error flushes the FIFO and the state machine (`ClearError`); a failed attach releases all it took; insertion and removal are media changes; the device-reset entries rebuild the card's session. Points for an arrival, each a fact of the source:

- It needs the storage core's block target (`MscVirtAttach`, `MscVirtMediaChange`, `MscVirtDetach`). Record 0004 left that out, and record 0016's unit core replaces the slot, so the seam is a unit of that core, not the carried interface.
- `SdScsi` answers START STOP UNIT, PREVENT ALLOW, SYNCHRONIZE CACHE and VERIFY as success, writing having waited already (`WaitReady`). The test `Len < cnt * 512` is 32-bit: a count of 2^23 or more (READ(12), READ(16) on a card of 4 GB or more) wraps and can pass it with a short buffer. It is corrected on arrival (question 354, the maintainers), with a test.
- A failed `WaitReady` after a write is an error after the data was accepted; the retry writes it again.
- A GCC attribute (`__attribute__((unused))`) and the `Os*` and `Usb*` calls go by edits.

The set is manufacturer (bound by id): `src/manufacturer/storage/rtsxusb`, with `sdcard.c` beside it, since no other reader here uses it.

## 2. usb-wdm-free's drivers

At `8f8ad83`; game pads (`xpad98`) excluded. Lines, hosts and tests are record 0003, section 2; here, what has arrived, what was decided and what is left.

| Driver (lines built in, record 0003) | Systems | Evidence (its own documents) | Arrived here | Decided | Left | Set |
|---|---|---|---|---|---|---|
| `uac2` (10,779), `uac1` (11,670), shared core | 98 SE to 8; `uac1` 98 SE | Section 3.7 | `uac1` and its shared files, the test set (0015) | Base of the WDM binary (22); `uac1` leaves the test set later (236) | `uac2`: `uacco.c`, its INF and tests; the merge | class |
| `usbmidi` (2,131) | 98 SE to 8 | Section 3.7 | None | Base of the WDM binary (22) | All; `umroland` waits (23) | class; its listed ids manufacturer (0011) |
| `uvc98` (4,327) | 98 SE, ME, 2000 | 98 SE on a real PC by its author's report; a Brio 100 in guests, mostly failing above 160x120 in QEMU | Its candidate (section 2.1) | Base of the WDM binary (22); merge step 5 of record 0003, 4.9 | The WDM binary; the merge | class |
| `usbcom` (6,447) | 98 SE, ME; an INF from 2000 | Every simulated part, two host controller stacks; no real chip, no real PC | Its INF (`rdcucdc.inf`); design in 0013 | Base (3, 211), one binary (176), bridges manufacturer (174) | The arrival 0013 plans | class, manufacturer |
| `usbprn` (2,855) | 98 SE; an INF for ME | QEMU's printer model on three stacks; no real printer | Its INF (`rdcuprnm.inf`) | Base (3) | `usbprn.c`, `prncore.c` and `prncore.h` (from Linux's `usblp.c`, in its `NOTICE.md` as GPL-2.0-or-later), the port monitor `usbprnmn.c` | class |
| `absptr` (2,619) | 98 SE to 7 x64 | Simulator | Its devices, by record 0010 | Compared, carried (62 to 64) | The id lists (64) | basic; ids manufacturer |
| INF packages (`usbflop`, `USBCDC`, `CDCRNDIS`, `USBPRNME`) | 98 SE to 8 | Record 0003 | `src/class/inf` | 26, 77 | Readings (11.2) | class |
| `noaud` | 98 SE | 0 of 10 plugs froze with it in each of three legs | None | Left with usb-wdm-free (roadmap question 26; record 0003, section 3.1) | None | - |
| `uvcdec`, `libusb0`, `usbmtp` | - | - | None | Outside, or in view (3) | `usbmtp`: "no library code" still; read again when it is released | - |
| `mediakeys`, its smart card design | - | Documents only, by their author's choice | None | - | None | - |
| Network drivers | - | - | None | Not carried | None | - |

### 2.1 The uvc98 candidate

`candidate/usb-wdm-free/uvc98` (task 8.2, its first step): 51 files of `src/video/uvc98` at `8f8ad83`, the sources and headers, the host tests and guest tools, and the simulators with their tests, unadapted, with `ARRIVAL.tsv`. Made and checked by `scripts/arrival-uvc98/uvc98_arrival.py` with the plan `uvc98-files.json`: each file's line count and the SHA-256 of its blob, in the manifest. Its files are usb-wdm-free's but for line endings and seven comment lines that carried a date, each listed with the SHA-1 of its source line and its reason in `comment-rewrites.json`. Not brought: `README.md`, which the candidate's own replaces; the INFs and resource scripts, written anew here; the build and test scripts; `camcheck.c` and `preview.cmd` (question 3); and `testdata`, its three binary files waiting with no licence (record 0003, section 3.1), the Brio 100 descriptors already in `tests/host/captured` (question 356). Nothing under `src/` includes the candidate and nothing is built from it; the merge with the video core is task 8.3.

Later decision (maintainers: "Viewer from CamCheck"): `camcheck.c` arrived directly as `src/class/video/rdcuview.c` (record 0075; task 8.6). `preview.cmd` stays outside.

**Order** (question 358, answered: (maintainers: "Serial, printer, audio/MIDI, UAC2, webcam, tablet (Recommended)")), by what is ready, what it needs and what it proves of the shared parts:

1. **`usbcom`**: its record (0013) is written and its questions decided; nothing in it is isochronous; on Windows it needs the URB adapter (task 1.4).
2. **`usbprn`**: no parent, a small pure core with a host test, two bulk pipes; the smallest whole driver left and the first use of the URB adapter for a class request and a long bulk OUT.
3. **The audio pure parts and `usbmidi`'s core** (section 4): no isochronous transfer needed, and the pure files of `uac1` are here.
4. **`uac2` streaming**, after the isochronous slice (task 1.3).
5. **`uvc98`**, after the video core (task 8.1).
6. **`absptr`'s ids** (the tablets), with the INF readings as the HID and INF work reaches them.

## 3. Audio and MIDI side by side

`U` is usb-wdm-free's audio (`uac2`, `uac1`, `usbmidi` at `8f8ad83`; the line numbers are of `src/audio/common` unless a folder is named); `W` is WINUSB 1.4-pre's `usbaudio.c` with its line numbers. "Better" is judged for a class driver a user's device must work under, with the reason.

### 3.1 Descriptors and topology

| | U | W | Better |
|---|---|---|---|
| Framing | Every descriptor bounded first; a malformed one refuses the function (`uacdesc.c` 121-124) | Bounded step by step, stopping at the first bad one (`UsbNextDesc`): what follows is unseen | U for safety; tolerance is question 355 |
| Function | IAD, an inferred run of interfaces, or a whole device with no hub split (`UacFunction` 19, `UacWholeFirst` 258) | UAC1 header list or UAC2 IAD, else every audio interface (`InCollection` 1910) | U: two audio functions of one device are told apart |
| Alternate | One data endpoint, at most one feedback and that IN, entity minimum lengths before a field is read (`Finish` 72; 180-188) | `ParseAlt` 1316: a second isochronous IN endpoint taken as feedback whatever the OUT endpoint's type (1382-1385; record 0014, 12.4) | U |
| Entities | By id, 256 of them, duplicates refused, walks bounded by a visited set (`uacvol.c`) | An array of 64 by position, later ones dropped without a word (`AddEnt` 482); a search to depth 16 (`PathTo` 609) | U |
| Streams | Per USB-streaming terminal (`UacPlanFormatsFor`, `UacPlanEndpoints`); several endpoints offered for listed boards | One list per direction; the terminal is the last alternate's (1313), so a device with two outputs has its alternates in one list and its path from the last | U |
| Inputs and selectors | The playback path; a capture graph with classes, choosers and claims, written, and not yet used by a driver but for discovery (`uaccap.h`, its head) | Paths by terminal rank, selectors set, the capture input chosen by the client (`BuildPaths` 658, `UaSelectInput` 4276) | W works today; U's design is the stricter |
| Versions | 1.0 and 2.0, one at compile time (`UAC_V1`) | 1.0, 2.0, 3.0 and BADD, chosen per device | W in reach; U's two builds have to become one |

### 3.2 Formats and rates

| | U | W | Better |
|---|---|---|---|
| Formats | UAC2: integer PCM, 1 to 4 bytes; UAC1: PCM8, float, A-law and mu-law converted as well (`uacconv.h`) | Type I with float, A-law, mu-law and big-endian, handed raw to the client's engine | W in reach; U converts without an engine. Type II, III and DSD: neither |
| Choosing an alternate | Only one whose endpoint carries the rate, the smallest (`UacPlanPick` 457, `UacPlanPacketBytes` 310) | A score over rate, channels and bits (`ChooseAlt` 3638); an endpoint too small for the rate is not refused, its packets are cut at `MaxFrames` (`Submit`) | U: a cut packet is a wrong pitch |
| UAC2 rates | Validated triples, up to 32 (`SourceRanges` 591), tried with the step (`InRanges` 620) | Tolerant, up to 16, CUR as the fallback, 48,000 as the last (`ClockRates` 1116; a loop, 3.8) | U for correctness, W for devices that answer CUR only |
| UAC1 rates | Discrete, up to 32, and continuous (`UacPlanHasRate` 400) | Discrete, up to 16, and continuous | U |
| Limits | 8 to 384 kHz, high speed `bInterval` 1 to 4, full speed 1 (`UacRateInitialize`) | Wider (`IsoSlots`), untested | Neither reaches all |

### 3.3 Clocks

| | U | W | Better |
|---|---|---|---|
| Path | A walk over selectors for each rate, recorded, bounded by visits (`Walk` 679, `WalkEntity` 690) | The current selector input first, then the others (`ClockSource` 1036), to depth 8 | Equal in reach; U records the path |
| Multiplier | 1/1 required, read from the device (`UnityMultiplier` 644) | Walked as if 1/1 (1049-1050) | U: W plays a real multiplier at the wrong rate |
| Two streams, one clock | Claims: a second stream that would change the clock is refused (`ClaimPath` 984, `PathFree` 972) | None: the second open moves the clock under the first | U |
| Setting | Set, read back, validity required where readable, and a read-only clock at another rate refused (`SetClock` 1095) | A fixed clock at another rate is logged and the stream runs on (1212); a read back that differs is logged only | U |
| UAC3 and the power domain | None | The same code with UAC3's offsets; power domains set to D0 at the attach (`AudioAttach`, 2394-2401) | W |

### 3.4 Feedback and cadence

| | U | W | Better |
|---|---|---|---|
| Nominal cadence | An exact remainder (`UacRateNextBytes`) | Q16.16 of the rate per packet (`PerPacket` 3295): at 44.1 kHz on microframes 5.5125 is held as 361,267/65,536, short by about 0.55 ppm, and the shortfall accumulates | U (small) |
| Explicit format | By speed and length: 4 bytes of 16.16 at high speed, 3 of 10.14 or 4 of 16.16 at full (`UacRateFeedback`) | The first value shifted until near nominal, the shift kept until a value leaves the range (3395-3414); a second correction for Tenor chips | W for devices that get it wrong; U is the specification's |
| Accepted range | Nominal within one eighth, and the endpoint's capacity | 7/8 to 5/4 of nominal (3409), capacity not checked | U |
| Feedback lost | The stream ends at 1 s before the first value and 200 ms after, unless the stack held the URBs or refused a start frame (`uacwatch.h`, `UacPlanFbRefused`) | The last value is kept for ever | Neither is the specification's: question 351 |
| Implicit | Not run: such an alternate is left out (`Runnable` 246) | Pairing by usage bits, next interface, vendor rules and a table (`ImplicitFb` 1234); cadence from a running average of the capture packets (3440-3458) | W, the only one. Its class pairing is usable; its average is not the packet counts mirrored (question 352) |
| An adaptive source's Ff | Yes, UAC1 (`uacconv.h`, its head) | No | U |

### 3.5 Controls, streaming, errors, latency

| | U | W | Better |
|---|---|---|---|
| Volume | Device dB within its ranges, never above 0 dB, master or channels, software gain where a unit cannot, levels kept, a level engine tested with a fake device (`uaclevel.c`) | At attach unmutes and sets every unit of a path to 0 dB or the nearest (`InitPath` 857); the volume of the unit nearest the jack; a mute of a channel-volume unit by the minimum (982-985). A mute or volume write that fails ends the path's set-up (a range that cannot be read skips that unit's volume alone), and `AudioFinish` ignores it | U, by a wide margin |
| Capture level and source | Not written to the device yet (graph only) | Level and input chosen | W |
| Processing, effect and mixer units | Passed over | Passed over | Equal |
| Isochronous errors | A lost interval ridden out up to 1 s, a refused start frame resynchronised at explicit frames, lag behind the bus found (`uacplan.c`: `UacPlanDataDone`, `UacPlanResyncFrame`, `UacPlanBehind`) | Errors counted; a transfer refused by `UsbSubmit` ends that transfer; a late completion adds one transfer to the queue (3324) | U in recovery; W's growing queue is a good idea U lacks |
| Latency | 32 ms queued (16 to 128), 4 ms a transfer, a real-time worker with a fairness rule (`uacplan.h`, its section 19) | 48 ms (24 to 96), 8 ms a transfer, packets made in the completion | U: lower, and measured by its author |
| Unplug | Gate, hold and drain, worked out against 98 SE's removal order (its design sections 25, 29, 30) | `QuiesceStream` 3733 drains submitters, then callbacks, then the notice to the client | U against a real system; W's drain waits without a bound (record 0014, 12.4) |
| Device reset | None found by search | Stops, then restores levels, format and the running state (`AudioRestoreDevice` 4933) | W |

### 3.6 MIDI

| | `usbmidi` | W | Better |
|---|---|---|---|
| Parser | Only a MIDI 1.0 header, the jack graph, cable names, MIDI 2.0 alternates passed over for the 1.0 one (`msdesc.c`) | Endpoint counts, cables by the class endpoint descriptor (`ParseMidi` 1774) | `usbmidi` |
| Endpoints and ports | Up to four endpoints and 32 ports a direction (`UmMapPorts`) | One OUT and one IN, the first interface only (`MidiCreate` 1579); one sound device a port, at most eight | `usbmidi` |
| Encoder | Undefined status refused, running status, SysEx ends as the table has them (`umpkt.c`) | The same; an undefined status sent as one byte | `usbmidi` |
| Output full | The caller is told what was taken | The event is dropped in silence (`MidiPut` 4427): part of a SysEx can go missing | `usbmidi` |
| Stalls and errors | IN and OUT pipes reset by the worker, retries 100 ms apart, dead after ten (`umusb.c` 498-560, 694-780) | A stalled IN is never submitted again until input is turned off and on; any other error submits at once (4665) | `usbmidi` |
| MIDI 2.0 | None | UMP on alternate 1, discovery, function blocks, conversion both ways (1643-1772) | W only; its bodies name Linux (question 357) |
| Vendor MIDI | Roland, waiting | Nine protocols | W; held |

### 3.7 Evidence

| | Real device | Real device in a guest | Simulators |
|---|---|---|---|
| `uac2` | 98 SE on a real PC: two CX31993 dongles, its author's report, what was exercised not recorded | Creative X4 on XP and 7: 30 s play on both, capture at half speed on XP; X4 and X1 on XP x64, play and record; a replay of the ALC4080 | Eight or more layouts on 98 SE, ME, 2000 to 8, most passing (8 channels under NUSB fails) |
| `uac1` | Sound Blaster Play! 2 on a real 98 SE PC: play at 48 and 44.1 kHz, volume, mute, record, replug | The Play! 2 and a Logi headset; **here**: `rdcuuac1.sys` played QEMU's `usb-audio` on 98 SE under rdc-usb-windows's xHCI, recording not read (`docs/testing/uac1-test-driver-w98se.md`) | Eight formats and more |
| `usbmidi` | None | A UM-ONE opened on 7, no bytes moved | Several layouts on 98 SE to XP, loopbacks passing; 98 SE replug fails by a limit of 98 SE |
| W | None ("not with real USB sound devices", `MANUAL.md`) | QEMU's `usb-audio` on NT | Its own models on four controllers in DOS and Windows 3.1: every format, explicit feedback within 2 ppm of the device, implicit within 100 ppm, UAC3 and BADD at 16 and 24 bit, MIDI 2.0 |

So the maintainers' view is confirmed: `uac2` has met real devices and Windows' own systems; W has met none, though its device models reach more class forms and are the only means to test UAC3, BADD, implicit feedback and MIDI 2.0. **UAC3 and BADD are untested on any device by either project.** U's known failures on 98 SE (first-plug freezes, unplug stops, its `open-items.md`) remain its own and come with it (record 0015, section 5.7).

### 3.8 Defects and Linux-following parts of W, for an arrival

Beyond record 0014, section 12.4, each read in source:

1. `ClockRates` 1144, `for (r = mn; r <= mx && ...; r += rs)`, has no guard against a wrap. A range with minimum 1, maximum 4294967295 and step 2147483648 never yields a standard rate and never ends, at the attach, in the worker: a device's answer alone causes it.
2. An alternate whose endpoint cannot carry the rate is used, its packets cut (3.2).
3. A multiplier and a fixed clock at another rate are played wrong (3.3).
4. A second stream moves a clock already in use (3.3).
5. One failing feature-unit request ends a path's set-up (3.5).
6. The last alternate's terminal decides the path (3.1).
7. A stalled MIDI IN is dead, a full MIDI ring loses events (3.6).
8. `ClockHasRate` 1011 reads at most eight ranges and takes a rate of a later one as absent; `SetRate` then falls back to any valid clock.

Bodies that name Linux beyond question 210's list: in `usbaudio.c`, `ImplicitFb` (1232), `FocusriteRateOk` (1082), `ClockRates` (1114), `VolQuirks` (768), the feedback detection in `XferDone` (3385), the mixer quirks (2000) and the vendor sub-drivers (2459); `rtsxusb.c` names the driver whose programming model it follows (9-11). Facts and constants are question 210's; bodies are question 353's.

## 4. One audio core, the best parts of each (question 350, answered)

### 4.1 What it replaces

Record 0014, section 3, keeps two bases, `usbaudio.c` as the core and `uac2` as the WDM binary, "merged later". Reading both, that later merge would replace most of `usbaudio.c`: about 2,000 of its 5,016 lines are held vendor and quirk parts, and section 3 finds its descriptor model, rate choice, clocks, volume and error handling the weaker side. So the merge is the arrival: **one core from the start, in pure modules taken from usb-wdm-free's shared files (already here, as arrived with `uac1`), extended by what only `usbaudio.c` has, UAC3 marked untested** (maintainers: "One core from the start (Recommended)"; question 350). It changes questions 9 and 22 for audio: `usbaudio.c` is a source of parts, not the core's base, and no second audio base is kept for a later merge. It replaces the audio parts of record 0014, sections 3 and 8; the rest of that record, video and the engine's part among them, stands.

Not carried as a file: `usbaudio.c`. What comes of it comes as section 4.2 lists, each part a range with its reason or a module written here over its facts (question 353), never its held parts; the candidate of record 0014, section 8.1, is then only those parts and the engine's and synthesizer's files.

### 4.2 The modules

`src/class/audio`, C only, pure but for the stream engine, built from one source for DOS and for Windows. Names in the `rdcu` 8.3 form are proposed with the arrival.

| Module | Base | Taken from the other |
|---|---|---|
| Descriptor model: one function for 1.0, 2.0 and 3.0, the version at run time (`UAC_V1` goes) | `uacdesc.c`, `uac1desc.c`, `uac1model.c` | UAC3 and BADD parse, cluster descriptor read and power domains written over W's facts, marked **untested** |
| Alternates and rates | `uacplan.c` | A clock that answers CUR only; interval and channel limits as queries, not constants |
| Clocks | `uacusb.c`'s walk, claims and set sequence, cut out of the WDM file as steps over a request hook | W's selector order |
| Rate and feedback arithmetic | `uacrate.c` | Format detection (facts), off for a device that conforms; implicit feedback |
| Feedback loss | `uacwatch.h` | A policy of the host (question 351) |
| Formats | `uacconv.c` | W's Type I list for UAC2 and UAC3 |
| Volume and mute | `uacvol.c`, `uaclevel.c` | W's ranges and corrections, as facts |
| Capture source and level | `uaccap.c` (read-only today) | W's selector and input list and its write path |
| Stream engine: queue, resync and lost-interval rules | `uacplan.c`'s decisions, over the lower edge | W's growing queue |
| Device reset | - | W's order (`AudioBeginDeviceReset` and after), as a design |
| MIDI 1.0 | `umpkt.c`, `msdesc.c`, the port map | - |
| MIDI 2.0 | Written from the specifications (question 357) | W, as evidence only |
| Engine and synthesizer | `aeng.c`, `synth.c`, unchanged (questions 12 and 218), over the stream operations | - |

On top, for Windows 98 SE and later, the WDM front end: `uacwdm.cpp`, `uacusb.c` less what moved, `uacco.c`, `usbmidi.cpp` with `umusb.c`; for DOS, the glue of question 218. `uac1` stays a test driver (record 0015) until this driver has played `usb-audio` on 98 SE, then leaves.

What the contract must give, each noted before or new: the isochronous slice of the adapter (task 1.3), a packet's length and status in the completion, **a bus frame query and an explicit start frame** (the adapter answers no start frame, record 0008, question 50; `uac2`'s recovery needs both), a distinct failure when bandwidth is refused.

### 4.3 Order

1. Host tests of both parsers and of the arithmetic on one vector set (section 5), from files already here: they settle disputed rows by result.
2. The pure modules, one at a time, each held to its source's vectors, the run-time version last.
3. The MIDI 1.0 core.
4. The isochronous slice, the stream engine, then the WDM front end and the DOS glue.
5. UAC3, BADD and implicit feedback, marked untested, off until the models or a device read them. Vendor modules last, if question 353 and an exception open them.

## 5. Test plan

**Host, with no device.**

- One table of vectors in `tests/host`, run on every parser: the built-in layouts of usb-wdm-free's `desctest.c`, `uac1test.c`, `captest.c` and `voltest.c`, and layouts written from W's models as facts. The captured sets (`alc4080`, `cx31993m`, `logi0a64`, `play2`, `sbx1`, `sbx4`, `brio100`; `umone2`, `umtab` for MIDI) are read from a usb-wdm-free checkout, each held to its blob's SHA-256, none tracked, until the maintainers have looked at them and said which come in (question 356; section 5.1).
- Vectors that fail before and pass after each defect of 3.8 (the endless range with a bound on the test's time); rates and feedback at 44.1, 48, 88.2, 96 and 192 kHz on both speeds over 10 s of packets; feedback late, empty, short, 10.14 at high speed, 16.16 at full; a synchronous playback endpoint with a second isochronous endpoint present; implicit feedback mirrored packet by packet; two streams on one clock; a stalled MIDI IN; a full MIDI ring.
- Altered copies, each caught.

### 5.1 The nine captured sets, and the choice

Question 356: (maintainers: "I look first (Recommended)"). Each set is a device's own descriptors as a request read them, in usb-wdm-free's `src/audio/uac2/testdata`, but `brio100` (`src/video/uvc98/testdata`) and the last two (`src/audio/usbmidi/testdata`). Bytes are the binary files; text files beside them (a decode, strings, a hub report, a README) are not needed by a test. The bytes hold no serial number; some strings sit in text files only.

| Set | Device | Bytes (files) | What it covers | Why it is useful | Choose |
|---|---|---|---|---|---|
| `sbx4` | Creative Sound Blaster X4, 041E:3278 | 1,143 (`config0.bin`), 1,044 (`xpconf.bin`), 18, 10 | UAC2, high speed: stereo to 8 channels out at 16 and 24 bit, asynchronous with a feedback endpoint; a second, S/PDIF output with a non-PCM alternate; capture as an implicit-feedback source; HID, CDC and other functions; XP's own cut of the configuration | The fullest UAC2 layout here, several functions and several streams, and the `xpconf.bin` a split parent shows | In |
| `sbx1` | Creative Sound Blaster X1, 041E:3286 | 707, 18, 10 | UAC2: small packets and larger ones of the same format (16 and 24 bit), feedback, implicit-feedback source | The choice of the smallest alternate that fits a rate | Later |
| `cx31993m` | CX31993 with MAX97220 dongle, 3302:12C3 | 285, 18 | UAC2: 16, 24 and 32 bit, adaptive, no feedback; volume per channel, no mute, an extension unit on the path | Adaptive playback and volume without mute; the dongle users report | In, emulated only (below) |
| `alc4080` | Realtek ALC4080 on a board, 0B05:1B9B | 3,619, 18 | UAC2 of an on-board codec: five or more streaming interfaces, 8 or 12 alternates each, 2 to 8 channels, 16, 24 and 32 bit, several outputs and inputs | The multi-output case where `usbaudio.c` takes the last terminal; the largest parse | In |
| `play2` | Creative Sound Blaster Play! 2, 041E:323D | 273, 109 (HID report), 18 | UAC1, full speed: 16 bit at 44.1 and 48 kHz both ways, asynchronous OUT with a feedback endpoint of 3 bytes | Explicit 10.14 feedback at full speed; the device that has been read on a real machine | In |
| `logi0a64` | Logi USB Headset, 046D:0A64 | 280, 142 (HID report), 18 | UAC1: mono capture of five rates, stereo playback of seven rates, adaptive, 768-byte packets | Many discrete rates, different each way | Later |
| `brio100` | Logitech Brio 100, 046D:094C | 2,453, 18 | UVC 1.0 (YUY2 and MJPEG, 19 sizes each, 11 alternates) and a UAC1 microphone of three rates, one per alternate | The only set that also serves the video core, and an audio function beside another class | In |
| `umtab` | Roland UM-ONE mk2, 0582:0168 (TAB) | 101, 18 | USB MIDI 1.0: one cable, bulk 64 each way, embedded jacks | The standard MIDI parse and its smallest form | In |
| `umone2` | Roland UM-ONE mk2, 0582:012A (an earlier capture under Roland's own driver; the switch was said to be TAB, which descriptors cannot show) | 67, 18 | A vendor interface (class FF), bulk or interrupt by alternate, Roland's own descriptor | Not a class device: what a MIDI 1.0 parser must refuse; its driver part waits (question 23) | Later |

**Followed up by the maintainers.** Asked which sets come in: (maintainers: "cx31993 had a bsod issue before. What about the rest, let's connect the most useful ones."). Asked which real devices can be attached: (maintainers: "UAC2 device with feedback"), (maintainers: "UAC1 headset or sound card"), (maintainers: "USB MIDI interface"), models not named. Read as: `sbx4`, `alc4080`, `play2`, `umtab` and `brio100` come in; `cx31993m` does not, unless the maintainers say otherwise; `sbx1`, `logi0a64` and `umone2` are left to a later choice. Which five are the most useful is this reading, not the maintainers' words. A set that comes in is a change of its own, with its provenance row and a SHA-256 check against usb-wdm-free's blob; until then each is read from a checkout, untracked. The rows of section 5 that rest on `cx31993m` (adaptive playback, volume per channel with no mute) are met by layouts written here as facts, and by `alc4080`, whose playback endpoints are adaptive. **Then:** asked whether the CX31993's descriptor bytes come in as an emulated-only test case: (maintainers: "Yes, emulated only (Recommended)"). So `cx31993m` comes in as the sixth set, its descriptors for host vectors only; the recorded levels stay as question 384 has them, and the real device is never passed through (rule 1).

#### The CX31993 stop the maintainers mean: the host's

The four devices put to them being the Creative Sound Blaster X4, the Sound Blaster Play! 2, the Roland UM-ONE and the Logitech Brio 100: (maintainers: "I can connect the 4 devices later. the cx31993 BSOD happened on the host machine itself due to rapid requests."). The host stopped, not a guest, so it is a different stop from Windows 2000's below.

xHCI98's `docs/contributing/runs/run-50.md`, "50.9" (3.6.0.0, commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`) records it, and the cause as far as it was read:

- **When:** twice, with two USB-C dongles that usb-wdm-free's `README.md` (note s) calls CX31993 (3302:3366, 55 s into a stream, and 06CB:1595, 17 s into one), passed by QEMU `usb-host` to an XP SP3 guest, bound to WinUSB on the host, `isobsize=1,isobufs=64`. The second capture ends inside a steady stream, with no interface change and no completion error.
- **What:** host bug check 0x139, parameter 1 = 0xA, a control-flow-guard check on an indirect call; the two stacks the same: a user-mode `DeviceIoControl` into `WinUSB.SYS`, `Wdf01000.sys`, `ucx01000.sys`, `USBXHCI.SYS`, the failure in `ntoskrnl.exe`. Windows' own host stack on the path that submits QEMU's isochronous transfers, "No code in the guest can reach it"; whether the host's build (an Insider build) has a part is not known.
- **The rate:** one packet a transfer is about 8,000 host transfers a second for a high-speed endpoint. The dumps do not name the rate as the cause; the maintainers' words do, and `isobsize=1` is what they have in common. With `isobsize=32` the host did not stop, and nearly every OUT transfer was refused ("-2 INVALID_PARAM", 2,714 times), the guest reading a pass. The run concludes: "`isobsize=1` crashes the host and `isobsize=32` delivers nothing", and moved real-device sound to a machine with no host stack between.
- **What it was not, by that reading:** control requests. The stop was isochronous submission, so pacing a driver's control requests (question 360) would not have prevented it.

**Rules for every real-device reading of this section.** Rules 1, 2, 4 and 5 are as relayed from the maintainers. Rules 3, 6 and 7 are precautions inferred from the run above, taken under the maintainers' standing instruction (section 7), not the maintainers' words, and stand until they confirm or change them: **Confirmed by the maintainers**, the precautions put to them as: no `isobsize=1` for high-speed audio by passthrough; the Play! 2 only with their word in that session; the host's error count clean; the X4 on a real machine first: (maintainers: "Confirm all (Recommended)"). So rules 3, 6 and 7 are now theirs.

1. The real CX31993 (any of them: 3302:3366, 3302:12C3, 3302:336A, 06CB:1595) is never passed through and never sent a request; it is read emulated only.
2. No rapid or stress loop to any real device by passthrough: rate changes, seeks, starts and stops, volume ramps, and control-request storms stay on emulated devices.
3. **No `isobsize=1` on a high-speed isochronous OUT endpoint by passthrough, at all** (a precaution; the X4 and any high-speed UAC2 device): the only setting that carried such a stream through WinUSB is the one that stopped the host. The Play! 2 at full speed (1,000 packets a second) ran `isobsize=1` with no stop in usb-wdm-free's legs; it is the same host path, so it too needs the maintainers' word in that session.
4. The maintainers are asked before each session, with the device, the settings and the plan, and the session ends when they say.
5. No host driver is rebound, installed or removed without their word.
6. A guest's pass decides nothing; the host's libusb error count does. Every step counts it.
7. A high-speed audio device is read first on a machine that plays it straight into this project's drivers, no host stack between, as the run above decided for the CX31993.

#### What usb-wdm-free's records say of the CX31993 and a stop of Windows 2000

| What | System, device | Where it stopped | Cause as read there |
|---|---|---|---|
| STOP 0x1E (C0000005) on Update Driver from Windows' own USB audio driver to `uac2` (3 of 3), and on Disable then Enable of a working `uac2` (1 of 1) | Windows 2000 SP4, QEMU, Windows' EHCI, the **simulated** `cx31993`; not a device | In `usbhub20.sys`, answering a Plug and Play query PortCls sends from `PcAddAdapterDevice` | "The stop is not in `uac2`'s code"; a device already used and still plugged in. Avoided by asking for a restart on Update Driver (from its 0.1.6); Enable after Disable still stops (`docs/status.md`, its 2000 rows and "Known issue: Windows 2000 stops"; `docs/testing/<d>-uac2-2000-stop.md`) |

No other stop screen with a CX31993 was found by a search of its documents for STOP 0x1E, STOP 0x7E, "BSOD" and "blue screen". Its other CX31993 reports are not stops of Windows: pops under load on XP x64 (the queue, above; a user's device); a real device (3302:336A) on 7 x64 that stopped answering control transfers and left xHCI98's controller failed, rough playback and silence, cause not settled, no stop screen (`docs/testing/<d>-uac2-device-stops-answering.md`); Windows 10's own `usbaudio2` failing with code 10 on the simulated `cx31993m`. Two stops it records are not the CX31993's: STOP 0x7E on XP with the real Creative X4 (once, not repeated in later builds), and once 35 s after a replug of a simulated `x4full`, the driver not named; its `README.md` keeps "can, rarely, end in a blue screen" as a known issue of `uac2` on XP. The maintainers have said their stop is the host's (above), so the Windows 2000 row is a different stop, kept here as a fact of `uac2`.

#### Real devices, in order of use, under the rules above

The maintainers can attach the four devices put to them, "later" (above). The order is by how little the host is asked of: bulk first, isochronous last, and by what each proves. The table's host findings are that project's, on a Windows host with QEMU, none repeated here; no host device or driver is touched by this record, and any binding of a host device is the maintainers' step.

| Order | Kind the maintainers named | Suggested device | Why | What usb-wdm-free found about passing it through QEMU on a Windows host |
|---|---|---|---|---|
| 1 | "USB MIDI interface" | Roland UM-ONE mk2, 0582:0168 | A standard MIDI 1.0 function, the first by the rules (bulk, no isochronous stream); bulk, so no isochronous limit; set `umtab` is its own | Bound to WinUSB (0582:0168 after the rebinding, 0582:012A under Roland's own driver); on 7 x86 in QEMU the composite parent, `usbaudio` and then `usbmidi` started, open and close returned 0, **no MIDI byte sent and no loopback**; on 98 SE the run with no project driver installed ended in a fatal exception in 98's own audio install; the replug limit of 98 SE stands |
| 2 | "UAC1 headset or sound card" | Creative Sound Blaster Play! 2, 041E:323D | Full speed, 10.14 feedback of 3 bytes, both directions, read on a real 98 SE PC; set `play2` is its own | Bound to WinUSB; QEMU's default `isobsize=32` had every OUT transfer refused while the guest reported PASS, so the **host's error count decides**; **rule 3: only with the maintainers' word** for the setting; `isobsize=1,isobufs=32` passed every step under xHCI98 on `qemu-xhci`; under QEMU's UHCI no setting carried both directions (IN starved, OUT packets dropped), the passthrough path the likely limit, not proven; stream errors on return to alternate 0, one a stream |
| 3 | Put to them with the four; a camera and microphone | Logitech Brio 100, 046D:094C | Video and a UAC1 microphone; isochronous IN, a wide stream; set `brio100` is its own | In usb-wdm-free's legs: 160x120 YUY2 passed under xHCI98 in some sessions, 320x240 and above and 2000 mostly failed (high-bandwidth packets fail on the host side of the passthrough); under NUSB's EHCI no frame, the host's `usb-host` restarted the stream 275 times in one capture; a hang of the guest at 640x480. Isochronous IN only, no OUT stream |
| 4 | "UAC2 device with feedback" | Creative Sound Blaster X4, 041E:3278 | Feedback endpoint, several streams, S/PDIF, capture with implicit-feedback usage; set `sbx4` is its own | **Rule 3 and rule 7: a machine first, not passthrough; no `isobsize=1`.** Its functions bound on the host, not the composite parent: **WinUSB** through stock libusb refuses the OUT transfers, whose packets are shorter than the endpoint's maximum (`winusbx_submit_iso_transfer`: "-2 INVALID_PARAM"; `docs/testing/<d>-uac2-winusb-boundary.md`). With **libusbK** it played on 7 x86 and XP (`isobufs=16`, EHCI), about 0.3 per cent of a 30 s stream's data lost between QEMU's EHCI and its host ring in one soak, and capture on XP at half speed as with the simulator; a later build of the same project (its emulator fork, devices bound to WinUSB) played and recorded the X4 and the X1 on XP x64 under xHCI98. `docs/design/uac2.md` 695: an audio composite's passthrough once called shut, "libusb could claim only some of the interfaces"; its 1114: the real X4's 3 s play completed 6 of 8 buffers under xHCI98 in QEMU and 8 of 8 under XP's own EHCI, cause not read |

A DIN loopback cable, or a second MIDI device, is needed to move a byte through a UM-ONE; none was used. `docs/design/uvc.md` 817 asks for passthrough for cameras and for `-display none`, since isochronous timing in QEMU suffers with a display; the Brio 100 is one of the four, used for IN streams only.

### 5.2 On emulators and on devices

**On QEMU, emulator readings and called that,** the same models under every driver:

| Model | What it adds |
|---|---|
| QEMU `usb-audio` | UAC1, the device Windows' own driver stops on |
| `dev-uac.c` (UAC1 and UAC2, every format, feedback in the wrong format, implicit feedback, MIDI in), `dev-uacx.c` (UAC3, BADD, MIDI 1.0 with several cables, MIDI 2.0) | The only models of UAC3, BADD, implicit feedback and MIDI 2.0; written for QEMU 8.2, in a QEMU of their own (question 359) |
| usb-wdm-free's `uacemu.py`, `uac1emu.py`, `midiemu.py` over usb-redir | Devices as captured, unplug while playing, drift to be added |
| `dev-userial.c`, the model `usb-rtsx` | Serial and card readers |

Each driver (`rdcuuac1.sys` as it is; usb-wdm-free's `uac2` image as a control; the new core later; W on DOS for the cases its author passed) under rdc-usb-windows's xHCI, EHCI, UHCI and OHCI on 98 SE, 2000 and XP, and the DOS driver: playback and recording with the tone measured in windows (as W's `wavan.py`), malformed packets counted, frames against the device's clock at plus and minus 600 ppm, volume and mute, unplug while playing, replug, two streams.

**A real device, when the maintainers attach one,** by the rules of section 5.1 (the X4, Play! 2, UM-ONE and Brio 100, "later"), by `usb-host` or on a machine; none is claimed here. A device with an asynchronous endpoint, one with implicit feedback and one UAC3 or BADD device would each close a row that nothing today closes.

## 6. Roadmap tasks, ranked

| Rank | Task | Needs |
|---|---|---|
| 1 | 7.6 The vector set and host tests of both audio code bases, the defects of 3.8 pinned | Nothing; the captured sets as the maintainers choose (356) |
| 2 | 7.7 The QEMU readings of `rdcuuac1.sys` and of usb-wdm-free's `uac2` image on the models | A QEMU with the models (359) |
| 3 | 9.1, 9.2 `usbcom` (record 0013) | 1.4 on Windows |
| 4 | 11.1 `usbprn` | A record; 1.4 |
| 5 | 7.8 The merged pure modules, section 4.3's order | 7.6 |
| 6 | 7.9 The MIDI 1.0 core and `usbmidi`'s front end | 1.4 on Windows |
| 7 | 1.3's isochronous slice, with the frame query and start frame | rdc-usb-core; record 0008 |
| 8 | 7.10 The stream engine, `uac2`'s front end, the DOS glue | Ranks 5 and 7 |
| 9 | 8.1 to 8.3 and `uvc98` | Rank 7; the video core |
| 10 | 13.1 The Realtek USB card readers | Task 3.3's unit core |
| 11 | 7.11 UAC3, BADD, implicit feedback (MIDI 2.0 not scheduled) | Rank 8; 352; models or a device |
| 11 | Request pacing (360), with 7.8 and 7.10 | 7.6 |
| 12 | Vendor audio, MIDI and cameras | 353 with an exception of question 210; 212 |

## 7. Questions

Each is also a numbered question of `docs/roadmap.md`. The delegated ones are decided under the maintainers' standing instruction (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, not a pick of the maintainers, an independent review agreeing.

- **350. One audio core or two.** (a) One core from the start, the modules of section 4.2: usb-wdm-free's pure files the base, `usbaudio.c`'s own parts taken into it; questions 9 and 22 changed in that, and record 0014, sections 3 and 8, replaced by section 4; (b) as decided: `usbaudio.c` the core, `uac2` the WDM base, merged later; (c) as (a), the WDM binary kept on usb-wdm-free's tree until the merge is tested. **Recommended: (a)**: the merge is done once, and section 3 finds most of one side replaced. **Answered by the maintainers** (maintainers: "One core from the start (Recommended)"), as relayed with it: usb-wdm-free's pure files as the base, WINUSB 1.4's unique parts added, UAC3 marked untested: (a).
- **351. When feedback stops.** (a) The core keeps the last good rate, counts and reports the loss, and each host chooses to end the stream (as `uac2`, the WDM default) or play on (as `usbaudio.c`); (b) always end; (c) always play on. **Recommended: (a)**: the specification names neither. **Decided under the standing instruction:** (a).
- **352. Implicit feedback.** (a) Pairing by the endpoint's usage bits and the class's interface rule, each capture packet's count mirrored to playback (USB 2.0, section 5.12.4.3), `usbaudio.c`'s device table as facts later; (b) `usbaudio.c`'s average as it is; (c) not done. **Recommended: (a)**. **Decided under the standing instruction:** (a), off until read on the models or on a device.
- **353. Linux-following bodies beyond question 210's list.** (a) Question 210's rule applies to any body whose comment names the Linux function it follows, in whatever file (3.8's list); facts, constants and tables come; each such body waits for an exception or is written again from the specification; (b) only the files 210 names; (c) all come. **Recommended: (a)**: the rule is about bodies, not files. **Decided under the standing instruction:** (a); `rtsxusb.c`'s bodies are read against this before any arrival.
- **354. The Realtek USB card readers.** (a) Scheduled after record 0016's unit core, in the manufacturer set (question 13 changed); (b) kept in view; (c) never. **Recommended: (a)**: good code, and the one driver of WINUSB 1.4-pre of this kind not decided. **Answered by the maintainers** (maintainers: "Schedule it (Recommended)"), as relayed with it: after the storage unit core, in the manufacturer set rather than the default set, the 32-bit length check fixed on arrival: (a).
- **355. Tolerance of descriptors.** (a) Bounds as `U` has them; a fault in one alternate disables that alternate; a function is refused only when its framing cannot be followed or its entities cannot be walked; (b) the whole function refused, as `U` (a wrong entity total refuses it, `uacdesc.c` 236); (c) `W`'s. **Recommended: (a)**: a wrong total in a header whose stream is sound is not a reason to give no sound. **Decided under the standing instruction:** (a), each refusal kept being a recorded row.
- **356. Captured descriptors and devices.** (a) The maintainers look at the nine sets of section 5 and say which come as test data, and which real devices they can attach; until then read from the checkout by hash; (b) all brought; (c) none. **Recommended: (a)**: question 235's rule. **Answered by the maintainers** (maintainers: "I look first (Recommended)"), as relayed with it: the maintainers review the nine sets and say which come in; until then they are read from the checkout, untracked; the devices they can attach are said separately: (a). The sets: section 5.1. **Followed up by the maintainers.** Asked which sets come in: (maintainers: "cx31993 had a bsod issue before. What about the rest, let's connect the most useful ones."). Asked which real devices can be attached: (maintainers: "UAC2 device with feedback"), (maintainers: "UAC1 headset or sound card"), (maintainers: "USB MIDI interface"), models not named. Read as: `sbx4`, `alc4080`, `play2`, `umtab` and `brio100` come in; `cx31993m` does not, unless the maintainers say otherwise; `sbx1`, `logi0a64` and `umone2` are left to a later choice. Which five are the most useful is this reading, not the maintainers' words. Then, the four devices put to them being the Creative Sound Blaster X4, the Sound Blaster Play! 2, the Roland UM-ONE and the Logitech Brio 100: (maintainers: "I can connect the 4 devices later. the cx31993 BSOD happened on the host machine itself due to rapid requests."). So the stop they meant was the host's, not the one in Windows 2000; the rules for a real device are section 5.1. Then, asked whether the CX31993's descriptor bytes come in as an emulated-only test case: (maintainers: "Yes, emulated only (Recommended)"), and the precautions confirmed (maintainers: "Confirm all (Recommended)"; section 5.1).
- **357. MIDI.** (a) `usbmidi`'s pure parts the MIDI 1.0 base; MIDI 2.0 written from the MIDI 2.0 and USB MIDI 2.0 specifications after it, `usbaudio.c`'s as evidence only; (b) `usbaudio.c`'s MIDI as the core's; (c) no MIDI 2.0. **Recommended: (a)**. **Decided under the standing instruction:** (a), MIDI 2.0 not scheduled.
- **358. The order of what is left of usb-wdm-free.** (a) As section 2; (b) audio first; (c) another order. **Recommended: (a)**. **Answered by the maintainers** (maintainers: "Serial, printer, audio/MIDI, UAC2, webcam, tablet (Recommended)"): (a).
- **359. WINUSB 1.4-pre's test models.** (a) Built into a QEMU outside the repository, cited by SHA-256, the build and lines in the test record, none tracked; (b) tracked here; (c) written again here. **Recommended: (a)**: `dev-userial.c` states GPL-2.0-or-later (QEMU), `dev-uac.c` and `dev-uacx.c` state nothing, and a model is a tool. **Decided under the standing instruction:** (a).
- **360. Whether the audio core paces its requests to the device.** A device, or the host's stack, can be flooded by volume ramps, clock and level polls, and rapid starts and stops; usb-wdm-free's `uac2` sends about five control requests and two SET_INTERFACEs a start and stop, as fast as a client asks, one at a time (`<d>-uac2-device-stops-answering.md`, section 2), and its record recommends a deferred alternate 0 and a state that stops sending to a device that does not answer. (a) Pacing in the core, host-set: one control request outstanding a device; volume and mute writes coalesced, the latest value sent, at most one a unit in 10 ms, the last value always sent; no periodic poll of the clock or of levels while nothing changes, and change polls at 1 s or more; the alternate kept for 200 ms after it is selected and released 2 s after a stop, each a documented setting; after a request times out the device is marked as not answering, nothing more is sent, the failure is reported and only a new arrival clears it; the isochronous rate is the device's, not paced; (b) none; (c) a fixed pause after every request, as `usbaudio.c`'s `CtlDelay` (1 to 5 ms) has it for listed devices. **Recommended: (a)**: it bounds what one client can send, costs no latency at a first write, and (c) helps only devices already listed; it answers a flood of control requests, not the host stop of section 5.1, which was isochronous submission. **Decided under the standing instruction:** (a), the figures to be read on the emulated devices before they are kept.

## 8. What changes, what stays, how it is tested

By this record's commit: this record; `docs/design/README.md`; the roadmap's Phases 7, 11 and 13 and questions 350 to 359. By the commit of the maintainers' answers: this record, record 0014 (notes to its Decided, sections 3 and 8), record 0015 (a note to its Decided), and the roadmap (questions 9, 13 and 22, tasks 7.1, 7.5, 7.8, 11.1 and 13.1, the decided list). Every other document stays. Nothing here is code; the text check holds it to ASCII and CRLF.

## 9. As made: the pure modules (task 7.8)

What each module does beside its source, as section 4.2 asks. The modules are `src/class/audio`, made by `scripts/arrival-audio/audio-ranges.json`; the readings, `docs/testing/audio-vectors.md`.

### 9.1 Clocks (`rdcuauck`)

`uacusb.c`'s walk, claims and set sequence, cut out of the kernel file. A request hook takes the place of the URBs and the caller serialises the calls and owns the storage; the hook answers done, refused, or that the device does not answer, after which the call under way sends nothing more. Kept: the selector's current input first, a multiplier read and used only at 1/1, a source that cannot be set used only at the rate it runs, the claims. Changed:

- The 32-bit sum that wraps for a step wider than the span, from below 8 kHz, is not formed; that range adds no stepped rate.
- A source that refuses a RANGE request, the count's or the whole, is used at its current frequency alone; one whose answer is malformed is not used (question 385).
- The first 32 of more subranges are used (question 386).
- A selector is read back after it is set, and a stream is refused when it did not move.
- A path that carries the rate and is another stream's is told from no path.

A walk enters at most 64 entities, 16 deep, none twice on one path, so its requests are bounded whatever the descriptors and the answers are.

### 9.2 Tolerance (question 355)

An alternate is left out, and the rest of the function stands, for: a malformed or doubled class descriptor of it, a short endpoint, no alternate 0 before it, a second alternate of its number, a class-specific descriptor with no subtype in it, a second alternate 0, another class or protocol on an interface of the function, an alternate of the AudioControl interface or one that says it is AudioControl, more than 128 alternates (64 for 1.0). A wrong total in the AudioControl header, and an interface the IAD (2.0) or the header (1.0) names that is not there or is not audio streaming, are passed over; the discovery (`RdcuUacFunction`) takes the IAD's word for the function's interfaces and the parser leaves such a one out. `UAC_DESC.Faults` says which of them were met. Still refused, as rows:

| Row | Why |
|---|---|
| A descriptor's length under 2, past the configuration, or the configuration's past the buffer | The framing cannot be followed |
| An interface or IAD descriptor shorter than its form | The framing cannot be followed |
| No AudioControl header, two, one of another release, or shorter than its form | The entities cannot be found |
| A class-specific descriptor with no subtype in the AudioControl interface; an entity of id 0, two of one id, or shorter than its form; for 1.0, a mixer or processing unit whose controls do not fit it | An entity cannot be read |
| An IAD that overlaps the function and is not its own (1.0: one that does not cover every collected interface as it covers the AudioControl one); the AudioControl interface's alternate 0 with another class or protocol, or twice (2.0); two AudioControl interfaces in one function (2.0) | Which interfaces are the function's is not known |

### 9.3 The version at run time

`UAC_DESC.Version` (1 or 2) in place of `UAC_V1`: the layouts of the entities, the form of a feature unit's controls, how a range is read, and whether an alternate lists its own rates. `rdcuaudv` reads it from the AudioControl interface's protocol; 3 is known for what it is and not parsed (task 7.11).

### 9.4 Limits and formats

The numbers the modules had each for itself are in `rdcuauli.h`, unchanged; a host asks for them (`RdcuUacPlanLimits`) and for the reasons an alternate is not run (`RdcuUacPlanWhy`). USB Audio 2.0's Type I formats beside PCM (PCM8, IEEE float, A-law, mu-law) are parsed and offered as 16-bit, converted by `rdcuaucv` as 1.0's are; a playback alternate that names several is run as PCM when it names it, else as the lowest of the others that its layout (the subslot and the resolution) can be; one that names none of them in a layout that `rdcuaucv` converts, Type II and III and raw data are left out. A capture alternate that names more than one format, of whatever kind, may send any of them, and the descriptors do not say which: it is kept with no encoding (`UAC_TAG_NONE`), in no list and no pick, and `RdcuUacPlanWhy` says so; the read-only Audio Data Format control of its interface (USB Audio 2.0, 5.2.6.1.3), asked after the alternate is selected, gives it one when the answer is exactly one format that the alternate names and its layout can be (`RdcuUacEncoding`). A device that refuses the request leaves it out (question 387).

### 9.5 Feedback lost, and feedback in another format (`rdcuaufb`)

**Lost** (question 351). `rdcuauwa.h`'s deadlines, unchanged, kept in one state: bus time of feedback that came back unusable, of data since the last usable value, and the clock; a loss is said when both the bus time and the clock are past (1 s before the first value, 200 ms after). The host's policy, given at the start: end the stream (the default, as `uac2`), or play on. Either way nothing touches the cadence, so the last good rate is kept; the loss and a return are counted, a loss is said once, and a value ends it. A stack that keeps refusing the feedback transfers is a loss that ends no stream, as `uac2` has it. Implicit feedback's counts are its usable values by the same entry.

**In another format** (question 440). Off unless the host turns it on, and then entered only for a value the specification's reading refuses: the one shift, 8 bits either way, that brings it within an eighth of nominal, used after three values in a row agree, given up after eight refused in a row; a value of another size, or a packet outside its bounds, is refused as one, and an empty packet is none. A shifted value passes the same limits, the endpoint's capacity among them. The fact (devices send 10.14 at high speed, three-byte values and per-frame rates) is `usbaudio.c`'s; its body, which names Linux, and its Tenor correction are not here.

### 9.6 Implicit feedback (`rdcuauim`): untested, off

Questions 352 and 441. Nothing is paired until the host asks. A pair: an asynchronous OUT alternate of a 2.0 or 3.0 function with no feedback endpoint, and an asynchronous IN endpoint of implicit feedback usage, of the same service interval and the same clock entity, on another interface, that could itself be run. By the endpoint number first, else on the next interface; of that interface the alternate of the same number, else the only one; two interfaces that fit alike, none. An alternate so paired is run; any other stays left out (`UAC_WHY_NO_FEEDBACK`). Each capture packet's frames become one playback packet's, in order, through a queue of 1,024; a packet that failed, or whose bytes are no whole count within an eighth and a frame of nominal and the playback endpoint's capacity, keeps its place and is filled at the nominal cadence, as are the lead-in and a capture that ran dry. `usbaudio.c`'s device table is not taken (later, question 352).

**Read against USB 2.0, USB Audio 2.0 and USB Audio 3.0** (task 7.8, questions 447 and 990): the mechanism was read in the USB 2.0 specification, section 5.12.4.3 (implicit feedback) and section 9.6.6 with Table 9-13 (the endpoint's usage type, synchronization type and the association of a feedback endpoint); in the USB Audio Device Class Definition for Audio Devices, release 2.0, section 4.10.1.1 with Table 4-33 (usage type 10b, "Implicit feedback Data endpoint") and section 4.10.2.1 with Table 4-35 (the explicit feedback endpoint, usage type 01b, which is not what this module pairs); and in the same definition release 3.0, section 3.11.4.3 (source and sink endpoints: both asynchronous, with data flowing both ways on one clock, is the class's implicit feedback case) and section 4.8.1.1 with Table 4-51 (usage type 10b and the synchronization type). What agrees: the implicit feedback endpoint is a data endpoint of usage type 10b in the direction opposite its data endpoint's (9.6.6; 4.10.1.1; 4.8.1.1); the case used is the first of 5.12.4.3, an asynchronous sink with an asynchronous source endpoint in the group, which 3.11.4.3 states for 3.0 as well; the group's endpoints must take their clocks from one master clock (5.12.4.3; 3.11.4.3); the capture endpoint is required to be asynchronous (line 26), as that case is; and how a rate is derived from the other direction's data rate is implementation-dependent (5.12.4.3). Where `rdcuauim.c` does not match:

- Line 27 refuses a capture endpoint on the playback endpoint's own interface. Sections 5.12.4.3 and 9.6.6 state no interface rule (a group is a set of endpoints), 4.10.1.1 states only the usage type, and 3.11.4.3 names no interface either. A 3.0 AudioStreaming interface names one terminal (4.7.2), so a pair is normally two interfaces and a conforming device is unlikely to meet the rule; one that kept both directions on one interface would be left unpaired.
- Line 27 also requires equal service intervals. Section 5.12.4.3 requires the group's clocks to share a master; neither it nor 9.6.6 nor 3.11.4.3 requires equal service intervals. A 1 ms playback endpoint with a 4 ms capture endpoint is left unpaired.
- Lines 27 and 28 also require the capture endpoint's clock entity to equal the playback endpoint's (`ClockOf`). Section 5.12.4.3's one master clock for the group supports this where the two terminals name the same clock entity, and 3.11.4.3 says the streams share the device's clock; the equality is stricter than the rule, since two clock entities can derive from one master. A pair whose terminals name different clock entities is left unpaired.
- Line 41 pairs on an equal endpoint number; this is 9.6.6's rule for the first data endpoint of a group. A group whose feedback endpoint serves later data endpoints of higher numbers (9.6.6: the first feedback endpoint with a number equal to or less than a data endpoint's) is not paired for those endpoints.
- Line 62 then pairs a capture endpoint on the interface after the playback one when no number matches (line 40's test). Section 9.6.6 says the association is based on endpoint number matching; pairing by interface order is not an association the section defines, and 3.11.4.3 defines none, so it can mirror a capture stream the device did not tie to the playback endpoint.

A 3.0 function is paired too: `d->Version < 2` is the only version test. The mechanism and its rules are the class's own for 3.0 (3.11.4.3, 4.8.1.1), so the two departures and three restrictions above stand for a 3.0 function as for a 2.0 one, and no 3.0-specific test is needed. Linux's generic match tests protocol 0x20 alone and adds no 3.0 pair; that is a driver's rule, not the class's.

The fourth and fifth lines above are where the pairing departs from 9.6.6: the association it defines is not followed for later data endpoints, and interface order stands in for it. The first, second and third are restrictions the class text does not state; the asynchronous pair, the usage type and the one clock are its.

### 9.7 Volume corrections (`rdcuauvq`)

Question 443. `usbaudio.c`'s twelve range corrections, its two devices whose volume is an amplitude, and the nine controls whose dB range its mixer maps give (`src/nt/src/uaquirk.h`, SHA-256 `71abb773e1a617914a4ac23ab67756ff82df1161f036d2d5b1efb8b1c2255208`), as rows; a step in front of the host's request, so the level engine and the capture writes are unchanged and a device that is not listed sends what it sent. A correction that would turn a range over is not made, and a device that answers several subranges is not corrected: neither its range nor the values set and read. Of the mixer maps, the lists of controls to leave alone are not taken, nor the lowest value of two devices that mutes.

### 9.8 Capture writes (`rdcuauca`)

Question 442. Over the capture graph (`rdcuaucp`), which stays read only: the chooser moved to a source, its inner selectors first, each read before and read back after, put back when one is refused or does not move; volume and mute of the source's own controls, one failure not stopping the others (defect 5); the claims asked before each write. Nothing is written at a start: `usbaudio.c`'s 0 dB and unmute at the attach are not taken. A capture range is offered whole, above 0 dB included.

### 9.9 Request pacing (`rdcuaupc`)

Questions 360 and 444: the decisions, with the time and the requests the host's. One request outstanding; a level write waits 10 ms after the last to its unit and carries the latest value, controls by turns, the last value always sent; a poll only after a change, a second apart; an alternate selected at once, kept for 2 s after a stop and 200 ms after it was selected, another alternate waiting the 200 ms; after a timeout nothing more is sent until an arrival makes a new state. The four figures are settings, brought into range (`RdcUsbAudio...` names and their documents come with the front end, task 7.10). **Read on no device, emulated or real**: they are the figures of question 360, to be read before they are kept.

### 9.10 USB Audio 3.0 and BADD (`rdcuaud3`): untested, off

Questions 445 to 447 and 990. **The USB Audio 3.0 and Basic Audio Functions documents are held** and were read; the module's layouts, codes and figures are still facts of WINUSB 1.4-pre's `usbaudio.c` and of its model `dev-uacx.c` (SHA-256 in record 0014 and below), and the read below checks them against the documents' sections and tables. Where the two differ, the document's section and table are named. The vectors are the model's layouts, so they agree with that reading by construction and confirm nothing about a device.

A 3.0 function is written out, in the caller's storage, as the 2.0 function it corresponds to, then parsed by the 2.0 parser, so question 355's rules and every module above hold for it. The channels come from the cluster descriptors by a request hook, at most 32, each asked once. A unit whose channels or work are not read (mixer, effect, processing, extension, rate converter) stands as an Extension Unit: crossed by a playback path, opaque to a capture level. Channel positions are not read. Each power domain is listed, and set to D0 by a call of its own; a function with more than eight is refused. A BADD profile (20h to 26h in the association descriptor) has no class descriptors: its paths, its feature units 2 and 5 (a mute on the master, a volume on each channel), clock 9 and power domain 10 are made, its formats read from the packet size, its rate 48 kHz with no request; the terminals are USB streaming, a speaker and a microphone whatever the profile. A profile whose control interface is said more than once is refused. `RdcuUacOpen` does not open a 3.0 function; the host calls `RdcuUac3Open`, which is the switch task 7.11 keeps off.

**The read** (task 7.8, questions 447 and 990). The documents are held and were read: the Universal Serial Bus Device Class Definition for Audio Devices, Release 3.0; its USB Audio Data Formats, Release 3.0; and its USB Audio Device Class Definition for Basic Audio Functions, Release 3.0, the BADD. The sections and tables below are those documents'. The module is unchanged: its layouts and codes are still WINUSB 1.4-pre's facts, and nothing here is read on a device or on a model.

**What agrees:**

- The class-specific AC header (4.5.2, Table 4-15): 10 bytes, `bCategory` at 3, `wTotalLength` at 4, `bmControls` 4 bytes at 6. The code requires 10 bytes (line 311) and reads the total at 4 (line 312); the 9-byte 2.0 header it writes (`bcdADC` 0200h, total at 6) is the parser's form, which has no category or 3.0 controls. The 3.0 header's own `bCategory` and `bmControls` are not read.
- Input Terminal (4.5.2.1, Table 4-16): 20 bytes, `bCSourceID` at 7, `wClusterDescrID` at 12, `bmControls` 4 bytes at 8. Output Terminal (4.5.2.2, Table 4-17): 19 bytes, `bSourceID` at 7, `bCSourceID` at 8. The code requires those lengths and reads those fields (lines 71 to 83); the terminals' controls, extended terminal, connectors and string are not carried.
- Feature Unit (4.5.2.7, Table 4-31): `bLength` 7+(ch+1)*4, `bmaControls(0)` 4 bytes at 5, four bytes for each channel, the string 2 bytes after them. The code requires 11 or more and a remainder of 0 modulo 4 (line 97), then writes the 2.0 form of 6+(ch+1)*4 bytes, its one-byte `iFeature` in place of the 3.0 two-byte string (lines 98 to 100).
- The subtype codes (4.5.2, Appendix A.15, Table A-15): extended terminal 04h, mixer 05h, selector 06h, feature 07h, effect 08h, processing 09h, extension 0Ah, clock source 0Bh, clock selector 0Ch, clock multiplier 0Dh, rate converter 0Eh, connectors 0Fh, power domain 10h. The effect unit's source at 6 (4.5.2.9, Table 4-33), the processing unit's pin count at 6 and sources from 7 (4.5.2.10, Table 4-38) and the extension unit's the same (4.5.2.11, Table 4-42) are the documents' layouts. The extended terminal and connectors subtypes are passed over, having no 2.0 form.
- The AudioStreaming general descriptor (4.7.2, Table 4-49): 23 bytes, `bTerminalLink` at 3, `wClusterDescrID` at 8, `bmFormats` 8 bytes at 10, `bSubslotSize` at 18, `bBitResolution` at 19. The code requires 23 bytes and reads the terminal, cluster, subslot and resolution there (lines 320 to 325); the formats are the exception below.
- The cluster request (5.2.3.3, Table 5-17): `bmRequestType` 10100001B, `bRequest` HIGH_CAPABILITY_DESCRIPTOR 06h (Table A-22), `wValue` the descriptor's id, `wIndex` the interface, `wLength` the parameter block. `RdcuUac3ClusterSetup` builds exactly that (lines 44 to 50), and the reply's Cluster descriptor header (4.3.1, Table 4-3) has `bNrChannels` at 6, which `Channels` reads (line 39).
- The power-domain control (5.2.1.4.4; AC_POWER_DOMAIN_CONTROL 02h in Table A-23; CUR 01h in Table A-22): the entity is the domain, channel 0, the CUR parameter one byte (5.2.1.3.1, Table 5-2) with values D0 to D2 (0 to 2). `RdcuUac3Power` sends that request with 0 (lines 349 to 361).
- BADD: the profile IDs 20h to 26h and the full function 01h (Table A-2), in the association descriptor's `bFunctionSubClass` with `bFunctionClass` 1 and `bFunctionProtocol` 30h (6.2.1, Table 6-3); the profiles' standard AC and AS descriptors (6.2.2 to 6.2.4); the eight packet sizes of Table 8-26 (96, 98, 144, 147, 192, 196, 288 and 294) and the 48 kHz fixed clock 9 (Table 6-16); the entities IT1, OT3, FU2 and PD10 for output and IT4, OT6, FU5 and PD11 for input (5.1 to 5.3). A BADD function exposes no class-specific AC or AS descriptors: they are inferred from the profile (8), which is what this module does when it writes them.

**Where the module does not match:**

- **Every entity descriptor's length is checked against less than its form** (4.5). The code accepts the head of a descriptor and writes zeros or nothing for the fields it does not carry: Clock Source 12 bytes (4.5.2.12, Table 4-43) accepted from 6 (line 111); Clock Selector 11+p (4.5.2.13, Table 4-44) from 6+p (line 91); Clock Multiplier 11 (4.5.2.14, Table 4-45) from 6 (line 117); audio Selector 11+p (4.5.2.6, Table 4-30) from 6+p (the same case, line 88); Mixer 13+p+N (4.5.2.5, Table 4-29) with no check beyond the pins (line 85); Sampling Rate Converter 9 (4.5.2.8, Table 4-32) from 5 (line 123); Effect 17+4ch (4.5.2.9, Table 4-33) from 7 (line 103); Processing 9+p+x (4.5.2.10, Table 4-38) from 7+p (line 107); Extension 15+p (4.5.2.11, Table 4-42) from 7+p (line 107); Power Domain 11+p (4.5.2.15, Table 4-46) from 4 (line 126). A descriptor shorter than its form is accepted where the class's layout would have it refused, and of a conforming one the 4-byte controls, the reference, cluster and string fields and the process-specific part are dropped. No read changes today: the core sends no clock, selector or effect control and makes those units opaque. The Input Terminal, Output Terminal and Feature Unit lengths are the documents' (lines 72, 79, 97).
- **`bmFormats` is read as four bytes where its form is eight** (4.7.2, Table 4-49). Lines 323 and 324 take the first four bytes only and write them into the 2.0 form's 4-byte `bmFormats`; a format above D31 is not seen, and an alternate that offers only such a format is left out. The bit meanings also differ: USB Audio Data Formats, Release 3.0 (Table A-2) puts RAW_DATA at D6, where the 2.0 form this module parses has TYPE_I_RAW_DATA at D31 (Audio Data Formats, release 2.0, Table A-2). A 3.0 alternate that offers raw data alone is read as the 2.0 form's D6, which the core does not run, and is left out; for playback, one that offers PCM beside it runs PCM, and for capture it is kept with no encoding because it names more than one format. (PCM is D0 in both.)
- **The power-domain descriptor is not read, and every domain is set** (4.5.2.15, Table 4-46; 5.2.1.4.4; 3.14.4). The code keeps only the ID (lines 126 to 131) and accepts four bytes; the entity list, the recovery times and the string are not read. `RdcuUac3Power` then sets every listed domain to D0 (lines 349 to 361). Section 3.14.4 has the host indicate the inputs and outputs it will use by the state of their domains, and 5.2.1.4.4 has one control per domain, addressed by the Power Domain ID; the code does not use the member lists to find the domain whose terminals a stream uses. D0 is the default state (3.14.4), so a function whose domains this host has not lowered is unaffected; the descriptor's recovery times, which 3.14.4 describes as the device's approximate times from D1 and D2 to D0 (50 us units; 600 and 6000 in the BADD, or 30 ms and 300 ms), are discarded, and the class names no host use for them.
- **BADD's input power domain is not set** (5.3; Tables 6-17 and 6-18). Domain 10 holds IT1 and OT3, the output path; domain 11 holds IT4 and OT6, the input path. `Badd` adds only 10 (line 219), so a BADD capture stream never has its own domain set. D0 is the default, so this shows only if domain 11 was put lower; then nothing in this module brings it back for the capture stream.
- **The profiles' directions and channel counts are not checked** (8.1 to 8.7, Tables 8-27 to 8-33). The profile fixes the paths: generic out, in or both, mono or stereo; headphone output only, stereo; speaker output only, mono or stereo; microphone input only, mono or stereo; headset both, mono input with mono or stereo output; headset adapter both, mono input and stereo output only; speakerphone both, mono. Section 8 says a device adheres to exactly one profile. `BaddChannels` reads the first data endpoint of each direction and its packet size (lines 176 to 187) and `BaddPath` makes a path wherever there is an endpoint (lines 189 to 203), so a headphone profile with a capture endpoint, a microphone with playback, a headset whose capture is stereo, a headset adapter with mono playback and a speakerphone with stereo playback are all accepted; the widest configuration of the alternates is not checked either.
- **The profile's terminals, units and insertion controls are not made** (5.1 to 5.3, 6.2.2, 8.1 to 8.7). The terminal types are profile-specific: generic IT4 0200h and OT3 0300h; headphone OT3 0302h; speaker OT3 0301h; microphone IT4 0201h; headset IT4 and OT3 0402h with `bAssocTerminal` 3 and 4; headset adapter the same, with Insertion Control D0 in both terminals' `bmControls`, Connectors descriptors 3 and 4, and the status interrupt endpoint that reports the insertion event; speakerphone IT4 and OT3 0403h (Tables 8-27 to 8-33, 6-3 to 6-11). The headset and headset adapter add Feature Unit 7 (mute on the master, volume on channel 1; Table 6-15) as the side-tone path and Mixer Unit 8 (Table 6-12). `BaddPath` makes Feature Units 2 and 5 only, with a mute on the master and a volume on each channel, and the terminals 0101h (USB streaming), 0301h (speaker) and 0201h (microphone) whatever the profile, `bAssocTerminal` 0 (lines 189 to 203). A headphone is described as a speaker, a headset as a speaker and a microphone with no association, its side-tone volume is absent, and the adapter's insertion controls and status endpoint are not made. The profile's `bCategory` (ACID1) and the AC header's read-only latency control (Table 6-5) are also not carried by the 2.0 form; no read today uses either.
- **The module's own bounds** (`rdcuaud3.h`). There are 32 distinct cluster descriptors, eight power domains and 8,192 bytes of the 2.0 form it writes. The documents allow more: a cluster descriptor ID is 16 bits (4.3.1, Table 4-3), a power domain ID is one byte (4.5.2.15), and `wTotalLength` is 16 bits. A function above the domain or byte bound is refused (`UAC_BAD_DESCRIPTOR`); above 32 clusters the affected path's channels are read as 0 (line 34), so its alternates are skipped.

**What is left:** a device or a model, and the decisions of question 990. The documents are read, so the module's corrections no longer wait for them; it stays as the header says: untested, off, and its vectors hold it to one source's facts only.

## 10. As made: the engine, the synthesizer and the glue (tasks 7.1, 7.3 and 7.4)

Section 4.2's last row: WINUSB 1.4-pre's engine and synthesizer, unchanged in what they do, over the stream operations, with the glue of question 218 for rdc-usb-dos's hosts. Questions 473 to 475 are decided under the maintainers' standing instruction (section 7's wording; roadmap).

### 10.1 What arrived, and the engine's edge (question 473)

**The candidate**, `candidate/winusb-1.4-pre/audio`, as record 0014, section 8.1, and question 216 have it, less `usbaudio.c`, `usbaudio.h` and `winusbaud.h` (section 4.1: what comes of `usbaudio.c` came under task 7.8; `winusbaud.h` is the glue's model and nothing of it is carried): WINUSB 1.4-pre's `src/core/aeng.c` (1,723 lines), `synth.c` (715), `synthtab.h` (172), `srctab.h` (270) and `audio.h` (168), each named in `ARRIVAL.tsv` by its path and SHA-256, the SHA-256s of record 0014's "What was read". The source files have CRLF line endings already, so the only change is `aeng.c`'s nine held ranges (question 213), 366 lines, which never enter it; `HELD.tsv` lists each with the SHA-1 of its text and its question. Each range was read again against the file: all nine are the `WIN_AUDIO` blocks and the sound bridge the record names, and leaving them out leaves `SB_ON()` defined as 0. `scripts/arrival-audio/audio_arrival.py` originally made it (`make-engine`) and checked it. With a WINUSB 1.4-pre copy named by `--winusb14-dir` or `RDCU_WINUSB14PRE`, it verified each source SHA-256 and held-range hash, then compared the candidate with the source after omitting those ranges. Without a copy, it checked the candidate manifest.

Record 0073 retired candidate generation and the external source comparison. The current checks verify the tracked candidate manifest and compare the range map with the core using that candidate.

**The range map**, `scripts/arrival-audio/engine-ranges.json`, the second of `audio_arrival.py`, read and built by the first map's code: 22 ranges, 3 renames, 51 edits, each pinned and with its reason; every line of the candidate placed once or left out with its class and its place.

| Here | From | What |
|---|---|---|
| `rdcuauen.c` | `aeng.c` | The engine: devices, streams, mixing, rate conversion, capture, the service, the synthesizer's device |
| `rdcuauen.h` | `audio.h` | Its interface: the device (`struct adev`, `struct adevops`, `struct ahw`) and the engine's calls |
| `rdcuausy.c` | `synth.c`, whole | The General MIDI synthesizer |
| `rdcuaust.h`, `rdcuausr.h` | `synthtab.h`, `srctab.h`, whole | Their generated tables |
| `rdcuauet.h` | Written here | What both take from outside (section 10.2) |
| `rdcuaugl.c`, `.h` | Written here | The glue (section 10.3) |

**The edge** (question 473; question 12: by responsibility). The engine keeps every function that works on its own tables: the devices, the streams of every kind (wave streams, the real-time streams, DirectSound's buffers), what is mixed and converted, the service, and which device the synthesizer plays on. Four functions are drawn from WINUSB 1.4-pre's API, each its body less the request block: `aeng_open` (from `api_open`), `aeng_ctl` (`api_ctl`), `aeng_mix` (`api_mix`) and `aeng_dev_midi` (the MIDI case of `aeng_api`). The host keeps what is its programming interface's or its system's: the request blocks and their decoding (`aeng_api`, the short message's length), the saved mixer settings (`WINF_AUD_VOLS`, on DOS a file and on Windows 95/98/ME the registry: the host applies them through `aeng_mix` after a device registers and stores them after a set), where a device is for the devnodes of Windows 95/98/ME (`aeng_ds_loc`), and the choice of CPU instruction for the cache flush (section 10.2). Left out as not USB: `audio.h`'s PCI sound devices and drivers; as held: its three prototypes of the bridge (question 213). One behaviour is changed, by an edit with its reason: `aeng_mix` no longer gives the input source to a device that is gone, as WINUSB 1.4-pre's already gives it no volume or mute then (its `api_mix`, `aeng.c` lines 1611-1615 against 1622 and 1631); the source chosen is kept and given to the device when it is registered again. And `aeng_init` forgets which device the synthesizer and the real-time streams played on, which WINUSB 1.4-pre's engine has only from its static initial values (`aeng.c` lines 51-52), so that an engine started again after `aeng_shutdown` chooses afresh and does not start the playback side of a device that has none. And `aeng_ctl` neither starts a stream nor sets its resampler again on a direction its device no longer has (a function attached again with one side only, its stream of the other side still open), whose rate is 0; the stream can still be closed. The real-time streams and DirectSound's buffers the same: on a device with no playback side `aeng_rt_run`, `aeng_ds_run` and `aeng_ds_play` start nothing, `aeng_rt_rate` and `aeng_ds_rate` set no resampler, and `aeng_ds_format` answers -1. The table below lists every such divisor and its guard.

rdc-usb-dos's record 0001, section 4, placed DirectSound's streams in its `src/win95`. They stay in the engine here, because each of them sets the fields of the engine's stream table that `render` and `mix` read; what is Windows 95's is the DirectSound HAL that calls them (WINUSB 1.4-pre's `src/vxd/dsvxd.c`), which stays out. That consumer's record follows this (question 473).

**Divisors a device can make 0** (an audit of `rdcuauen.c`, `rdcuausy.c` and `rdcuaugl.c`, every division, modulo and resampler setup whose divisor comes from a device's rate or ring size, which a function attached again with one side only, or a device given with one ring, leaves 0). One test, `AE_HAS(a, dir)` in `rdcuauen.c`: the device has the direction in its capabilities, with a rate and a ring. The stream's own frame size and ring size are checked where the stream is opened (`aeng_open`: bits, channels, a ring of whole frames; `aeng_ds_open` and `aeng_ds_format`: the same; the real-time stream is 4 bytes a frame) and are not a device's. The glue divides only by constants.

| Where | Divisor | Reached from | Guard |
|---|---|---|---|
| `rs_rate` (from `rs_init`), the resampler's ratio and step | the output rate (playback: the device's; recording: the stream's) | `aeng_open`, `aeng_ctl` `AC_RESET`, `aeng_rt_open`, `aeng_rt_run`, `aeng_rt_rate`, `aeng_ds_format` (and so `aeng_ds_open`), `ds_start` (`aeng_ds_run`, `aeng_ds_play`), `aeng_ds_rate` | `AE_HAS` in each: `aeng_open` and `aeng_ctl` `AC_START` answer `WINE_NODEV`, `AC_RESET` leaves the resampler, `aeng_rt_open` and `aeng_ds_format` answer -1, `aeng_rt_run` leaves the stream stopped, `ds_start` starts nothing, `aeng_rt_rate` and `aeng_ds_rate` set nothing (added) |
| `aeng_rt_run`, the real-time stream's lead | the device's playback rate | `aeng_rt_run` | `AE_HAS` (added) |
| `out_service`, `zero_ahead`, `in_service`: modulo by the device's ring size | the ring's size | `aeng_poll`, `aeng_tick`, only for a direction running | `hw_start`, the one way a direction starts (from `aeng_open`, `aeng_ctl`, `aeng_midi`, `aeng_dev_midi`, `aeng_rt_run`, `ds_start` and `aeng_poll` for the synthesizer), starts none with no ring or no rate (added) |
| `synth_render` into `set_rate`, `note_inc` (by the internal rate) | the device's playback rate, given by `mix` | `out_service`, and `synth_midi` through `note_on` (the drum divisions of `rdcuausy.c`, lines 293 and 294, too) | as above: no direction with no rate runs; `synth_init` sets 48 kHz first; `note_on` returns first when the internal rate is 0; the block length `blk` and the ramp length `rampn`, divisors derived from the rate, are clamped to 1 in `set_rate` |
| `latency_bytes` | none (the rate and the ring's size only multiplied and compared) | `hw_start`, `out_service`, `aeng_rt_run` | none needed |
| `stream_limit` (by a stream's step) | the step, from the stream's own rate | `out_service` | wave streams only (real-time and DirectSound streams are passed over), whose rate `aeng_open` held to 2000-384000 Hz |
| `aeng_ds_pos`, `aeng_ds_play`, `aeng_ds_stop`, `aeng_ds_setpos`, `render`, `peek`, `capture`, `rt_pad`: modulo by a stream's ring size or frame size | the stream's | their calls | the stream's ring (`ringp`, or `aeng_ds_open`) refused when its size is 0; the frame size set at open |
| `aeng_mix`, `aeng_dev_midi`'s USB MIDI output, `aeng_att_cdb`, `clip16` | none a device gives (`aeng_att_cdb` divides by its argument only when it is not 0; `clip16` by at least 4095) | | none needed |

The engine's and the synthesizer's names (`aeng_`, `adev_`, `synth_`) are as they arrived, a proposal as question 381's names are. WINUSB 1.4-pre's log lines (`kprintf`) are left out: the contract's log takes a finished line (`RdcuClLogLine`) and the engine has no formatter; the counters they printed (`late`, the latency's growth) stay.

### 10.2 What the engine takes from its host (question 474)

`rdcuauet.h`, written here: the base types and `MIN` of WINUSB 1.4-pre's `src/core/core.h` (lines 5-12, 20; the 64-bit ones as `__int64` for MSVC 6.0 and Open Watcom, `long long` elsewhere); facts of its `src/inc/winapi.h` with their values there (lines 616-618, 621, 643-655, 657-661, 663-667, 669-677, 689-693): the shared ring's header and flags, the device capabilities, input sources, mixer and stream controls, and the answers; and `struct aehost`, the host's table, given once to `aeng_init` and copied, in place of WINUSB 1.4-pre's platform:

| WINUSB 1.4-pre | Here |
|---|---|
| `plat_ms` (`aeng.c`, `synth.c`) | `ms`, through `aeng_ms` |
| `plat_sysrm` (a stream's real-mode ring address) | `ring`, the ring at the address the host gave `aeng_open` |
| `aeng_flush_dma`'s CPUID, CLFLUSH and WBINVD | `flush`; none needed when NULL |
| `plat_mode` in the latency (70 ms in its VxD, 40 and 400 ms on DOS) and in a real-time stream's cushion (25; 15 and 120 ms) | `lat`, `latlow`, `cush`, `cushlow` |
| The control block's `/NOSYNTH` | `nosynth`, given to `synth_init` |
| `memset`, `memcpy` (no C library in a core) | `aeng_set`, `aeng_copy`, written in `rdcuauen.c` |

**Contexts** (`rdcuauen.h`, before `adev_register`): every call of the engine and of the synthesizer is made in the host's work or deferred context, never in an interrupt, and one at a time: they share the engine's tables and its mixing buffers, so the host serializes all of them as one (`aeng_poll` and `aeng_tick` among them, and `aeng_ds_pos`, which WINUSB 1.4-pre's comment reads without its lock). None waits. The device's operations and the host's table are called from inside those calls, with that serialization held, and call none of them. A device given to `adev_register` stays where it is until `aeng_shutdown` has returned: `adev_unregister` and `aeng_remove` keep it, as WINUSB 1.4-pre's engine does, to give it its number and settings again when it is registered again. The other options were (b) the contract's services bound at link time (`RdcuClClockMs`, `RdcuClLogLine`) and link-time hooks for the rest, and (c) WINUSB 1.4-pre's `plat_*` names kept as link-time hooks. (a) keeps the engine a module no service of the contract is linked into, as the other modules here are, so a host test gives it a table.

### 10.3 The glue (questions 218 and 475)

`rdcuaugl.c` presents one function of the core to the engine as a device of its own, as WINUSB's `uaudio.c` registers a USB audio function (its `ua_start`, `ua_stop`, `ua_pos`, the rings of `RINGSZ` and `RINGPER`, 64 KiB and 1,024 bytes; read as the model, none of it carried). Each direction has a ring of 16-bit stereo frames at the function's rate. The master volume and the mute are given to the function only when it has a master volume of its own; otherwise they stay the engine's, in its mix. The engine mixes its streams and the synthesizer into the playback ring ahead of the position, and converts the capture ring into each recording stream; the function's side moves the frames, taking playback frames by `RdcuAuGlFill` and giving captured ones by `RdcuAuGlData`, as `winusbaud.h`'s `Fill` and `Data` callbacks do, and the engine reads the position each moved. The function's side (`RDCU_AUGL_FUNC`: start, stop, volume, input, MIDI out) is the core's stream engine's, task 7.10, and is a fake in the host tests until then. The glue's storage stays where it is from its first attach until `aeng_shutdown` has returned, its detach notwithstanding (section 10.2); a function that comes back is attached again with the same storage and keeps its number, its volumes, its mute and its input source, the rest made again, and the synthesizer added again, which the engine adds at a first registration only. `RdcuAuGlFill` and `RdcuAuGlData` are called under the same serialization as the engine's calls, one at a time: they read the state of a direction and its ring, which `aeng_poll` writes, so a core whose completion runs beside the engine's calls takes the host's serialization first or hands the frames to its work context; which of the two is task 7.10's.

Question 475, the frames between them: (a) 16-bit stereo at the function's rate, the core converting to and from the format on the bus (`rdcuaucv`), as `uaudio.c` and `winusbaud.h` do; (b) the format on the bus, the glue converting; (c) the engine's ring given to the core to read and write itself. Taken: (a): the engine's rings are 16-bit stereo already, and the conversion stays in the core's one module for it.

### 10.4 Building

MSVC 6.0 at level 4 warns in `rdcuauen.c` of a constant condition (`SB_ON()`), of an int narrowed by assignment and of an assignment in a condition, and in `rdcuausy.c` of the narrowing; WINUSB 1.4-pre's `build.sh` builds both with Open Watcom's `wcc386` (its lines 32, 57 and 80), and Open Watcom 2 builds them with no warning at `-w3`. So the two files turn those three warnings off for MSVC (`#pragma warning`), each by an edit of the map with its reason, and their lines stay as they arrived. `rdcuaugl.c` and the tests build with no warning on both, as every audio program here. Two of the tests make a stream's values through a function: written inline, MSVC 6.0 at `/O2` built programs whose filling loop left one frame in the ring, a fault of the tests' build and not of the files under test (`docs/testing/audio-engine.md`).

### 10.5 The tests (`docs/testing/audio-engine.md`)

`tests/host/rdcuaute.c` (task 7.3), on a fake device and a fake host: a stream played through exactly, two mixed by sum, the soft limit above 28672 at six sums against `32767 - 16769025 / (v - 28672 + 4095)`, a stream's and the wave control's volume and the master's mute, every format read (8-bit, 24-bit, 32-bit, float, six channels), conversion from 44.1 kHz (the taps of every phase summing to 32767, so 10000 comes out as 9999; 4410 input frames yielding 4801 non-silent output frames; a 1 kHz tone's zero crossings and level), from 96 kHz (a 40 kHz tone attenuated, a 6 kHz one kept) and a checksum of 22.05 kHz's, capture into mono, 24-bit and float with the overrun, the requests' refusals, the underrun, the idle stop at its boundary and the attenuation in dB. `tests/host/rdcuauts.c` (task 7.4): a sequence rendered at 48 and 44.1 kHz against its checksums, and what a checksum does not show. `tests/host/rdcuautg.c` (task 7.1): the glue over a fake function. Each has altered copies in `scripts/audio-mutants.ps1`.

Two facts of `synth.c` as it is, read by `rdcuauts.c` and not changed: `synth_init` and `synth_reset` clear the voices and the channels but not the noise generator, the vibrato's phase or the output's low pass, so a sequence rendered again after a new start of the engine is not the same, and the first frames after a start can carry what the low pass held; and with nothing sounding the low pass can keep one unit, so a side panned away shows 1, not 0, until it is next rendered. The checksums are taken in one run of the program, in its order.

### 10.6 What task 7.1 still needs

The glue over the core's own stream operations, when task 7.10 writes them. The task's list of host tests other than the engine's, the synthesizer's and the glue's (topology and alternates from captured descriptors, the alternate and rate request, the feedback format, the packet sizes) was read against the suites of tasks 7.8 and 7.9. Covered there: `play2` and `brio100` (USB Audio 1.0) by `rdcuaut1`, `sbx4` by `rdcuautd`, the feedback value's formats and stride by `rdcuautr` and the detection of a value in another format by `rdcuauvn`, `umtab`'s MIDI streaming by the MIDI core's `rdcumdtu`, and USB Audio 3.0's layouts, for which no set is captured, by `rdcuauv3`. Missing were the topology and streaming alternates of `alc4080` and `cx31993m`, the alternate and sample-rate request for a format (USB Audio 1.0's request at the data endpoint in no suite, 2.0's clock request only on layouts built by a test), the feedback format a captured endpoint carries, and the packet sizes of an asynchronous and an adaptive endpoint over one second. `tests/host/rdcuautq.c`, the `plan` part of `scripts/test-audio.ps1`, carries them; `docs/testing/audio-captured-streams.md` records the cases and the suite's runs with MSVC 6.0 and Open Watcom 2 (26,351 checks, 0 failures). Until the glue's own step task 7.1 stays open; tasks 7.3 and 7.4 are ticked on the readings of section 10.5.

## How its counts were taken

Lines by `wc -l` and SHA-256 by `sha256sum` on WINUSB 1.4-pre's files as they stand; usb-wdm-free's by `git show 8f8ad83:<path>`. Notices of WINUSB 1.4-pre: a search of `src/core`, `src/nt/src`, `src/vxd` and `src/wdm` for "GPL" and "Copyright" finds `serchip.h` (both), `userial.c`, `ntserial.c`, `usbcls.c`, `ser9x.c`, `winucom.asm` (GPL-2.0-only; record 0014, section 2), `ntcli.c` and `winusbcli.h` (a copyright line); `usbaudio.c`, `rtsxusb.c`, `sdcard.c` and the files of section 1 marked "none" have neither. Line numbers of a function are those of the file at its SHA-256 here or in record 0014.

| File of WINUSB 1.4-pre | SHA-256 |
|---|---|
| `src/nt/src/rtsxusb.c` | `ba0c40406871d8094f86e239b8711d4f098c443c6de9ba099114c91d29709540` |
| `src/nt/src/sdcard.c` | `88e002e3ab6c4f5ddc9db997d10b08fad64d8e77e5f063a9c0833decbf28fa16` |
| `src/nt/src/sdcard.h` | `33aec753f9d8f289d5712a094570d0f1084ec30a649c2477e22688c48b86b0b5` |
| `src/nt/src/usbblk.h` | `0e4bae9f042647110646db557d9ef902e25feb7bf7666c2ed2e9c0a3e4b5df49` |
| `src/nt/src/ptp.c` | `ccf0b03b92d1581ad931277be0eed20abcda071bbcd2ef45d20772590552d6ac` |
| `src/nt/src/ntaudio.c` | `bf4dde6e39ad5bb09eac92fe34bf5bf12bad6107e500afcf839dda7861d244a6` |
| `src/nt/src/ntcli.c` | `f72b2af8b4ea0a122c4e4bee05e6929ddd1cc0cdba0265ad1adc8887783814f2` |
| `src/nt/src/winusbcli.h` | `bc8806707f0a4c5d3967d709e3eed41855565ecb215b671e5d3460d8d2d9f415` |
| `src/nt/tools/winucap.c` | `6c64c6e83f2eb01602f2bc4a315d80690d0c8a8328c3486ef6a33773965bf2bf` |
| `src/core/usbgen.c` | `aa8629322814494a53f0a0fbd9760461c3890ae5dddd0aec065c609917f77c9e` |
| `src/tests/qemu/dev-uac.c` | `652b085ccf1e0b3a89574fc81e4d7a04451429e96a97c8772c8e876ef768b004` |
| `src/tests/qemu/dev-uacx.c` | `f3b75b7192a75d84c9db85f317e7782b7c707627087ede9310473e98c7242a81` |
| `src/tests/qemu/dev-uavnd.c` | `84d2e7a2ebb4ce78972f0567bfc393395e43f48db2720fe04c2e110c14dc863b` |
| `src/tests/qemu/dev-userial.c` | `c4b220cfde2a845ab60e42a9b3490e3466140ecf863ca9134652dc0a5d5620d3` |
| `src/tests/qemu/uatest.py` | `ff9a494100251f56797c5bb6092d09cde1781a5f6ad621663ea4dc9322507216` |

| File of usb-wdm-free, under `src/audio` | Lines | SHA-256 |
|---|---|---|
| `usbmidi/umpkt.c` | 99 | `7d99b87fdb50763bb3dcecb5dd2075ace58f172e929dd9013a790e43f286f330` |
| `usbmidi/msdesc.c` | 277 | `3553f44bc274e0a06f7d03b65f665a132584851b13da075d2964655c91282aa2` |
| `usbmidi/umcore.h` | 108 | `85311f4dad05b4a9a7000a51051e8462f9a3bde985c76a664bc451df64cdb0d8` |
| `usbmidi/umusb.c` | 971 | `58e6f7d10f6bbc038aeba25f47d4761806147db997781ffa5addf0647e0f74df` |
| `usbmidi/usbmidi.cpp` | 632 | `fd114169da9c4b1b733298a57bb8a68616d8aa44770b925b56f291601c58b974` |
| `uac2/uacco.c` | 365 | `ccb110935b13febd5466ff11ff2c84f02d84c7611a3d5b28796142b793e1d8c4` |

The shared files are hashed in record 0015, section 5.2.
