# The contract's services and entries, drafts, on the fake host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0002, section 11: the draft headers of the class-driver contract's beside edge, `src/include/rdcuclsv.h` (the host's services), and of its entries, `src/include/rdcuclen.h` (the class table and the executor's rules), under the one draft mark of `rdcuclle.h`, built with the fake host `tests/host/rdcuclfh.c` and checked by its self-test `tests/host/rdcuclth.c`, with two compilers.

## What was run

- **This repository:** branch `wt/clshdr`, the commit that adds this record and the commit after it that answers an independent review (the reset entries' exception to one entry at a time, the timer's horizon, ordinary blocks tracked): `src/include/rdcuclsv.h` and `rdcuclen.h`; `tests/host/rdcuclfh.c`, `rdcuclfh.h` and `rdcuclth.c`; the entry `rdcuclth` in `scripts/test-contract.ps1`. The readings below are of the second commit.
- **rdc-usb-core:** its `src/include/rdcutypes.h`, read in place from the sibling checkout, the same file as at the pinned commit `ff006f8` (`scripts/core.commit`); nothing else of it is read.
- **The self-test:** `tests/host/rdcuclth.c` linked with the fake `tests/host/rdcuclfh.c`, by `scripts/test-contract.ps1`, as console programs with each compiler's C library:
  - the grid: each of the sixteen services but the unlock called outside every entry, in work, deferred and interrupt context, each with no lock held and with an instance's lock held, 128 points; the verdict at each (accepted, refused for the context, refused for the lock held) from the test's own table, written from `rdcuclsv.h`, which also names each service so that a rule filed under another service's number shows;
  - the unlock: held and let go in work and in deferred context; refused when not held, held by another instance, out of order, or given another token, the lock left held; in interrupt context and outside every entry refused for the context; the same lock twice and two instances' locks at once each recorded (roadmap question 141); memory under the lock refused, the context checked before the lock;
  - the arguments: a handle not initialized and a NULL handle, an event not initialized or of no kind, an alignment not a power of two, a size of 0, a free with another size, by another instance or of what was not given, a line of the log that is NULL or not ASCII, a setting's index past the table answered `RDCUCL_E_PARAM` with no violation;
  - what the fake does: the clock and the stall; a sleep with its hook run each virtual millisecond in deferred context; a sleep of a detached instance cancelled at once and one cancelled in its course; synchronization and notification events, their reset, an event set from the deferred entry inside a wait, cancelled before signalled, signalled before timed out, a wait of 0 ms; wakes per instance; the timer kept earliest, also across the wrap of the clock; the timer's horizon: at clock 0 a deadline due now kept against `RDCUCL_TIMER_MAX`, `0x80000000` and `0xFFFFFFFF` recorded as argument faults and not taken, from nothing pending at clock `0x80000010` the longest delay landing past the wrap and a short one still coming first, a pending deadline already due kept, also when overdue by nearly 2^31 ms; the settings by index, absent, within, above and below the range, at the maximum, per instance; memory zeroed, counted and failed on demand, a block freed twice and a block never given recorded and not passed to the C library, blocks still held given back by a reset of the fake; transfer memory aligned on both addresses, placed in order, never at or above 4 GB; the log kept and dropped;
  - a class table built from `rdcuclen.h` (a match row, three settings, attach, detach, work, deferred and the three reset entries), every entry run between the fake's brackets as a host runs it: its attach reads a setting by index and asks a timer under its lock, its work entry's wait is ended by its deferred entry run inside the wait, its detach gives back what the attach took, all with no violation; a wait planted in its deferred entry caught as a call in the wrong context (roadmap Phase 2's exit: a planted context fault caught); a device reset asked from its work entry with a peer bound, run by the test's stand-in for the adapter (record 0008, section 3.8): every instance's begin (the caller's last), restore and end with the result, the caller's nested in its own work entry, each taking its lock and the begin waiting, with no violation; a reset asked from a restore recorded and answered busy, the reset failing with it and every end still run;
  - the executor's rules, each broken once: a work entry entered inside another of its instance, the work entry reentered, a deferred entry inside its own, a reset entry outside a reset and inside a work entry with no reset running, a reset begun outside a work entry or with the lock held, an entry entered with a lock held, another entry inside a reset entry, a nested reset, a reset ended by another instance, a leave with nothing entered, by another instance and of another entry, an entry unknown; another instance's work entry and the instance's deferred entry beside its work entry accepted.
- **Compilers:** MSVC 6.0 (`cl`, `-W3`); Open Watcom 2.0 (`wcl386 -w3 -bt=nt`, the 64-bit host build). Both x86. Also built by hand at the highest warning levels and strict ANSI: MSVC `-W4 -Za`, Open Watcom `-wx -za`. While iterating, also built with gcc's address and undefined-behaviour sanitizers (a scratch build, not a reading of record): no fault, no leak.

## The self-test

| Compiler | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 912 | 0 | 0 |
| Open Watcom 2 | 912 | 0 | 0 |

At the highest levels and strict ANSI: MSVC 6.0 0 warnings, Open Watcom 2 0 warnings, 912 checks and 0 failures each. The lower edge's test in the same script, `rdcucltl`, unchanged: 123 checks, 0 failures, 0 warnings with each. The other class suites with rdc-usb-core at `ff006f8`, with both compilers: storage, HID (also with plain char both ways), UAS, the adapter (its 74 mutants caught) and the CD and DVD command set, 0 failures and 0 warnings each.

Single readings on the build host; the test is deterministic, with no timing and no device. The headers are not built yet with a DDK's `ntddk.h` before them nor with WDK 7.1 for amd64 (roadmap question 17).

## Altered copies of the fake

Thirty copies of `rdcuclfh.c`, each with one rule broken by one edit, built with the unchanged `rdcuclth.c` by hand with each compiler's flags of the script; every copy fails the self-test with both compilers (the failures counted are the same with each; MSVC 6.0's below):

| Copy | The rule broken | Failures |
|---|---|---|
| `sleep-deferred` | `RdcuClSleep` allowed in deferred context | 9 |
| `eventset-nolock` | `RdcuClEventSet` refused with the lock held | 7 |
| `mem-underlock` | `RdcuClMemAlloc` allowed with the lock held | 16 |
| `interrupt-allowed` | interrupt context taken as deferred | 81 |
| `unlock-owner` | the unlock's owner not checked | 6 |
| `unlock-token` | the unlock's token not checked | 10 |
| `lock-nesting` | a lock allowed with one held | 28 |
| `sync-kept` | a synchronization event not consumed by its wait | 2 |
| `hook-work` | the wait's hook run in work context | 1 |
| `timer-latest` | the latest timer kept, not the earliest | 7 |
| `timer-nowrap` | the timers compared without the clock's wrap | 3 |
| `config-norange` | a stored setting answered outside its range | 2 |
| `dma-unaligned` | the device address not aligned | 1 |
| `config-deferred` | `RdcuClConfigGet` allowed in deferred context | 5 |
| `clock-nolock` | `RdcuClClockMs` refused with the lock held | 2 |
| `eventinit-lock` | `RdcuClEventInit` allowed with the lock held | 8 |
| `log-nodrop` | the log's drop ignored | 2 |
| `log-ascii` | a line that is not ASCII not recorded | 4 |
| `dmafree-size` | a free with another size not recorded | 12 |
| `wait-cancel-last` | a wait's cancel not checked | 2 |
| `timer-nohorizon` | a delay past the horizon taken | 13 |
| `timer-signed-old` | the deadlines compared by the new one against the old, so an overdue deadline is displaced | 1 |
| `memfree-unknown` | a free of a block not held not recorded | 8 |
| `entry-reentry` | a work entry allowed inside another of its instance | 27 |
| `reset-anywhere` | a reset entry allowed outside a reset | 8 |
| `reset-as-work` | a reset entry held to one entry at a time | 17 |
| `deferred-nested` | a deferred entry allowed inside its own | 4 |
| `devreset-nested` | a nested reset allowed | the run does not end normally (the restore's reset recurses) |
| `entry-locked` | an entry allowed with a lock held | 1 |
| `leave-unchecked` | a leave not checked against the innermost entry | 9 |

A copy that gives back no block at a reset of the fake is not among them: the leak is not visible to the self-test, only to a leak checker (the sanitizer build above found none).

## Not read

The first two of these are read since (`contract-no-thread.md`).

A host with no thread that parks a work entry (roadmap question 19's mechanism; the fake's hook models the stall and poll only); the lower edge's "lock not held" against the fake host's lock (the fake lower edge keeps its own flag, set by the test); the device behind a reset, and a peer's work entry running on another thread beside it; a core built on the headers (none includes them yet). The fake's limits are in record 0002, section 11.

## A detach beside a reset

Read for record 0002, section 11's amendment, "A detach beside a reset" (roadmap questions 1030 and 1033; record 0008, section 22), on branch `wt/detreset` over `wt/batch17` at `38ea927`, with rdc-usb-core read in place from its `dev` checkout: the fake's three new records (a `Detach` entered inside a reset's bracket or while the instance is inside a reset, its `ResetBegin` entered and its `ResetEnd` not yet left; a `ResetBegin` once the instance's detach has begun, unless that reset was under way when it began, the fake numbering each reset its bracket begins and keeping, at the beginning, the last number given; any reset entry once its `Detach` was entered) and the cases the rule allows (the detach's beginning marked inside a reset after the instance's `ResetBegin`, the reset's remaining entries entered, `Detach` after the reset; the beginning marked inside a reset before the instance's `ResetBegin`, every entry of that reset entered, and a later reset's `ResetBegin` recorded), in the self-test's new `TestDetachResetRule`; and, in `rdcuclnt`'s `TestTwo`, a reset parked in the asker's `ResetBegin` with a peer's detach begun from outside it, the peer's `ResetBegin` and `ResetEnd` of that reset allowed once it resumes and its `ResetBegin` in a later reset recorded; and a detach begun inside another reset while the first is parked, the peer's entries of both resets allowed and a later reset's `ResetBegin` recorded; by `scripts/test-contract.ps1 -Rebuild`, the kits linked into the worktree's `tools` folder, its header legs included:

```
headers: 15 of 15 compiled, 5 of 5 planted clashes caught
```

| Compiler | `rdcuclth` checks | `rdcuclnt` | `rdcucltl` | `rdcuclct` | Failures | Build warnings | Altered copies caught |
|---|---|---|---|---|---|---|---|
| MSVC 6.0 | 990 | 1674 | 372 | 1497 | 0 | 0 | 216 of 216 |
| Open Watcom 2 | 990 | 1674 | 372 | 1497 | 0 | 0 | 216 of 216 |

The altered copies include twelve new ones of `rdcuclfh.c`, eleven run against `rdcuclth` and one against `rdcuclnt` (a detach begun beside a parked reset taken as begun before it): the record of a `Detach` inside a reset's call, and of one while the instance is inside a reset, each taken away; the record of a reset entry after `Detach` taken away; the record of a `ResetBegin` after the beginning taken away, widened to every reset entry, and made blind to the reset the beginning was marked inside; the resets under way not kept at the beginning; every reset given the same number; the instance's being inside a reset never set, and never cleared; `Detach` not marked entered. The copy `detach-unbegun` has its fragment rewritten for the braces the new lines needed, its rule unchanged. An earlier reading, before the fake told the reset a beginning was marked inside, gave 983 `rdcuclth` checks and 212 of 212 with each compiler (header legs not run); an independent review then found that it recorded a `ResetBegin` the rule allows, a beginning marked inside a reset before the instance's own `ResetBegin`, which the numbering fixes. The first run after that fix reported `nt-reset-left` not found (214 of 215), the new lines having split its fragment; the lines were put back in an order that keeps it, and a second independent review then found that a detach begun from outside a parked reset was taken as begun outside every reset, which the parked executor's number fixed (`rdcuclnt` 1647 checks and 215 of 215 before it; one run after it reported `detreset-begun-in-none` not found, 215 of 216, its fragment rewritten since; then 1660 checks and 216 of 216); a third found that with two resets under way, one parked and one running or both parked, only one was taken as under way, and the fake now keeps the last number given instead, every reset numbered at most that one being under way or over; and a check of that fix found that the numbers could wrap, so the bracket now refuses and records a reset past 2^32 - 1 of them (not reached by any test; record 0002, section 11, lists it among the fake's limits). The run above, at the final sources, followed, with the same counts as the run before the wrap fix. Single readings on the build host; deterministic.

The suites of the cores that link the fake host, run again with its new records, each by its script with `-Rebuild -NoMutants` (their altered copies not run again), MSVC 6.0 and Open Watcom 2 alike, every program exiting 0 with 0 build warnings: `scripts/test-aues.ps1` (`rdcuautp` 207, `rdcuclsft` 4 checks), `scripts/test-midi.ps1` (`rdcumdtu` 6826, `rdcumdtp` 461436, `rdcumdte` 8857), `scripts/test-printer.ps1` (`rdcuprtp` 95, `rdcuprte` 1025, `rdcuprwt` 10877), `scripts/test-serial.ps1` (`rdcusrtv` 200565, `rdcusrth` 88, `rdcusrtn` 32, `rdcusrto` 35, `rdcusrte` 1600), `scripts/test-uas.ps1` (`rdcuasti` 142, `rdcuastw` 23, `rdcuastd` 173, `rdcuastx` 2122) and `scripts/test-video.ps1` (`rdcuvdtc` 526), every check passing, the same counts before and after the fix above. `scripts/test-ctglue.ps1` (`rdcuclgd`, the class glues over the twin): 171 checks passed, 31 of 31 altered copies caught, with each compiler. Host-only; not visible in a guest.
