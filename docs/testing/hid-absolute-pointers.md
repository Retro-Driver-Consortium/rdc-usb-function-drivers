# The HID core's absolute pointers carried from usb-wdm-free's absptr

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of the change of design record 0010 (roadmap task 6.5): what usb-wdm-free's `absptr` does for absolute pointers carried into the HID core of `src/hid`. Host tests on the build host, with two compilers each in both signedness modes of plain `char`, and the bare-metal harness on QEMU; single readings, the harness's emulator readings. No device was read.

## What was run

- **This repository:** branch `wt/absptr`: the core and the host test of commit `3492a50`, the harness runner of commit `1f3a279`. `scripts/arrival-hid/hidranges.py check`: `hid-ranges.json` 4 files, 17 ranges, 102 edits, 0 failures, `rdcuhdco.c`, `rdcuhdrp.c` and `rdcuhdin.h` 0 differences; `ptp-ranges.json` 1 file, 2 ranges, 60 edits, 0 failures, `rdcuhdtp.c` 0 differences. `scripts/build.ps1`, all 13 steps passed.
- **rdc-usb-core:** for the host tests and the arrival check, commit `1fbca9085b74d03bff78d8cff3590734262b19fe` (`scripts/core.commit`), read in place from a detached checkout, with its mirrors of WINUSB 1.4 (its NT line, as it stood at 1.3) (`bf571d2`) and WINUSB (`931b07f`); for the harness, commit `8ab4bcadebf5450c28b2b1c019da0f3b7920096d` (`tests/harness-hid/core.commit`), its files as committed.
- **usb-wdm-free:** commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, read for the comparison (record 0010, "What was read"); nothing of it built, run or used by the tests.
- **The tests,** by `scripts/test-hid.ps1`:
  - `tests/host/rdcuhdta.c`, new: report descriptors written from HID 1.11 and the HID Usage Tables. A pen (Tip Switch, Barrel Switch, Eraser, In Range, Secondary Barrel Switch, X and Y 0 to 10,000): hovering in range gives its position and no button, touching the left button, out of range with a report of zeros no position and the tip let go, then nothing, the secondary barrel switch the middle button. A single-touch screen (Tip Switch, Confidence, X and Y 0 to 4,095): a touch at its position with the left button, lifted with zeros no position and the button let go, a palm (Confidence 0) nothing. A multi-touch screen (report 1: two fingers with Tip Switch, Confidence, Contact Identifier, X and Y; Contact Count; report 3: a Device Configuration collection's Device Mode and Device Identifier): two slots found with their offsets; contact 5 followed when contact 7 takes the first slot and it the second; let go by its Tip Switch, contact 7 not taken in the same report and taken in the next; a palm on a followed contact lets it go; Contact Count 0 with no frame lets go; three contacts over two reports (hybrid), the second report nothing given and the contact still followed; a frame without the contact followed, then the next frame's start letting it go alone; a report of 7 bytes not read; the Device Mode report written to 2 with the ID and the Device Identifier kept, another report and a short one left alone, a range of 0 to 1 written to 1 with the other bits cleared; with a mouse collection beside it, the mouse read and no Device Mode kept. Absolute mice: 12-bit fields at X 4,095 and Y 2,048; 0 to 65,535 in 16 bits read unsigned, X 40,000; a report of three bytes not read; X and Y with Logical Maximum 0 not taken. Transfers: two reports in one transfer without report IDs, both read; with report IDs, a report of another collection between two of the pointer's, the pointer's two read; a report cut off at the end dropped; an ID of no input report ending the walk; a short first report read as it is and not taken; the longest report 5 and 6 bytes. The Wacom PenPartner (the layout's kind set as attach sets it): report 2 at 2,520 and 1,890 touching (left), at 5,040 and 3,780 with the side switch and pressure -127 (right, left let go), report 1 out of proximity (no position, every button up), report 1 in proximity at pressure -100 with X past its range (left, held to 65,535), a mouse-mode report of 4 bytes not read. 114 checks.
  - `tests/host/rdcuhdts.c` (83 checks), `rdcuhdtw.c` (60) and `rdcuhdtg.c` (237), unchanged.
- **Compilers:** MSVC 6.0 (`cl -W3`), plain `char` signed by default and unsigned with `-J`; Open Watcom 2 (`wcl386 -w3 -bt=nt`), plain `char` unsigned by default and signed with `-j`; the kits named by `RDCU_MSVC6` and `WATCOM` (`docs/build-and-test.md`).
- **Harness:** `tests/harness-hid/run_hid.py`, GCC 15.2.0 and GNU ld 2.46 of a WSL distribution; QEMU 11.1.0 for Windows (`qemu-system-i386`, the version it reports, 11.1.0, commit e470268ff4; https://gitlab.com/qemu-project/qemu), the machine and devices of `docs/testing/hid-core-harness.md`, and the configuration `uhci-wacom` added by commit `1f3a279`: QEMU's `usb-wacom-tablet` alone on a `piix3-usb-uhci`, plugged again on the same port after its unplug.

## After the change

| Compiler, mode | Plain char | rdcuhdta | rdcuhdts | rdcuhdtw | rdcuhdtg | Build warnings |
|---|---|---|---|---|---|---|
| MSVC 6.0 | signed | 114, 0 failures | 83, 0 failures | 60, 0 failures | 237, 0 failures | 0 |
| MSVC 6.0 `-J` | unsigned | 114, 0 failures | 83, 0 failures | 60, 0 failures | 237, 0 failures | 0 |
| Open Watcom 2 | unsigned | 114, 0 failures | 83, 0 failures | 60, 0 failures | 237, 0 failures | 0 |
| Open Watcom 2 `-j` | signed | 114, 0 failures | 83, 0 failures | 60, 0 failures | 237, 0 failures | 0 |

## Each change reverted

Each change of record 0010, section 3, was undone in a copy of `src/hid` (one condition or statement of the change made inert, as listed) and `rdcuhdta.c` built against it with MSVC 6.0 and with Open Watcom 2; the same checks failed with both, and the other three tests passed:

| Change | Made inert | Checks failing (of 114) |
|---|---|---|
| A2 contact and range | `DigiReport`'s "not followed" branch | 4: the pen out of range given a position, twice; the touch screen lifted given a position; the palm given an event |
| A3 secondary barrel switch | the middle button not set | 2: pressed, let go |
| A4 Confidence | both tests of Confidence | 3: the single-touch palm; on the multi-touch screen, the palm's release and the next contact's press |
| A5 multi-touch | `TouchFollow` not called | 11: the contact in the second slot not followed, its release, the second contact taken, the hybrid frame, the release by absence |
| A6 several reports | every transfer read as one report | 5: the second report of a transfer, with and without IDs |
| A7 Device Mode | `HidDevModeApply` writing nothing | 4: the report not written, for both ranges |
| A8 PenPartner | every report taken as not the tablet's | 10: every PenPartner check but the two that expect no position or no event |
| A9 range | the check in `Finish` | 1: the descriptor with no range taken |
| A10 short report | `AbsFieldsIn` not called | 2: the 3-byte report and the short first report read |

## Two more findings (record 0010, section 3.1)

After the merge of `dev` into the branch, with the core and the test of the commit that adds this section: `rdcuhdta.c` 133 checks, 0 failures, with MSVC 6.0 and Open Watcom 2 each both ways, 0 build warnings; the other three tests unchanged. `scripts/build.ps1` after the merge, all 14 steps passed; the HID arrival check: `hid-ranges.json` 104 edits, 0 failures, the three files 0 differences; `ptp-ranges.json` unchanged, 0 differences. Its new checks: an absolute mouse of the whole signed 32-bit range (its ends at 0 and 65,535, 0 at 32,768, -1 at 32,767), and the Device Mode report of 255 bytes of data read and written, one of 256 not read. With `HID_DEVMODE_MAX` put back to 64 in a copy, the check of the 255-byte report's length fails, 1 of 133, with both compilers. The scale's signed overflow does not show on these compilers (a wrapped difference equals the unsigned one); `ScaleAbs` compiled alone with GCC 15.2.0 for x86-64 and its signed-overflow sanitizer set to trap, `LONG` and `ULONG` 32 bits: the earlier form trapped on the whole range, this one gave 32,768, 65,535 and 0. The harness was not run again for these two changes, which no QEMU device reaches.

## The harness

The whole set of configurations, with the core of commit `3492a50` and the runner of commit `1f3a279`, one reading:

| Configuration | Checks | Passed | Failed |
|---|---|---|---|
| `uhci` | 85 | 85 | 0 |
| `ohci` | 86 | 86 | 0 |
| `ehci-uhci` | 94 | 91 | 3 |
| `ehci-ohci` | 103 | 103 | 0 |
| `ehci` | 75 | 75 | 0 |
| `uhci-wacom` | 27 | 27 | 0 |

- **QEMU's `usb-tablet`,** an absolute mouse of 0 to 32,767 in 16 bits, gave its four positions scaled to 0 to 65,535 exactly and its button, in every configuration, as in `docs/testing/hid-core-harness.md`: the absolute pointer's path through `AbsFieldsIn` and `MouseReports` changed nothing for it.
- **`ehci-uhci`:** the same three failures as that record's, at the same step: QEMU ended at `device_del` of the hub on the UHCI companion, its log `ERROR:../../../hw/usb/core.c:439:usb_handle_packet: assertion failed: (dev->state == 3)`. Not the HID core's (that record says why).
- **`uhci-wacom`,** QEMU's model of the PenPartner (`056a:0000`, "QEMU Wacom PenPartner"): bound by the HID core as an absolute pointer (function 08) after its tablet mode was set, with no error line; positions 16384, 8192 / 0, 0 / 32767, 32767 / 1000, 30000 of QEMU's 0..32767 given as 32767, 16383 / 0, 0 / 65535, 65535 / 1989, 59987, each within one of the tablet's units of the exact scale (QEMU scales to the tablet's 0..5,040 by 0..3,780 first); the tip as the left button (0001, 0002) and the side switch as the right (0004, 0008), absolute, at the last position; unplugged with the tip down, the left button let go by the core; plugged again, the same; the core's tables empty at the end. QEMU's `GET_REPORT` answer does not confirm the mode (record 0010, change A8), so the mode write was taken unconfirmed, as designed.

**Before the change,** for comparison: the same runner's `uhci-wacom` with `src/hid` of commit `39cdb48` (the branch's base), one reading: 27 checks, 16 failed. The tablet was taken by its report descriptor as a relative mouse ("mouse, 3 buttons, wheel", function 04), and no event at all followed the positions and buttons sent: in its power-on mode QEMU's model gave the core nothing it reported.

**Not read:** a touch screen, a pen, a multi-touch screen or a PenPartner on a device (QEMU has no USB touch screen or pen model); a report longer than a packet; the Device Mode requests, which no QEMU device answers.
