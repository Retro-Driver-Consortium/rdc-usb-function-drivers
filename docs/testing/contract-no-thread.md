# The fake host with no thread, and the two fakes as one host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0002, section 12 (roadmap task 2.1): an executor of the fake host that parks a work entry at a wait, and the fake lower edge bound to the fake host, checked by `tests/host/rdcuclnt.c`. Build-host readings; no emulator and no machine.

## What was run

- **This repository:** branch `wt/nothread`, the commit that adds this record and the ones that make the corrections of record 0002, section 12, whose readings these are: `tests/host/rdcuclnt.c`, `rdcuclfw.c`, `rdcuclfw.h`, `rdcuclfb.c`, `rdcuclfb.h`, and the changes of `rdcuclfh.c`, `rdcuclfh.h`, `rdcuclfl.c` and `rdcuclfl.h`; `scripts/test-contract.ps1`.
- **rdc-usb-core:** its `src/include/rdcutypes.h` alone, at commit `ff006f8` (`scripts/core.commit`).
- **Compilers:** MSVC 6.0 (`cl -W3`) and Open Watcom 2 (`wcl386 -w3 -bt=nt`), both x86. By hand also at MSVC `-W4 -Za` and Open Watcom `-wx -za` (`rdcuclfw.c`, which includes `windows.h`, without the strict ANSI switch): no warning from either. While iterating, x86 gcc with the undefined-behaviour sanitizer: 1,357 checks, 0 failures, no report (a scratch build, not a reading of record).

## The test

- **The grid:** fifteen operations of the lower edge, outside every entry and in work, deferred and interrupt context, with no lock and with the lock held, the verdict from the test's own table; the fake lower edge's own flags unused when bound.
- **The waits:** parked, resumed early and parked again with the same time, ended late, across the clock's wrap, past half the clock's range (a sleep and an event wait, to `FFFFFFFFh` ms), within, past and at the edge of the budget, a stall counted; an event set while parked, its signal consumed, signalled before timed out, timed out; a wake while parked, between the last look and the park, and of another instance; the detach.
- **What is refused:** a call or resume while running, parked, idle, from inside an entry or with a lock held; `Deferred`, a reset entry and an unknown entry on the executor; another entry of a parked instance; an executor made again from inside an entry. An executor made again while parked, also two entries deep in a reset, with another parked, and after its host was made again, then used cleanly. A host made again while an entry of it is parked and reused before that entry is dropped, the same with the newer dropped first, the older resumed to its end beside the newer and after it, an older reset beside a newer, and deferred and work entries left after it, the count of the host as it is held at each. The generations past their range, and past those that entries parked, nested in a parked reset or running hold. What never parks: a wait with the lock held, in deferred context, off every executor.
- **Beside a park:** the deferred entry, completions, a second executor, a reset on it while one is parked on the first.
- **A device reset** over both fakes: parks in `ResetBegin`, the port reset, the restore's open and `ResetEnd`, submits refused while gated and accepted after.
- **Each of the nine operations that may wait** parked once; for the six that drain, a submit meanwhile refused with no completion; the control transfer timed out while parked; each cut short or run to its end at a detach; a transfer submitted while a streams open is parked.
- **Whose wait:** an operation in a peer's reset entry, parked and inline, ended by the peer's detach and not the initiator's, with the peer's hook; the same in an entry off every executor; outside every entry the clock alone.
- **A device that leaves** while each of six operations is parked, and before an open or a streams open.
- **The services that may wait,** and the stretch between two parks.

| Test | MSVC 6.0 | Open Watcom 2 | Build warnings |
|---|---|---|---|
| `rdcuclnt` | 1,357 checks, 0 failures | 1,357 checks, 0 failures | 0 |
| `rdcuclth` | 912 checks, 0 failures | 912 checks, 0 failures | 0 |
| `rdcucltl` | 293 checks, 0 failures | 293 checks, 0 failures | 0 |

`rdcuclth` and `rdcucltl` are unchanged, and `rdcucltl` counts 293 at the branch's base too. The suite's fifty altered copies of the fake lower edge are caught as before.

The whole build (`scripts/build.ps1`, with rdc-usb-core at `ff006f8` and the source mirrors beside it): all 16 steps passed.

## The jump of a wait (record 0002, section 12, "How time passes in a wait"; question 461)

Host-only; not visible in a guest. A wait of the fake host, which passed its time one virtual millisecond at a time, now passes it at one jump to the first moment it has to act at (the end of the wait, or the end of the call's budget, where it parks) when the test has set no hook, and still a millisecond at a time, the hook run at each, when it has. Before it, `TestLong(0, 0xFFFFFFFFUL, ...)` of `rdcuclnt.c` was served by about 4.3 billion steps (`ServeWait` and `WaitStep` of `tests/host/rdcuclfh.c`); `scripts/test-contract.ps1` read it in the altered copy `nt-never-park`, which serves every wait inline.

- **What was run:** `scripts/test-contract.ps1` whole, both compilers (MSVC 6.0 `cl -W3`, Open Watcom 2 `wcl386 -w3 -bt=nt`), `-Rebuild`, with rdc-usb-core's `src/include/rdcutypes.h` only. The code before the change was run the same way from a copy of this branch's base, for the counts and times below. Single readings, taken while other work ran on the same machine.
- **What did not change:** `rdcuclth` 953 checks and `rdcucltl` 318 checks, 0 failures, 0 build warnings, on both compilers, as before. `rdcuclnt` was 1,378 checks at the branch's base (the 1,357 above is its count when this record was written) and passes, 0 failures and 0 build warnings on both compilers; every one of its 1,378 checks is still in the file, unchanged.
- **What was added:** `TestJump` of `rdcuclnt.c`, 269 more checks, 1,647 in all, 0 failures on both compilers. For twelve waits (starts 0, 7, 1000 and `FFFFFF00h`, the last across the clock's wrap; lengths 0 to 5000 ms; budgets 0, below, at and above the length), each as a sleep and as an event wait, it runs the wait with `ClFhStepOnly` set (a millisecond at a time) and without it, and checks that the answer of the call and of each resume, the clock after each and the time answered for a park, the parks, the longest call and the answer of the wait are the same; that the wait parked when its budget was below its length and not otherwise; that stepping takes no jump and that the jump mode takes at most three jumps (and at least one where the wait is not zero and its budget is not); and, with a hook set, that it ran for each of 100 ms across the wrap, the wait taking no jump and the clock ending at 84.
- **Altered copies:** every one of the 155 caught at the base is caught on both compilers, by the same suite. Their failure counts are the same, except that these have more, all of them failures of the new checks as well: `nt-budget-ignored` 27 to 56, `nt-ctx-left` 196 to 224, `nt-cur-left` 201 to 229, `nt-frames-lost` 64 to 78, `nt-never-park` 324 to 338. The 14 more of `nt-never-park` are all the check that a wait with its budget below its length parked (its output read, MSVC 6.0 copy); the others' extra failures were not itemized. Three altered copies of the jump are added, 158 in all, 158 of 158 caught on both compilers: `nt-jump-budget` (a jump past the budget's end, 10 failures), `nt-jump-over` (a jump one millisecond too far, 24) and `nt-jump-hook` (a jump over a wait that has a hook to run, 21). No altered copy makes the wait never jump: it would serve the 4.3 billion steps again in every full run.
- **`nt-never-park`, caught for the same reason as before** (a wait past the budget never parks; the checks that a wait parks fail):

| Run of the copy's program | MSVC 6.0 | Open Watcom 2 |
|---|---|---|
| Before the change | 50.3 s, 1,380 checks, 324 failures | 99.7 s, 1,380 checks, 324 failures |
| After the change | 0.018 s, 1,649 checks, 338 failures | 0.019 s, 1,649 checks, 338 failures (the times from a second run of the programs, timed to the millisecond; the first, timed to a tenth of a second, read 0 s) |

- **The whole script** (`test-contract.ps1`, both compilers, 155 altered copies each before and 158 after): 424.7 s before, 273.8 s after, one reading each. The rest of its time is builds.

Not read: a whole `scripts/build.ps1` (left to the batch); the wait of `ClFhStepOnly` itself at 4.3 billion steps (the point of the change).

## Altered copies

Eighty, each with one rule broken, built with `rdcuclnt.c`; every one fails it by its checks with both compilers, with the same count of failures:

| Copy | The rule broken | Failures |
|---|---|---|
| `nt-never-park` | a wait past the budget served inline | 317 |
| `nt-budget-ignored` | every wait parked, the budget unused | 27 |
| `nt-early-inline` | a wait resumed early served from the new budget | 1 |
| `nt-budget-kept` | the budget measured from the first call | 3 |
| `nt-park-locked` | a wait with a lock held parked | 2 |
| `nt-park-deferred` | a wait in deferred context parked | 2 |
| `nt-due-from-park` | the time a wait ends counted from its park | 17 |
| `nt-cancel-late` | a parked wait not ended by the detach | 14 |
| `nt-cancel-drain` | a drain cut short by the detach | 23 |
| `nt-sync-kept` | a synchronization event not consumed by a parked wait | 6 |
| `nt-time-first` | the time looked at before the event | 5 |
| `nt-ctx-left` | the host left in work context by a park | 194 |
| `nt-ctx-lost` | the work context not put back by a resume | 85 |
| `nt-frames-left` | the frames of a parked entry left with the host | 14 |
| `nt-frames-lost` | the frames not put back by a resume | 63 |
| `nt-reset-left` | a parked reset left running on the host | 8 |
| `nt-reset-lost` | a parked reset not put back by a resume | 7 |
| `nt-cur-left` | an executor taken as running while parked | 198 |
| `nt-call-parked` | a call with a sequence parked carried out | 16 |
| `nt-call-inside` | a call from inside an entry carried out | 8 |
| `nt-call-locked` | a resume with a lock held carried out | 4 |
| `nt-resume-idle` | a resume with nothing parked carried out | 5 |
| `nt-call-deferred` | Deferred entered on the executor | 1 |
| `nt-call-reset` | a reset entry entered on the executor by itself | 3 |
| `nt-end-locked` | an entry that ends with a lock held not recorded | 4 |
| `nt-notbefore` | the not_before of the entry answered for a park | 36 |
| `nt-ready-time` | a wait whose time has come not ready | 9 |
| `nt-ready-nowrap` | the parked time compared without the wrap of the clock | 6 |
| `nt-ready-half` | the parked time compared by a signed difference | 7 |
| `nt-reinit-depth` | the dropped entries left entered by a second init | 8 |
| `nt-reinit-one` | one dropped entry alone undone by a second init | 3 |
| `nt-reinit-twice` | an entry of a host made again undone once more | 15 |
| `nt-reinit-running` | a second init from inside an executor not recorded | 4 |
| `nt-gen-positive` | a dropped entry known by the host and a count above 0 | 12 |
| `nt-gen-same` | a host made again keeping its generation | 28 |
| `nt-gen-reset` | a generation used again after a reset of the fake | 1 |
| `nt-gen-leave` | an older entry left counted in the host made again | 6 |
| `nt-gen-kept` | the generation of an entry not set aside by a park | 26 |
| `nt-gen-resumed` | a resumed entry given the generation its host has now | 3 |
| `nt-whose-initiator` | an operation in a reset entry of a peer waiting for the initiator | 19 |
| `nt-whose-off` | an operation off every executor waiting for no instance | 4 |
| `nt-gen-zero` | a generation of 0 given | 1 |
| `nt-gen-held` | a generation an entry holds given again | 6 |
| `nt-gen-held-running` | a generation an entry running holds given again | 2 |
| `nt-gen-held-parked` | a generation a parked entry holds given again | 4 |
| `nt-gen-held-first` | a generation of a parked entry but the first given again | 1 |
| `op-select-gone` | an alternate selected on a device that left in the wait | 2 |
| `op-open-gone` | a pipe opened on a device that left in the wait | 2 |
| `op-open-gone-before` | a pipe open of a device that is gone waiting | 2 |
| `op-reset-gone` | a halt cleared on a device that left in the wait | 2 |
| `op-devreset-gone` | the port reset of a device that left in the wait | 2 |
| `op-streams-gone` | streams opened on a device that left in the wait | 2 |
| `op-streams-gone-before` | a streams open of a device that is gone waiting | 2 |
| `nt-ready-wake` | a wake not a reason to resume | 2 |
| `nt-wake-lost` | a wake made before the park forgotten at it | 1 |
| `nt-ready-cancel` | the detach not a reason to resume | 7 |
| `nt-ready-event` | the event not a reason to resume | 1 |
| `nt-service-nowait` | a service that may wait never waiting | 8 |
| `nt-dmafree-nowait` | RdcuClDmaFree never waiting | 5 |
| `nt-stretch` | the stretch not begun again at a call | 1 |
| `nt-callms` | the last call taken as the longest | 2 |
| `nt-reset-parked` | a reset of the fake keeping what is parked | 1 |
| `fb-lock` | the lock of the fake host not read | 16 |
| `fb-none` | outside every entry taken as work | 24 |
| `fb-deferred` | a deferred call taken as work | 10 |
| `fb-complete` | a completion run in the context of its caller | 9 |
| `fb-restore` | the context of the caller not restored | 3 |
| `fb-uncounted` | an operation not counted in the stretch | 9 |
| `op-control` | a cut control transfer answered | 4 |
| `op-control-gone` | a device that left in the wait not seen | 2 |
| `op-select` | RdcuClIfSelect never waiting | 15 |
| `op-open` | a cut open opening its pipe | 3 |
| `op-close-unmarked` | a close parked with its pipe not marked | 2 |
| `op-cancel-unmarked` | a pipe cancel parked with its pipe not marked | 2 |
| `op-reset-unmarked` | a pipe reset parked with its pipe not marked | 2 |
| `op-cycle` | a cycle never waiting | 9 |
| `op-devreset` | a port reset never waiting | 11 |
| `op-streams-open` | a cut streams open opening its streams | 3 |
| `op-streams-pending` | streams opened over a transfer submitted in the wait | 1 |
| `op-streams-close` | a streams close never waiting | 9 |

`nt-ready-nowrap` was not caught by the first form of the test, which read the wrap only after it had passed; a check before it was added. With the two corrections' new checks, the code before them failed thirteen checks and then ended in a fault, at the executor made again from inside its own entry (gcc, a scratch build). With the third correction's new checks, the code before it, given the new field alone, failed eighteen (the same). With the checks of whose wait it is and of a device that leaves, the code before them failed thirty-five (the same; the generations' wrap could not be reached there).

## Not read

A core on these fakes (none includes the headers yet); the time of the work between two waits, and a stack's depth, which are the DOS host's; the headers with a DDK's `ntddk.h` first, and WDK 7.1 for amd64.
