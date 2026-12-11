# The UAS core's transport engine, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0012, section 14, step 4, its first sub-step: the streamless transport of the UAS core's engine (`src/basic/uas/rdcuasxp.c`, `rdcuasif.h`), its suite on the fake UAS device, its deliberately broken copies, and the correspondence map's check. This first sub-step was read on the build host. See [the later WDM front-end readings](uas-front-end.md) for guest coverage.

## What was run

- **This repository:** branch `wt/next4`, the commit that adds this record: `src/basic/uas/rdcuasxp.c` and `rdcuasif.h`; `tests/host/rdcuastx.c`, `rdcuasfk.c` and `rdcuasfk.h`; `tests/host/rdcuclfl.c` and `rdcuclfl.h` with the configuration a test gives (`FakeLe.Config`); `scripts/arrival-uas/uas-engine-map.json`.
- **The source:** xHCI98 3.6.0.0, commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`, read in `candidate/xhci98/uas`; for `uas_arrival.py check`, a clone read with git.
- **rdc-usb-core:** `src/include/rdcutypes.h` and, for the arrival check only, its tools, from a checkout at its `dev`, commit `e243ef1`.
- **Compilers:** MSVC 6.0 (`-W3`) and Open Watcom 2 (`wcl386 -w3 -bt=nt`), both x86, by `scripts/test-uas.ps1` with the maintainers' change (applied), readings first taken from a copy of that script outside the repository, rooted at this tree; and gcc 15.2.0 (Ubuntu 15.2.0-16ubuntu1) on the build host's Linux subsystem, `-m32 -std=c89 -Wall -Wextra -Wno-unused-parameter`, x86. Each with the C library of the host test. The new files also compile with gcc's `-pedantic` and no warning (`rdcuasxp.c` with `-Wconversion` too).
- **Not in the first commit, applied since:** the entries of `scripts/test-uas.ps1` that build and run `rdcuastx` and its broken copies, and the engine map's check in `scripts/arrival-uas/uas_arrival.py`: build, test and check scripts are the maintainers' to change, so both were a change given to them, and both are now applied. The readings below were first taken from copies of the two scripts with that change, outside the repository, reading this tree (historical); in the class batch that merged them, `test-uas.ps1 -Rebuild` read `rdcuasti` 142, `rdcuastd` 173 and `rdcuastx` 532 checks, 0 failures with MSVC 6.0 and Open Watcom 2, and the 29 altered copies were all caught, and `uas_arrival.py check` and `self-test` read 0 failures with the engine map (192 functions placed).

## The suite

`tests/host/rdcuastx.c` on the fake UAS device `tests/host/rdcuasfk.c` (High Speed, interface 0 with a Bulk-Only alternate 0 and a UAS alternate 1, four endpoints with their Pipe Usage descriptors), over the fake lower edge bound to the fake host, the fake host's clock started 4,096 ms before it wraps, so the scenarios that pass more than that (the attach's bound, the timeouts) cross the wrap.

| Build | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 532 | 0 | 0 |
| Open Watcom 2 | 532 | 0 | 0 |
| gcc 15.2.0, `-m32` | 532 | 0 | 0 |
| the same with `-fsanitize=address,undefined` | 532 | 0 | 0 |

In the same run of the copy of `scripts/test-uas.ps1`, the pure part's `rdcuasti` (142 checks) and the decisions' `rdcuastd` (173 checks) passed with no warning on both compilers, and 29 of 29 broken copies of `rdcuasdc.c` were caught on each.

Single readings; the suite is deterministic, with virtual time and no device.

The scenarios (each the streamless transport): attach (the pipes and their stated transfers, two logical units from REPORT LUNS and INQUIRY, a unit with a peripheral qualifier other than 0 not made, REPORT LUNS refused twice and answered the third time, never answered and LUN 0 taken, the largest command the layer below's); attach refused (SuperSpeed, roadmap question 492; no UAS alternate; REPORT LUNS taken and never answered, the attach failing at its bound of 10 s, question 490; a pipe that cannot be opened), each leaving no pipe open, and the interface at alternate 0 where it is read (the first, third and fourth); a read, a write, a command with no data, a short read; five requests queued, one COMMAND IU posted at a time; CHECK CONDITION with sense, the sense cut to the host's room, no sense wanted, and CHECK CONDITION after READ READY with the data transfer cancelled, also on a lower edge that cancels collaterally; RESPONSE IUs (INVALID INFORMATION UNIT, INCORRECT LOGICAL UNIT NUMBER, OVERLAPPED TAG ATTEMPTED) and a READY of the wrong direction; a timeout answered by ABORT TASK, by LOGICAL UNIT RESET after a failed ABORT TASK, and by the device reset after an unanswered ABORT TASK (its tag and the command's held: the device reset of this sub-step, question 488); a timeout past the final IU with the data transfer's cancel never ended, held a tick and then given to the device reset, no ABORT TASK sent; a refused submit (`RDCUCL_E_REFUSED`, `RDCUCL_E_GONE`) and a stalled data transfer; the submit's refusals (question 491); an abort of a queued request, of one in flight and of one completed; a flush and a LOGICAL UNIT RESET request; detach with a command in flight and one queued, and with the data phase posted; a data transfer whose cancel ends `RDCUCL_E_KEPT` (the request answered `RDCUUAS_SRB_KEPT` with no bytes, its tag held, its pipe taking nothing again, the instance's memory not freed at detach; roadmap question 126); an ABORT TASK answered while its IU's transfer is still the layer below's, that transfer then ending `RDCUCL_E_KEPT` (the function's tag held though it was answered); a configuration with two UAS interfaces, the instance of each taking its own alternate and endpoints; a tick that comes 3 s late, which ages a command by 3 s, two runs within one second, which age it by one, a command started 900 ms after a run with the next run a second late, charged its own time and not the run's, and a final IU 900 ms after a run, its data held from the IU's own time.

Checked in every scenario: no request completed more than once, and none inside the `RdcuUasSubmit` that accepted it (each scenario checks that the requests it expects ended have ended once); no IU sent under a tag the fake device still held; at most one command live in the device at once; no operation of the lower edge in a context its comment does not allow or with the lock held, and no violation of the beside edge; after Detach every pipe closed and no memory left (in the two kept scenarios, the instance's alone).

## The broken copies

Each is `rdcuasxp.c` with one rule broken, built with the suite in its place: the engine mutants of the change to `scripts/test-uas.ps1`, run with MSVC 6.0 and Open Watcom 2, and the same twelve built with gcc. The failures were the same on all three:

| Mutant | The rule broken | Exit, failures |
|---|---|---|
| `quarantine-freed` | a quarantined command's tag given back at its finish | 1, 3 |
| `tmf-unanswered-freed` | an unanswered task management function's tag not held | 1, 3 |
| `answer-from-wait` | a function's answer not read from its slot | 1, 19 |
| `data-not-cancelled` | the data transfer left out after a SENSE that is not GOOD | 1, 12 |
| `refusal-ignored` | a refused submit not taken as its transfer's failed end | 1, 5 |
| `shared-not-reposted` | the shared status read not posted again while a command waits | 1, 203 |
| `timeout-ignored` | a command's timeout not aged by the tick | 1, 29 |
| `final-held-ignored` | a timeout past the final IU not held for its data | 1, 7 |
| `tmf-kept-freed` | a task management function's tag given back though its IU's transfer was kept | 1, 1 |
| `aged-by-run` | a command's timeout aged by the instance's time, not its own | 1, 1 |
| `final-age-by-count` | the final IU's age taken from the instance's count of runs | 1, 1 |
| `lun-reset-not-ending` | an answered LOGICAL UNIT RESET not ending the unit's commands | 1, 7 |

Twelve of twelve caught on each compiler, each a single reading.

## The fake lower edge

`tests/host/rdcuclfl.c` now answers the configuration a test gives in `FakeLe.Config` (its own `FakeLeConfig` after `FakeLeReset`, as before). `scripts/test-contract.ps1` as it stands, with MSVC 6.0 and Open Watcom 2: `rdcuclth` 953 checks, `rdcuclnt` 1,647, `rdcucltl` 318, `rdcuclct` 1,497, each 0 failures on both, and 192 of 192 broken copies caught on each. With gcc, `rdcucltl` passed 318 checks, `rdcuclnt` 1,647 and `rdcuclct` 1,497, each with 0 failures; `rdcuclth` was not built with gcc.

## The correspondence map

`uas_arrival.py check`, the copy with the change: the candidate, 12 files, 69,687 code tokens and 12,635 lines, 0 differences; the range map, 4 source files, 84 ranges, 15 edits, 0 failures, its seven destinations 0 differences each; the engine map, 192 functions placed: core 58, core pending a later sub-step 39 (streamed 6, device reset 11, power 18, settings 4; roadmap question 487), front end 77, replaced 18; 0 failures.

The map's parser finds 106 functions in `uas_xport.c`, 29 in `uas_fdo.c`, 28 in `uas_pdo.c`, 6 in `uas_streams.c`, 14 in `uas_entry.c` and 9 in `uas_mem.c`. Record 0012 ("How its counts were taken") has 27 and 5 for the second and fourth: its rule takes one type name before a function's name, which leaves out `uasTakeLimit` and `uasTakeDword` (`uas_fdo.c` 258 and 326, their headers carrying `NTAPI`), and `uas_streams.c` has six definitions by that rule too (lines 11, 22, 51, 78, 164 and 174).

`uas_arrival.py self-test`, the same copy: the engine map's own fifteen cases (a function not placed, placed twice, at another line, a prototype placed, a carrier missing, no engine file, a class the place does not take, a place that does not exist, a pending row and a pending row of no sub-step, the rows of each place lacking what they need), 0 failures; rdc-usb-core's `strip_compare.py` (96 checks), `apply_renames.py` (39 checks) and `ranges.py` self-tests and the range map's, 0 failures. `uas_arrival.py check` with the change applied reads the candidate, the range map and the engine map, 0 failures.

## The detach begun inside a wait

A later change, on branch `wt/uasfix`: the engine's two waits (`uasTmf`, a task management function's, and `uasInternalCommand`, an internal command's) now keep `RdcuClEventWait`'s answer. `RDCUCL_WAIT_CANCELLED` means the host has begun the detach and comes before a signal (`rdcuclsv.h`), so an answer that came in the same look is not taken. On it the waiter sets `Stopping` under the lock (admission closed), leaves the slot's transfers and tag to the cleanup it already had, and starts nothing more: `uasTmf` answers `UAS_RC_TMF_CANCELLED`, which `uasAbortTask` and `uasResetLun` do not escalate; `uasWork` ends its pass on `Stopping`, `uasPump` starts no command, and `uasPostData` and `uasPostStatus` post no transfer once `Stopping` is set, so a completion after the cancel submits nothing; `uasInternalCommand` answers `RDCUCL_E_CANCELLED`, which `uasReportLuns` and `uasInquiry` return at once and Attach returns after its stop. Record 0012, section 5, already says a cancelled wait ends the recovery pass and nothing more is sent; the change makes the engine do so.

This branch also carries the two script changes named under "Not in the first commit, applied since" above, applied as they stand on the class staging branch, and adds thirteen engine mutants to `scripts/test-uas.ps1`.

The new scenarios of `tests/host/rdcuastx.c` (`TestDetachInAttach`, `TestDetachInRecovery`) begin the detach from the fake host's wait hook, after the fake device's step of that look:

- REPORT LUNS's wait, the device silent: Attach answers `RDCUCL_E_CANCELLED` before its 10 s bound, no command taken, no pipe open, alternate 0.
- REPORT LUNS answered in the look the detach began: `RDCUCL_E_CANCELLED`, no INQUIRY sent.
- The first INQUIRY's wait, the device silent to it (the INQUIRY still live in the device when the detach began): `RDCUCL_E_CANCELLED` before the bound.
- The first INQUIRY answered in the look the detach began: `RDCUCL_E_CANCELLED`, no second INQUIRY.
- ABORT TASK's wait after a timeout, the function unanswered: the wait ends before its 3 s, no LOGICAL UNIT RESET, the instance not Dead, no command started, a later submit refused `RDCUCL_E_GONE`; Detach ends the command in flight and the queued one `NO_DEVICE`.
- ABORT TASK answered in the look the detach began: the command not ended by that answer, the function's tag given back (none quarantined, one tag in use), the queued request not started, a later submit refused; Detach ends both `NO_DEVICE`.
- A LOGICAL UNIT RESET asked of LUN 1, LUN 0's command answered during its wait and the next request held at the recovery's barrier, the function unanswered: no device reset, the reset request completed, and the pump starts nothing once the pass ends; Detach ends the held request `NO_DEVICE`.
- A read's COMMAND IU still unread by the device when a LOGICAL UNIT RESET's wait is cancelled at its first look, the device then reading it and sending READ READY: neither the data transfer nor the shared status read posted again, and Detach ends the read `NO_DEVICE` with no bytes.

The same suite run with the engine as it was before this change (`rdcuasxp.c` at `4127070`) failed 16 of its checks, all in these eight scenarios (gcc, single reading).

| Build | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 658 | 0 | 0 |
| Open Watcom 2 | 658 | 0 | 0 |
| gcc 15.2.0, `-m32` | 658 | 0 | 0 |
| the same with `-fsanitize=address,undefined` | 658 | 0 | 0 |

`rdcuasxp.c` and `rdcuastx.c` also compile with gcc's `-pedantic` and no warning (`rdcuasxp.c` with `-Wconversion` too). MSVC 6.0 and Open Watcom 2 by `scripts/test-uas.ps1 -Rebuild` on this branch, against rdc-usb-core's `src/include` at the commit `scripts/core.commit` names; gcc against the same headers.

The thirteen new engine mutants, each caught on all three compilers:

| Mutant | The rule broken |
|---|---|
| `icmd-cancel-answer-taken` | an internal command answered in the look its wait was cancelled taken |
| `icmd-cancel-as-timeout` | an internal command whose wait was cancelled answered as timed out |
| `luns-cancel-retried` | REPORT LUNS tried again after its wait was cancelled |
| `inquiry-cancel-retried` | INQUIRY tried again after its wait was cancelled |
| `tmf-cancel-ignored` | a task management function whose wait was cancelled taken as unanswered |
| `tmf-cancel-answer-taken` | a task management function answered in the look its wait was cancelled taken |
| `tmf-cancel-admits` | admission left open after a task management function wait was cancelled |
| `abort-cancel-escalates` | a cancelled ABORT TASK wait escalated to LOGICAL UNIT RESET |
| `lunreset-cancel-escalates` | a cancelled LOGICAL UNIT RESET wait escalated to the device reset |
| `work-past-cancel` | the recovery pass going on after a cancelled wait |
| `pump-past-cancel` | the pump starting a command after a cancelled wait |
| `post-data-past-cancel` | a data transfer posted by a completion after a cancelled wait |
| `post-status-past-cancel` | the shared status read posted again by a completion after a cancelled wait |

With the twelve above, 25 of 25 engine mutants caught on MSVC 6.0 and on Open Watcom 2, and the 29 broken copies of `rdcuasdc.c` caught on each; `rdcuasti` 142 checks and `rdcuastd` 173, 0 failures. Each a single reading.

The new scenarios change three of the earlier twelve mutants' failure counts in the table above, which are those of the suite before this change: on this branch `answer-from-wait` fails 20 checks, `shared-not-reposted` 244 and `timeout-ignored` 35, on MSVC 6.0 and Open Watcom 2; the other nine fail as the table says.

Not shown by a host case: the internal command's own closing of admission. Inside Attach no request of the host can arrive and Attach stops the engine itself, so nothing reads it there; it is kept so that the rule is the same at both waits.

`uas_arrival.py check` on this branch: the candidate 0 differences, the range map 0 failures, the engine map 192 functions placed, 0 failures (no function added to the engine). This reading was on the build host.

## The streamed transport and the contract recovery

Readings of record 0012, section 14, step 4, its second sub-step, on branch `wt/clsnext17`: the streamed transport of `src/basic/uas/rdcuasxp.c` at SuperSpeed and the stream recovery of a contract device, carried after xHCI98's `uasStreamsWanted` (`uas_fdo.c` 527), `uasStreamProofLocked`, `uasResetPipe` and `uasStreamRecover` (`uas_xport.c` 2214, 2263, 2281) and the streamed parts of the functions already carried (`uasActCancel`, `uasPostStatus`, `uasPostData`, `uasPump`, `uasStatusIu`, `uasXferDone`, `uasTmf`, `uasRecoveryNext`, `uasEndSlotLocked`, `UasEngineStart`, `uasFdoStart` 695-717). Host-only: no host builds the engine yet, so nothing of it is visible in a guest, and no guest was run; the readings with QEMU's `usb-uas` on `qemu-xhci` wait for the UAS harness (record 0012, section 14, step 5) or the front end (task 4.3): not read yet in a guest.

What changed for it beside the engine: `tests/host/rdcuclfl.c` completes the oldest transfer of one stream (`FakeLeQueuedOn`, `FakeLeCompleteStream`), checked in `rdcucltl.c`; the fake UAS device (`tests/host/rdcuasfk.c`) at SuperSpeed answers each IU on the status read of its tag's stream and moves each command's data on its stream, with no READY unless asked, taking every IU on the command pipe before answering any (so the commands are live together), and optionally moving the newest command's data first; a broken copy of the engine may loop, so each run is bounded twice: the fake host (`tests/host/rdcuclfh.c`) counts the calls of its services and, past `ClFhCallLimit`, ends the program itself (exit 3), the suite setting ten million where its unaltered run makes 24,005 calls (gcc, single reading); and `scripts/test-uas.ps1` stops a mutant's run after 60 s, as `scripts/test-serial.ps1` bounds its own, and fails by name a run it cannot stop.

The scenarios (each at SuperSpeed, with the fake lower edge's 31 streams and the companions' 32 unless said): attach, 31 streams granted on the status and data pipes and none on the command pipe, each pipe stated for 32 transfers, the transport reported streamed, no acknowledgment on a controller not flagged; four streams granted where the layer below has four; a controller that states the restriction, counted, and with the declaration every pipe acknowledged (a contract device); a contract device answering REPORT LUNS CHECK CONDITION once after its data transfer was posted, the stream recovery that cancel owes done inline before the next command of attach (no pass of Work runs inside Attach), the data-in pipe reset and the attach going on; an attach failing after the streams opened (REPORT LUNS never answered), the streams and pipes closed and the interface at alternate 0; refused with no streams and with one stream (`RDCUCL_E_NOT_SUPPLIED`, nothing open, no command sent). A read with its status read and data transfer on its tag's stream posted with the COMMAND IU, a write, a command with no data, a short read, a read whose device sends a READY all the same; a full queue of 31 requests, 30 commands in the device at once and the 31st held for a tag, answered newest first; four streams, three commands at once. Not a contract device: CHECK CONDITION after the data transfer was posted, its cancel ending the data stream alone while the other command completes, also on a lower edge that cancels collaterally; CHECK CONDITION before the data, a RESPONSE IU. A contract device: CHECK CONDITION with the data transfer cancelled, the next request held at the barrier, the proof waiting for the cancel, the data-in pipe reset and the request run after; another command still live, so the device reset (in this sub-step the instance ended, question 488); a cancel that never ends, the proof's budget of 5 s run out, then the device reset, the request completed only when its data transfer comes back; a gated pipe's reset failing (the device gone under it), the device reset; the cancelled data transfer kept, its tag held, the quarantine taking the device to the device reset before the stream recovery; a timeout answered by ABORT TASK, both gated pipes (status and data-in) reset in the same pass after the proof waited; ABORT TASK answered FAILED and LOGICAL UNIT RESET answered, the device reset on a contract device and the device left running on one that is not; the detach begun during the proof's wait, the pass ending with the recovery still owed and nothing reset.

Checked in every scenario as before (section "The suite"), but for one command at once, which is the streamless transport's rule only.

| Build | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 1,036 | 0 | 0 |
| Open Watcom 2 | 1,036 | 0 | 0 |
| gcc 15.2.0, `-m32` | 1,036 | 0 | 0 |
| the same with `-fsanitize=address,undefined` | 1,036 | 0 | 0 |

`rdcuasxp.c`, `rdcuastx.c`, `rdcuasfk.c` and `rdcuclfl.c` also compile with gcc's `-pedantic` and no warning (`rdcuasxp.c` with `-Wconversion` too). MSVC 6.0 and Open Watcom 2 by `scripts/test-uas.ps1 -Rebuild` on the build host, against rdc-usb-core's `src/include` at the commit `scripts/core.commit` names; gcc on the build host's Linux subsystem against rdc-usb-core's headers. Single readings.

The fourteen new engine mutants, each caught on MSVC 6.0 and Open Watcom 2 by `scripts/test-uas.ps1`, and with gcc by a runner outside the repository that reads the same table and builds each copy as the suite above (one run, 39 of 39 caught):

| Mutant | The rule broken |
|---|---|
| `stream-not-owed` | a stream transfer cancelled on a contract device owing nothing |
| `barrier-not-owed` | the pump not stopped while the stream recovery is owed |
| `proof-skipped` | the gated pipes reset with nothing proven idle |
| `gated-not-reset` | a gated pipe left held, the barrier dropped |
| `proof-cancels-unread` | the proof not waiting for the cancelled transfers |
| `status-not-on-stream` | a streamed status read posted on no stream |
| `data-not-with-command` | a streamed command's data transfer not posted with it |
| `stream-status-not-reposted` | a streamed status read not posted again after a READY |
| `tmf-failed-ignored` | a function answered but not a success taken as proof of an ended task |
| `streams-undeclared` | the streams opened without the declaration |
| `grant-ignored` | tags beyond the streams granted |
| `too-few-streams-taken` | a device with fewer than 2 streams attached |
| `attach-recovery-skipped` | a stream recovery owed inside Attach left to a pass of Work |
| `proof-sleep-cancel-ignored` | the proof polling on after its sleep was cancelled |

With the twenty-five before, 39 of 39 engine mutants caught on each compiler; `work-past-cancel` now loops (with the `Stopping` test gone, the recovery pass of the detach begun during the proof's wait does not end; inferred from where it stops) and is caught by the fake host's limit of calls, where before it failed checks. The 29 broken copies of `rdcuasdc.c` caught with MSVC 6.0 and Open Watcom 2; `rdcuasti` and `rdcuastd` 0 failures on both. The suite run with the engine before the inline recovery failed 4 checks, all in that attach scenario (gcc, single reading). Each a single reading.

The fake lower edge and the fake host: `scripts/test-contract.ps1 -Rebuild` with MSVC 6.0 and Open Watcom 2: `rdcuclth` 953 checks, `rdcuclnt` 1,647, `rdcucltl` 323, `rdcuclct` 1,497, each 0 failures and no build warning on both, and 192 of 192 broken copies caught on each. With gcc, `rdcucltl` 323 checks, 0 failures.

`uas_arrival.py check`: the candidate 0 differences, the range map 0 failures, the engine map 192 functions placed: core 62, core pending the device reset 13, power 18, settings 4, front end 77, replaced 18; 0 failures. The recovery phase (`uasRecoveryPhase`, 2362) and its command's storage (`uasIcmdTake`, 3163), which the map had in the streamed sub-step, are the device reset's (roadmap question 624): the phase runs only after the engine's own port reset.

Not shown by a host case: acknowledgments that disagree (some stream pipes acknowledged, not all), which the fake lower edge cannot give (it acknowledges every pipe of a set or none); the decision is `UasStreamsContract`'s, read by `rdcuastd` and its `contract-partial` mutant, and the engine's refusal on `UAS_SC_FAULT` is read by no scenario.

## The device reset

Readings of record 0012, section 14, step 4, its third sub-step, on branch `wt/clsnext20`: the device reset of section 4.7 in `src/basic/uas/rdcuasxp.c` and the close and opening of one logical unit of section 5, carried after xHCI98's `uasReleaseQuarantine`, `uasCycleOwed`, `uasResetDevice`, `uasGiveUp`, `uasSlotOfPdo`, `uasEndPdoSlots`, `uasCloseLun`, `uasRecoveryPhase`, `UasEngineOpenLun`, `UasEngineCloseLun` and `uasIcmdTake` (`uas_xport.c` 1745, 1774, 1818, 1894, 2030, 2045, 2085, 2362, 3055, 3074, 3163) and the parts of the functions already carried that these reach (`uasRequestDone`, `uasAdmit`, `uasPump`, `uasRecoveryNext`, `uasRecoveryWorker` as `uasWork`, `UasEngineReset` beside `RdcuUasResetDevice`, `UasInternalCommandEx` and `uasInternalCommandAs` as `uasInternalCommandAs`). Host-only: no host builds the engine yet, so nothing of it is visible in a guest, and no guest was run: not read yet in a guest.

What changed for it beside the engine: the fake lower edge (`tests/host/rdcuclfl.c`, `rdcuclfl.h`) answers a pipe reset and a cycle as a test sets them (`PipeResetStatus`, `CycleStatus`) and counts the cycles asked (`CyclesAsked`); the fake UAS device (`tests/host/rdcuasfk.c`, `rdcuasfk.h`) sees each port reset, which ends every task and every IU not yet delivered, answers each unit's first commands after one with UNIT ATTENTION as a test sets (`ResetAttention`), counts TEST UNIT READY, and ends the program itself (exit 3) past an hour of the core's waits in one scenario (`FK_LOOK_LIMIT`), so a broken copy of the engine that waits for ever in steps ends with no kill from outside, as the fake host's limit of calls ends one that loops calling.

The scenarios of the earlier sub-steps that ended the instance on a reset owed (question 488) now read the reset: on a contract device at SuperSpeed, another command still live so nothing proves its stream idle, that command ended `BUS_RESET`, the port reset, the pipes and the 31 streams restored with every pipe acknowledged again, the recovery phase (one TEST UNIT READY per unit answered UNIT ATTENTION, then one answered GOOD), the quarantine released, and the next read completed; the proof's budget run out, the command ended `BUS_RESET` once the reset's pipe cancel brought its data transfer back; ABORT TASK answered FAILED and LOGICAL UNIT RESET answered, the device reset and its phase; and, on the streamless transport, the RESPONSE IU, timeout, refused submit and late tick scenarios that owed it, each now ending the command `BUS_RESET` with the device running on after one port reset.

The new scenarios (`TestDevReset`, `TestCloseLun` in `tests/host/rdcuastx.c`, and the host's reset of the device in `TestResetFlush`):

- The restore failing: the layer below with fewer streams than the start's grant (the grant is exact, `rdcuclle.h`), or the restore's acknowledgment not the start's: what it opened closed, the instance Dead, the cycle asked, no TEST UNIT READY sent.
- The port reset failing with no cycle below (`RDCUCL_E_NOT_SUPPLIED`, the interim seam's answer): Dead, the cycle not asked again by the tick, a later submit refused `RDCUCL_E_GONE`; the cycle refused for want of resources (`RDCUCL_E_NOMEM`): asked again at each tick until it is taken, then not again; the port reset finding the device gone: no cycle.
- The recovery phase reading past four UNIT ATTENTIONs per unit and no more (eight TEST UNIT READY for two units), the fifth left for the host's next request; the phase with no answer within its 5 s: the reset failed, Dead, the cycle asked.
- A peer function's reset of the device, run as the adapter runs it inside `RdcuClDevReset`: this instance's begin entry ends its command `BUS_RESET` and cancels its pipes, its restore opens them again, and the queued request runs after the end, meeting the UNIT ATTENTION the reset left, not counted as this instance's reset; a peer's reset that fails: Dead, the cycle owed by the end entry and asked by the next pass.
- The give-up: a read answered CHECK CONDITION whose data transfer's cancel never ends, each time held a tick after its final IU and then given to the device reset; after three such resets with no data moved, the fourth asked gives the drive up: `NO_DEVICE`, Dead, no cycle, since every transfer came back.
- Inside Attach: the stream recovery done inline finds its gated pipe's reset failing, which owes the device reset; none is asked and the attach fails (question 644).
- The host's reset of the device (`RdcuUasResetDevice`, `SRB_FUNCTION_RESET_BUS`): held for the worker, the command in flight ended `BUS_RESET`, the port reset with no task management function sent, the request answered `SUCCESS`; asked of a unit not listed, refused `RDCUCL_E_PARAM`.
- The close of one logical unit (`RdcuUasCloseLun`): an abort held for the worker whose victim then completes on its own and whose storage the host reuses with another unit's number, the close of the victim's unit completing the abort once with the close's status (the abort's unit taken when it was held, not read from the victim; the suite failing 1 check with the engine before that change, gcc, single reading); nothing of the unit in flight, its queued request failed with the close's status, the unit admitting nothing until opened again (`RdcuUasOpenLun`, question 645), the other unit's command left alone; a command in flight, ABORT TASK answered inside the close, which returns with the command ended with the close's status and its tag back, no pass of Work run inside it, and the unit opened again running its next request; ABORT TASK refused, LOGICAL UNIT RESET answered ending the command `BUS_RESET` inside the close; the device gone, the command ended at once with its tag held and no function sent, the close returning only once its completion has run, 1.5 s later when the layer below's cancel brings it (question 646); streamed, commands of two units in flight, only the closed unit's aborted and ended.

Checked in every scenario as before (sections "The suite" and "The streamed transport and the contract recovery").

| Build | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 1,362 | 0 | 0 |
| Open Watcom 2 | 1,362 | 0 | 0 |
| gcc 15.2.0, `-m32` | 1,362 | 0 | 0 |
| the same with `-fsanitize=address,undefined` | 1,362 | 0 | 0 |

`rdcuasxp.c`, `rdcuastx.c`, `rdcuasfk.c`, `rdcuclfh.c` and `rdcuclfl.c` also compile with gcc's `-pedantic` and no warning (`rdcuasxp.c` with `-Wconversion` too). MSVC 6.0 and Open Watcom 2 by `scripts/test-uas.ps1 -Rebuild`, against rdc-usb-core's `src/include` at the commit `scripts/core.commit` names; gcc on the build host's Linux subsystem against rdc-usb-core's headers. In the same run, `rdcuasti` 142 checks and `rdcuastd` 173, 0 failures and no build warning on both compilers, and the 29 broken copies of `rdcuasdc.c` caught on each. Single readings.

The sixteen new engine mutants, each caught on MSVC 6.0 and Open Watcom 2 by `scripts/test-uas.ps1`, and with gcc by the runner outside the repository named above, with the same failures on all three:

| Mutant | The rule broken | Failures |
|---|---|---|
| `quarantine-not-released` | the quarantine kept after a successful port reset | a loop, ended by the fake host's limit of calls (exit 3) |
| `restore-ack-ignored` | a restore whose acknowledgment differs from the start's taken | 3 |
| `phase-skipped` | no recovery phase after the port reset of a contract device | 7 |
| `phase-failure-ignored` | a recovery phase with no device answer taken for a device back | 2 |
| `phase-attention-other` | a UNIT ATTENTION in the recovery phase not read past | 3 |
| `cycle-not-owed` | a failed port reset owing no cycle | 10 |
| `cycle-nomem-dropped` | a cycle refused for want of resources not owed again | 3 |
| `cycle-not-asked-by-tick` | a cycle owed not asked again by the tick | 3 |
| `peer-begin-ends-nothing` | a peer function's reset not ending the commands in its begin entry | 2 |
| `reset-in-attach` | a device reset asked inside Attach | 2 |
| `giveup-skipped` | no give-up before a device reset | 2 |
| `close-not-inline` | a closing unit's commands ended with no answer of the device's | 7 |
| `close-not-waiting` | the close returning before its unit's requests have completed | 4 |
| `closed-admits` | a closed unit admitting requests | 1 |
| `reset-request-as-lun` | a reset of the device asked by the host taken as a reset of its unit | 3 |
| `count-not-dropped` | a unit's request count not dropped at its completion | a wait for ever, ended by the fake device's limit of waits (exit 3) |

With the thirty-nine before, 55 of 55 engine mutants caught on each compiler and with gcc. Four of the earlier mutants' edits were rewritten to match the engine's new lines (`post-data-past-cancel`, `post-status-past-cancel`, `pump-past-cancel`, `barrier-not-owed`), each breaking the same rule. Each a single reading.

The fake lower edge and the fake host: `scripts/test-contract.ps1 -Rebuild` with MSVC 6.0 and Open Watcom 2: `rdcuclth` 953 checks, `rdcuclnt` 1,647, `rdcucltl` 323, `rdcuclct` 1,497, each 0 failures and no build warning on both, and 192 of 192 broken copies caught on each. With gcc, `rdcucltl` 323 checks, 0 failures.

`uas_arrival.py check`: the candidate 0 differences, the range map 0 failures, the engine map 192 functions placed: core 73, core pending power 18, settings 4, front end 77, left out 2, replaced 18; 0 failures. The two left out are `uasCloseDone` and `uasCloseNext` (`uas_xport.c` 2067, 2130): the close runs its recovery inline in its own entry (record 0012, section 5), so no closing unit waits for the worker or is signalled by it.

## The power entries, the hold and the turn

Readings of record 0012, section 14, step 4, its fourth sub-step, on branch `wt/uaspwr`: the class table's `Suspend` and `Resume` of record 0033 in `src/basic/uas/rdcuasxp.c`, carried after xHCI98's `UasEngineSleep`, `UasEngineWake`, `uasWakeWorker`, `uasMediumCheck`, `uasReadId`, `uasIdPage`, `uasIdCommand`, `uasLunsHold`, `uasQuiescentLocked`, `uasUnseal`, `uasDeadlineStart` and `uasDeadlineLeft` (`uas_xport.c` 3457-4088) less the bus's resume requests, which are the front end's; the hold of one logical unit's queue (`RdcuUasHoldLun`, `RdcuUasReleaseLun`, `RDCUUAS_RF_PAST_HOLD`; xHCI98's `LOCK_QUEUE` and `UNLOCK_QUEUE`, `uas_pdo.c` 618-629, read by `uasPump`, `uas_xport.c` 987-1003); and the instance's turn, new code, taken by `Work`, `Suspend`, `Resume` and `RdcuUasCloseLun` (`rdcuasif.h`, at `RdcuUasCloseLun`, "Which thread"). Roadmap questions 651 to 655. Host-only: no host builds the engine yet, so nothing of it is visible in a guest, and no guest was run: not read yet in a guest.

What changed for it beside the engine: the fake UAS device (`tests/host/rdcuasfk.c`, `rdcuasfk.h`) answers what the power entries read of each unit, with no step of a test's script: INQUIRY's vital product data pages 0x00, 0x80 (a serial naming the unit and `IdGen`, which a test changes for another medium or drive) and 0x83, READ CAPACITY (10), START STOP UNIT, and SYNCHRONIZE CACHE (10) as `SyncAct` sets (answered, CHECK CONDITION, or never); `NoVpd` refuses the pages; it counts `Syncs`, `CapReads` and `VpdReads`.

The new scenarios (`TestHold`, `TestSuspend`, `TestSuspendDrain`, `TestSealed`, `TestResumeFail`, `TestCloseRace` in `tests/host/rdcuastx.c`):

- The hold: a held unit's requests wait while another unit's and one flagged `RDCUUAS_RF_PAST_HOLD` run, and the release starts what waited, after the one past it; a second hold is the same hold and one release lifts it; a request accepted before the hold and not yet started stops at the pump while the one in flight runs on; a held request flushed, aborted, and closed with its unit, the close lifting the hold; a unit not listed refused; held at the detach, failed `NO_DEVICE`; and streamed, several commands in flight (question 651).
- `Suspend` idle: `QUIET` and `KEEP`, each unit read and flushed, a request during the hold waiting until `SAME` releases it with no read; a command in flight drained first, then `KEPT` reading every unit again and, the same, releasing; a stacked `Suspend` reading no identity and keeping nothing, flushing again, `KEPT` checking against the first's records; flushes refused with CHECK CONDITION counted and still kept; a unit with no serial and no identification page, `QUIET` and not `KEEP`; a closed unit neither read nor flushed; streamed, the same answers.
- The drain: a command that times out during it, its recovery (ABORT TASK) run inside `Suspend`, then `QUIET` and `KEEP` (question 652); a command that does not end within the 30 s, 0 and nothing flushed, the hold standing until `Resume`; a flush never answered, abandoned at its bound, 0, the tick's recovery ending it after the release; a command that times out 28 s into the drain, its ABORT TASK never answered: that function runs to its own bound, the device reset it owes is not begun inside `Suspend`, which answers 0 within 34 s, and `Work` does the reset after the release; streamed, on a contract device, a command timing out 28 s into the drain, its ABORT TASK answered, owing the stream recovery, whose proof waits for cancels the layer below never ends: no poll past the 30 s and no reset inside `Suspend`, which answers 0 with the recovery still owed, and `Work` ends it after the release; the same with the cancels ended, the first gated pipe's reset taking 3 s and failing past the 30 s: no device reset inside `Suspend`, the failed pipe and those after it left gated and owed, and `Work` resetting them after the release before the barrier drops; the detach begun during the drain, 0 and admission closed.
- The seal: while it stands nothing reaches the device, a reset of the unit asked meanwhile waiting (a pass of `Work` doing nothing) and running after `SAME`; a second `Suspend` lifting the first's seal, what waited running before its own drain ends; a peer function's reset of the device after `QUIET`, its restore refused (the alternate left at 0), the instance ended and the cycle asked only after `Resume`, which answers `RDCUCL_E_GONE`; a `Suspend` between a peer's reset's begin entry and its end, every unit closed so nothing is read or flushed, answering 0 (question 653).
- A failed resume: `KEPT` with units that are not the ones recorded, the instance ended, the held request `NO_DEVICE`, the cycle asked; not running, `Suspend` answering 0 and holding nothing; `LOST` with a reset held meanwhile, failed `NO_DEVICE` by a pass; any other hint taken as `LOST`, a command still in flight (`Suspend` having answered 0) ended `NO_DEVICE` with its tag held (question 654); `Detach` after `Suspend` with no `Resume`.
- The turn (question 655): the fake host's executor runs `Work` on its stack, parking at every wait, and the test's own stack stands for a thread of the host's own calling `RdcuUasCloseLun` in work context outside every entry. `Work` parked in its ABORT TASK of unit 1's timed-out command when the close of unit 1 comes: the close waits for the pass, which ends the command `TIMEOUT`, and then finds nothing of its unit in flight and sends no function of its own. The close first, in its ABORT TASK of unit 0's command, when the executor runs `Work` for a reset of unit 1 held meanwhile: `Work` waits for the close's turn, and the reset goes once the close has ended its commands. The detach begun while the close waits for the turn a parked pass of `Work` holds: the close returns while `Work` is still parked, no LOGICAL UNIT RESET sent, and the host enters `Detach` only once both have returned.

Checked in every scenario as before (sections "The suite" and "The streamed transport and the contract recovery").

| Build | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 1,782 | 0 | 0 |
| Open Watcom 2 | 1,782 | 0 | 0 |
| gcc 15.2.0, `-m32` | 1,782 | 0 | 0 |
| the same with `-fsanitize=address,undefined` | 1,782 | 0 | 0 |

`rdcuasxp.c` (with `-Wconversion`), `rdcuastx.c` and `rdcuasfk.c` also compile with gcc's `-pedantic` and no warning. gcc on the build host's Linux subsystem against a copy of rdc-usb-core's `src/include` equal, line endings aside, to the commit `scripts/core.commit` names. MSVC 6.0 and Open Watcom 2 by `scripts/test-uas.ps1 -Rebuild` at `e91976e`, against rdc-usb-core's `src/include` at the same commit, the run ending with exit 0: in the same run `rdcuasti` 142 checks and `rdcuastd` 173, 0 failures and no build warning on both compilers, 82 of 82 engine mutants and 29 of 29 decision mutants caught on each (a run before it stopped one MSVC 6.0 build of `count-not-dropped` at C1083, the compiler's own temporary file not opened; that run is not counted). Single readings.

The twenty-seven new engine mutants, each caught on MSVC 6.0 and Open Watcom 2 by `scripts/test-uas.ps1`, and with gcc by the runner outside the repository named above, with the same failures on all three (each a single reading):

| Mutant | The rule broken | Failures |
|---|---|---|
| `hold-ignored` | a held unit's request started | 11 |
| `past-hold-held` | a request past the hold held with the rest | 5 |
| `head-only` | the pump taking only the head of the queue, so a held request blocks the rest | 6 |
| `release-not-pumped` | a release that starts nothing | 5 |
| `close-keeps-hold` | a unit's hold left standing after its close | 1 |
| `sleep-hold-ignored` | a host's request started during a Suspend's hold | 2 |
| `seal-not-set` | QUIET answered with no seal | 8 |
| `work-past-seal` | a pass of Work run while the seal stands | 1 |
| `drain-no-recovery` | a recovery owed during the drain not run inside Suspend | 20 |
| `quiet-unproven` | QUIET answered with the drain not ended | 12 |
| `keep-when-stacked` | KEEP answered by a stacked Suspend | 2 |
| `id-read-when-stacked` | a stacked Suspend reading the identities again | 2 |
| `keep-unmatchable` | KEEP answered for a unit whose identity no check could pass | 1 |
| `refusal-as-failure` | a flush refused with CHECK CONDITION taken as a failed one | 2 |
| `kept-not-checked` | KEPT released with no identity read | 10 |
| `lost-released` | LOST, or an unknown hint, released as SAME | 5 |
| `lost-commands-left` | commands in flight left running when Resume ends the instance | 2 |
| `lost-no-cycle` | no cycle owed when Resume ends the instance | 1 |
| `close-no-turn` | the close of a unit reaching the device beside a pass of Work | 11 |
| `work-no-turn` | a pass of Work run beside the close of a unit | 11 |
| `turn-kept` | the turn not given back by Work | a wait for ever, ended by the fake device's limit of waits (exit 3) |
| `drain-recovery-unbounded` | a recovery action begun inside Suspend after its 30 s have run out | a loop, ended by the fake host's limit of calls (exit 3) |
| `escalation-unbounded` | an escalation begun inside Suspend after its 30 s have run out | 9 |
| `proof-past-reset` | QUIET proven while a reset of the device runs | 4 |
| `restore-past-seal` | a peer function's reset restored while the seal stands | 5 |
| `stream-proof-unbounded` | the stream recovery's proof polled inside Suspend after its 30 s have run out | 1 |
| `failed-reset-ungated` | a gated pipe whose reset failed no longer gated | 1 |

With the fifty-five before, 82 of 82 engine mutants caught on each compiler and with gcc. The edit of `close-not-inline` was rewritten to match the close's new line, which now asks for the turn (12 failures), and those of `abort-cancel-escalates` and `lunreset-cancel-escalates` to match the escalations' new condition, which also stops at the end of a Suspend's 30 s (3 failures each), each breaking the same rule.

`uas_arrival.py check`: the candidate 0 differences, the range map 0 failures, the engine map 192 functions placed: core 86, core pending settings 4, front end 77, left out 5, replaced 20; 0 failures; `uas_arrival.py self-test` 0 failures (rdc-usb-core's tools from its checkout at `fbc9177`). The three newly left out are `uasPowerLock`, `uasPowerUnlock` and `uasLunsRelease` (`uas_xport.c` 3457, 3462, 3564): the power entries run one at a time on the instance's executor, and no close of a unit runs beside them, each taking the turn, so neither the lock nor the units' references are needed. The two newly replaced are `UasEngineHold` and `UasEngineRelease` (3899, 3915), by the class table's entries, which the host enters one at a time and never once the detach has begun.

## A drive's own settings

Readings of record 0012, section 14, step 4, its fifth sub-step, on branch `wt/uasset`: a drive's own settings (record 0012, section 2, class D; the engine's half of task 4.5) in `src/basic/uas/rdcuasxp.c`, carried after xHCI98's `uasReadNoAta` (`uas_fdo.c` 377-404), `uasNoAta`, `uasAtaReplay`, `uasSrbNoAta` and their filter in `uasPdoScsiInside` (`uas_pdo.c` 471-530, 588-597), the refusal read in `uasStatusIu` (`uas_xport.c` 1110-1116), the faster reset's cancel wait in `uasTick` (1469-1488), its arming in `uasAbortTask` (1986-1992), `uasFastDue` (2010-2027) and its use in the worker (2562-2566), and its clearing after a port reset (1858): the class table's settings `RdcUsbUasNoAtaPassThrough` and `RdcUsbUasFastReset` read by `RdcuClConfigGet` inside `Attach`; an ATA PASS-THROUGH answered with no device contact by a pass of `Work` (`uasLocalDone`, new code); the refusals given upward in `RdcuUasStats`. Roadmap questions 749 to 755. Host-only: no host builds the engine yet, so nothing of it is visible in a guest, and no guest was run: not read yet in a guest.

What changed for it beside the engine: the fake UAS device (`tests/host/rdcuasfk.c`, `rdcuasfk.h`) answers `FK_ACT_BAD_OPCODE`, CHECK CONDITION with fixed sense ILLEGAL REQUEST, INVALID COMMAND OPERATION CODE (5/20/00), before any READY; `FkReset` gives the fake host the core's table of settings (`RdcuUasClass.Settings`), so a test sets a value by `ClFhConfigStore` before `Attach`.

The new scenarios (`TestSettings`, `TestAtaReplay`, `TestFastReset`, `TestFastCancel` in `tests/host/rdcuastx.c`):

- The settings: the class table names `RdcUsbUasNoAtaPassThrough` and `RdcUsbUasFastReset`, each default 0, least 0, most 1; at their defaults an ATA PASS-THROUGH goes to the drive; a stored value outside 0 to 1 reads as 0 (question 749).
- `RdcUsbUasNoAtaPassThrough` 1: ATA PASS-THROUGH (16) and (12) accepted, not completed inside the submit, completed by the next pass of `Work` with no command sent: CHECK CONDITION, ILLEGAL REQUEST, INVALID FIELD IN CDB, 18 bytes of sense, nothing moved; with `RDCUUAS_RF_NO_SENSE`, `ERROR` and no sense; with a room of 4 bytes, 4; a READ (10) still sent; the same with the unit held and while a `Suspend`'s seal stands; streamed, the same answer beside a command in flight (question 750). Such a request not yet completed: a flush leaves it, an abort of it answers `ABORT_FAILED`, the close of its unit fails it `NO_DEVICE` once while another unit's is answered by `Work`, and the detach fails it `NO_DEVICE` (question 751).
- The replay: the drive answers ATA PASS-THROUGH (16) INVALID COMMAND OPERATION CODE; the request gets that answer, the refusal is recorded for its unit, and the next (16) on that unit is answered the same with no command sent, while (12) on it and (16) on the other unit still go to the drive; a refusal of (12) read from the IU though the request asked for no sense; the same refusal of a command that is not ATA PASS-THROUGH, and another refusal of one, record nothing; the record kept across the close of its unit, forgotten when it is opened again, the (16) then going to the drive; a new `Attach` with none (question 752).
- The faster reset: at the default a second timeout after an answered ABORT TASK sends another ABORT TASK; with `RdcUsbUasFastReset` 1 the answered ABORT TASK arms it, the next timeout with no command ended GOOD since goes to the device reset with no ABORT TASK (`BUS_RESET`, one port reset), the reset disarms it and the timeout after sends ABORT TASK again; a command ended GOOD in between sends the next timeout to ABORT TASK; streamed, a command started before the answered abort gets its own ABORT TASK; a peer function's reset of the device disarms it (question 754).
- The cancel wait: a command whose final IU is in and whose data transfer's cancel the layer below never ends: with `RdcUsbUasFastReset` 1 the device reset at 5 s, no ABORT TASK and no timeout counted, and the next command answered; at the default nothing by then, the command answered once the cancel ends; one run of the tick 5 s after the final IU is enough; the wait counted from the final IU, not from the command's start: the IU coming 4.9 s into the command, just before a run of the tick 5 s late, that run resets nothing and the device reset comes 5 s after the IU; a 3 s timeout not aged meanwhile (the device reset at 5 s, not at 3); each command counts its own wait, the third command, on the first's tag after a wait of 3 s, reset only at its own fifth second (question 753).

Checked in every scenario as before (sections "The suite" and "The streamed transport and the contract recovery").

| Build | Checks | Failures | Build warnings |
|---|---|---|---|
| gcc 15.2.0, `-m32` | 2,122 | 0 | 0 |
| the same with `-fsanitize=address,undefined` | 2,122 | 0 | 0 |
| MSVC 6.0 | not run | | |
| Open Watcom 2 | not run | | |

The same suite against the engine as the fourth sub-step left it (`4fc8e21`'s `rdcuasxp.c` with this branch's headers and tests): 2,118 checks, 41 failures, every one in the four new scenarios (single reading). `rdcuasxp.c`, `rdcuastx.c` and `rdcuasfk.c` also compile with gcc's `-pedantic -Wconversion` and no warning. gcc on the build host's Linux subsystem against a copy of rdc-usb-core's `src/include` whose `rdcutypes.h` is equal, line endings aside, to the one of the commit `scripts/core.commit` names. MSVC 6.0 and Open Watcom 2 were not run for this sub-step: `scripts/test-uas.ps1` finds its compilers only by the environment (`RDCU_MSVC6`, `WATCOM`), and the class batch builds and runs it once for the branches it merges. With gcc, `rdcuasti` 142 checks and `rdcuastd` 173, 0 failures, and 29 of 29 decision mutants caught by `rdcuastd`, each a single reading.

The twenty new engine mutants, each caught with gcc by a runner outside the repository that applies `scripts/test-uas.ps1`'s edits as that script does (each a single reading):

| Mutant | The rule broken | Failures |
|---|---|---|
| `settings-not-read` | a drive's settings not read at Attach | 31 |
| `settings-no-table` | no settings in the class table | 32 (2,118 checks) |
| `noata-ignored` | ATA PASS-THROUGH sent to a drive set to have it answered | 15 |
| `local-in-submit` | a request answered with no device contact completed inside the submit | 10 |
| `local-no-wake` | no pass of Work asked for a request answered with no device contact | 9 |
| `local-sense-unasked` | sense given to a request that asked for none | 1 |
| `replay-ignored` | a drive's own refusal of ATA PASS-THROUGH not replayed | 4 |
| `replay-as-noata` | a replayed refusal answered as the setting's | 2 |
| `refusal-not-recorded` | a drive's refusal of ATA PASS-THROUGH not recorded | 9 |
| `refusal-other-unit` | a drive's refusal recorded for another unit | 7 |
| `refusal-kept-at-open` | a unit's recorded refusals kept when it is opened again | 3 |
| `local-left-at-close` | a request answered with no device contact left by the close of its unit | a wait for ever, ended by the fake device's limit of waits (exit 3) |
| `local-left-at-detach` | a request answered with no device contact left by the detach | 1 |
| `fast-not-armed` | an answered ABORT TASK not arming the faster reset | 8 |
| `fast-due-ignored` | a timeout the faster reset takes sent to ABORT TASK | 4 |
| `fast-kept-after-reset` | the faster reset left armed after a reset of the device | 2 |
| `fast-progress-ignored` | a command ended GOOD not taken as progress | 3 |
| `fast-cancel-ignored` | the final IU's wait for its data cancel not counted | 6 |
| `fast-cancel-from-aging` | the final IU's wait counted from the command's aging mark, not from the IU | 6 |
| `fast-cancel-ages-timeout` | a command's timeout aged while its final IU waits for its data cancel | 1 |

With the eighty-two before, 102 of 102 engine mutants caught with gcc; no earlier mutant's edit changed. Not run with MSVC 6.0 or Open Watcom 2 (above).

`uas_arrival.py check`: the candidate 0 differences, the range map 0 failures, the engine map 192 functions placed: core 91, front end 76, left out 5, replaced 20, nothing pending; 0 failures; `uas_arrival.py self-test` 0 failures (rdc-usb-core's tools from its checkout at `29ccb07`). The four rows pending the settings now carried by `uasFastDue`, `uasNoAta`, `uasAtaReplay` and `uasSrbNoAta`; `uasReadNoAta` (`uas_fdo.c` 377) moved from the front end to the core, class D, carried by the function of its name, its registry read the WDM host's (question 749).

## The failure ring and the telemetry's counts (record 0037, sections 17.3 and 17.4)

Readings on branch `wt/uaspt`: the engine notes each command that did not end GOOD at xHCI98's points (`uasFailNoteLocked`'s callers, `uas_xport.c` 780-789, 1481-1483, 1505-1510, 1931-1934, 1942-1943, 2019-2023; `UasEngineNoteLocal` and `UasEngineNoteReplay`, 681-720) into a ring of the last eight (`uasFailNote`, `uasFailNoteLocal`, `RdcuUasFailures`), the origin from `Core[1]` and `RDCUUAS_RF_PROGRAM`, and counts each command at its start (`uasTeleCount`, 911-925) into `RdcuUasStats`; `UasTeleBucket`, `UasTeleDepthBucket`, `UasTeleAdd64` and `UasFailPack` arrived into `rdcuasdc.c` and `rdcuasdc.h` by the range map, with `test_tele` into `tests/host/rdcuastd.c`.

What the suite reads (`tests/host/rdcuastx.c`): in `TestCheckCondition` each CHECK CONDITION noted as event 1 with its origin, operation code, tag, statuses, the sense as the request received it (18 bytes, 8 where the room was 8, none with `RDCUUAS_RF_NO_SENSE`), its length, its final state and transfers; in `TestResponse` three RESPONSE IU refusals as event 4, `INVALID_LUN` with no sense; in `TestTimeout` the timeout noted as event 2 in its third second, the command still active with nothing of its own in flight (streamless: the status read is shared, the data waits for READ READY), then its end as event 3 `TIMEOUT` on the same tag; in `TestKept` a KEPT answer as event 3 with status 38h; in the give-up scenario the give-up as event 10, a final timeout as event 8, the count past eight and the newest entry `NO_DEVICE`; in `TestSettings` four answers with no device contact as event 5, each with the answer's whole sense (18 bytes) whatever the request had room for, no slot and no timeout; in `TestAtaReplay` the drive's own refusal as event 1; in `TestFastReset` the second timeout, then the faster reset (event 7), then its end `BUS_RESET`; in `TestFastCancel` the cancel wait's faster reset as event 7 with its final IU in and a cancel outstanding, none at the default. The new `TestFailRing`: GOOD reads and a GOOD command not noted, the counts at each start read against those of `Attach`'s own commands (two data commands more, their sum, the longest 2,048 bytes, both in the first length bucket, three in the first depth bucket); ten CHECK CONDITIONs, the first two a program's, the ring holding the last eight with the count ten and the newest at entry 1; REPORT LUNS refused once inside `Attach` noted with the engine's own origin; a program's request with its origin; a new `Attach` with an empty ring and counts afresh.

| Build | Checks | Failures | Build warnings |
|---|---|---|---|
| gcc 15.2.0, `-m32 -std=c89 -pedantic` | 2,230 | 0 | 0 |
| MSVC 6.0 (`scripts/test-uas.ps1 -Rebuild`) | 2,230 | 0 | 0 |
| Open Watcom 2 (the same run) | 2,230 | 0 | 0 |

`rdcuastd` 183 checks (`test_tele`'s ten among them), 0 failures, with gcc, MSVC 6.0 and Open Watcom 2; `rdcuasti` 142 and `rdcuastw` 327, 0 failures, no build warning; 29 of 29 altered copies of the decisions caught on each compiler (the same run; single reading).

Sixteen new engine mutants in `scripts/test-uas.ps1`, each caught with gcc by a runner outside the repository that applies the script's edits as it does (single readings), and by the script's own run (below):

| Mutant | The rule broken | Failures (gcc) |
|---|---|---|
| `fail-good-noted` | a command that ended GOOD noted | 25 |
| `fail-kept-other` | a KEPT answer noted as another status | 1 |
| `fail-sense-dropped` | the sense a request received not noted | 2 |
| `fail-timeout-unnoted` | a timeout not noted as it runs out | 5 |
| `fail-cancelwait-unnoted` | the faster reset at the data cancel's wait not noted | 2 |
| `fail-fastdue-unnoted` | the faster reset at the recovery not noted | 2 |
| `fail-final-unnoted` | a final timeout's reset not noted | 1 |
| `fail-giveup-unnoted` | the give-up not noted | 1 |
| `fail-local-unnoted` | an answer with no device contact not noted | 2 |
| `fail-local-room` | that answer noted with the request's room for sense | 1 |
| `fail-ring-short` | the ring holding seven entries | 3 |
| `fail-origin-program` | a program's request noted as a class driver's | 1 |
| `fail-origin-internal` | the engine's own command noted as a class driver's | 1 |
| `fail-timeout-field` | a command's timeout not noted | 3 |
| `tele-uncounted` | a started command not counted | 4 |
| `tele-data-all` | a command with no data phase counted as a data command | 2 |

A first form of `fail-sense-dropped` (sense noted whatever `AUTOSENSE_VALID` says) was not caught: the request's `SenseLength` is 0 whenever that bit is clear, so the copy was equivalent, and it was replaced. `scripts/test-uas.ps1`: 118 of 118 engine mutants caught with MSVC 6.0 and 118 of 118 with Open Watcom 2 (single reading).

`uas_arrival.py check`: the candidate 0 differences, 88 ranges and 64 edits 0 failures, every destination 0 differences, the engine map 192 functions placed: core 97, front end 70, left out 5, replaced 20; 0 failures. The five rows of the failure ring and `uasTeleCount` moved from the front end to the core, class E (question 1092). Host-only. The [release 1 test gaps](untested-release-1.md) list the unread guest snapshot case.

## Surprise removal during I/O

At c3b70132, a lower-edge transfer refusal or completion reporting
`RDCUCL_E_GONE` asks for recovery. The recovery pass ends active commands
and drains the queues with `NO_DEVICE` before Detach (record 0012). The
initial `scripts/test-uas.ps1` run had 2,369 engine checks per compiler
and caught 122 engine and 29 decision altered copies per compiler. MSVC
6.0 and Open Watcom 2 each reported zero failures and build warnings.

The follow-up host run with `scripts/test-uas.ps1 -Rebuild` had 2,414 engine
checks, 142 IU checks, 406 WDM helper checks and 183 decision checks on
each compiler, with zero failures and build warnings. Each compiler
caught all 126 engine and all 29 decision altered copies.

- A refused submit and removal reported by the shared status read both
  end commands before Detach, with zero task management functions and
  port resets. After the shared status read reports removal, the write
  stays pending while its data transfer remains under cancel and ends
  only after that transfer returns.
- In `TestGoneDuringCancel`, a data transfer already under cancel
  reports removal while its COMMAND IU transfer is still outstanding
  and another request is queued on the other LUN. The queue drains while
  the cancel work is held. The active request ends after the COMMAND IU
  transfer returns. Both requests complete once with `NO_DEVICE` before
  Detach.
- In `TestGoneWhileSealed`, both LUNs have a queued request after Suspend
  returns QUIET and KEEP. A quiet seal leaves no transfers in flight,
  so the host test injects a status submit through the engine's action
  runner. The fake lower edge refuses it with `RDCUCL_E_GONE`. Both
  requests complete once with `NO_DEVICE` before Detach while the seal
  still stands. The test has no active slot to supply a recovery wake.

Each new altered copy was also read with the corresponding line
temporarily reverted in the worktree. The refusal's missing wake and
the seal blocking the wake each left both sealed requests pending
(two failures each per compiler). The missing completion wake left the
other LUN's request and the active command pending (three each).
Removing the abort call left active transfers and commands outstanding
(six each).

Single QEMU removal reruns at c3b70132 used a High Speed, streamless
two-LUN `usb-uas` on EHCI. Windows 2000 SP4 used TCG and Windows XP
used WHPX. Both LUNs started and received commands, the drive writes
and readback checks passed, and the host sent `device_del` during a
write loop. Both guests reported the drives gone, showed no started UAS
device or LUN in the post-cut tree, and reached `E0 END`. Each rig exited
1 on its image-unloaded row alone. The Windows 2000 image lacked
`sc.exe`, so service state was unread. XP reported the service
`RUNNING`, consistent with the session-long image hold in record 0031,
section 14 (question 977). See the
[surprise-removal issue](../issues/uas-surprise-removal.md).

A separate Windows Me QEMU xHCI mixed-I/O rerun at the same commit,
with both UAS LUNs and a BOT disk, reached `E0 END` and passed the UAS
`RAND2.BIN` host readback. The BOT `RAND3.BIN` host readback failed.
Both BOT images, before and after the UAS change, had the 1 MiB file's
payload in contiguous clusters and a zero next-cluster entry for its
starting cluster in both FAT copies. The cause of the missing BOT
metadata is open. The mixed-I/O leg did not remove the device.

### Instrumented NT joins (record 0102)

**PASS.** Windows XP SP3 and Windows 2000 SP4 QEMU EHCI emulator readings
with test-only `RDCUAS.SYS` showed the exit-event return followed by the
thread-object return at `FdThreadEnd` and `WhJoin`. The image stayed loaded
after surprise removal. The judges marked `queued`, `content` and
`abort-task` as `not_read`. See the [NT join record](join-platform.md#instrumented-nt-joins-record-0102).

A separate Windows 95 OSR2 QEMU xHCI emulator reading passed the
storage front end's power-worker join after removal of the StoreJet UAS
model. See the [storage power-worker record](join-platform.md#storage-power-worker-emulator-reading).

## Standby identity (record 0078)

On the build host, the new fake-device power tests in `test-uas.ps1`
failed against the unchanged core under MSVC 6.0 and Open Watcom 2,
with zero build warnings. The old core refused a removable LUN with a
medium at suspend and did not reject changed LBA 0 data on a fixed LUN.

With the change, the streamless and streamed cases read each open LUN's
identity after its cache flush and let held I/O complete on an unchanged
medium. The cases exercised VPD 80h, 83h and USB serial precedence, blank
and failed VPD, the control-transfer size limit, empty readers, capacity
and block-length changes, changed LBA 0 in one of two open LUNs, and
complete, short, oversized and timed-out block reads. Matching blocks
include 512 and 4096 bytes. A reported medium change (28h), including one
consumed by a first or stacked flush, prevents retention. A reset
attention (29h) was retried. Failed wake checks ended the held request
once with NO_DEVICE and asked for a cycle. SAME released the hold
without an identity read.

The strong-identity cases ran on both streamless and streamed transports.
A fixed LUN returned NOT READY 04h/01h at wake, accepted START UNIT and
passed verification after the 500 ms poll interval. A stopped LUN
returning 04h/02h at capture received no START UNIT. The cases also
accepted page 80h with a nonzero reserved byte 2 and page 83h with a
zero-length designator before a usable one. A truncated USB serial
could not establish a baseline, and an otherwise matching descriptor
returned at the wake deadline failed verification.

The full UAS core suites passed with zero warnings on both compilers.
Each caught all 133 engine and all 36 decision altered copies.
The WDM adapter and host suite (`test-urbad.ps1`) also exercised same and
changed bus epochs through the real UAS engine on a fake streamless
removable unit. The UAS front end, storage SRB, storage WDM front end
and both storage upper-side host suites passed. The x86 and amd64
`rdcuas.sys` images built with zero warnings. The x86 import check
passed on both Windows 98 export lists, and the amd64 import check
passed against its own list. Guest readings are task 4.9-R.
