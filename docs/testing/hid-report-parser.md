# The HID core's report parser

Readings of design record 0005, section 11: the host test of the report descriptor parser `src/basic/hid/rdcuhdrp.c` (WINUSB 1.4's `hidparse.c`) as it stands, with no line of the core changed. On the build host only. Host-only: the test runs in no guest and the core is unchanged, so no guest, emulator or device was read.

## What was run

- **This repository:** `src/basic/hid` as on `dev` at `0426702`, unchanged; the test `tests/host/rdcuhdtr.c` of the commit that adds this record. Branch `wt/next3`.
- **rdc-usb-core:** `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`): its fake host of the interim seam (`tests/host/fakeseam.c`) and `src/common`, read in place.
- **Compilers:** MSVC 6.0 (`cl` 12.00.8804; default and `-J`) and Open Watcom 2 (default and `-j`), by `scripts/test-hid.ps1`; MSVC 6.0 at its default for the altered copies.

## The suites

`scripts/test-hid.ps1`, every suite, each with plain `char` signed and unsigned:

| Suite | MSVC 6.0 | MSVC 6.0 `-J` | Open Watcom 2 | Open Watcom 2 `-j` |
|---|---|---|---|---|
| `rdcuhdtr` (new) | 358 checks, 0 failures | 358, 0 | 358, 0 | 358, 0 |
| `rdcuhdts` | 83, 0 | 83, 0 | 83, 0 | 83, 0 |
| `rdcuhdtw` | 60, 0 | 60, 0 | 60, 0 | 60, 0 |
| `rdcuhdtg` | 237, 0 | 237, 0 | 237, 0 | 237, 0 |
| `rdcuhdta` | 133, 0 | 133, 0 | 133, 0 | 133, 0 |
| `rdcuhdtq` | 41, 0 | 41, 0 | 41, 0 | 41, 0 |
| `rdcuhdtd` | 89, 0 | 89, 0 | 89, 0 | 89, 0 |
| `rdcuhdti` | 1044, 0 | 1044, 0 | 1044, 0 | 1044, 0 |

Every build had 0 warnings; the script's exit was 0. The other suites' counts are the same as in a run of the same script before the test was added.

## Altered copies

Each a copy of `rdcuhdrp.c` with one change, the test built against it with MSVC 6.0 and run; a copy is caught when the test exits non-zero. 34 of 34 caught:

| Rule changed | Caught |
|---|---|
| a one-byte item's sign extension; a two-byte item's | yes; yes |
| a usage range held at its maximum; the last usage of a list given to the remaining fields | yes; yes |
| a long item's length; four bytes for bSize 3 | yes; yes |
| Pop restoring the state; the stack of four | yes; yes |
| a one-byte Logical Maximum read unsigned where the minimum is not negative | yes |
| offsets counted for input, output and feature apart | yes |
| the application usage only for an Application collection; cleared at its End Collection | yes; yes |
| the local items cleared by a main item; the 32 usages kept | yes; yes |
| a Report Size over 32 not given to a layout | yes |
| logical collections counted; the Finger number; the innermost collection past the eighth level | yes; yes; yes |
| the LED's bit offset; the LED report's ID; its room | yes; yes; yes |
| a bitmap's first usage; a bitmap's ErrorRollOver | yes; yes |
| a key array's page from the global Usage Page; its slot size up to 16 bits; its Logical Minimum; ErrorRollOver in its slots; a modifier in it | yes; yes; yes; yes; yes |
| the boot form's report ID check; the bit reader's bound | yes; yes |
| a field's sign extension | yes |
| only input reports kept in the pointer's table; a report's length with its ID byte | yes; yes |
| the Keyboard application required | yes |

In a first round, against the test without its case of ErrorRollOver in one slot (349 checks), the copy that took ErrorRollOver only where it filled every slot was not caught: 33 of 34. The case was added and every copy run again.

## What the readings show

- The parser does what the test reads for every case in record 0005, section 11; no defect was found.
- A key array of more than six slots: the first six keys are given in boot form and the others left out, with no ErrorRollOver; a bitmap keyboard's seventh key gives ErrorRollOver. WINUSB 1.4-pre's `HidKbdToBoot` is the same function (record 0005, section 11).
- An empty slot of a 16-bit key array whose Logical Minimum is 1 and whose usages start at 04h gives 03h in boot form, which `KbdReport` in `rdcuhdco.c` passes over as no key.

## Not read

A parse of any device's own report descriptor; the parser through a host of a system; Open Watcom 2 for the altered copies.
