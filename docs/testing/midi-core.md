# The MIDI 1.0 core, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0020: the MIDI 1.0 core (`src/class/midi`), its arrival and its host tests. Host tests only: no controller, no system, no device.

## What was run

- **This repository:** branch `wt/midicore`, the commit that adds this record.
- **The source:** usb-wdm-free at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, read with git in a clone. WINUSB 1.4-pre's `src/nt/src/usbaudio.c` (record 0020, section 4) was read and not built or run.
- **rdc-usb-core:** at commit `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`), a clone.
- **The tests:** `tests/host/rdcumdtp.c` and `tests/host/rdcumdte.c`, by `scripts/test-midi.ps1 -Rebuild`; the descriptors are the source's built-in ones and ones made up here, no captured set.
- **Compilers:** MSVC 6.0 (`cl -W3`); Open Watcom 2 (`wcl386 -w3 -bt=nt`). Both x86.

## The host tests

| Compiler | `rdcumdtp` checks | `rdcumdte` checks | Failures | Build warnings | Mutants caught |
|---|---|---|---|---|---|
| MSVC 6.0 | 461,436 | 8,779 | 0 | 0 | 92 of 92 at 8124089 |
| Open Watcom 2 | 461,436 | 8,779 | 0 | 0 | 92 of 92 at 8124089 |

Single readings; the tests are deterministic, with no timing and no device. The mutants are 76 of `rdcumden.c`, 8 of `rdcumdpk.c` and 8 of `rdcumdds.c`. At first three were not caught (a submit while the pipe's transfer is cancelled, a cancel nobody asked for submitted again at once, a descriptor past the end of the blob); a case was added for each. `rdcumdte` was also built with gcc's address and undefined-behaviour sanitizers (32-bit), 8,779 checks, 0 failures, nothing reported.

## Read again after the review and the merges of dev

At the commit that adds this section, after the review's findings (a drain waiting for a submission on its way, the stop of an instance being detached or beside a device reset, the tenth failure, the contexts) and the merges of dev at 9e8d872 and 334f105 (contract draft 0.3): `rdcumdte` 8,779 checks and `rdcumdtp` 461,436, 0 failures, 0 warnings, with MSVC 6.0 and Open Watcom 2. The engine's 86 mutants (102 in all) were built and run with gcc under WSL, each caught; with MSVC 6.0 and Open Watcom 2 the mutant runs were begun and not waited for, the first ten and fifteen caught. The arrival checks of storage, HID, UAS, CD and DVD, uac1, MIDI, the audio core and serial: 0 failures each. `scripts/build.ps1` was run to its step 8 and stopped there by hand, its time spent; steps 1 to 7 passed. Single readings.

## WINUSB 1.4-pre's two defects

Pinned as rules given to copies of the engine, not by running WINUSB's code: `w-stalled-in` and `w-stalled-in-halt` (a stalled input is not submitted again) fail `TestStalledIn`; `w-out-ring-drop` (a full ring drops and answers success) fails `TestOutRingFull`. Beside them `w-error-at-once` and `pk-undefined`. Each caught with both compilers.

## Other builds of the core alone

`rdcumden.c`, `rdcumdpk.c`, `rdcumdds.c`, with no C library's header on the path: MSVC 6.0 `-W4 -Za -X` at `-Od`, `-O1` and `-O2`, one warning (C4244, `rdcumdpk.c` 20, a line as it arrived, seen at `-W4` only), and no symbol wanted but the contract's and the core's own; Open Watcom 2 `wcc386 -wx -za -ox`, no warning; WDK 7.1's amd64 compiler `-W4 -X -O2`, no warning, with `memcpy` and `memset` wanted by the compiler's own structure copies and fills. Compiled only, not linked into a driver.

## The arrival

`python scripts/arrival-midi/midi_arrival.py check`: the candidate 6 files, 1,889 lines, 12 lines rewritten as listed, 0 differences; the range map 6 ranges, 4 renames, 15 edits, each destination 0 differences, 0 failures. `self-test`: 0 failures.

`scripts/build.ps1`, of 18 steps: steps 1 to 12 passed, every host suite and this one among them; step 13, the storage arrival check, stopped the run because the clone of rdc-usb-core used has no mirrors under `external`. Steps 13 to 18, the arrival checks, were then run one by one with the mirrors named: 0 failures each.

## Not read

More than one processor; any host of a system, the WDM front end not being written (record 0020, section 6); any emulated or real device; the captured set `umtab` (read since, by its own suite: `midi-umtab.md`); the core over `src/adapt`.
