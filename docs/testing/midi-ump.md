# MIDI UMP arrival and host vectors

Record 0050, section 16; roadmap task 7.12, step 4. The implementation is
behind RdcUsbMidiUmp, default 0. rdcumidi.sys reads the device driver key
and passes the values through its glue to the WDM host. rdcuaud.sys reads
it through the function table, after its five audio settings; the MIDI
child uses its stored settings base. No task is ticked by this record.

## What was run

| Check | Observed |
|---|---|
| midi_arrival.py check against usb-wdm-free | 9 files, 2706 candidate lines, 9 ranges, 4 renames, 30 edits, 4 destinations; 0 differences or failures |
| midi_arrival.py self-test | 0 failures |
| ump_arrival.py check against the WINUSB 1.4-pre snapshot | 2 source files, 411 candidate lines, 8 destinations; 0 failures |
| ump_arrival.py self-test against that snapshot | 8 of 8 altered destinations caught; 0 failures |
| check-midinf.py --self-test | 34 checks, 0 failures; 18 of 18 altered copies caught |
| check-text.ps1 -SelfTest | 10 cases, 0 failures |
| check-text.ps1 | all tracked and unignored text ASCII with CRLF |
| check-lists.ps1 -Check | 57 ticked tasks; every summary and task-number check passed |
| PowerShell parser | test-midi.ps1, build-midi.ps1 and test-urbad.ps1: 0 parse errors |
| Python bytecode compilation | ump_arrival.py and check-midinf.py: succeeded |
| git diff --check | no errors |

## Host suites and builds

Single runs.

| Run | Compiler legs | Result |
|---|---|---|
| `scripts/test-midi.ps1`: `rdcumdt2.c` (new), `rdcumdte.c`, `rdcumdtp.c`, `rdcumdtu.c` | MSVC 6.0 /Od, MSVC 6.0 /O2, Open Watcom 2, WDK 7.1 amd64 | 1,303, 8,857, 461,436 and 6,826 checks, 0 failures and 0 build warnings on each leg; 109 of 109 altered copies and 28 of 28 in `rdcumdtu` caught on each leg, among them the five codec copies and the three pinned WINUSB 1.4-pre defects |
| `scripts/build-midi.ps1`, `rdcumidi.sys` | x86 MSVC 6.0 with the Windows 2000 DDK, amd64 WDK 7.1 | built; x86 within its import list and both Windows 98 floors, amd64 within its list |

Host tests and the build only; not read in a guest. Neither a model nor a real MIDI 2.0 device was read. The default stays 0.

## Settings integration checks

The glue case supplies a value of 1 and reads it back through
RdcuMdConfigGet. The function-table case checks the appended MIDI setting
row and the combined count. The audio glue case supplies all six rows.
The image and function-table build lists include rdcumdum.c beside
rdcumden.c.

These were run after this branch was brought up to date with the audio
function table and the levels, single runs: `test-midi.ps1` on its four
legs with the counts above (109 of 109 and 28 of 28 altered copies caught
on each), `test-aufn.ps1` (471 checks, 0 failures on each of four legs,
11 of 11), `test-aufw.ps1` (665 checks, 0 failures on each of four legs,
16 of 16), `test-aucore.ps1` (585 checks, 45 of 45), `test-audio.ps1`
(every test exit 0, 179 of 179), and `build-midi.ps1` and `build-aufe.ps1`
(x86 within its import list and both Windows 98 floors, amd64 within its
list). The INF checker self-test, the text check and the list check passed.

## What the cases hold

rdcumdt2.c contains packet-size, conversion, scaling, SysEx, stream reply,
function-block name, GTB truncation and port-choice vectors. Its engine
cases use the fake lower edge bound to the fake host: alternate 0 at 0,
alternate 1 at 1, invalid-setting default, endpoint and block discovery,
MIDI 1.0 negotiation, MIDI 2.0-only conversion, GTB fallback, group-range
routing, directional blocks, stall recovery, full-ring acceptance, protocol
restoration after reset, refused cancellation and kept discovery storage.
The original three suites remain unchanged. Five altered codec copies and
the three pinned WINUSB defect copies run against the new suite.

The available usbaudio.c hash differs from record 0050, section 2.2; the
verified hashes and exact ranges are in ARRIVAL.tsv and the provenance
record. The Linux 7.4-rc3 files named by uavnd.h each carry
`// SPDX-License-Identifier: GPL-2.0-or-later` as line 1, recorded in
docs/legal-provenance.md. GPL-2.0-or-later records the maintainers' answer to question 1170.
