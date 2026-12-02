# The printer core, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0040, sections 7 and 9: the arrival of usb-wdm-free's `usbprn` pure parts (`src/class/printer`) and their host test; the engine (`rdcupren.c`), its host test and its altered copies. Host tests only: no controller, no system, no device; host-only, not visible in a guest.

## What was run

- **This repository:** branch `wt/prn111`, the commit that adds this record.
- **The source:** usb-wdm-free at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, read with git in a clone.
- **The test:** `tests/host/rdcuprtp.c` with `src/class/printer/rdcuprco.c`, by `scripts/test-printer.ps1`; the configuration descriptors and 1284 ids are the test's own, built in it.
- **Compilers:** MSVC 6.0 (`cl -W3`); Open Watcom 2 (`wcl386 -w3 -bt=nt`), both x86; and, as a quick check before them, gcc under WSL (`-Wall -Wextra -O1`, x86-64).

## The host test

| Compiler | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 95 | 0 | 0 |
| Open Watcom 2 | 95 | 0 | 0 |
| gcc (WSL) | 95 | 0 | 0 |

The MSVC 6.0 and Open Watcom 2 rows were read at the commit before the sixth edit, a comment in `rdcuprco.h` (the context of its functions) and no code token; gcc was read again after it, 95 checks, 0 failures, no warning. Single readings; the test is deterministic, with no timing and no device. No altered copies: the step brings the source across with mechanical renames and adds no logic (record 0040, section 1).

## The arrival

`python scripts/arrival-prn/prn_arrival.py check`: the candidate 6 files, 3,124 lines, 0 lines rewritten, 0 differences; the range map 6 files, 6 ranges, 4 renames, 6 edits, 0 failures; `rdcuprco.h`, `rdcuprco.c` and `rdcuprtp.c` 0 differences each. `self-test`: 0 failures.

## Not read

- The pure part built alone with no C library's header on the path, and with WDK 7.1's amd64 compiler: not run.
- `scripts/build.ps1` whole: not run here; its two new steps (the host suite and the arrival check) were run on their own, above.

## The engine

- **This repository:** branch `wt/prneng`, the commit that adds this section, read again after this repository's `dev` was merged into it (its class table's new `Suspend` and `Resume`, record 0033).
- **The test:** `tests/host/rdcuprte.c` with `src/class/printer/rdcupren.c`, `rdcuprco.c`, `src/adapt/rdcuclau.c` and the fake lower edge bound to the fake host (`tests/host/rdcuclfl.c`, `rdcuclfb.c`, `rdcuclfh.c`, `rdcuclfw.c`), by `scripts/test-printer.ps1`; then its 51 altered copies of `rdcupren.c` (record 0040, section 9.6). The device, its descriptors and its answers are the test's own.
- **Compilers:** MSVC 6.0 (`cl -W3`), x86, by `scripts/test-printer.ps1 -Compiler msvc6`, which also ran the pure part's test again; and gcc under WSL (`-m32 -std=c89 -Wall -Wextra -O0`), x86, the test and the altered copies built by a script outside this repository that applies the same 51 edits. Open Watcom 2 not run for this step.

| Compiler | Test | Checks | Failures | Build warnings | Altered copies caught |
|---|---|---|---|---|---|
| MSVC 6.0 | `rdcuprtp` (pure part) | 95 | 0 | 0 | - |
| MSVC 6.0 | `rdcuprte` (engine) | 995 | 0 | 0 | 51 of 51 |
| gcc (WSL) | `rdcuprte` (engine) | 995 | 0 | 0 | 51 of 51 |

Single readings; the test is deterministic, its clock virtual. Two altered copies are caught by a fault of the test program rather than by a failed check under gcc (the alternate not selected, a write in one transfer), which counts as caught.

Read again on branch `wt/prnfe` after the engine's class requests and `Work`'s status reads were put under the one control flag (record 0040, section 9.1): gcc under WSL, the same 995 checks, 0 failures, no warning; the 51 altered copies' fragments are all still in `rdcupren.c`.

Read again on branch `wt/prnfe` after the alternate was chosen among the alternates of the interface the host names only (record 0040, question 961), with a fourth configuration of two printer interfaces: gcc under WSL, 1,025 checks, 0 failures, no warning. The engine as it stood at commit `0529556` of this branch fails the new case (3 failed checks: the second printer interface refused). The altered copy "another interface taken" was replaced by "the alternate chosen outside the interface the host names" (the copy limits the choice to interface 0), since the interface's comparison it removed now only guards what the choice already ensures; with gcc that copy is caught by a fault of the test program. Read again with `scripts/test-printer.ps1` at the same commit as the front end's record: MSVC 6.0 and Open Watcom 2, `rdcuprtp` 95 checks and `rdcuprte` 1,025 checks, 0 failures and no warning each, 51 of 51 altered copies caught with each compiler.

The fake lower edge's five additions (record 0040, section 9.5) were read with the suites that use it, built with gcc under WSL as above but with warnings off: `rdcucltl` 323 checks, `rdcuclct` 1,497, `rdcuclnt` 1,647 and `rdcumdtu` 6,826, 0 failures each; every mutant fragment of `scripts/test-contract.ps1` (77) and `scripts/test-serial.ps1` (7) that is in the fake lower edge is still in it. `scripts/test-contract.ps1` and the other suites were not run with MSVC 6.0 or Open Watcom 2 for this step.

## Not read for the engine

- The engine with Open Watcom 2 and with WDK 7.1's amd64 compiler: not run.
- `scripts/build.ps1` whole: not run; its printer step now passes `-CoreDir`, as the MIDI step does.
- Host-only: no guest can show this step; the engine is read in a guest once the Windows 98 front end is built (record 0040, section 6).

## The port monitor, written ahead of the front end

Readings of design record 0040, section 11: `src/class/printer/rdcuprmn.c` (the spooler's port monitor), its part with no system header `rdcuprmp.c`, its controls `rdcuprdi.h`, its export table, its INF and its build. Host-only: no spooler, no system, no device; not visible in a guest.

- **Read:** `python scripts/arrival-prn/prn_arrival.py report` (the six candidate files and the map's three destinations as they stand) and `self-test` (0 failures).
- **Read (gcc under WSL):** `tests/host/rdcuprmt.c` with `src/class/printer/rdcuprmp.c` and `rdcuprco.c`, built by gcc `-m32 -std=c89 -pedantic -Wall -Wextra -Werror` and run: 119 checks, 0 failures, no warning; the eight altered copies of `rdcuprmp.c` each built and run, and its test then failed (caught). The text check, run as its Python equivalent, read every tracked file ASCII with CRLF, 0 failures.
- **Not run:** `scripts/test-prnmon.ps1`'s MSVC 6.0 and Open Watcom 2 rows, and `scripts/build-prnmon.ps1` with `scripts/check-imports.ps1`: the monitor's Windows part, `rdcuprmn.c`, is written, not built, and its part is not built on those compilers here. `scripts/check-lists.ps1` was not run.
- **Not read:** `prn_arrival.py check`'s candidate half needs a clone of usb-wdm-free at its commit, which this machine does not hold.

- **Open, between the front end and the monitor:** the front end completes a write that a cancel, a sleep, the device gone or a stop ended after it moved bytes with its failure status and the bytes (`rdcuprwd.c`, `WdTake`; `rdcuprwt.c` reads it), while record 0040 section 4.2 and the monitor (`rdcuprmn.c`, `WritePort`) take every such write as success, short, since a failed `WriteFile` gives no byte count: a partly written job could be sent again at the spooler's Retry. Roadmap question 972 puts it, recommending that the front end complete such a write as success with its bytes; not made here.
