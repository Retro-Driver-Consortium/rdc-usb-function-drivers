# The HID core's precision touchpads and what WINUSB's hid.c adds

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of the change of design record 0005, section 10 (roadmap task 6.2): WINUSB 1.2's touchpad code arrived in `src/hid/rdcuhdtp.c` and used by the core, and four behaviours of WINUSB's `hid.c` taken into the core. Host tests on the build host, with two compilers each in both signedness modes of plain `char`; single readings. No device, emulator or harness was read.

## What was run

- **This repository:** branch `wt/hid-parity`, the commit that adds this record. `scripts/arrival-hid/hidranges.py check`: `hid-ranges.json` 4 files, 17 ranges, 51 edits, 0 failures, `rdcuhdco.c`, `rdcuhdrp.c` and `rdcuhdin.h` 0 differences; `ptp-ranges.json` 1 file, 2 ranges, 33 edits, 0 failures, `rdcuhdtp.c` 0 differences; `--self-test` 0 failures.
- **rdc-usb-core:** commit `ed6dc6de5e89c6c4010ff2e557aa1b89ed0f3aa5`, read in place (the same before and after the final run): `src/include`, `tests/host/fakeseam.c` and `fakeseam.h`, `src/common/usbclass.c`, `usbxfer.c`, `usbenum.c`, `usbhub.c`, `usbutil.c`, `dmapool.c`; and its mirrors of WINUSB 1.4 (its NT line, as it stood at 1.3) (`bf571d2`) and WINUSB (`931b07f`) for the range maps.
- **The tests,** by `scripts/test-hid.ps1`:
  - `tests/host/rdcuhdtg.c`, the touchpads, over two report descriptors constructed from the HID Usage Tables: five fingers a report with a scan time, a mouse collection (report 5) before the touch pad (report 1) and the configuration collection (feature reports 3 and 4); and two fingers a report (hybrid) with no scan time. It reads the descriptor (five slots, report 1, the pad 100 by 60 mm from its physical extent and unit, the scan time, the contact count and the button found, a finger every 6 bytes), the feature reports' bytes (Input Mode 3 in report 3; surface and button bits in report 4), and drives reports through `ptp_input` with the fake host's clock and `ptp_tick` every 10 ms: one finger moving 2 mm and 3 mm (16 and 24 counts); taps of one, two and three fingers (left, right, middle; let go after 180 ms for one finger and 50 ms for more, not before); a double tap (down, up, down, up); tap and drag (the button held while the finger moves 10 mm and after, let go with the lift, no click after); two fingers 5 mm down (wheel -2), up (+2), right (pan +2), with no pointer motion; three fingers 14 mm right (button 4) and left (button 5); a palm alone (nothing) and a finger beside a palm (pointer motion, no scrolling); the pad's button with one finger (left, let go while the finger rests, no tap after) and two (right); three fingers over two reports (middle) and a report of a lost frame's rest (nothing); `ptp_release` letting a held click go at once; and through the core, reports through `HidDone` (a tap), `HidTick` letting it go, `HidMouseCount` 1, `HidMouseButtons` 5, `HidMouseHasWheel` true, `HidReleaseInput` with nothing held. 177 checks.
  - `tests/host/rdcuhdtw.c`, what `hid.c` adds: a boot mouse's fourth byte as its wheel (-1, 3, none with three bytes); a pen's eraser as the right button; a touch screen with no tip switch keeping its Button 1, one with a tip switch not using its Button 2; relative X, Y, wheel and pan with Logical Minimum 0 read as -5, -3, -1, -2; Print Screen and Pause pressed once and not repeated over a second, an ordinary key repeated. 40 checks.
  - `tests/host/rdcuhdts.c`, the signed values of section 9, unchanged but for its head comment, now linked with `rdcuhdtp.c`. 83 checks.
- **Compilers:** MSVC 6.0 (`cl` 12.00.8804, `-W3`), plain `char` signed by default and unsigned with `-J`; Open Watcom 2.0 beta (`wcl386 -w3 -bt=nt`), plain `char` unsigned by default and signed with `-j`.

## After the change

| Compiler, mode | Plain char | rdcuhdts | rdcuhdtw | rdcuhdtg | Build warnings |
|---|---|---|---|---|---|
| MSVC 6.0 | signed | 83, 0 failures | 40, 0 failures | 177, 0 failures | 0 |
| MSVC 6.0 `-J` | unsigned | 83, 0 failures | 40, 0 failures | 177, 0 failures | 0 |
| Open Watcom 2 | unsigned | 83, 0 failures | 40, 0 failures | 177, 0 failures | 0 |
| Open Watcom 2 `-j` | signed | 83, 0 failures | 40, 0 failures | 177, 0 failures | 0 |

## Before the change

`rdcuhdtw.c` built against `src/hid` as it stood before (the parent commit's `rdcuhdco.c`, `rdcuhdrp.c`, `rdcuhdin.h`), the same four ways: 40 checks, 18 failures in each, the same with each compiler and mode:

- the boot mouse's wheel, 4: no wheel and no event for a wheel alone;
- the pen's eraser, 2: not found, no right button;
- the touch screen with a button, 3: its button dropped, no left button down or up;
- relative fields from 0, 8: not marked signed; X 251, Y 253, wheel 255, pan 254 for -5, -3, -1, -2;
- Print Screen, 1: 14 makes over the second, not 1.

`rdcuhdts.c` passed before as after (83, 0 failures). `rdcuhdtg.c` does not build against the core before the change, which has no touchpad kind.

**The pad's button let go, the one change from WINUSB's gestures:** `rdcuhdtg.c` built with MSVC 6.0 against `rdcuhdtp.c` with that edit taken back (WINUSB's condition on line 504 of `ptp.c`): one failure, "pad button: let go: got 0, expected 1"; every other check passed (176 checks: the count of checks made per event differs).

## The fixes of section 10.6

Five findings of a code review of section 10's code, fixed by record 0005, section 10.6. Branch `wt/hid-parity` with `dev` merged into it, the commit that adds this section. rdc-usb-core: the figures after the fixes are those of `scripts/build.ps1` run with rdc-usb-core at `ed6dc6de5e89c6c4010ff2e557aa1b89ed0f3aa5` (`scripts/core.commit`; a detached checkout of that commit, since the sibling checkout had moved on), every step passed; the readings before the fixes were made with the sibling checkout, which moved from that commit to `e4b5965` while they ran. `hidranges.py check`: `hid-ranges.json` 55 edits, `ptp-ranges.json` 55 edits, 0 failures, every destination 0 differences; `--self-test` 0 failures. `scripts/test-hid.ps1` (the build's step 6), the same four builds as above, 0 build warnings in each:

| Compiler, mode | rdcuhdts | rdcuhdtw | rdcuhdtg |
|---|---|---|---|
| MSVC 6.0 | 83, 0 failures | 49, 0 failures | 210, 0 failures |
| MSVC 6.0 `-J` | 83, 0 failures | 49, 0 failures | 210, 0 failures |
| Open Watcom 2 | 83, 0 failures | 49, 0 failures | 210, 0 failures |
| Open Watcom 2 `-j` | 83, 0 failures | 49, 0 failures | 210, 0 failures |

**Before the fixes:** the same tests built against `src/hid` of the parent commit, the same four ways, the same failures in each: `rdcuhdtw.c` 49 checks, 5 failures (a pen with both switches: the second found never the right button, 3; a mouse item of Report Count 0xFFFFFFFF: longer than 250 ms, and taken as a mouse, 2); `rdcuhdtg.c` 207 checks, 13 failures (the split feature reports: built 2 bytes long into a 16-byte buffer with report ID 4, a byte written past the 16, and a third report built where both switches share one, 5; the 32-bit range taken, and a position past the maximum read as 47,600 counts where 400 are right, 2; the pad's button not let go in a report of no contact, and a click with no finger lost, 4; a Report Count of 0xFFFFFFFF longer than 250 ms and the descriptor taken, 2). Each finding has at least one failure before and none after. `rdcuhdts.c` 83, 0 failures before as after. Single readings.

## The fixes of section 10.7

Four further findings, fixed by record 0005, section 10.7. Branch `wt/hid-parity`, the commit that adds this section; rdc-usb-core at `ed6dc6de5e89c6c4010ff2e557aa1b89ed0f3aa5` (a detached checkout of `scripts/core.commit`) for every reading here, before and after. `hidranges.py check`: `hid-ranges.json` 65 edits, `ptp-ranges.json` 59 edits, 0 failures, every destination 0 differences; `--self-test` 0 failures. `scripts/test-hid.ps1`, the four builds, 0 build warnings in each:

| Compiler, mode | rdcuhdts | rdcuhdtw | rdcuhdtg |
|---|---|---|---|
| MSVC 6.0 | 83, 0 failures | 53, 0 failures | 233, 0 failures |
| MSVC 6.0 `-J` | 83, 0 failures | 53, 0 failures | 233, 0 failures |
| Open Watcom 2 | 83, 0 failures | 53, 0 failures | 233, 0 failures |
| Open Watcom 2 `-j` | 83, 0 failures | 53, 0 failures | 233, 0 failures |

**Before the fixes** (the same tests against `src/hid` of the parent commit, the four builds, the same in each): `rdcuhdtw.c` 53 checks, 2 failures (the keyboard whose LED report's length wraps taken, and an LED written past the one-byte report); `rdcuhdtg.c` 236 checks, 5 failures (the 32-bit Y taken as a relative touch pad, and a position past the maximum read there as 95,200 counts where 800 are right; a report of an ID alone letting a drag go, letting the pad's button go, and ending a touch as a tap). Findings 1 to 3 each have failures before and none after. Finding 4 changes how the tests bound the walks, by a count of steps through `PTP_STEP` and `HP_STEP` in place of `clock`: before the fix those marks do not exist, so the count reads 0 and those checks pass; the refusals beside them are what fail before. The counts of checks differ before and after because the number made per event differs. Single readings.

## The fixes of section 10.8

Three remaining gaps, fixed by record 0005, section 10.8. Branch `wt/hid-parity`, the commit that adds this section; rdc-usb-core at `ed6dc6de5e89c6c4010ff2e557aa1b89ed0f3aa5` (a detached checkout of `scripts/core.commit`) for every reading here. `hidranges.py check`: `hid-ranges.json` 68 edits, `ptp-ranges.json` 60 edits, 0 failures, every destination 0 differences; `--self-test` 0 failures. `scripts/test-hid.ps1`, the four builds, 0 build warnings in each, the same in each: `rdcuhdts.c` 83 checks, `rdcuhdtw.c` 60, `rdcuhdtg.c` 237, 0 failures.

**Before the fixes** (the same tests against `src/hid` of the parent commit, the four builds, the same in each): `rdcuhdtw.c` 60 checks, 2 failures (a keyboard with 256 fields of 256 bits taken; a mouse whose report ID comes after the walker's table is full taken); `rdcuhdtg.c` 237 checks, 1 failure (a touchpad whose report ID comes after the touchpad parser's table is full taken). Each of the three findings has a failure before and none after; the controls beside them (one field of 256 bits, a descriptor that fills each table exactly, its fields at their own offsets, the touchpad's ID-only report refused) pass before and after. Single readings.

## WINUSB 1.4-pre's changes (record 0005, section 10.9)

The touchpads' changes P1 to P4 and the digitizers' D1 to D5 of record 0005, section 10.9, carried in from WINUSB 1.4-pre as it stands. Branch `wt/wusb14-hid`, the commits that add this section; rdc-usb-core at `ff006f817e1d980ae860318822c56687e2487492` (a detached checkout of `scripts/core.commit`) for every reading here, and its mirrors of WINUSB 1.4 (its NT line, as it stood at 1.3) (`bf571d2`) and WINUSB (`931b07f`) for the range maps. `hidranges.py check`: `hid-ranges.json` 4 files, 17 ranges, 118 edits, 0 failures, `rdcuhdco.c`, `rdcuhdrp.c` and `rdcuhdin.h` 0 differences; `ptp-ranges.json` 1 file, 2 ranges, 65 edits, 0 failures, `rdcuhdtp.c` 0 differences.

**The tests,** by `scripts/test-hid.ps1`, the four builds, 0 build warnings in each, the same counts in each:

| Compiler, mode | rdcuhdts | rdcuhdtw | rdcuhdtg | rdcuhdta | rdcuhdtq | rdcuhdtd |
|---|---|---|---|---|---|---|
| MSVC 6.0 | 83, 0 failures | 60, 0 failures | 237, 0 failures | 133, 0 failures | 41, 0 failures | 52, 0 failures |
| MSVC 6.0 `-J` | 83, 0 failures | 60, 0 failures | 237, 0 failures | 133, 0 failures | 41, 0 failures | 52, 0 failures |
| Open Watcom 2 | 83, 0 failures | 60, 0 failures | 237, 0 failures | 133, 0 failures | 41, 0 failures | 52, 0 failures |
| Open Watcom 2 `-j` | 83, 0 failures | 60, 0 failures | 237, 0 failures | 133, 0 failures | 41, 0 failures | 52, 0 failures |

- `tests/host/rdcuhdtq.c` (new): WINUSB 1.4-pre's `tptp.c` vectors over a two-finger descriptor of this test's own, X 0..3000 and Y 0..2000 as `tptp.c`'s pad, three buttons, no scan time; and P1 to P4.
- `tests/host/rdcuhdtd.c` (new): WINUSB 1.4-pre's `thiddigi.c` vectors over its descriptor (a multi-touch screen in report 1, a pen in report 2), the eraser checked as the right button (question 222); and the rest of D1 to D5.
- `tests/host/rdcuhdtg.c`: the single tap's click checked held to 290 ms and let go by 310, where it was 170 and 190 (P1); `tests/host/rdcuhdta.c`: the multi-touch state read from `Dg[0]`.

**Each change taken out of a copy.** Each line below is a copy of the code with one change of section 10.9 undone or broken, built with MSVC 6.0 and run by `scripts/test-hid.ps1`; the result is the checks that failed. Single readings.

| Copy | Change | Result |
|---|---|---|
| `DRAG_MS` 180 again | P1 | Caught: 2 checks (`rdcuhdtg` a tap's click held too long; `rdcuhdtq` a touch at 250 ms no drag) |
| The press's right button counted by every finger (`n >= 2`, as WINUSB 1.2) | P2 | Caught: 2 checks (`rdcuhdtq`, the thumb in the bottom sixth) |
| The bottom sixth's test inverted | P2 | Caught: 6 checks (`rdcuhdtg`, `rdcuhdtq`) |
| `realbtn` ignored in `frame` | P3 | Caught: 3 checks |
| `ptp_set_buttons` doing nothing | P3 | Caught: 3 checks |
| No `clicked` after a separate button's press (a tap follows it) | P3 | Caught: 1 check |
| A frame's event given only on WINUSB 1.2's conditions | P4 | Caught: 9 checks (`rdcuhdtg` the pad's button let go, the button alone; `rdcuhdtq` P4) |
| `HidParseMouse2` refusing every descriptor | D1 | Caught: 8 checks |
| A report of the second's ID not read by its layout | D1 | Caught: 7 checks |
| One digitizer only in the parser | D1 | Caught: 8 checks |
| A touch pad taken as the second | D1 | Caught: 1 check |
| The second taken in the first's report | D1 | Caught: 1 check |
| The second taken where reports have no IDs | D1 | Not caught: equivalent; with no IDs every report is ID 0, the first's, so the check of the first's report refuses it as well |
| Each layout's buttons given alone, not together | D2 | Caught: 3 checks |
| `TouchTap` off whatever the setting | D3 | Caught: 4 checks |
| No click at a pending lift | D3 | Caught: 2 checks |
| No drag when the finger moves | D3 | Caught: 2 checks |
| `DigiTick` not called by `HidTick` | D3 | Caught: 3 checks |
| A hold not kept (`Held` 0) | D3 | Caught: 2 checks |
| The hold time ignored (a hold at the first tick) | D3 | Caught: 2 checks |
| `TouchTap` not run for a single-touch screen | D3 | Caught: 2 checks |
| `TouchTap` not run for a multi-touch screen | D3 | Caught: 2 checks |
| A pen's Button page first bit kept as the left button | D4 | Caught: 2 checks |
| A pen's Button page dropped | D4 | Caught: 4 checks |
| The touch state kept at a release | D5 | Caught: 2 checks |
| The layouts' buttons kept at a release | D5 | Caught: 1 check |

**The build:** `scripts/build.ps1`, its 14 steps passed (the text check, the core check, the import check, every host suite and every arrival check), on the commit that ends this change.

**Not read here:** `HidAttach`'s second digitizer and hold time, and `HidDetach`'s lock against the tick (no control transfer in the fake host, no concurrency in a host test); a pen with a touch screen, a touch screen's hold, a pen's own buttons and a pad's separate buttons on any device.

## The events in order, and complete pointer layouts (record 0005, sections 10.9.6 and 10.9.7)

Two findings of an independent review of section 10.9's digitizer changes, fixed by edits of `scripts/arrival-hid/hid-ranges.json`. Branch `wt/wusb14`, the commit that adds this section; rdc-usb-core at `ff006f817e1d980ae860318822c56687e2487492`, a detached worktree read in place. Host tests on the build host, single readings; no guest and no emulator.

- **The tests:** `tests/host/rdcuhdtd.c` gains `TestRace` (a report of another context run inside an event's delivery by the capturing `OsMouseInput`: a pen's barrel report inside the hold's right click, given after the hold's down and up, the host's buttons ending as `PrevButtons`; the hold's tick inside a pen report's delivery; a release through the queue) and `TestButtonsFirst` (a pen with its buttons alone in report 3 ahead of its stylus in report 2, alone and with a touch screen in report 1 after them).
- **After:** `rdcuhdtd` 89 checks, 0 failures (with `TestMergeBounds`, the merge's sums saturating, and `TestNoMemory`, a parse with no memory failing the attach) (52 before these fixes; `TestOverflow` added with the queue's merge, and the parse's slots moved off the stack); `rdcuhdts` 83, `rdcuhdtw` 60, `rdcuhdtg` 237, `rdcuhdta` 133, `rdcuhdtq` 41, 0 failures; each with MSVC 6.0 and Open Watcom 2, plain `char` signed and unsigned (`scripts/test-hid.ps1`, four ways), 0 build warnings. `hidranges.py check`: 0 failures, every destination 0 differences (122 and 65 edits).
- **Altered copies,** each put in place alone, `rdcuhdtd` built and run the four ways of `scripts/test-hid.ps1`, each caught on all four with the same counts:

| Copy | Section | Result |
|---|---|---|
| The tick's two events given directly after the lock, as before | 10.9.6 | Caught: 2 checks |
| A report's event given directly after the lock, as before | 10.9.6 | Caught: 4 checks |
| The giver gives no queued event | 10.9.6 | Caught: 34 checks |
| `HidParseMouse` taking slot 0, as before | 10.9.7 | Caught: 3 checks |
| `HidParseMouse2` taking slot 1, as before | 10.9.7 | Caught: 1 check |
| Two slots in place of three | 10.9.7 | Caught: 1 check |
| An incomplete slot counted as a pointer | 10.9.7 | Caught: 3 checks |
| A full queue drops the event, as the first form did | 10.9.6 | Caught: 10 checks |
| A full queue merges the position but not the buttons | 10.9.6 | Caught: 1 check |
| A merge adds X and Y without saturating | 10.9.6 | Caught: 3 checks |
| A merge adds the wheel and the pan without saturating | 10.9.6 | Caught: 2 checks |
| `HidParseMouse` answering `USB_ERR_PARAM` with no memory | 10.9.7 | Caught: 2 checks |
| The attach going on after the first parse had no memory | 10.9.7 | Caught: 4 checks |
| The attach going on without the second digitizer after its parse had no memory | 10.9.7 | Caught: 3 checks |

**Not read here:** two contexts truly at once (a host test has one thread; the interleaving is modelled at the one point where a caller has let the lock go); `HidDetach`'s wait for a caller still giving events (no concurrency in a host test), read only in the code.

## Not read

- `HidAttach`'s touchpad path (the feature reports by SET_REPORT) and `HidRestoreDevice`'s: the fake host of the interim seam gives no control transfer. Since read on the lower edge by `tests/host/rdcuhdtl.c` (`docs/testing/hid-lower-edge.md`, "A touchpad's attach").
- A touchpad on any device, emulator or system: QEMU offers no USB touchpad, and the bare-metal harness of `tests/harness-hid` was not run.
- The core built by rdc-usb-dos, and a touchpad through its DOS host: rdc-usb-dos's record.
- GCC with the host tests.
