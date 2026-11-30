# The MIDI WDM front end, on the build host

What was run for the MIDI 1.0 core's WDM front end (roadmap task 7.9; design record 0020, section 7; questions 777 to 782), on the build host: no guest, no machine, no emulator, no device. Host-only and the build; not read yet in a guest. Single readings.

## What was run

All at `0c4f90d` of this branch (the arrival's check at `bda622d`, whose files it reads are the same at `0c4f90d`; the glue's host test and the image on the working files `0c4f90d` carries: no file they read changed after the runs), on the build host, the kits found under the worktree's `tools` folder, `rdcutypes.h` from an rdc-usb-core checkout at `5ebca1e` (not the commit of `scripts/core.commit`; single reading, stated).

**The arrival.** `python scripts/arrival-midi/midi_arrival.py --source-repo <a usb-wdm-free clone> check`: the candidate nine files, 2,706 lines, fourteen lines rewritten as listed, 0 differences; the source part nine files, nine ranges, four renames, 30 edits, 0 failures; the four destinations of the map, 0 differences each; `midi arrival: 0 failures`. Its `self-test`: 0 failures.

**The image.** `scripts/build-midi.ps1`, exit 0: `x86\rdcumidi.sys` (MSVC 6.0, the Windows 2000 DDK; subsystem 4.00) and `amd64\rdcumidi.sys` (WDK 7.1; subsystem 5.02), each with `rdcumidi.inf` beside it; the x86 imports, 48 rows, each declared by the Windows 98 DDK's own import libraries and within `scripts/imports/rdcumidi.imports` and both Windows 98 lists ("OK: import check: 1 binaries within their lists and both Windows 98 floors"); the amd64 imports, 43 rows, within `rdcumidi.amd64.imports` ("OK: import check: 1 amd64 binaries within their lists"); the glue's KS numbers checked against the kits' `ks.h` in the C++ file's compile. Sizes and SHA-256 as the script printed them:

| Image | Bytes | SHA-256 |
|---|---|---|
| `x86\rdcumidi.sys` | 37,184 | `5bb1cf09e09cb717d7684bdf9c46b945661610bee10baaf584be3440f20b5378` |
| `amd64\rdcumidi.sys` | 49,664 | `da1c01161b219a0cca203dda1f05c99a61baabda903916859562dd7576fedb6b` |

An image's bytes change from one link to the next (two builds at `bda622d`, before the glue's fix, gave other hashes at the same sizes), and the script packages nothing; the batch's build makes those that ship.

**The other images over the changed WDM host**, at `bda622d` (`src/adapt` is the same at `0c4f90d`), the same kits: `scripts/build-urbad.ps1` (the link check `rdcuclwk.sys`, its eight altered copies each failing at a number check, its imports within its unchanged lists and both Windows 98 lists) and `scripts/build-msfe.ps1` (the storage front end's `rdcumsc.sys`, its imports within its unchanged lists, both Windows 98 lists and what rdc-winwdm's `WINWDM.386` supplies, read from an rdc-winwdm checkout), exit 0 each: the call adds no import to them.

**The glue's host test.** `tests/host/rdcumdwt.c` by `scripts/test-urbad.ps1` (its run in `adapter-over-urbs-kernel.md`, "The front end's calls", exit 0): `w-msvc6-c`, `w-msvc6-o2`, `w-ow` and `w-wdk71-amd64`, 330 checks, 0 failures each (271 of them `rdcuclwx.c`'s, run first; 59 the glue's). The glue's altered copies, each of which the glue's own cases must catch: 13 of 13 caught.

| Altered copy | What it changes |
|---|---|
| `wg-state-direct` | A state change run on the caller's thread, not through `RdcuClWhCall` |
| `wg-stop-nowait` | The stop does not wait for a call inside the gate |
| `wg-gone-write-kept` | A write to a port whose pipe has ended takes nothing |
| `wg-closed-write-kept` | A write at the closed gate takes nothing |
| `wg-acquire-as-stop` | ACQUIRE taken as STOP |
| `wg-gone-run-taken` | RUN of a port whose device has left answers success |
| `wg-closed-run-taken` | RUN at the closed gate answers success |
| `wg-power-direct` | The engine's `Suspend` run on the caller's thread |
| `wg-resume-lost` | No `Resume` at D0 |
| `wg-leave-silent` | The last call to leave a closed gate does not say so |
| `wg-read-closed` | A read at the closed gate answers a byte |
| `wg-name-unbounded` | A filter's name not ended at 31 units |
| `wg-unbind-nowait` | A notification taken away at the closed gate returns before the stop has taken them all |

The cases (record 0020, section 7.4): the start, the engine's `Attach` and its string requests on the executor, two filters and two ports each way, a name, the IN transfers kept by the device, no such port or state refused, the stop, nothing left, a second stop; a write before RUN taking nothing, RUN each way, a note written and sent as one packet of cable 0, the output port told, a note received and read, the input port told, the engine's counts; ACQUIRE while the device keeps an OUT transfer (the transfer given its 2 s, then cancelled, on the executor) and the queued note sent at RUN after it; STOP dropping a queued note; a transfer past its time cancelled by `Work`, then a STOP, every abort on the executor; D3 ending the IN transfers through the engine's `Suspend`, D3 again doing nothing, D0 starting them again; the device gone (writes dropped, RUN refused, leaving RUN taken); the stop while a STOP is inside the gate (the stop waits until the STOP has given the transfer its time) and a notification taken away by a thread that first runs once the gate is closed (it returns only after that, once the stop has taken every notification away), then every call at the closed gate; a device with no MIDI interface refused with nothing left; no memory, lock, DPC or thread left.

Earlier, not kept as readings: builds with gcc under WSL while writing (`-m32`, AddressSanitizer and UndefinedBehaviorSanitizer, POSIX threads), 329 checks, then with the fix of the closed gate's taking away 330, 0 failures, and the glue's altered copies by a loop of the scratch folder's: each of the thirteen caught; a fourteenth, the gate's flag replaced by the instance's pointer, was not, as the pointer is cleared at the stop when the flag would be, and is not kept.

## A real device's function

Record 0020, section 9 (questions 1150 to 1153), after a reading of the real UM-ONE mk2 on Windows 2000 found its function out of the class line's reach (`docs/issues/midi-real-device-function.md`). Host tests and the build only, on the build host, with the kits of the runs above; rdc-usb-core at the commit of `scripts/core.commit`.

**The glue's host test.** `tests/host/rdcumdwt.c` by `scripts/test-urbad.ps1`, exit 0: `w-msvc6-c`, `w-msvc6-o2`, `w-ow` and `w-wdk71-amd64`, 562 checks, 0 failures each (489 of them `rdcuclwx.c`'s, run first; 73 the glue's, 14 of them new). The new cases (section 9.3): the `umtab` configuration (audio control interface 0, MIDIStreaming interface 1, OUT 0x02, IN 0x81) and an audio function of audio control interface 0, audio streaming interface 1 (no endpoint at alternate 0, an isochronous IN at alternate 1) and MIDIStreaming interface 2 (OUT 0x01, IN 0x81): each started through the glue, one SELECT_CONFIGURATION with its two or three interfaces at alternate 0 and no interface selected again, one filter with one port each way, the IN transfers kept on 0x81, a note sent at RUN on the function's own OUT endpoint, nothing left at the stop. The glue's altered copies: 15 of 15 caught, the two new ones among them:

| Altered copy | What it changes |
|---|---|
| `wg-interface-0` | The host started on interface 0 in place of the class table's match: the audio control interface of every case's function, which the core refuses |
| `wg-interface-1` | The host started on interface 1: caught by the audio function, whose interface 1 is audio streaming |

The rest of the script's run, unchanged: `rdcuclwt` 759 checks on its five legs, `rdcuclwx` 489 and `rdcumsbw` 632 on their four, 0 failures each; altered copies 91 of 91, 114 of 114 and 12 of 12 caught.

**The INFs.** `scripts/check-midinf.py --self-test`, exit 0: 33 checks on `rdcumidi.inf` and `rdcumidm.inf`, no failure; 16 of 16 altered copies caught (a class line on the audio control subclass, the bare audio class and the class line on XP in the class INF; a class line, a whole device's id, a row on XP, another install section, the 9x install without SysAudio, the service's start type, a shared string, a row's name missing and without " (RDC)", another class, a row twice, a line ended by LF alone and a byte that is not ASCII in the manufacturer INF).

**The build.** `scripts/build-midi.ps1`, exit 0: `rdcumidi.sys` for x86 and amd64 within their import lists and both Windows 98 floors, `rdcumidi.inf` beside each image and `rdcumidm.inf` beside the x86 one, `DriverVer` stamped. The driver's sources are unchanged by section 9; no guest reading is made by these runs.

**The rig.** `tests/guests/midi/test_mididev.py`, 0 failed, its new cases reading the `umtab` shape: the captured set's 18 and 101 bytes, two interfaces told to QEMU (01/01/00 and 01/03/00), endpoints 0x02 and 0x81 on interface 1, the connect message naming 0582:0168 at full speed and release 1.10, GET_DESCRIPTOR answering the captured bytes, SET_INTERFACE of interface 1 at alternate 0 taken and of interface 2 refused, an OUT on 0x02 echoed on 0x81 and one on 0x01 refused, high speed refused, the `lone` shape still the default. `run_midig.py selftest` (with an rdc-usb-windows checkout), 0 failed, its leg cases for the `umtab` shape on 98 SE, 2000 and XP: every wait and show naming `USB\VID_0582&PID_0168&MI_00`, `rdcumidm.inf` copied or staged after `rdcumidi.inf` (on XP copied, the id installed by hand).

## Not read

PortCls, KS and the C++ file (`rdcumdwd.cpp` is read by its build alone: no fake of PortCls); the installation file on any system; two processors truly at once; any system, stack or device. The readings of record 0020, sections 7.7 and 9.5 are jobs of the shared guest queue, not read yet in a guest.
