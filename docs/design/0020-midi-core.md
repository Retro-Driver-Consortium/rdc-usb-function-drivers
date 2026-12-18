# 0020 - The MIDI 1.0 core: usb-wdm-free's usbmidi pure parts, and an engine over the lower edge

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The arrival and engine choices in roadmap questions 390 to 395 have recorded independent agreement. Its code arrived and is read on the build host; its WDM front end (section 7) is written, built for x86 and amd64 and its glue read on the build host, not read yet in a guest; how a real device's function, an audio control and a MIDIStreaming interface, reaches it is section 9.** It carries out roadmap task 7.9, as record 0017 (section 4) and question 357 decide: usb-wdm-free's `usbmidi` is the base of MIDI 1.0, MIDI 2.0 is not scheduled. Questions 390 to 395, below, are decided under the maintainers' standing instruction, an independent review agreeing; questions 512 to 514 (section 5.1) the same way, an independent review agreeing once its fixes were written in; questions 777 to 782 (section 7) the same way, with questions 775 and 776 of record 0031, section 13, which the front end stands on; questions 1150 to 1153 (section 9) the same way, an independent review agreeing once its fix was written in.

## 1. What the core is

`src/class/midi`, in C, with no operating system's header and no C runtime, for any host of the class-driver contract:

| File | What it is | From |
|---|---|---|
| `rdcumdco.h` | The pure part's header: encoder, decoder, descriptor model, port map, port name | usb-wdm-free `umcore.h` |
| `rdcumdpk.c` | The codec: bytes to USB MIDI event packets and back (USB MIDI 1.0, section 4) | `umpkt.c` |
| `rdcumdds.c` | The descriptor parser, the ports, the names (section 6) | `msdesc.c` |
| `rdcumden.h`, `rdcumden.c` | The engine: an instance of one MIDIStreaming interface, its pipes, rings and recovery, over `rdcuclle.h` and `rdcuclsv.h`; its class table and its upward functions | Written here, by the rules of `umusb.c` |

Tests: `tests/host/rdcumdtp.c` (from `umtest.c`) and `tests/host/rdcumdte.c` (written here), by `scripts/test-midi.ps1`.

## 2. The arrival (question 390)

usb-wdm-free at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, `src/audio/usbmidi`, read with git and not written to. The method is record 0015's, section 5.4.

### 2.1 The candidate

`candidate/usb-wdm-free/midi`, six files: `umcore.h` (108 lines), `umpkt.c` (99), `msdesc.c` (277), `umtest.c` (390), `umusb.c` (971), `umusb.h` (44), each with its SHA-256 in `scripts/arrival-midi/midi-files.json`; those record 0017, section 9, lists are the same. Each states GPL-2.0-or-later and the maintainer's copyright, kept. Twelve comment lines carried a date or named a review and are rewritten, listed with pins and reasons in `candidate-rewrites.json`; nothing else changes but line endings. `umusb.c` and `umusb.h` come because the engine follows their rules and the front end is to be read against them; nothing is built from them.

Not here: `usbmidi.cpp`, `usbmidi.rc`, `usbmidi.inf` (with the front end; they have since arrived, section 7.1), `umroland.c` (waits, question 23), `umclean.c` and its tests (a research prototype, its head comment), the two captured sets (question 356; `umtab` is in `tests/host/captured`, by a change of its own, and read by the suite of section 5.1), the simulator and the guest test programs (with the front end's readings).

`msdesc.c` says its tolerance rules "follow the behaviour the design cites from Linux sound/usb/midi.c (skip, not fail); no Linux code is copied": a behaviour, kept said in `rdcumdds.c`. No file is a row of usb-wdm-free's `NOTICE.md`.

### 2.2 The range map

`scripts/arrival-midi/midi-ranges.json`: every line of the six files placed once, the four pure files whole. Renames: the prefixes `Um` to `RdcuMd` and `UM_` to `RDCUMD_`, the header's name, and `memset`, the one C runtime routine, to a static one. Edits: head comments and comments that cite another project's documents, the include guard, the name's mark (question 391), the test's expected names, a warning of Open Watcom's, and the test's last line. `midi_arrival.py check` holds each destination to the map's text line for line.

## 3. The engine (questions 392 to 394)

### 3.1 Why it is in the core

`umusb.c` holds device-kind logic (the rings, the fill in turn, what a stall does, when an endpoint is given up) inside a WDM file with a thread. rdc-usb-dos builds the same core and has no thread, so that logic is written over the contract, with the base's numbers: 4,096 bytes of ring a port each way, two requests kept on an IN endpoint, one OUT transfer of a packet, 100 ms, ten failures, 2 s.

### 3.2 How it runs

- **Attach** takes the interface's lowest alternate that parses as MIDI 1.0, opens its pipes (four a direction, 32 ports a direction), reads the names, and wakes Work, which starts the IN pipes. Alternate 0 is not selected again: a device with one alternate may refuse SET_INTERFACE (USB 2.0, 9.4.10).
- **Completions** (deferred) put an IN packet's events in the ports' rings by cable, and submit again; an OUT completion fills the next transfer, a packet of each port in turn.
- **A drain misses no submission.** A submission is decided under the lock and made after it; the pipe counts it until it has ended, and Suspend, a cancel, a close and the reset's begin, having blocked the pipe, wait for the count to fall to none before they drain (`Settle`).
- **A failure** marks the pipe Halted (to be cleared, `RdcuClPipeReset`) or Retry (to be submitted again), and wakes Work. Until Work has acted, no completion, write or stop submits on that pipe.
- **Work** clears and tries again at the deadline, and cancels an OUT transfer past its 2 s, which Deferred finds by the timer.
- **A stop or a pause of an output port** returns when no transfer holds its bytes, at most 2 s later (then cancelled; at once when the instance is being detached). A cancel that a device reset beside it refuses is followed by a wait for that reset's drain. It runs in work context, not beside another work entry.
- **A device reset** drops the handles at its begin, opens again in the restore, and leaves the IN pipes to Work; a failed one ends every pipe, and the next one that succeeds brings them back. A detach beside a reset of the device it does not make safe, nor can it: `MdDetach` frees the instance, and a reset's remaining entries (`MdResetEnd` among them), its drains and their completions would reach it afterwards. The host keeps the two apart (record 0002, section 11, "A detach beside a reset"; record 0008, section 22; roadmap question 1030): no `Detach` entered while a reset of the device runs, no reset entry once `Detach` was entered. **Suspend** ends every transfer and resume starts them.
- **A kept transfer** (`RDCUCL_E_KEPT`) ends its pipe for good and keeps the instance's memory at the detach; a stop or a pause does not wait for it.

### 3.3 What differs from umusb.c, and why

| `umusb.c` | The engine | Why |
|---|---|---|
| A stall is cleared and submitted again with no count and no pause; a device that always stalls is cleared without end | The first stall of a row at once, the next 100 ms apart, given up at the tenth like any other error | A loop only the device ends |
| An error other than a stall is submitted again with no clear | The endpoint is cleared first | A host keeps an endpoint halted after a transaction error; each retry would fail on it |
| A pipe given up stays so until the device is taken out | RUN of one of its ports tries it again | A user can recover without unplugging |
| The packets of a stalled OUT are lost, counted in the registry | Kept and sent again: a STALL takes no data (USB 2.0, 8.4.6.3) | No loss where none is needed |
| The packets of another OUT failure are lost, counted in the registry | Not sent twice, but counted on their port, the port told (`RdcuMdLost`) | Not silent |
| A full input ring drops an event, counted in the registry | The same whole event, counted on its port, the port told | Not silent |
| A write to a pipe that ended takes the bytes and answers success | Takes none and answers `RDCUCL_E_GONE`; a front end may discard | Not silent |
| A worker that waits in an OUT transfer (up to 2 s) delays an IN stall's clear | No entry waits in a transfer | One device's output does not hold its input |
| An IN endpoint of more than 512 bytes refuses the device | Up to 1,024, the SuperSpeed bulk packet | - |

An OUT transfer's refused submit is kept as a stalled one is.

## 4. WINUSB 1.4-pre's MIDI, read in source

`src/nt/src/usbaudio.c`, SHA-256 `8602cc4890096b1f8198ad589657dd03fa4b0c186adab2a9a615e0f440e1aab0` (record 0014's hash). Nothing of it is taken. The two defects of record 0017, section 3.8, item 7, and what stands beside them:

| Function | What it does | Here |
|---|---|---|
| `MidiInDone` (4651) | On `USB_ERR_STALL` the input is not submitted again; `MidiInKick` runs next from `UaMidiIn`, when a client turns input off and on, and nothing clears the endpoint's halt on that path. **Not solved in 1.4-pre** | `TestStalledIn`; mutants `w-stalled-in`, `w-stalled-in-halt` |
| `MidiPut` (4419), `UaMidiOut` (4450) | A full ring (1,024 events, `MIDI_RING`) drops the event; `UaMidiOut` answers `USB_OK` whatever was dropped. **Not solved in 1.4-pre** | `TestOutRingFull`; mutant `w-out-ring-drop` |
| `MidiInDone` | Any other error but an abort and a device gone is submitted again at once | `TestInErrors`; mutant `w-error-at-once` |
| `MidiDone` (4298) | The transfer's status is not read: a failed OUT's events are gone, and a halted endpoint is submitted on | `TestOutErrors` |
| `UaMidiOut`, `MidiLen` | F4, F5 sent as one-byte messages | Refused by the codec; mutant `pk-undefined` |

Each mutant gives the rule to a copy of the core, and the test named fails on it: the defect is pinned by the vector that shows it.

## 5. Tests

Descriptors made up here in the first two suites; the third reads the captured set `umtab` (section 5.1). `rdcumdtp`: the source's vectors, every status and cable, SysEx of 0 to 300 bytes, streams cut at every point, every one-byte change and truncation of a descriptor against a guard page. `rdcumdte`, on the contract's fake host and a fake lower edge of its own that counts an operation in a context, or with the lock, the contract forbids and a submit on a halted pipe: several cables on one endpoint and on several (bulk and interrupt, 16 to 512 bytes), the stalled input (one stall, both transfers stalled, a stall again and again, a halt that does not clear), other errors, refused submits, a device that leaves, a SysEx of 20,000 bytes through a ring of 4,096 with nothing lost, a full input ring, output errors and the timeout, stop and pause, kept transfers, device resets, suspend, the attach refusals, alternates and every failing allocation and open, a submission on its way beside a suspend, a detach, a reset and a cancel on another stack. The clock wraps in every case. Mutants: 87 of the engine, 8 of the codec, 8 of the parser.

The readings: `docs/testing/midi-core.md`. Not tested: two processors truly at once (the case above is an interleaving chosen by the test), any host of a system, any device.

### 5.1 The captured set `umtab` (questions 512 to 514)

`tests/host/rdcumdtu.c` reads the set's two files, a Roland UM-ONE mk2's device descriptor (18 bytes) and its configuration (101 bytes) as a request read them (record 0017, section 5.1; `tests/host/captured/README.md`), from the folder its one argument names (question 512). It runs the core over the contract's fake lower edge (`tests/host/rdcuclfl.c`) bound to the fake host (`rdcuclfb.c`; record 0002, section 12), the fake given those descriptors after `FakeLeReset`: `FakeLe.Config` and `FakeLe.ConfigLength`, and `FakeLe.Device`, the fake's own configuration and device descriptor answered when a suite sets none (question 513); at full speed, the most the descriptor's bcdUSB 1.10 allows. That fake refuses, and counts, an operation called in a context, or with the lock held, that its comment in `rdcuclle.h` rules out; it ends a pipe's transfers inside a close, a cancel and a clear of a halt, and runs a device reset's three steps; so the engine is read against the contract's layer below, not only against the fake of its own suite (section 5).

The cases:

- **The bytes.** What the device descriptor and the configuration say, descriptor by descriptor (USB 2.0, 9.6.1 to 9.6.6; USB MIDI 1.0, 6.1.2 to 6.2.2): 0582:0168, bcdUSB 1.10, strings 1 and 2 and no serial number; interface 0, audio control, with no endpoint; interface 1, MIDIStreaming, bcdMSC 1.00, an embedded and an external jack each way, no jack with a string; bulk endpoints 0x02 OUT and 0x81 IN of 64 bytes, each with one embedded jack.
- **The pure part.** The interface found, alternate 0, its two endpoints, one port each way; every cut of the configuration in two forms: as cut, refused but whole, as the parser holds the blob to its wTotalLength; and with its wTotalLength made the cut's length, taken at 87 and 96 bytes with the OUT endpoint alone.
- **The engine.** Interface 1 attached, interface 0 refused, alternate 0 not selected again; the strings asked (0, then 2 and 1; no jack has one); the name of a device that answers no string, and of one that answers one made-up text to every request (question 514); a note on, running status, 20 events written, the first sent alone and the other 19, written while it is in flight, taken 16 to a transfer of 64 bytes, a GS reset in four packets each way, a program change, a clock and padding read, a packet of a cable the endpoint lacks counted; a SysEx of 12,290 bytes each way through the ring of 4,096 with nothing lost; a stalled input cleared from work and going on by itself, a stalled output sent again, an output's bus error counted lost and not sent again; an output past its time cancelled and counted; a device reset by the fake's three steps, and one that finds the device gone; the detach with transfers in flight; every cut of the configuration attached, in both forms.

Every case ends with every pipe closed, no memory left and nothing recorded by either fake. The altered copies of `scripts/test-midi.ps1` that its list `$UmtabCatch` names are built into this suite as well, and each must be caught there.

Not read here: the text of the device's strings, which the set does not hold; any timing of a bus; the device itself. A session with the device passed through to a guest under Windows XP's own drivers found its device and configuration descriptors equal, byte for byte, to these (`docs/testing/umone-passthrough.md`); it read no driver of this repository. A later reading of the UM-ONE under one of this project's drivers compares the descriptors the device answers with these bytes, and reads its strings and the name made from them. The readings: `docs/testing/midi-umtab.md`.

## 6. The WDM front end (question 395)

As this record first had it, before section 7: it was not written, and waited for:

1. **The adapter of the lower edge over URBs** (task 1.4): a draft in record 0002, section 9, with no code. `src/adapt` has only the adapter over rdc-usb-core.
2. **A WDM host of the services and entries** (`rdcuclsv.h`, `rdcuclen.h`): the executor that runs Work and Deferred, the waits and timers at WDM 1.0, the instance's lock, the remove path. None exists; record 0002, section 11, is their draft.
3. **The proof of the contract** (task 2.4), before which the headers may change.

Then: `usbmidi.cpp`, `usbmidi.rc` and the INF arrive, the miniport over this core's upward functions in place of `umusb.h` (the port and name functions answer one for one; the KS states map to STOP, PAUSE and RUN, ACQUIRE to PAUSE), C++ as question 24 allows, the import list against both editions of Windows 98, `rdcumidi.sys` as the approved name, the listed ids of ME and later to the manufacturer set (question 83). usbmidi's 98 SE limits (a replugged device not opened until a restart; no wait on a thread object, which `umusb.c` decides by the WDM version, as record 0021 no longer has it) are that front end's and its executor's.

## 7. The WDM front end, as made (questions 777 to 782)

What section 6 waited for now stands: the URB adapter and the WDM host (record 0031, sections 10 and 11), the proof of the contract's WDM half (task 2.4, `docs/testing/bulk-only-proof-wdm.md`), and the host's call for a front end (record 0031, section 13; questions 775 and 776), written for this front end and serving every front end. The front end is `rdcumidi.sys`, for Windows 98 Second Edition and later, x86 and amd64 (`README.md`: MIDI needs kernel streaming, which has no stand-in).

### 7.1 What arrived, and what is written after it (question 777)

usb-wdm-free's `usbmidi.cpp` (632 lines), `usbmidi.rc` (31) and `usbmidi.inf` (154), at the commit of section 2, join the candidate `candidate/usb-wdm-free/midi` by `scripts/arrival-midi` (its plan now nine files, each with its SHA-256 in `midi-files.json`): `usbmidi.inf`'s `DriverVer` date and one comment's date rewritten and listed in `candidate-rewrites.json`, nothing else changed but line endings. The range map leaves each whole, with its place: the front end is written after it, as the engine was written after `umusb.c`.

| File | What it is | Written after |
|---|---|---|
| `rdcumdwd.cpp` | The PortCls adapter: one `IMiniportMidi` filter for each port number (output port i and input port i), its streams, the adapter's power management, the PnP path, `DriverEntry` | `usbmidi.cpp`: its filter descriptors, its passive destruction (with its x86 stub's assembly, as it stands), its objects and its PnP path, each call of `umusb.h` replaced by the glue's, one for one |
| `rdcumdwg.c`, `rdcumdwg.h` | The glue: every call of the front end into the engine and the WDM host, behind one gate (section 7.3) | Written here |
| `rdcumidi.rc` | The version resource | `usbmidi.rc`, the names of `README.md` |
| `rdcumidi.inf` | The installation file | `usbmidi.inf` (section 7.5) |

The PortCls file is C++, as question 24 allows; the glue, like the engine, is C. `docs/legal-provenance.md` records the three files written after usb-wdm-free's.

### 7.2 What is left out (question 780)

`usbmidi.cpp`'s diagnostics: the values it wrote into its own service key and its driver key (`MidiDiagBuild`, `MidiStage`, the counters, the transport's statistics) and its trace to the debug port of QEMU (`UMTRACE`, an `out` instruction). The engine keeps its counters (`RdcuMdGetStats`), which a later reading can give out by a means of its own.

### 7.3 The calls into the engine (questions 775, 778 and 779)

**On the executor.** `RdcuMdSetState` is to run "not beside another work entry of the instance" (`rdcumden.h`): its drain of an OUT pipe and `Work`'s cancel of a transfer past its time both end the same transfer (`DrainOut` and `MdWork`'s `ACT_CANCEL`, each through `CancelOut`). The glue runs it through `RdcuClWhCall` (record 0031, section 13), and the engine's `Suspend` and `Resume` through `RdcuClWhSuspend` and `RdcuClWhResume`, from the adapter's `PowerChangeState`: `Suspend` when the device leaves D0, `Resume` when it is back, each once for a change. Reads, writes, names and notifications are the engine's "work, deferred" functions and are called on the caller's thread, as `usbmidi.cpp` called its transport's.

When the turn owner's Suspend or Resume call answers RDCUCL_E_BUSY
(record 0031, section 18), the glue posts the power entry. It records
the requested power state when the post succeeds. Later turns run
behind the post. The device may leave D0 before the posted Suspend
runs because the turn owner cannot wait. A post that runs out of memory is logged and leaves
the glue's power state as it was. The gate lock is released for host
calls.

**The gate** (question 778). Every call that reaches the engine enters the glue's gate; the stop (a surprise removal, a stop, a removal, or a start that fails after it began) closes the gate, waits for every call inside it to leave, takes every port's notification away (the engine's rule before `Detach`), then stops the host (`RdcuClWhStop`, `RdcuClWhDelete`). So no call reaches an instance once its detach has begun, and a state change that is draining an OUT transfer when the stop comes is let finish. A notification taken away at the closed gate (a filter released while the stop runs) returns only once the stop has taken every one away and none runs, as a taking away on the open gate returns once none of it runs.

**At the closed gate, and once the device has left** (question 779), the glue answers as `umusb.c` answered once stopped, so that a client can drain and close its streams before PortCls sees the removal (`usbmidi.cpp`'s comment at the surprise removal, kept): a write takes every byte and drops it; a read gives none; leaving RUN is taken; RUN is refused `STATUS_DEVICE_NOT_READY`; a notification is refused and taking one away is taken (once the stop has taken them all). A write to a port whose pipe has ended answers the same (the engine's `RDCUCL_E_GONE`, which section 3.3 leaves to the front end: "a front end may discard").

**KS states.** STOP to `RDCUMD_STOP`, ACQUIRE and PAUSE to `RDCUMD_PAUSE`, RUN to `RDCUMD_RUN` (section 6); the numbers of `ks.h` are checked at the C++ file's compile. When the host refuses STOP, ACQUIRE or PAUSE on the turn owner's
thread, the glue posts the state change and answers success if it was
queued. It copies the direction, port and state with the target core
instance, which lives until the host detaches. A failed allocation
is logged and answers STATUS_INSUFFICIENT_RESOURCES. A busy RUN or a
busy answer from the engine answers STATUS_DEVICE_BUSY. The shared
MIDI gates drain before the outer host stops, and the host discards
any queued posts before detaching its children.

### 7.4 Tests

`tests/host/rdcumdwt.c`, by `scripts/test-urbad.ps1` (legs `w-msvc6-c`, `w-msvc6-o2`, `w-ow`, `w-wdk71-amd64`): the glue, the engine, the WDM host and the URB adapter together, over the small kernel and fake bus of `tests/host/rdcuclwx.c` (which it includes, as `rdcumsbw.c` does), the host's threads made as record 0031, section 13 has them, with a USB MIDI 1.0 device of the test's own (two cables each way on bulk endpoints 0x01 and 0x81, after an audio control interface). Read: the start, the engine attached on the executor, the filters, ports and names, the IN transfers kept; a note sent and one received, the notifications; every abort of the engine's pipes made on the executor, never on the caller's thread, through a STOP and an ACQUIRE while the device keeps an OUT transfer (the transfer given its 2 s, then cancelled), a transfer past its time cancelled by `Work`, a suspend and a resume; ACQUIRE keeping what is queued and STOP dropping it; the device gone; the stop while a state change is inside the gate (the stop waits for it), a notification taken away by another thread meanwhile (it returns only once the stop has taken every one away), and every call at the closed gate; a device with no MIDI interface refused; no memory, thread, lock or DPC left. The turn-owner cases reenter power and state calls to read busy Resume, STOP and PAUSE, with altered copies to check the posted changes and busy replies. The PortCls file is read by its build alone (section 7.6). The readings: `docs/testing/midi-front-end.md`.

### 7.5 The installation file (question 781)

`rdcumidi.inf`, one file where `usbmidi.inf` was a template that `mkinf.ps1` wrote once for each system: `[Models]`, which Windows 98 Second Edition, ME and 2000 read (none of them reads a TargetOS decoration), binds the class line `USB\Class_01&SubClass_03&Prot_00` and an id a user picks by hand; `[Models.NTx86.5.1]` and `[Models.NTamd64]`, which XP and later read, the hand-picked id alone, as usbmidi had it on the systems whose own `usbaudio.sys` serves MIDI. The Windows 98 SE and ME install uses NTKERN with MMDEVLDR. [Record 0066](0066-win9x-wdm-audio-install.md) amends the original SysAudio RunOnce setup to use the inbox KS and WDMAudio registration sections via AlsoInstall. The 2000 and later install (`ks.inf` and `wdmaudio.inf` included) follows usbmidi's. usbmidi's listed id (the UM-ONE) is not carried: an id list is the manufacturer set's (question 83), where section 9.2 puts it. The class line binds a MIDIStreaming interface that is a function of its own; a class-compliant device's function is named by its audio control interface, which the class line does not reach (section 9). Which systems the installer stages the file on is rdc-usb-windows's: usbmidi staged its class line on 98 SE and 2000, not on ME. The names: `rdcumidi.sys`, `rdcumidi.inf`, the service `rdcumidi`, provider `Retro Driver Consortium`, each string with ` (RDC)`; approved by the maintainers in roadmap question 1333.

### 7.6 The build and the imports (question 782)

`scripts/build-midi.ps1`, as `build-msfe.ps1` builds the storage front end: x86 with MSVC 6.0 and the Windows 2000 DDK (`/W3 /WX`, the C++ file with `/GR-`, as usbmidi was built; the DDK's `portcls.h` includes `punknown.h`, which that DDK calls `unknown.h`, so the test set's one-line `punknown.h` is found after every kit folder), amd64 with WDK 7.1; the image's imports held to `scripts/imports/rdcumidi.imports` (48 rows) and `rdcumidi.amd64.imports` (43), the x86 rows to both Windows 98 lists and to the Windows 98 DDK's own import libraries (its WDM, HAL, NTOSKRNL and PORTCLS libraries). It is not a step of `scripts/build.ps1`, as `build-msfe.ps1` is not; the image is not held to rdc-winwdm's surface (no stand-in for kernel streaming). The readings: `docs/testing/midi-front-end.md`.

### 7.7 Readings a guest is to give

Written as jobs of the shared guest queue (`GUESTJOBS.txt` of this task), none read yet in a guest: `rdcumidi.sys` installed by `rdcumidi.inf` and loaded on Windows 98 SE and 2000 (x86) with a USB MIDI device model under QEMU; a note out and a note in through the system's MIDI API; a stream's STOP while the device holds an OUT transfer; a standby and a resume; a surprise removal with a stream open, the stream closed after it; the same device on XP with the hand-picked id.

### 7.8 Questions

Each is also a numbered question of `docs/roadmap.md`, decided not by the maintainers' own choice but under their standing instruction, by its recommended option.

- **777. How usbmidi's front end arrives** (section 7.1). (a) `usbmidi.cpp`, `usbmidi.rc` and `usbmidi.inf` into the candidate, left whole by the range map, and the front end written after them over the glue; (b) `usbmidi.cpp` carried by the range map with its edits; (c) the front end rewritten in C. **Recommended: (a)**: every call of `usbmidi.cpp` into its transport changes, and its diagnostics and trace go (section 7.2), so a range map of it would be mostly edits, as the engine was written after `umusb.c` rather than mapped; C++ stays where PortCls asks for it (question 24). Decided: (a).
- **778. Where the front end's calls into the engine are** (section 7.3). (a) In a glue in C, every call behind one gate that the stop closes and waits for, the PortCls file calling only the glue; (b) in the PortCls file, as `usbmidi.cpp` called its transport; (c) in the engine. **Recommended: (a)**: the glue holds no PortCls name, so the host test reads it over the WDM host and the engine on the build host, and the stop's order (the gate, the notifications, the host) is in one place; (c) would put a front end's rule into the core. Decided: (a).
- **779. What a call answers once the stop or the device's leaving has come** (section 7.3). (a) As `umusb.c` once stopped: a write's bytes taken and dropped, a read none, leaving RUN taken, RUN refused not ready; a write to a port whose pipe has ended the same; (b) every call failed; (c) writes refused. **Recommended: (a)**: PortCls is not told of a surprise removal (`usbmidi.cpp`), so its streams must be able to drain and close against the gone device. Decided: (a). Kept by [0092](0092-midi-9x-remove-hold.md): failing a capture read after the removal was tried on Windows 98 SE and made the client re-submit it without end, so a read still answers none.
- **780. usbmidi's diagnostics** (section 7.2). (a) Left out; (b) carried, with value names of `RdcUsbMidi...` written to the driver's keys; (c) carried as they are. **Recommended: (a)**: they are usbmidi's own readings' means, the engine keeps its counters, and a value a driver writes is one more for `docs/using/` to describe. Decided: (a).
- **781. The front end's names and installation file** (sections 7.5 and 7.6). (a) `rdcumidi.sys` and one `rdcumidi.inf`, the class line in `[Models]` and the hand-picked id alone where XP and later read, no listed id, staging the installer's; (b) one INF for each system, as usbmidi's `mkinf.ps1` wrote them; (c) the class line on every system. **Recommended: (a)**: TargetOS decorations give XP and later the hand-picked id alone in one file, an INF cannot tell 98 SE from ME (the installer can), and a listed id is the manufacturer set's (question 83); the names are drafts. Decided: (a).
- **782. How the front end is checked** (sections 7.4 and 7.6). (a) Its image built by `scripts/build-midi.ps1` for x86 and amd64, its imports held to its lists, both Windows 98 lists and the 98 DDK's import libraries, not a step of `build.ps1`; its glue read by a host test over the WDM host and the engine with the host's threads, legs of `test-urbad.ps1`, with altered copies; the PortCls file read in a guest; (b) a fake PortCls for a host test of the C++ file; (c) the build alone. **Recommended: (a)**: the glue holds every decision of the front end, the PortCls file only connects it, and a fake of PortCls would read the fake. Decided: (a).

## 8. Questions

Roadmap 390 to 395, 512 to 514 (section 5.1), 777 to 782 (section 7.8) and 1150 to 1153 (section 9.6); 775 and 776 are record 0031's (section 13).

## 9. A real device's function: the audio control and MIDIStreaming interfaces (questions 1150 to 1153)

A reading with a real device, a Roland UM-ONE mk2 in its class-compliant mode (0582:0168, the device of the captured set `umtab`) passed by QEMU's `usb-host` to Windows 2000 under Windows' own UHCI driver, with `rdcumidi.inf` staged before the plug, found no device node with the class line `USB\Class_01&SubClass_03&Prot_00` in 300 s; the device was enumerated at full speed and its function went to Windows' own audio driver (`docs/issues/midi-real-device-function.md`). The rig's model (`tests/guests/midi/mididev.py`) had a MIDIStreaming interface alone, which no class-compliant device presents, so the emulator readings could not show it. A second plug of the same device, its function given `rdcumidi.inf`'s model by hand, stopped the guest inside Windows 2000's own `usbaudio.sys` install, before `rdcumidi.sys` was reached: so `rdcumidi.sys` itself is unread on real hardware.

### 9.1 What each system makes of the device

A USB MIDI 1.0 function is an audio function: an audio control interface (class 01h, subclass 01h) and, after it, a MIDIStreaming interface (subclass 03h) that the control interface's header names in its collection (USB MIDI 1.0, section 3 and Appendix B.3; USB Audio 1.0, 4.3.2; `umtab`: interface 0 audio control with no endpoint, interface 1 MIDIStreaming). The device's class is 00h and it has no interface association descriptor, so Windows' composite parent makes its functions; and that parent groups an audio control interface with the audio class interfaces after it into one function, named by the first: hardware ids `USB\VID_v&PID_p&REV_r&MI_nn` and `USB\VID_v&PID_p&MI_nn`, `nn` the audio control interface's number, and that interface's compatible ids, `USB\Class_01&SubClass_01&Prot_00`, `USB\Class_01&SubClass_01` and `USB\Class_01` (Microsoft, "Enumeration of interface collections on audio devices without IADs"). The configuration descriptor the function's device object answers holds only the function's interfaces, its count and length made to match.

| System | The composite parent | The function of an audio control and MIDIStreaming device | Read |
|---|---|---|---|
| Windows 98 Second Edition | `usbhub.sys`, from `usb.inf` (`USB\COMPOSITE`) | One function, `&MI_00`, "USB Audio Device" | By usb-wdm-free with its emulated device of this shape under 98 SE's own composite parent (its readings of `usbmidi`); here by the emulator readings of section 9.5 |
| Windows ME | `usbhub.sys`, as 98 SE | One function, `&MI_00` | By usb-wdm-free, as 98 SE; not read here |
| Windows 2000 | `usbhub.sys` | One function, `USB\Vid_0582&Pid_0168&Mi_00`, interfaces 0 and 1 | Here, with the real device; and by usb-wdm-free with its model under Windows' UHCI |
| Windows XP and later | `usbccgp.sys` | One function, `&MI_00` | Microsoft's page above; not read here |

A MIDIStreaming interface is a function of its own, with the compatible id `USB\Class_01&SubClass_03&Prot_00` that `rdcumidi.inf`'s class line names, only where no audio control interface comes before it: a device that leaves the control interface out, against the specification, or a MIDIStreaming interface after a function an interface association descriptor groups. The class line serves those, and no class-compliant device.

### 9.2 What reaches rdcumidi.sys, and what does not (questions 1150 and 1151)

The function's compatible ids are a USB speaker's, microphone's or headset's as well: an audio control interface of protocol 00h heads every USB Audio 1.0 function. Each of these systems has `usbaudio.sys` bound to the bare `USB\CLASS_01` (`wdma_usb.inf`: 98 SE line 25, ME line 24, 2000 SP4 line 27, XP SP3 line 36; read on the build host from the systems' extracted INFs). A line of `rdcumidi.inf` on `USB\Class_01&SubClass_01&Prot_00` would be the better match on every one of those functions, and on 98 SE, ME and 2000, where `[Models]` is read, `rdcumidi.sys` would take every USB speaker from `usbaudio.sys`. Refusing the function at the start does not give it back: Windows does not try the next driver after a start that fails, and the speaker is left at code 10 with no sound (usb-wdm-free's readings on 2000, which also found that an unsigned INF's date does not outweigh the better match there). So:

1. **No class line names the audio control subclass**, in either INF; `scripts/check-midinf.py` fails any id `USB\Class_01` alone or with a subclass other than 03h in any models section of the two.
2. **A class-compliant device reaches `rdcumidi.sys` by its function's own id**, `USB\VID_v&PID_p&MI_nn`, from a list of the manufacturer set (question 83 placed `usbmidi`'s id lists there): `src/manufacturer/inf/rdcumidm.inf`. A row names one product whose function holds MIDIStreaming and no audio streaming interface, its ids read from the device; the first, the UM-ONE mk2 in its class-compliant mode, `USB\VID_0582&PID_0168&MI_00`, whose descriptors are `umtab`. A hardware id ranks above any compatible id, so the row takes the function from `usbaudio.sys` and from nothing else. The device's whole id (`USB\VID_v&PID_p`) is not listed: under a stack whose own hub names the device node by it, the row would take the device from the composite parent.
3. **The rows are in the undecorated `[Models]`**, which 98 SE, ME and 2000 read; `[Models.NTx86.5.1]` and `[Models.NTamd64]` are empty, `usbaudio.sys` serving USB MIDI on XP and later (record 0017, section 4). ME's `usbaudio.sys` serves USB MIDI too, and the INF cannot tell ME from 98 SE: whether the file is offered on ME is the installer's, as the class line's staging is (question 781). The manufacturer set is offered by device name, unticked, not staged by default (question 84).
4. **`rdcumidm.inf` installs `rdcumidi.sys` with `rdcumidi.inf`'s own sections**: its `[Version]` and `[Manufacturer]` lines are the class INF's, the text from `[SourceDisksNames]` up to `[Strings]` the same bytes, its strings the class INF's less its two model names; `scripts/check-midinf.py` holds the two to that, with altered copies it must catch. `rdcumidi.sys` is found beside it, in the folder it is installed from: `scripts/build-midi.ps1` copies it beside the x86 image. An `Include` of `rdcumidi.inf` in its place would not be found once installed: Windows 2000 and later keep an INF of a third party as `oemN.inf`, and `Include` names a file of the system's INF folder by its own name.
5. **Any other class-compliant device** is installed by hand on 98 SE and ME once plugged in, with `rdcumidi.inf`'s model of the id `RDCUMIDI_BY_HAND` (the Update Driver wizard needs the device present). On 2000 it must be named before its first plug: its function's id, read on another system, added to `rdcumidm.inf`'s `[Models]` and that file staged (by the RDC installer, or found through Windows' own `DevicePath`) before the device is plugged in. Windows 2000 has no USB MIDI driver: the real device's function went to its `usbaudio.sys`, whose install stopped the guest once (`docs/issues/midi-real-device-function.md`); usb-wdm-free saw that driver stop 2000 with an emulated device of the same shape, and read the same route of an id added before the first plug on 2000. A device plugged before any INF here names it is therefore left to the system, and the user documents say so (`docs/using/midi.md`).

Not done: usb-wdm-free's option of a co-installer on 2000 that reads the function's configuration descriptor through the hub from user mode and marks `usbaudio.sys`'s node bad for a function with MIDIStreaming and no audio streaming interface. It would serve every device and leave speakers alone, but it is a new user-mode file on one system, and whether that read works at install time on 2000 is not known; a record of its own if the maintainers want it.

### 9.3 How the driver finds the MIDIStreaming interface (question 1152)

As it was written; nothing assumes interface 0 is the MIDIStreaming one. The URB adapter reads the configuration the function's device object answers and selects it with every interface of the function at alternate 0 (record 0031, question 613): the audio control interface and the MIDIStreaming one, and on a function installed by hand any audio streaming interface too, at its alternate 0, which has no endpoint. The front end starts the WDM host with `RDCUCL_WH_IF_MATCH` (`rdcumdwg.c`), and the host attaches the core to the first interface of the function at alternate 0 that the core's class table matches, class 01h and subclass 03h (`rdcuclwm.c`; record 0029, section 9, question 630): the MIDIStreaming interface, whatever its number. The core's `Attach` refuses an interface that is not MIDIStreaming (section 5.1: `umtab`'s interface 0 refused, 1 attached), and a function with none is refused at the start, `STATUS_NO_SUCH_DEVICE`. Alternate 0 of the MIDIStreaming interface is not selected again (section 3.2).

`tests/host/rdcumdwt.c` reads it through the glue, the WDM host and the URB adapter: the `umtab` configuration (MIDIStreaming interface 1, OUT 0x02, IN 0x81) and an audio function with an audio streaming interface 1 before its MIDIStreaming interface 2, each started, both or all three interfaces selected at alternate 0 in one SELECT_CONFIGURATION and none selected again, one port each way, a note sent on the function's own OUT endpoint, nothing left at the stop. Two altered copies of `rdcumdwg.c` start the host on interface 0 and on interface 1 in place of the match; the cases catch each (`scripts/test-urbad.ps1`).

### 9.4 The rig's model

`tests/guests/midi/mididev.py` presents a second shape, `--shape umtab`: the captured set's own bytes, read from `tests/host/captured`, so vendor and product 0582:0168, the audio control interface 0 and the MIDIStreaming interface 1, bulk OUT 0x02 and IN 0x81, full speed only, the rig's own strings (the set holds no string's text), and the rig's loopback, every OUT echoed on the IN. The old shape, a MIDIStreaming interface alone, stays the default (`--shape lone`), for the class line. `tests/guests/midi/run_midig.py --shape umtab` copies or stages `rdcumidm.inf` after `rdcumidi.inf` and waits for `USB\VID_0582&PID_0168&MI_00`; on XP the id is given `rdcumidi.inf`'s model by hand, as before. `test_mididev.py` and the rig's self-test read the shape and the legs.

### 9.5 Readings a guest is to give

Emulator readings: the `umtab` shape on Windows 2000 and on Windows 98 SE under each system's own UHCI driver, each the function `&MI_00` bound to `rdcumidi.sys` from `rdcumidm.inf` with no install of `usbaudio.sys` before it, then section 7.7's readings. A real-device reading: the UM-ONE mk2 on Windows 2000 under Windows' UHCI driver, `rdcumidm.inf` staged before the plug, the function bound to `rdcumidi.sys`, notes out (no loopback cable: nothing comes back), under record 0017, section 5.1's rules.

### 9.6 Questions

Each is also a numbered question of `docs/roadmap.md`, decided not by the maintainers' own choice but under their standing instruction, by its recommended option, an independent review agreeing once its fix was written in.

- **1150. How a class-compliant MIDI device, an audio control and a MIDIStreaming interface, reaches `rdcumidi.sys`** (sections 9.1 and 9.2). (a) By its function's own id `USB\VID_v&PID_p&MI_nn` from a list of the manufacturer set, in the undecorated `[Models]` alone; any other such device by hand on 98 SE and ME, and on 2000 by its id added to the list and staged before its first plug; the class line kept for a MIDIStreaming interface alone; no line on the audio control subclass; (b) a class line `USB\Class_01&SubClass_01&Prot_00` in `[Models]`, the driver refusing a function that has an audio streaming interface; (c) a co-installer on 2000 that reads the function's descriptors and marks `usbaudio.sys`'s node bad for a MIDI-only function. **Recommended: (a)**: (b) takes every USB speaker on 98 SE, ME and 2000 and leaves it at code 10, Windows trying no other driver after a refused start; (c) serves every device but is a new user-mode file whose read at install time on 2000 is not known.
- **1151. Where the list's rows are** (section 9.2). (a) `src/manufacturer/inf/rdcumidm.inf`, installing `rdcumidi.sys` with `rdcumidi.inf`'s own sections, the two held to the same text by `scripts/check-midinf.py` with altered copies, copied beside the x86 image by `scripts/build-midi.ps1`; (b) the rows in `rdcumidi.inf`; (c) `rdcumidm.inf` with an `Include` of `rdcumidi.inf`. **Recommended: (a)**: question 83 puts `usbmidi`'s id lists in the manufacturer set; (c) is not found once Windows 2000 keeps the file as `oemN.inf`.
- **1152. How the driver finds the MIDIStreaming interface of a function** (section 9.3). (a) As written: every interface of the function selected at alternate 0, the core attached to the first interface its class table matches, read by host tests over the `umtab` configuration and an audio function with an audio streaming interface, with two altered copies of the glue; (b) the front end asks for the last interface of the function; (c) the core given the function's whole set and choosing. **Recommended: (a)**: the match is the host's, by the core's own table, for every front end (question 630), and a front end holds no device-kind logic; (b) is wrong for a function with an interface after its MIDIStreaming one.
- **1153. How this is read** (sections 9.3 to 9.5). (a) The host tests and the INF check above; the rig's model given the `umtab` shape beside the old one, with its host tests; emulator readings on 2000 and 98 SE with that shape; one reading of the real UM-ONE on 2000, `rdcumidm.inf` staged before the plug; (b) the real device alone; (c) the emulator alone. **Recommended: (a)**: the model shows the systems' grouping on every leg, and the real device what no model shows (its own timing, and Windows' path to the driver with nothing of the rig's in between).
