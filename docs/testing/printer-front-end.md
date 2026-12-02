# The printer front end, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0040, section 10: the Windows 98 front end `rdcuprwd.c` (`rdcuprn.sys`), its host test `tests/host/rdcuprwt.c` over a small kernel of the test's own with its races on real threads (`tests/host/rdcuprrc.h`), and the test's altered copies. Host tests only: no controller, no system, no device; host-only, not visible in a guest.

## What was run

- **This repository:** branch `wt/prnfe`, the commit that adds this record's compiler results: `rdcuprwd.c` and `rdcupren.c` as at the commit before it, and the test with the one line that commit adds (an unused parameter marked, for Open Watcom 2's warning W303).
- **The source checked against it:** usb-wdm-free's `usbprn.h` at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b` (`candidate/usb-wdm-free/usbprn/usbprn.h`), read with git and not written to: the `IOCTL_USBPRINT_*` and `IOCTL_USBPRN_*` codes, the `UP_TIMEOUTS` and `UP_INFO` forms, and `UP_INFO.Description[96]` of `src/class/printer/rdcuprwd.h` were checked field by field against it, with the same offsets, packing and lengths.
- **The test:** `tests/host/rdcuprwt.c` with `src/class/printer/rdcuprwd.c`, `rdcuprco.c` and `src/common/rdcuclut.c`, over `tests/host/prnwdm/wdm.h`; then the test's 36 altered copies of `rdcuprwd.c` (record 0040, section 10.2), each an edit `scripts/test-printer.ps1` lists.
- **Compilers:** gcc under WSL (`-m32 -std=c89 -pedantic -Wall -Wextra -Werror -pthread`), the test and the altered copies built by a script outside this repository that applies the same 36 edits; MSVC 6.0 (`cl -W3 -MT`) and Open Watcom 2 (`wcl386 -w3 -bm`) by `scripts/test-printer.ps1`, once with the altered copies, before that line (Open Watcom 2 then counted the one warning, its test 0 failures), and once again with `-NoMutants` after it.

## The host test

| Compiler | Checks | Failures | Build warnings | Altered copies caught |
|---|---|---|---|---|
| gcc (WSL, -m32) | 10,877 to 10,997 | 0 | 0 | 36 of 36 |
| MSVC 6.0 | 10,877 | 0 | 0 | 36 of 36 |
| Open Watcom 2 | 10,877 | 0 | 0 (1 before the line above) | 36 of 36 |

The number of checks differs from run to run: the race of 200 writes, each ended while another thread cancels it, takes a spin lock a different number of times as the threads meet; every other case is in a fixed order. Each MSVC 6.0 and Open Watcom 2 reading is single; the gcc build was run 30 times in a row: 30 exits 0, 0 failures each (10,877 to 10,997 checks).

The test is the front end's own (record 0040, section 10.1), its cases as that section lists them. Every case is checked, as the next begins and at the end, to have left no spin lock, cancel lock, memory or registry key and the test's thread at PASSIVE_LEVEL, and every engine call to have been made at PASSIVE_LEVEL with no lock of the front end held.

**The earlier form read by the same test:** `rdcuprwd.c` as it stood at commit `0529556` of this branch, built with gcc into the same test: it fails (24 failed checks, then a fault of the test program): among them, "the cancel routine leaves its caller at the caller's own IRQL", "the write's end waits for its selected cancel routine", "a write whose routine is selected at its install is pending", "a spin lock taken twice" (the cancel routine and the engine's callback, run while the engine takes the write, find the device lock held by the dispatch around `RdcuPrWrite`), and "it is not completed inside RdcuPrWrite".

## Altered copies

36 altered copies of `rdcuprwd.c`, each breaking one rule, built and run with gcc as above; a copy counts as caught only when it compiles and its test then fails. 36 of 36 caught. Two end in a fault of the test program under gcc after a failed check, which counts as caught: the callbacks bound with the wrong context and the host published before its start and bind; two more end at a race's give-up ("the test stops") after failed checks. The rules are record 0040, section 10.2's: the front end's own (the interface left to the match to the sleep flag, the sleep checked where the IRP is published, the power requests that change it, the system's and the device's sleep kept apart, a sleep held under a transfer, a failed wake, the removal passed down before every request has ended, the executor for the bind and the waiting controls), and the faults of the earlier forms, each put back into the protocol of section 10.3: the cancel lock let go to DISPATCH_LEVEL rather than the IRP's `CancelIrql`; the cancel routine returning with the cancel lock held; an IRP completed while its selected cancel routine has not run; a second cancel work item beside the first; an operation completed and replaced while `RdcuPrCancel` names it; an old cancellation made to end a later write; a cancel that comes while the engine takes the write lost; an end inside `RdcuPrWrite` completed before the engine has returned; the host published before its start and bind; the control work item with no hold of its own (caught by the race of a removal while that work item is inside the engine: "a spin lock of a deleted device taken").

## Not read

- `scripts/build-prn.ps1`, which builds the image and runs `scripts/check-imports.ps1` against `scripts/imports/rdcuprn.imports`: not run from this lane (lanes run no image builds), and not a step of `scripts/build.ps1`. The front end imports nothing new for this step: `IoSetCancelRoutine` is the kit's macro over `InterlockedExchange`, and `KeClearEvent`, `IoReleaseCancelSpinLock`, `PoStartNextPowerIrp` and `PoCallDriver` were imported already (`scripts/imports/rdcuprn.imports`).
- Host-only: no guest can show this step; the front end is read in a guest once its port monitor is built (record 0040, section 6).
