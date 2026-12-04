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

## Windows 9x STOP regression host checks

The working fix for the STOP hang after `062e3f02` built with
`scripts/build-midi.ps1 -LogE9` and with tracing disabled. The x86 and
amd64 import checks passed, including both Windows 98 import floors for x86.

`scripts/test-urbad.ps1` passed on the build host. Each MIDI leg
(`w-msvc6-c`, `w-msvc6-o2`, `w-ow`, and `w-wdk71-amd64`) reported 827
checks and zero failures. All 16 MIDI glue altered copies were caught.
The host cases check that STOP cancels a held transfer, that the reopened
render stream sends a new note, and that a pending capture create becomes
eligible for the removal reset when its first read arrives. The host
suite uses a fake bus and does not exercise the PortCls dispatches.

## Windows 9x pin identification during removal

In one Windows ME guest reading of `93aed365` with input and output open
in `midigd hold`, the create for `c155bb30` raised the tracked-open count
from zero to one. Removal completed both KS reset requests for that file,
PortCls returned, and the guest reported `G HOLD PASS`.

In one Windows 98 SE guest reading of the same build and hold mode, both
creates (`c15066b0` and `c1512af0`) returned success with zero tracked
opens. Earlier loopback and STOP creates also returned success with zero
tracked opens, including files followed by capture-stream destruction.
At unplug the glue stop completed. PortCls received removal without a
reset, processed one pin's cleanup and close, and never returned in the
recorded trace. This build requires the name-based CaptureRequest to
pass before it can track the file. Its trace does not show which name
or related-file check failed on Windows 98 SE.

The updated driver built with and without `-LogE9`. The x86 and amd64
import checks passed, including both Windows 98 import floors for x86.
`scripts/test-urbad.ps1` exited zero. Each MIDI leg (MSVC 6 debug and
optimized, Open Watcom, and WDK 7.1 amd64) ran 837 checks with zero
failures, and all 16 MIDI glue altered copies were caught. The added cases
read file accounting for capture without a KS name, nested and concurrent
creates, render and filter exclusion, replay, and the fallback reset.
The updated image awaits guest readings on Windows 98 SE and ME.

## Windows 9x capture stop before reset

Both `-LogE9` removal variants built with `scripts/build-midi.ps1` on the
build host. Their x86 imports passed both Windows 98 floors and their
amd64 imports passed the amd64 list. `scripts/test-urbad.ps1` exited zero.
Each MIDI leg (MSVC 6 debug and optimized, Open Watcom, and WDK 7.1 amd64)
ran 845 checks with zero failures. The suite caught all 16 MIDI glue
altered copies. The added host cases check the pin state and reset
sequence and the disconnected capture read result. The PortCls removal
sequence awaits Windows 98 SE and ME guest readings.

On Windows 98 SE, variant A logged about 1.3 million immediate read failures as the client resubmitted, and removal stalled after `KSRESET_BEGIN`.

## Windows 9x release hold restored

On the build host, the ordinary and E9 MIDI builds and the audio build
passed their x86 and amd64 import checks. `scripts/test-urbad.ps1`,
`scripts/test-aufw.ps1` and `scripts/test-aufe.ps1` exited zero, including
their altered-copy checks. The MIDI and audio glue suites exercise the
shared hold rules using the fake kernel. They check the quiet run after
stream destruction and dispatch completion, the 500-delay cap with a
frozen interrupt clock and the inactive NT gate. PortCls close and removal
with the restored hold are read in the guest (see the readings below).

## Windows 9x wait mode during normal operation and removal

The fake WDM kernel advances an ordinary 30 ms bounded wait through a
timed kernel wait on both VMM glues. The altered copies that enable stalls
at start fail that check. With the clock frozen and timed waits rejected,
both owning glues retry the drain and join their host threads. The MIDI
reopen fixture exits immediately for a closed slot, caps a closing
slot at 200 delay steps of 10 ms with clock reads rejected, and lets a
queued closer clear the slot at the first step so the reopen proceeds (a
busy spin there starved the closer on one processor). The host script also checks that both WDM removal entry points use
their glue shutdown before the common removal requests D0.

On the build host, `scripts/test-urbad.ps1`, `scripts/test-aufw.ps1` and
`scripts/test-aufe.ps1` passed, including the altered-copy checks. The
ordinary and E9 MIDI builds and the audio build passed their x86 and
amd64 import checks, including both Windows 98 import floors on x86.

Guest readings of the final package (model device, UHCI; record 0092,
Readings, has the detail). Windows 98 SE output-only and closed-first
unplugs: G STOP PASS with marked=1 and the close about 2035 ms, no create
refused with 80000011; the output-only hold ended on the 25-quiet-step exit
and PortCls remove returned. The closed-first verdict is judged from the
debugcon lines "remove PortCls in" and "remove PortCls out"; its "G HOLD
FAIL" and every 98 SE leg's "E0 EXIT install 1" are rig artefacts by
construction (a quiet mode that never polls, and the first-boot install
pattern). ME default unplug with both pins open (twice) and output-only:
G HOLD PASS, G POWER PASS, G STOP PASS with marked=1, remove PortCls out,
G END, none refused with 80000011. With stall waits on for the whole
binding the 98 SE close took 5.3 to 5.5 s and failed G STOP; with a busy
reopen wait two of the three ME runs (output-only and the first default run)
refused 29 creates each and lost the marker, the second default run had none
and marked=1. The rig is `tests/guests/midi` on the `wt/midireal` branch at
commit c8f8eef3, which carries the hold modes and the marked gate that fails
G STOP when the marker was not done.

