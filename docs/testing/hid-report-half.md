# The HID core's report half

Readings of step 1 of design record 0023 (its section 8; questions 576 to 580): the HID core of `src/basic/hid` split into its report half, fed by reports with no USB below it, and its USB half, the class table. Host tests on the build host, altered copies, and the bare-metal harness on QEMU (emulator readings, each configuration run once: single readings).

## What was run

- **This repository:** before, `dev` at `bfe659d`; after, branch `wt/clsnext10` at `91b3c42` (the HID core and its test files as this record reads them; `dev` at `643157c` merged in before it, which changes no HID file).
- **rdc-usb-core:** `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit` and `tests/harness-hid/core.commit`): its `src/include`, `src/common` and `tests/host` taken from that commit for the host tests, a checkout of it for the harness.
- **Compilers:** MSVC 6.0 (default and `-J`) and Open Watcom 2 (default and `-j`) by `scripts/test-hid.ps1 -Rebuild`, on a second build host with the same kits; GCC for x86 (`-m32`, a WSL distribution's) for the comparison before and after, the altered copies and the harness; Open Watcom 2's `wcc386` with rdc-usb-dos's flags (`-mf -zp4 -ox -wx -we`) for a compile of the core's four files, objects only.
- **QEMU:** `qemu-system-i386` 11.1.0 of the build host, by `tests/harness-hid/run_hid.py`.

## The suites before and after

| Suite | Before | After | Edited for the change |
|---|---|---|---|
| `rdcuhdts` | 83 checks, 0 failures | the same | - |
| `rdcuhdtw` | 60 checks, 0 failures | the same | - |
| `rdcuhdtg` | 237 checks, 0 failures | the same | - |
| `rdcuhdta` | 133 checks, 0 failures | the same | - |
| `rdcuhdtq` | 41 checks, 0 failures | the same | - |
| `rdcuhdtd` | 89 checks, 0 failures | the same | - |
| `rdcuhdti` | 1,251 checks, 0 failures | 1,264 checks, 0 failures | `TestUsbDown` added, and the feature requests its fake answers and keeps while it runs; `rdcuhdtx.h`'s answer to `RDCUCL_Q_MAX_CONTROL` a variable, `TxMaxControl`, 2,048 unless a suite raises it |
| `rdcuhdtr` | 358 checks, 0 failures | the same | - |
| `rdcuhdtl` | 80 checks, 0 failures | the same | - |
| `rdcuhdth` | - | 69 checks, 0 failures | new |

"Before" is the GCC build of `dev`'s suites; "after" is each of the four ways of `test-hid.ps1`, all ten suites exit 0, every build with no warning (40 builds), and the GCC build. With GCC, the nine suites of `dev` (its `rdcuhdti.c`, without `TestUsbDown`) built with the branch's core give the same output, byte for byte, as with `dev`'s core; `TestUsbDown` passes on `dev`'s core as well (1,264 checks, 0 failures, with GCC), so the USB half's requests it reads are the ones it sent before.

The compile with rdc-usb-dos's flags: `rdcuhdco.c`, `rdcuhdrp.c`, `rdcuhdtp.c` and `rdcuhdsg.c`, each exit 0, no warning.

## What the new checks read

`rdcuhdth`: the report half linked with the core's three files and `src/common`'s helpers, on a fake host of its own (the services of `rdcuclsv.h`, the HID host's calls, the way down `RDCUHID_DOWN`), with no fake of the seam or of the lower edge:

- the kinds: a descriptor of a keyboard and a mouse gives both, the pointer first, then the keyboard; with `RDCUHID_K_ONE` the pointer alone; asked for the keyboard alone, the keyboard; a keyboard beside a consumer control, the keyboard alone; a keyboard with no keyboard asked, refused; a precision touchpad, taken as one, its mouse collection not;
- the reports: one unnumbered report of a keyboard and a mouse, the keys and the motion and button both read; the same in one report of ID 2; an ID of no collection, dropped; a keyboard of report 1 and a mouse of report 2, each read by its own, and both reports in one transfer, split and each read; a keyboard and a consumer control in one unnumbered report and in one report of ID 3, the keys alone read; a report of the consumer control's own ID 4, dropped;
- the lights: unnumbered, one byte (Num Lock and Caps Lock, then Scroll Lock); of report 2, its ID first; a keyboard beside a pointer, its lights; a pointer alone, none;
- the Device Mode of a touch screen (feature report 3): nothing sent at the open; read first, whole (3 bytes), then written back with multi-input and the Device Identifier kept; its ID put back where the answer left it out; a short read, a refused read and a cancelled read, nothing written; a refused write, written once and nothing more;
- a touchpad's modes with every feature read refused: no read asked, Input Mode 3 written to report 3, then the surface and the button to report 4;
- a transfer of several reports, split at the lengths of the descriptor's input reports whatever was taken: two of a keyboard alone (the make, then the break, and no repeat after it); the consumer control's report, then the keyboard's (the key read); an ID of no input report first (the walk ends, nothing read); two of a touchpad, each read (two motions);
- the limit: 4,097 bytes refused, 4,096 read, an empty descriptor refused; the touchpad's descriptor with an output report of 8,192 bytes after it, which the touchpad's parser takes and the walk of every report refuses (past 65,535 bits), refused, since its input reports are not known;
- a key's repeat asked at the delay set, made by `RdcuHidRpTimer` at its time and the next at the rate; a reset letting go the key and the button, no repeat after it; the close letting go a key and a button;
- each allocation of three opens made to fail in turn, each answered `RDCUCL_E_NOMEM` with nothing kept, and each opened once every allocation was given;
- throughout: every allocation given back, no host call and no way down taken with the lock held, the lock let go, nothing of the lower edge called, no wait and no wake asked.

`rdcuhdti`'s `TestUsbDown`: a keyboard of report 2 attached through the glue, its lights sent as `SET_REPORT` with wValue `0x0202` and its ID first; a touch screen with a Device Mode attached, its feature report read as `GET_REPORT` with `0x0303`, 3 bytes, and written back as `SET_REPORT` with `0x0303`; with `RDCUCL_Q_MAX_CONTROL` answered 8,192, a keyboard whose report descriptor is 4,100 bytes (report 2's keyboard and zeros) attached and read in report protocol, its lights to output report 2, as `dev`'s core reads it (question 578).

## Altered copies

23 copies of `rdcuhdco.c`, each run with the ten suites (GCC): every one fails at least one.

| Copy | What it changes | Failed by |
|---|---|---|
| `output-lost` | the output report of a keyboard in report protocol not sent | `rdcuhdth`, `rdcuhdti` |
| `devmode-no-read` | the Device Mode written without its read | `rdcuhdth`, `rdcuhdti` |
| `devmode-short-read` | written after a short read | `rdcuhdth` |
| `devmode-bits-lost` | the report's other bytes not kept | `rdcuhdth` |
| `devmode-id-not-put-back` | the ID not put back | `rdcuhdth` |
| `ptp-waits-on-read` | a touchpad's write made to wait on a read | `rdcuhdth` |
| `first-collection-only` | a shared report given only to the first collection with fields in it | `rdcuhdth` |
| `second-collection-dropped` | the keyboard beside a pointer not taken | `rdcuhdth` |
| `one-kind-ignored` | `RDCUHID_K_ONE` not kept | `rdcuhdth` |
| `limit-unchecked` | the report half's limit not checked | `rdcuhdth` |
| `limit-off-by-one` | a descriptor at the limit refused | `rdcuhdth` |
| `reset-keeps-keys` | keys not let go at a reset | `rdcuhdth` |
| `close-keeps-keys` | keys not let go at the close | `rdcuhdth` |
| `close-leaks` | the close keeps the report half's memory | `rdcuhdth` |
| `keyboard-too-not-let-go` | a keyboard beside a pointer not let go | `rdcuhdth` |
| `rp-no-timer-asked` | no `Deferred` time asked after a report | `rdcuhdth` |
| `rp-not-split` | a report half's transfer read whole, not split into its reports | `rdcuhdth` |
| `took-keyboard-missing` | the keyboard taken not answered | `rdcuhdth` |
| `usb-output-id-dropped` | the USB half's output report sent with no ID in wValue | `rdcuhdti` |
| `usb-feature-get-id-dropped` | its feature read with no ID | `rdcuhdti` |
| `usb-feature-set-id-dropped` | its feature write with no ID | `rdcuhdti` |
| `walk-refusal-taken` | a descriptor whose input reports the walk refuses opened, with none known | `rdcuhdth` |
| `usb-limit-added` | the USB half's read of the descriptor held to the report half's limit | `rdcuhdti` |

One more copy, the touchpad freed on a parser's failure for want of memory, was dropped with the code it changed: `ptp_new` answers NULL with no memory, so no touchpad is held on that path, and the free was taken out (an equivalent copy).

## The harness

`tests/harness-hid/run_hid.py`, GCC and ld of a WSL distribution, core `ff006f8`:

| Configuration | Before (`dev`) | After (`wt/clsnext10`) |
|---|---|---|
| `uhci` | 85 checks, 0 failed | 85 checks, 0 failed |
| `ohci` | 86 checks, 0 failed | 86 checks, 0 failed |
| `ehci-uhci` | 94 checks, 3 failed | 94 checks, 3 failed |
| `ehci-ohci` | 103 checks, 0 failed | 103 checks, 0 failed |
| `ehci` | 75 checks, 0 failed | 75 checks, 0 failed |
| `uhci-wacom` | 27 checks, 0 failed | 27 checks, 0 failed |

"After" is the run at `bfea530`; a run at `9ac0ca5`, before the fixes of question 578 and of the report half's transfers, read the same. The change after `bfea530`, the refusal at a report half's open, is of code the harness does not reach. Each run, before and after: 470 checks, 467 passed, 3 failed, 0 not read, each QEMU process ended; the same three checks failed in both. The three failures of `ehci-uhci` are those `docs/testing/hid-lower-edge.md` records: QEMU stops at the hub's unplug (`hw/usb/core.c:439: usb_handle_packet: assertion failed: (dev->state == 3)` in its log), so the hub's removal and the run's end are not read. Every other check passes: binding as a keyboard, a mouse or an absolute pointer, keys, typematic, the lock state of every keyboard, motion, buttons, the wheel, the tablet's and the PenPartner's positions, `RdcUsbHidMouseInterval=4` in `ohci`, unplug and replug, the tables empty at the end. The harness reads the USB half only, through the glue; it reads no report half.

## Not read

- A report half under a host of a system: the stand-in is steps 2 and 3 of record 0023, not built.
- A keyboard beside a touchpad (no descriptor of one was read), and a keyboard taken beside a pointer through the USB half, which takes one kind an interface.
- A report half's transfer whose last report is cut off at its end.
- The altered copies with MSVC 6.0 or Open Watcom 2 (GCC alone).
- Any real device.
