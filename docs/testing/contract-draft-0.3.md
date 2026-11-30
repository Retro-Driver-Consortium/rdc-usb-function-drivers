# Draft 0.3 of the contract's headers, on the fakes and in the adapter

Readings of design record 0016, section 13 (its step 1; roadmap tasks 1.2 and 1.3). Build-host readings; no emulator and no machine.

## What was run

- **This repository:** branch `wt/seamc1`, the commit that adds this record and the one that adds the attach rule, whose readings the fakes' rows are: the three headers of `src/include`, `src/adapt/rdcuclac.c`, the fakes `rdcuclfl`, `rdcuclfh` and `rdcuclfs`, and the tests `rdcucltl.c`, `rdcuclth.c`, `rdcuclnt.c` and `rdcuclta.c` of `tests/host`.
- **rdc-usb-core** at commit `ff006f8` (`scripts/core.commit`).
- **Compilers:** MSVC 6.0 and Open Watcom 2, x86, by `scripts/build.ps1`, all 16 steps passing.

## The tests

- **The interval:** on the fake and in the adapter, at each of the four speeds: none stated, the least, the largest, above it (refused, nothing reaching the seam), no bandwidth and then none stated; a bulk and an isochronous endpoint refused; opened again by a reset's restore with it and without it. The fake also as a layer with no route. The adapter also on a reservation: its own interval stated, another, one with no bandwidth, the reservation kept and used after it, and the reservation lost when its own cannot be had again; at SuperSpeed the companion behind the copy, and an endpoint with a burst.
- **The detach:** a `Deferred` before it, between its begin and `Detach`, inside and after, one running when it begins and one running when `Detach` is entered, another instance's; the timer asked before and after. **The attach:** a `Deferred` inside it, beside a parked one, after one that succeeded, after one that failed, and after another `Attach`; its timer.
- **The stream query** in a work entry and in `ResetBegin` on the host with no thread, with a wait set for every operation that may wait: not parked, no time taken.

| Test | MSVC 6.0 | Open Watcom 2 | Build warnings |
|---|---|---|---|
| `rdcucltl` | 318 checks, 0 failures | 318 checks, 0 failures | 0 |
| `rdcuclth` | 953 checks, 0 failures | 953 checks, 0 failures | 0 |
| `rdcuclnt` | 1,378 checks, 0 failures | 1,378 checks, 0 failures | 0 |
| `rdcuclta` | 2,799 checks, 0 failures | 2,799 checks, 0 failures | 0 |

## Altered copies

Thirty-nine new ones, each caught with both compilers, by failed checks, the same count with each, or, two of them, by a fault after the first failed ones; the older ones are caught as before.

| Script | Copy | The rule broken | Failures |
|---|---|---|---|
| `test-contract` | `iv-dropped` | a stated interval dropped | 10 |
| `test-contract` | `iv-type` | an interval of another type of endpoint accepted | 2 |
| `test-contract` | `iv-type-iso` | an interval of an isochronous endpoint accepted | 1 |
| `test-contract` | `iv-range` | an interval above the largest of the speed accepted | 4 |
| `test-contract` | `iv-range-low` | a low-speed interval held to the exponent | 2 |
| `test-contract` | `iv-range-high` | a high-speed interval not held to the exponent | 1 |
| `test-contract` | `iv-nobw` | no bandwidth for an interval not answered | 2 |
| `test-contract` | `iv-no-route` | a layer with no route refusing an interval | 1 |
| `test-contract` | `query-waits` | the stream query counted as a wait | 2 |
| `test-contract` | `query-gated` | the stream query stopped by the gate of a reset | 1 |
| `test-contract` | `detach-deferred` | a Deferred entered once the detach has begun not recorded | 13 |
| `test-contract` | `detach-deferred-inside` | a Deferred recorded inside Detach alone | 13 |
| `test-contract` | `detach-running` | Detach entered with a Deferred running not recorded | 5 |
| `test-contract` | `detach-unbegun` | entering Detach not its begin | 1 |
| `test-contract` | `detach-timer-kept` | a timer asked before the begin kept | 2 |
| `test-contract` | `detach-timer-asked` | a timer asked after the begin taken | 1 |
| `test-contract` | `attach-deferred` | a Deferred inside Attach not recorded | 6 |
| `test-contract` | `attach-failed` | a Deferred after a failed Attach not recorded | 5 |
| `test-contract` | `attach-ended` | Attach taken as running after its return | 9 |
| `test-contract` | `attach-timer` | the run asked by a failed Attach kept | 2 |
| `test-contract` | `attach-timer-after` | a run asked after a failed Attach taken | 1 |
| `test-contract` | `attach-again` | a failure kept over another Attach | 1 |
| `test-contract` | `attach-parked` | a parked Attach taken as ended | 5 |
| `test-contract` | `attach-dropped` | a dropped Attach taken as running | 1 |
| `test-contract` | `detach-waits` | the waits not cancelled by the begin | 16 |
| `test-adapt` | `iv-dropped` | a stated interval dropped | a fault |
| `test-adapt` | `iv-type` | an interval of another type of endpoint accepted | 3 |
| `test-adapt` | `iv-type-iso` | an interval of an isochronous endpoint accepted | 2 |
| `test-adapt` | `iv-range` | an interval above the largest of the speed accepted | 28 |
| `test-adapt` | `iv-byte` | an interval cut to a byte before its check | 24 |
| `test-adapt` | `iv-super` | SuperSpeed taken for low speed by the bound | 6 |
| `test-adapt` | `iv-reopen` | a reservation left at its own interval | a fault |
| `test-adapt` | `iv-same` | a reservation opened again at its own interval | 2 |
| `test-adapt` | `iv-rsv-lost` | a reservation not opened again after a failure | 2 |
| `test-adapt` | `iv-rsv-dead` | a reservation kept whose seam pipe could not be opened again | 2 |
| `test-adapt` | `iv-rsv-unclosed` | a reservation opened again without its close | 2 |
| `test-adapt` | `iv-rsv-bounce` | the bounce buffer of a failed open on a reservation leaked | 2 |
| `test-adapt` | `iv-companion` | the companion not behind the copy | 1 |
| `test-adapt` | `iv-burst` | a copy made for an endpoint with a burst | 2 |

## Not read

An interval over a real controller core (the fake seam records the descriptor it is given); the headers with a DDK's `ntddk.h` first, and WDK 7.1 for amd64; a core on the headers (none includes them yet).
