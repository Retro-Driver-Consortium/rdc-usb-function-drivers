# The HID core's signed values, with plain char signed and unsigned

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of the change of design record 0005, section 9: the HID core of `src/hid` takes a signed byte through `signed char` where WINUSB 1.4's code took it through `CHAR`, plain `char`. A host test on the build host, with two compilers each in both modes, before and after the change; and one configuration of the bare-metal harness built with plain `char` unsigned, before and after, single emulator readings.

## What was run

- **This repository:** branch `wt/hid-char`. Before: `src/hid` as at commit `3aaa208` (`usbhid.c` and `hidparse.c` as arrived). After: `src/hid` of the commit that adds this record, `scripts/arrival-hid/hidranges.py check`: 4 files, 17 ranges, 22 edits, 0 differences. The test and its script are those of that commit in both.
- **rdc-usb-core:** for the host test, commit `3daf9d1ba44433c23dd98f124872a3025c5aeb5d`, read in place: `src/include`, `tests/host/fakeseam.c` and `fakeseam.h`, `src/common/usbclass.c`, `usbxfer.c`, `usbenum.c`, `usbhub.c`, `usbutil.c`, `dmapool.c`. For the harness, the tree of commit `8ab4bcadebf5450c28b2b1c019da0f3b7920096d` (`tests/harness-hid/core.commit`) exported with `git archive` into a folder of its own, since the checkout stood at a later commit with which the harness does not link (`usbdisc.c` there names `XhciOps`, and the harness builds no xHCI core); the runner was therefore given `--any-core` and could not confirm the commit itself.
- **The host test:** `tests/host/test_hid_signed.c` by `scripts/test-hid.ps1`, 83 checks: six boot protocol reports (X and Y at -5 and -3, -1, -127 and -128, 127, and positive values) through `MouseReport`; a mouse of 8 bit X, Y and wheel with Logical Minimum -127 in one byte, its layout as parsed, `HidGetField`, and three reports through `MouseReport`; the same with report ID 2 and AC Pan; a mouse of 16 bit X and Y with the minimum still in one byte; a mouse of 12 bit X and Y with the minimum in two bytes and an 8 bit wheel.
- **Compilers:** MSVC 6.0 (`cl` 12.00.8804, `-W3`), plain `char` signed by default and unsigned with `-J`; Open Watcom 2.0 beta (`wcl386 -w3 -bt=nt`, the 64-bit host build), plain `char` unsigned by default and signed with `-j`. The test prints which it was built with, from `CHAR_MIN`. No build warning in any of the eight builds.
- **The harness:** `tests/harness-hid/run_hid.py --only uhci --any-core`, GCC 15.2.0 and GNU ld of a WSL Ubuntu distribution with `-funsigned-char` added to the compiler command (so rdc-usb-core's units were built with it as well), QEMU 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4). GCC's default for x86, plain `char` signed, is what `docs/testing/hid-core-harness.md` read.

## The host test

| Compiler, mode | Plain char | Before | After |
|---|---|---|---|
| MSVC 6.0 | signed | 83 checks, 0 failures | 83 checks, 0 failures |
| MSVC 6.0 `-J` | unsigned | 83 checks, 32 failures | 83 checks, 0 failures |
| Open Watcom 2 | unsigned | 83 checks, 32 failures | 83 checks, 0 failures |
| Open Watcom 2 `-j` | signed | 83 checks, 0 failures | 83 checks, 0 failures |

The 32 failures were the same with both compilers:

- **Boot protocol, 6:** X and Y of the three reports with a negative value: 251 for -5, 253 for -3, 255 for -1 (twice), 129 for -127, 128 for -128.
- **The 8 bit mouse, 14:** the Logical Minimum of X and of the wheel read as 129; X, Y and the wheel not marked signed; `HidGetField` 251, 253 and 255 for -5, -3 and -1; through `MouseReport` X 251, Y 253, wheel 255, then X 129 and wheel 129 for -127, then Y 254 for -2.
- **With a report ID and the pan, 5:** the pan not marked signed; X 246 for -10, Y 236 for -20, wheel 254 for -2, pan 253 for -3.
- **16 bit X and Y with a one-byte minimum, 5:** the minimum 129, X not marked signed, X 65531 for -5, Y 64536 for -1000, wheel 255 for -1.
- **12 bit X and Y with a two-byte minimum, 2:** the wheel's one-byte minimum 129, and the wheel 252 for -4. X and Y passed: their minimum goes through `SHORT`.

Every positive value passed before and after.

## The harness, one configuration, plain char unsigned

Configuration `uhci` (a keyboard on port 1; a hub on port 2 with a mouse, a tablet and a keyboard; a mouse, a tablet and the keyboard plugged in turn on port 1), once before and once after, single emulator readings. QEMU's `usb-mouse` is bound by the core in the report protocol, so these read the parser's side of the change.

| | Checks | Passed | Failed | Not read |
|---|---|---|---|---|
| Before | 85 | 81 | 4 | 0 |
| After | 85 | 85 | 0 | 0 |

Before, for each of the two mice: "relative motion x 10, y -5" read `x 10 y 251`, and "wheel down: one detent, -1" read `w 255`. After, `x 10 y -5` and the wheel -1. One QEMU process per reading, each ended by the runner.

## Read again after the rename

The HID core's files and its tests renamed with the `rdcu` prefix (roadmap question 31; record 0005, section 5): `src/hid/rdcuhdco.c`, `rdcuhdrp.c` and `rdcuhdin.h`, the test `tests/host/rdcuhdts.c` (which includes `rdcuhdco.c`), the range map with two edits more (the includes of `rdcuhdin.h`), 24 in all. Branch `wt/uas2`, the commit that renames them; rdc-usb-core at commit `9a7917c`, read in place. `scripts/test-hid.ps1`: 83 checks, 0 failures, 0 build warnings, in each of the four builds (MSVC 6.0 with and without `-J`, Open Watcom 2 with and without `-j`). `hidranges.py check`: 4 files, 17 ranges, 24 edits, 0 failures, every destination 0 differences; `--self-test` 0 failures. Single readings. The harness of `tests/harness-hid` was not run.

## Not read

- The other four configurations of the harness, and the harness with plain `char` signed after the change: the two changed lines compile to the same code there, and this was not run to show it.
- The core built for DOS by rdc-usb-dos with Open Watcom for 16 bits without `-j`: that build is rdc-usb-dos's, and its record is there.
- A boot protocol mouse in the harness: QEMU's mouse is bound in the report protocol; the boot path is read by the host test only.
- GCC with the host test.
