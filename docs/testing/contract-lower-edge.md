# The contract's lower edge, a draft, on the fake lower edge

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0002, section 10: the draft header of the class-driver contract's lower edge, `src/include/rdcuclle.h` (version 0.1, marked draft), built with a fake lower edge on the build host and checked by a host test, with two compilers.

## What was run

- **This repository:** branch `wt/contract`, the commit that adds this record: `src/include/rdcuclle.h`; `tests/host/rdcuclfl.c`, `rdcuclfl.h` and `rdcucltl.c`; `scripts/test-contract.ps1`.
- **rdc-usb-core:** its `src/include/rdcutypes.h` at commit `ed6dc6d` (the merge of its design record 0026), read in place from the sibling checkout; nothing else of it is read.
- **The host test:** `tests/host/rdcucltl.c` linked with the fake `tests/host/rdcuclfl.c`, by `scripts/test-contract.ps1`, as console programs with each compiler's C library: the version and the device's information; control transfers in and out, a stall, a timeout on virtual time; an alternate selected, pipes opened and closed by it, an endpoint of another alternate refused, "no bandwidth" leaving the interface as it was; a refused submit with no completion, an accepted one completed once in deferred context and outside the lock, never inside the submit, a short IN with and without the flag, a zero-length OUT, a completion that submits again, a stream id refused on a pipe without streams; cancel, pipe reset, close and port reset each completing every transfer before returning, a stale handle refused, a cycle making the device gone; an isochronous transfer at a frame and as soon as possible with per-packet results; streams queried (the smallest of the endpoints' 32 and the layer's 31, 0 below SuperSpeed or with an endpoint that has none), opened all or nothing with an exact grant, stream 0 and a stream above the grant refused, closed with transfers ended and no transfer without a stream until the interface is selected again; the controller's flag readable before an open, the flag without a declaration giving no acknowledgment, a declaration on a flagged controller acknowledging every pipe, an acknowledged pipe held after a cancel until its reset, then running again with its streams open; and, for each operation the header gives work context only, a call in deferred context refused and counted, as are calls made with the core's lock held.
- **Compilers:** MSVC 6.0 (`cl`, `-W3`); Open Watcom 2.0 (`wcl386 -w3 -bt=nt`, the 64-bit host build). Both x86. Also built once by hand at the highest warning levels and strict ANSI: MSVC `-W4 -Za`, Open Watcom `-wx -za`.

## The host test

| Compiler | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 105 | 0 | 0 |
| Open Watcom 2 | 105 | 0 | 0 |

At the highest levels, after one cast was added to the fake (a `BOOLEAN` returned from a comparison, MSVC's C4244 at `-W4`): MSVC 6.0 0 warnings, Open Watcom 2 0 warnings, 105 checks and 0 failures each.

Single readings on the build host; the test is deterministic, with no timing and no device. The header is not built yet with a DDK's `ntddk.h` before it nor with WDK 7.1 for amd64 (roadmap question 17).

## Read again with the drain rule

The drain rule added to the header and the fake (record 0002, section 10): every pipe a drain affects refuses submissions, `RDCUCL_E_REFUSED` with no completion, while the drain runs, so a completion that submits again cannot keep it from returning. Branch `wt/contract` with class-drivers `dev` merged into it, the commit that adds this section; rdc-usb-core's `rdcutypes.h` at `ed6dc6d` (`scripts/core.commit`). The test gains `test_drain_resubmit`: a cancel, a pipe reset and a close whose completion resubmits itself, the two-transfer ping-pong under a cancel and under a close, and a device reset and a stream close whose completion submits to another affected pipe; each returns, each resubmit is refused with no completion, and the pipe kept by a cancel accepts again after it. A guard in the test, not in the fake, bounds the resubmissions, so the fake as it was would have failed these checks rather than hung.

| Compiler | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 123 | 0 | 0 |
| Open Watcom 2 | 123 | 0 | 0 |

Single readings on the build host, by `scripts/test-contract.ps1` and again as a step of `scripts/build.ps1`.

## Read again at draft 0.2

The header moved to draft 0.2 (record 0008, section 6; record 0012, sections 4.4 and 13; roadmap task 4.2, record 0012, section 14, step 3), and the fake lower edge and its test with it.

### What was run

- **This repository:** branch `wt/clle02-fl`: the header at commit `5f4d890` (draft 0.2), the fake, its test and the script at commit `f7d46f3` (`tests/host/rdcuclfl.c`, `rdcuclfl.h`, `rdcucltl.c`; `scripts/test-contract.ps1`). `tests/host/rdcuclth.c` and `rdcuclfh.c` build unchanged against the new header.
- **rdc-usb-core:** its `src/include/rdcutypes.h` as at commit `ff006f8` (`scripts/core.commit`), read in place from the sibling checkout, whose `rdcutypes.h` is the same file as at that commit; nothing else of it is read.
- **Compilers:** MSVC 6.0 (`cl -W3`) and Open Watcom 2 (`wcl386 -w3 -bt=nt`), both x86, by `scripts/test-contract.ps1`, with the image reuse of `scripts/testcache.ps1` as before. Also built once by hand at the highest levels and strict ANSI, MSVC `-W4 -Za` and Open Watcom `-wx -za`: no warning from either, 291 checks and 0 failures each.

### What the fake models, and what the checks cover

The fake's configuration gains a third interface (an interrupt IN endpoint at alternate 0) after the existing descriptors, so that every earlier endpoint offset stands; the interfaces given to the core are a set the test chooses, interfaces 0 and 1 by default. For each rule of draft 0.2 the test calls the operation in its allowed context and, where it has one, in a forbidden context or with the core's lock held, refused and counted:

- **The caps at the open** (`RDCUCL_PIPE_CAPS`): no caps, `Transfers` 0 or above what the fake can give, `MaxLength` 0 or above `RDCUCL_Q_MAX_TRANSFER`, `MaxPackets` on a bulk pipe or 0 on an isochronous one, each refused `RDCUCL_E_PARAM` with no pipe handed back; a submit beyond `Transfers` refused `RDCUCL_E_BUSY` with no completion, and accepted once one has completed; a `Length` above `MaxLength` and a `PacketCount` above `MaxPackets` refused `RDCUCL_E_PARAM`; at `Transfers` 1 a completion that submits again accepted (a transfer stops counting when its `Complete` starts); a transfer held at a cancel's gate counts.
- **`RDCUCL_E_NOBW` from the open:** an interrupt endpoint of the alternate an interface had at attach answers it, a bulk endpoint never does, and the same endpoint opens once the core has selected its interface.
- **`RDCUCL_Q_MAX_CONTROL`** answered in deferred context (2048, and a smaller limit the test sets; not supplied by a layer with none); a `wLength` above it and a timeout of 0 refused `RDCUCL_E_PARAM` with nothing sent (no SETUP recorded, no time taken); a `wLength` at the limit sent.
- **The completion's context:** every completion of the new checks runs in deferred context, outside the lock, never inside the submit nor inside `RdcuClXferCancel`.
- **Kept transfers:** a transfer the fake is told it cannot end never completes by itself; a close, a pipe cancel, a select, a device reset, a stream close and a cancel's work each complete it once with `RDCUCL_E_KEPT`, `Actual` 0, the others as cancelled, and each of those operations answers `RDCUCL_E_KEPT`; the pipe then refuses submissions `RDCUCL_E_REFUSED` with no completion, a later cancel answers `RDCUCL_E_KEPT`, a pipe reset answers it with nothing sent, the close answers it and makes the handle invalid all the same, and the endpoint opened afresh takes transfers; the select leaves the interface at its alternate with its pipes closed; the device reset leaves the port alone and tells the end entry `RDCUCL_E_KEPT`.
- **The interfaces as a set:** the default set; a set with a gap (0 and 2) and one whose lowest member is 1: `InterfaceMask`, `FirstInterface` and `InterfaceCount` as the header states them, `RdcuClDevInfo` in deferred context, a select and an open on an interface outside the set refused and leaving it alone, on a member accepted.
- **The device reset's three steps,** through reset entries the test gives the fake: each entry once and in its order; every pipe marked before the begin entry runs; in step 1 a submit refused `RDCUCL_E_REFUSED`, select, open, control, pipe reset and a nested reset `RDCUCL_E_BUSY`, the operations that only read passing, the function's own cancel and close passing and draining; in step 2 select, open, control, the streams query and the streams open passing, transfers refused, cancel, close, pipe reset and a nested reset `RDCUCL_E_BUSY`; in step 3 a nested reset `RDCUCL_E_BUSY` and, on `RDCUCL_OK`, transfers admitted; a restore that fails fails the reset and the end entry is told; a device that left at the port reset gives `RDCUCL_E_GONE` with no restore run.
- **`RdcuClXferCancel`:** the call completes nothing and is recorded, the work then ends the transfer once as cancelled; a cancel of a transfer never submitted, refused or already completed does nothing, and a second cancel of the same submission nothing more; a cancel with the lock held or outside deferred and work context refused and counted, nothing done; a cancel from a completion; a completion of a cancelled transfer that submits it again, held at the gate and run after; a submit after the request held at the gate, not queued, and a cancel of it taking it out, ended by the work; the gate opening in the order accepted; a target that completes with its own status before the work while its storage is submitted again to the same stream: held at the gate, not ended by the work, run after; the same storage submitted again to another stream: never ended by the cancel; without collateral only the transfer named ended; collateral (a test switch) ending the earlier transfers of the route and never a later one, nor, on streams, another stream's; a pipe not acknowledged running on after the work; an acknowledged pipe not held by the request itself, held after the work until its reset, which ends what was held, and running again after; and the pipe cancel, pipe reset, close, select, device reset and stream close each ending what a gate holds as cancelled and dropping the pipe's cancels.

### The host test

| Compiler | Test | Checks | Failures | Build warnings |
|---|---|---|---|---|
| MSVC 6.0 | `rdcucltl` | 291 | 0 | 0 |
| MSVC 6.0 | `rdcuclth` | 912 | 0 | 0 |
| Open Watcom 2 | `rdcucltl` | 291 | 0 | 0 |
| Open Watcom 2 | `rdcuclth` | 912 | 0 | 0 |

### The altered copies

`scripts/test-contract.ps1` now builds deliberately broken copies of `tests/host/rdcuclfl.c`, as `scripts/test-adapt.ps1` does for the adapter: in each the first occurrence of a fragment is replaced (a fragment not found fails the run), and the copy is built under `-Out` with `rdcucltl.c` in place of the real fake, required to build and to fail; `-NoMutants` skips them. There is one or more for each rule of draft 0.2; with each compiler each was caught by failed checks (exit 1 with the test's summary line), none by a fault:

| Mutant | The rule it breaks |
|---|---|
| `caps-transfers-0` | an open with `Transfers` 0 accepted |
| `caps-maxlength` | an open with `MaxLength` above `RDCUCL_Q_MAX_TRANSFER` accepted |
| `caps-maxpackets` | `MaxPackets` not checked against the endpoint's type |
| `caps-busy` | a submit beyond `Transfers` accepted |
| `caps-length` | a `Length` above `MaxLength` accepted |
| `caps-packets` | a `PacketCount` above `MaxPackets` accepted |
| `caps-count-late` | a transfer counted until its `Complete` returns |
| `nobw-open-never` | an open never answers `RDCUCL_E_NOBW` |
| `nobw-open-selected` | `RDCUCL_E_NOBW` from the open of an alternate the core selected |
| `control-max` | a `wLength` above `RDCUCL_Q_MAX_CONTROL` sent |
| `control-timeout-0` | a control timeout of 0 sent |
| `query-max-control` | `RDCUCL_Q_MAX_CONTROL` not answered |
| `kept-status` | a kept transfer completed as cancelled |
| `kept-close` | a close answers `RDCUCL_OK` with a transfer kept |
| `kept-cancel` | a pipe cancel answers `RDCUCL_OK` with a transfer kept |
| `kept-reset` | a pipe reset with a transfer kept clears the halt |
| `kept-refuse` | a pipe with a kept transfer takes transfers |
| `kept-select` | a select with a transfer kept changes the alternate and answers `RDCUCL_OK` |
| `kept-devreset` | a device reset with a transfer kept resets the port |
| `kept-streams-close` | a stream close answers `RDCUCL_OK` with a transfer kept |
| `ifset-mask` | `InterfaceMask` not filled |
| `ifset-first` | `FirstInterface` not the lowest member |
| `ifset-count-range` | `InterfaceCount` counted as a range from the first |
| `ifset-select` | a select of an interface outside the set accepted |
| `ifset-open` | an open on an interface outside the set accepted |
| `reset-unmarked` | the pipes not marked before the begin entry |
| `reset-begin-open` | step 1 lets every operation through |
| `reset-restore-closed` | step 2 refuses the restore's operations |
| `reset-restore-open` | step 2 lets cancel, close and pipe reset through |
| `reset-restore-streams` | the streams open refused in step 2 |
| `reset-restore-submit` | transfers admitted in step 2 |
| `reset-nested` | a nested reset answered `RDCUCL_OK` |
| `reset-restore-ignored` | a failed restore does not fail the reset |
| `reset-restore-after-failure` | the restore run after the port reset failed |
| `reset-end-result` | the end entry not told the result |
| `xc-context` | a cancel with the lock held carried out |
| `xc-not-deferred` | a cancel from a completion refused |
| `xc-inside` | the transfer completed inside the cancel |
| `xc-not-ours` | a cancel of a transfer not the layer below's recorded |
| `xc-no-gate` | a submit after the cancel queued on the route at once |
| `xc-by-storage` | the target set by storage, not by submission |
| `xc-collateral-stream` | a collateral end of another stream's transfer |
| `xc-collateral-later` | a collateral end of a transfer accepted after the one named |
| `xc-held-cancel` | a cancel of a transfer held at the gate ignored |
| `xc-acked-hold` | an acknowledged pipe not held after the cancel |
| `xc-gate-order` | the gate's transfers run in reverse order |
| `xc-gate-stays` | the gate's transfers never run |
| `xc-drain-gate` | a drain does not end what a gate holds |
| `xc-drain-record` | a drain does not drop the pipe's cancels |

49 of 49 caught with MSVC 6.0, 49 of 49 with Open Watcom 2.

Single readings on the build host; the test is deterministic, with no timing and no device. The fake runs on one thread and the cancel's work runs only when the test calls it, so these checks prove the rules' sequence, not the concurrency an adapter must also survive (record 0008, section 3.6, says the same of the drain). The adapter's rows for draft 0.2 are its own change.

## Read again after an independent review: the collateral model

Branch `wt/clle02`, the commit that adds this section; rdc-usb-core's `rdcutypes.h` at `ff006f8`. The review found the fake's collateral mode narrower than the header: `rdcuclle.h` lets a layer below end, as cancelled, every transfer accepted on the route before the cancel was asked, while the fake ended only those queued ahead of the one named, and the test required a transfer accepted before the call to survive. The fake now takes every transfer queued on the route at the call, ahead of the named one or behind it, and the tests (without streams and on a stream) check that a transfer submitted after the call, held at the gate, is never ended and runs after the work. The broken copy `xc-collateral-later` now ends what the gate held; a new one, `xc-collateral-ahead-only`, is the fake before the fix; `xc-collateral-stream` takes its new fragment.

| Compiler | `rdcucltl` checks | Failures | `rdcuclth` checks | Failures | Build warnings | Mutants caught |
|---|---|---|---|---|---|---|
| MSVC 6.0 | 293 | 0 | 912 | 0 | 0 | 50 of 50 |
| Open Watcom 2 | 293 | 0 | 912 | 0 | 0 | 50 of 50 |

Single readings on the build host, by `scripts/test-contract.ps1`.
