# The storage and HID fakes published in the core's table

Readings of a change to six host tests and two suite scripts: the fake controller of `tests/host/rdcumstr.c`, `rdcumstw.c`, `rdcumstl.c`, `rdcumsct.c`, `rdcumslu.c` and `rdcuhdtd.c` is published in rdc-usb-core's table of controllers (`UsbHcs[0]`, `UsbHcCount` 1), and `scripts/test-storage.ps1` and `scripts/test-hid.ps1` end a test program still running after `-TimeoutSec` seconds (300 by default) and count it a failure; a program that a failed `Kill` leaves running, or that is not seen to end within 30 s of the `Kill`, stops the suite with an error. No driver or core code changes. **Build-host readings, host-only; not visible in a guest.** Single readings.

## Why

rdc-usb-core's commit `8891c50c3f162a09a1c0d015f929c33320bc6d27` (its design record 0056, section 5.1, step 3a) gave each controller its own done list. `UsbXferDone` puts an ended transfer on the list of its owner, the controller `UsbSubmit` set in `USB_XFER.Owner`, and `UsbPollAll` takes the list of each controller in `UsbHcs[0]` to `UsbHcs[UsbHcCount - 1]` alone (`src/common/usbxfer.c`, `UsbXferDone` and `UsbPollAll`, at that commit). Before it, one done list served every controller, so the callbacks of a controller outside the table were still made. The six tests' fake controller was never in the table, so against a core from that commit on, the callbacks of the transfers it ends are never made and a wait for them never ends: `XferSync` polls until its callback marks the transfer done (`src/common/usbxfer.c`, the loop after `HsEventWait`, at rdc-usb-core `46f02ce`), and the storage core's Bulk-Only queue waits for its transfers' callbacks in `BotQDrain` (`src/basic/storage/rdcumsco.c`). That the waits named are the ones each program stops in is inferred from the code; no debugger was run. A host publishes every controller it starts in the table (`UsbInit`, `UsbAddController`, `src/common/usbdisc.c`), so the change is the tests', not the core's.

The commit was found by `git bisect` over rdc-usb-core from `ff006f817e1d980ae860318822c56687e2487492` (good, the commit `scripts/core.commit` names) to `46f02ce` (bad), `rdcumstr` built with gcc (`-m32`) at each commit and given 20 s: its parent `39f8945` passes, `8891c50` is the first that does not end.

## What was run

- **This repository:** branch `wt/storhang`, the commit that adds this record, and, for "before", the same tree with the six tests as on dev at `380f3ef` and the two scripts as on the branch.
- **rdc-usb-core:** at `ff006f817e1d980ae860318822c56687e2487492` (the pin) and at its dev, `7dd38fa`, read in place.
- **Compilers:** MSVC 6.0 and Open Watcom 2, by the two scripts (the HID suite also with plain char both ways, `msvc6-J` and `ow-j`); gcc (`-m32`) for the bisection and the first readings.

## Readings

| Tests | rdc-usb-core | Compilers | Result |
|---|---|---|---|
| Storage, before | dev | MSVC 6.0, Open Watcom 2 | each of the five programs TIMEOUT at 30 s (`-TimeoutSec 30`), the suite exit 1 |
| HID, before | dev | the four ways | `rdcuhdtd` TIMEOUT at 30 s each way, the other seven exit 0, the suite exit 1 |
| Storage, after | dev | MSVC 6.0, Open Watcom 2 | exit 0: `rdcumstr` 695 checks, `rdcumstw` 406, `rdcumstl` 294, `rdcumsct` 5569, `rdcumslu` 873, 0 failures |
| Storage, after | the pin | MSVC 6.0, Open Watcom 2 | exit 0, the same counts, 0 failures |
| HID, after | dev | the four ways | exit 0: `rdcuhdts` 83, `rdcuhdtw` 60, `rdcuhdtg` 237, `rdcuhdta` 133, `rdcuhdtq` 41, `rdcuhdtd` 89, `rdcuhdti` 1044, `rdcuhdtr` 358, 0 failures |
| HID, after | the pin | the four ways | exit 0, the same counts, 0 failures |

After the `Kill` handling was bounded, the suites were run again against rdc-usb-core's dev: before, with Open Watcom 2 and `-TimeoutSec 10`, each storage program and `rdcuhdtd` TIMEOUT at 10 s and the other seven HID programs exit 0, each suite exit 1; after, with every compiler of each suite, exit 0 with the counts above. No failed `Kill` was met, so that path was not run.

0 build warnings in every build. With gcc the storage programs before the change give the same counts at the pin as after it, so publishing the fake changes no check at the pin.
