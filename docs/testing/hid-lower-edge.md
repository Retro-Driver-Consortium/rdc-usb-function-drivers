# The HID core on the lower edge

Readings of step 7b of design record 0016 (its section 17; questions 480 to 486): the HID core of `src/basic/hid` on the class-driver contract, with its glue for a host of rdc-usb-core's interim seam. Host tests on the build host, altered copies, and the bare-metal harness on QEMU (emulator readings, each configuration run once: single readings).

## What was run

- **This repository:** before, `dev` at `0abd2b3`; after, branch `wt/laned`, the commit that adds this record.
- **rdc-usb-core:** `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`, and `tests/harness-hid/core.commit` after the change) for the host tests and the harness after; `8ab4bcadebf5450c28b2b1c019da0f3b7920096d`, the harness's pin on `dev`, for the harness before. Both from a checkout of their own; with the sibling checkout's later `dev` (`7dd38fa`) `rdcuhdtd` did not end, before and after alike (with MSVC 6.0 and with GCC; why is inferred, not read: its fake controller's control transfer not ended), so it was not used.
- **Compilers:** MSVC 6.0 (default and `-J`) and Open Watcom 2 (default and `-j`) by `scripts/test-hid.ps1 -Rebuild`; GCC for x86 (`-m32`, a WSL distribution's) for the altered copies and the harness; Open Watcom 2 with rdc-usb-dos's flags (`-mf -zp4 -ox -wx -we`) for a compile of the core, the glue and rdc-usb-dos's `src/dos/rdcuhid.c` at `0110bfa`.
- **QEMU:** `qemu-system-i386` of the build host, by `tests/harness-hid/run_hid.py`.

## The suites before and after

| Suite | Before | After | Edited for the change |
|---|---|---|---|
| `rdcuhdts` | 83 checks, 0 failures | the same | `rdcuhdtx.h` included |
| `rdcuhdtw` | 60 checks, 0 failures | the same | and its keyboard's tick the instance's `Deferred` |
| `rdcuhdtg` | 237 checks, 0 failures | the same | and the glue included; the completion's transfer the contract's; the tick its `Deferred`; the count of callbacks read as `Active` |
| `rdcuhdta` | 133 checks, 0 failures | the same | `rdcuhdtx.h` included |
| `rdcuhdtq` | 41 checks, 0 failures | the same | and `ptp_new`'s host, `ptp_tick`'s token |
| `rdcuhdtd` | 89 checks, 0 failures | the same | and the glue included, the tick its `Deferred`, the glue's limit `SG_MAX` |
| `rdcuhdti` | 1,044 checks, 0 failures | 1,251 checks, 0 failures | and the glue included; the reset through `HidResetDevice`; the buffer's failure by the allocation that is now ordinary memory; `TestCompanion` replaced by `TestNoCopy`; `TestRefused`, `TestKept`, `TestPeerReset`, `TestPeerResetAtEveryStep`, `TestGoneEnds` and `TestOwnerLeaves` added |
| `rdcuhdtr` | 358 checks, 0 failures | the same | `rdcuhdtx.h` included, no events |
| `rdcuhdtl` | - | 80 checks, 0 failures | new |

"Before" is the GCC build of `dev`'s suites at `0abd2b3`; "after" each of the four ways of `test-hid.ps1`, all nine suites exit 0, every build with no warning. `rdcuhdtx.h` is the contract the core calls, made over each suite's own fakes of the seam, so that a suite's checks stand as they stood; `rdcuhdtl` runs the core through the glue, `src/adapt/rdcuclsh.c` and `src/adapt/rdcuclac.c` on the fake core seam `tests/host/rdcuclfs.c`, with no fake of its own between them.

Against rdc-usb-core's `dev` at 8891c50 and after, `rdcuhdtd` (GCC for x86) built from this branch does not end: `timeout` kills it at 30 seconds (exit 124) with no output; with its fake controller set in the core's table (`UsbHcs[0]` and `UsbHcCount` set where `Attach` sets `AttDev.Hc`) it runs 89 checks, 0 failures. Both are single runs of one build. The two lines are `wt/storhang`'s (its record in `docs/testing/fakes-in-the-table.md`), which also edits `tests/host/rdcuhdtd.c`, so a merge of both may conflict there. This branch's own runs above are against the pin, where the table is not read.

The compile with rdc-usb-dos's flags: `rdcuhdco.c`, `rdcuhdrp.c`, `rdcuhdtp.c`, `rdcuhdsg.c` and rdc-usb-dos's `rdcuhid.c`, no warning, each object made.

## What the new checks read

`rdcuhdtl`: a device of a boot keyboard and a boot mouse bound, interface by interface, by the class table's row; their requests (the mouse's report descriptor asked, `SET_PROTOCOL` and `SET_IDLE` to each), their pipes opened by their own endpoints at their own interval, a transfer on each; the attach's lines given by the service; the lock state sent once by `Work` and again after `HidSetLeds`; a key's make through the adapter's completion, its repeat from `Deferred` at the delay and at the rate set from above, its break, no repeat after it; a stall and the pipe reset in `Work`, an error that is no stall and no reset; 21 errors in a row and the next transfer 100 ms on, none at 90 ms, no sleep; a count of errors begun again by a report; a port reset through `HidResetDevice`, the key held let go, both pipes opened again, the requests and the lock state sent again; the detach, every key let go, every pipe closed, nothing left allocated; `RdcUsbHidMouseInterval` reaching the adapter's copy of the endpoint; no seam call with the lock held, no event given with it held.

`rdcuhdti`: `TestNoCopy`, the open given the endpoint's own descriptor in the configuration and the interval stated at each speed, for descriptors of 7, 16 and 17 bytes; `TestRefused`, a transfer refused at the completion and given again by `Work`, refused again in `Work` and given 10 ms on; `TestKept`, a close that keeps a transfer leaving the instance and its buffer allocated at the detach, and a reset whose close keeps one failing with no pipe opened again (the fake answers the close `RDCUCL_E_KEPT` but completes the transfer as cancelled; no completion `RDCUCL_E_KEPT` is read); `TestPeerReset`, a peer's reset made inside `Work`'s output report, the state sent again by the next `Work` and not after; `TestPeerResetAtEveryStep`, which sweeps hook positions 1 through 39 of a `Work` that has a pipe reset, the lock state and an arm to do, a peer's reset begun and restored at the hook, postponing it to the next step during a counted call of `Work` on the pipe (on one thread such a call would hold the begin for ever), its control requests refused busy until its end, and checks, where the hook ran (at more than four positions, the suite asks), the state sent and a transfer on the new pipe after the end, and, at every position, no call on a closed pipe (the fake keeps a closed pipe to see one). A reset that waits for a counted call is not read.

## Altered copies

27 copies of `rdcuhdco.c` or `rdcuhdsg.c`, each run with `rdcuhdti`, `rdcuhdtl`, `rdcuhdtg`, `rdcuhdtw`, `rdcuhdts`, `rdcuhdta`, `rdcuhdtq` and `rdcuhdtr` (GCC; the last five with `rdcuhdti` and `rdcuhdtl` alone). all 27 fail at least one suite:

| Copy | The rule broken | Failing |
|---|---|---|
| `stoprep` | `RdcuHidStopRepeat` does nothing | `rdcuhdti` |
| `twolocks` | the lock taken twice in `Deferred` | `rdcuhdti`, `rdcuhdtl` |
| `interval` | the interval not stated at the open | `rdcuhdti`, `rdcuhdtl` |
| `retryslept` | the retry after many errors slept | `rdcuhdtl`; the suites with no sleep in their fake do not link |
| `resetnostall` | the pipe reset on an error that is no stall | `rdcuhdtl` |
| `underlock` | the key events given with the lock held | `rdcuhdti`, `rdcuhdtl` |
| `refusednowake` | a resubmit refused asks for no `Work` | `rdcuhdti` |
| `noasktimer` | no `Deferred` asked after a report | `rdcuhdti` (ends before its count), `rdcuhdtl` |
| `beginsdropped` | the host not told a repeat began | `rdcuhdti` (ends before its count), `rdcuhdtl` |
| `noallowed` | the host's answer before a repeat ignored | `rdcuhdti` |
| `keptfreed` | a kept instance freed | `rdcuhdti` |
| `keptrestore` | a kept instance restored | `rdcuhdti` |
| `retrynow` | no wait after many errors | `rdcuhdtl` |
| `armlater` | a refused arm in `Work` not tried again | `rdcuhdti` |
| `findif` | any interface taken for the one named | `rdcuhdtl` |
| `deadline` | `Deferred` asked 10 ms late | `rdcuhdti`, `rdcuhdtl` |
| `stalldone` | no pipe reset after a stall | `rdcuhdtl` |
| `resetgen` | the lock state taken as sent across a peer's reset | `rdcuhdti` |
| `statusafter` | the completion's status not the one read before `Active` is cleared | `rdcuhdtl` |
| `genlate` | the reset count read at the lock state, not with the pause | `rdcuhdti` |
| `usersarm` | the submit's pipe not counted as out | `rdcuhdti` (ends by its time limit), `rdcuhdtl` (a wait that does not end) |
| `usersreset` | the pipe reset's pipe not counted as out | `rdcuhdti`, `rdcuhdtl` (a wait that does not end) |
| `pads` | no limit of touchpads | `rdcuhdti` |
| `ledsonehold` | the lock state given in a hold for each instance | `rdcuhdti` |
| `newinstglobals` | a new instance not given the last setting | `rdcuhdti` |
| `gonecomplete` | a transfer that ends because the device left asks for `Work` | `rdcuhdti` (`TestGoneEnds`) |
| `ownerdetach` | the repeat's owner not cleared when its keyboard goes | `rdcuhdti` (`TestOwnerLeaves`) |

Two of the 27 first failed no suite, `gonecomplete` and `ownerdetach`, and each is now read by a check of `rdcuhdti`: `TestGoneEnds` counts the wakes of `Work` after a transfer that ends with a stall (one) and after one that ends because the device left (none); `TestOwnerLeaves` reads the glue's owner of the repeat after its keyboard is detached (none). For `ownerdetach` the answers of the glue do not differ (read in the code, not shown by a run): `Deferred` asks whether a repeat is allowed before it checks whether one is active; an inactive repeat sends nothing whatever the answer, and a key that begins a repeat writes the owner before its timer is asked for, so a pointer left to a freed instance changes no key sent; `TestOwnerLeaves` reads that the detach clears the owner.

## The harness

`tests/harness-hid/run_hid.py`, GCC and ld of a WSL distribution:

| Configuration | Before (`dev`, core `8ab4bca`) | After (`wt/laned`, core `ff006f8`) |
|---|---|---|
| `uhci` | 85 checks, 0 failed | 85 checks, 0 failed |
| `ohci` | 86 checks, 0 failed | 86 checks, 0 failed |
| `ehci-uhci` | 94 checks, 3 failed | 94 checks, 3 failed |
| `ehci-ohci` | not run | 103 checks, 0 failed |
| `ehci` | not run | 75 checks, 0 failed |
| `uhci-wacom` | not run | 27 checks, 0 failed |

The last run of the six, 470 checks, 467 passed, 3 failed, each QEMU process ended.

The three failures of `ehci-uhci`, before and after alike: QEMU stops at the hub's unplug (`hw/usb/core.c:439: usb_handle_packet: assertion failed: (dev->state == 3)` in its log), so the hub's removal and the run's end are not read.

The first run of the branch had 20 more failures, five in each of the four configurations with two or three keyboards (`uhci`, `ohci`, `ehci-uhci`, `ehci-ohci`), all of the check of the lock state, and the cause was the measurement, not the driver. QEMU's trace `vnc_key_guest_leds` is written by a VNC server at every LED write of any keyboard, and shows the state of the keyboard bound to that server's display (`qemu_input_get_leds_mask` of the server's console; `ui/vnc.c`, `kbd_leds`), not of the keyboard that wrote. The harness had one server, on the first keyboard's display, so a command read right only when the first keyboard was given its report last; the seam host gives the reports in the order of its list, and after the replug the replugged keyboard comes last. A run of `uhci` with a log line at each output report showed each keyboard sent the right value, 1 to 2 ms apart (the debug lines are not in the commit). Each keyboard's display now has a server of its own: a command gives one line per server for each keyboard present, and the last lines, one per server, are compared as a set with every keyboard's state (a server of a keyboard not present showing none lit). With the report given to the first keyboard only (an altered copy of the glue), 10 of the 10 LED checks of `uhci` fail.

Every other check of the six configurations passes: binding as a keyboard, a mouse or an absolute pointer with the core's new line, keys, typematic at the default and as set, the lock state of every keyboard, motion, buttons, the wheel, the tablet's and the PenPartner's positions, `RdcUsbHidMouseInterval=4` in `ohci`, unplug with a key or a button held, replug, the counts and the tables empty at the end, no error line.

## A touchpad's attach

Roadmap task 6.2 left attach's touchpad path unread, as the fake host of the interim seam gave no control transfer (`docs/testing/hid-winusb-parity.md`, "Not read"). On the lower edge it is run by `rdcuhdtl`'s `TestTouchpad`: a precision touchpad, interface 1 with no subclass and no protocol, its report descriptor of two fingers and a configuration collection written here as `tests/host/rdcuhdtg.c` writes them (Input Mode in feature report 3, the Surface and Button Switches in bits 0 and 1 of report 4), attached by `HidAttach` through the glue, `src/adapt/rdcuclsh.c` and `src/adapt/rdcuclac.c` on the fake core seam. Host tests only: nothing a guest can show (QEMU offers no USB touchpad).

- **This repository:** before, `dev` at `bfe659d`; after, branch `wt/clsnext8`, the commit that adds this section.
- **rdc-usb-core:** `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`), its `src/include`, `src/common` and `tests/host` taken from a checkout of their own.
- **Compilers:** MSVC 6.0 (default and `-J`) and Open Watcom 2 (default and `-j`) by `scripts/test-hid.ps1`; GCC for x86 (`-m32`, a WSL distribution's) for the altered copies.

The fake core seam `tests/host/rdcuclfs.c` gains two things, neither read by a suite that does not set them: `FsControlIn` and `FsControlInLen`, IN data of any length a control transfer answers in place of the 64 bytes of `FsControlData` (the touchpad's report descriptor is longer); and `FsCtl`, each control transfer's SETUP packet and the first 32 bytes of its OUT data, in order, counted by `FsCtlCount`. `FsReset` clears both. `scripts/test-adapt.ps1`, whose suites link the same fake, was run after the change, on both compilers: `rdcuclta` 2799 checks, `rdcuclhs` 651, `rdcuclts` 186 and `rdcuclte` 39, 0 failures each, and 234 of 234 mutants caught, on MSVC 6.0 and on Open Watcom 2 alike.

`rdcuhdtl`: 80 checks, 0 failures on `dev` (GCC); 120 checks, 0 failures on the branch, GCC and each of the four ways of `test-hid.ps1`, and the nine HID suites on each of the four ways, 36 of 36 runs exit 0 (`rdcuhdta` 133, `rdcuhdtd` 89, `rdcuhdtg` 237, `rdcuhdti` 1251, `rdcuhdtl` 120, `rdcuhdtq` 41, `rdcuhdtr` 358, `rdcuhdts` 83, `rdcuhdtw` 60 checks, 0 failures). The 40 new checks read:

- the attach: the descriptor read whole by one `GET_DESCRIPTOR` of the HID descriptor's length (its line given by the service: two contact slots, 100 x 60 mm, report 1); one mouse counted, of five buttons; four requests in order, `GET_DESCRIPTOR` (report), `SET_IDLE` (no `SET_PROTOCOL`, there being no subclass), `SET_REPORT` feature 3 of 2 bytes `03 03` (Input Mode 3) and `SET_REPORT` feature 4 of 2 bytes `04 03` (the Surface and Button Switches on), each to interface 1; the pipe opened by its own endpoint and a transfer on it; nothing sent by `Work` after it;
- reports through the adapter's completion: a finger moved 20 units (2 mm) gives 16 counts, as `rdcuhdtg` reads `ptp_input`; the transfer given again;
- a port reset through `HidResetDevice`: four requests, `SET_CONFIGURATION` by the adapter's restore, then `SET_IDLE` and the same two feature reports, a transfer on the new pipe; the detach, nothing left allocated;
- the switches in two reports of their own (Input Mode in report 5, the Surface Switch in report 3, the Button Switch in report 4): three feature reports, `05 03`, `03 01`, `04 01`;
- the Surface Switch in a report of 18 bytes (`rdcuhdtg`'s descriptor of section 10.6, finding 1): `PtpSetMode`'s buffer is 16 bytes (`rdcuhdco.c` 1077), so `ptp_feature` builds no such report and it is not sent; Input Mode and the Button Switch's own report are. WINUSB 1.4-pre's `hid_probe` (`src/core/hid.c` 473 to 485, SHA-256 `e0489ceb2b22007602bc318d1c26e01b3e8a8b17e098b8213051c6cff643c6d4`) has the same 16-byte buffer, sends only the first two reports (`w < 2`) and sends them before `SET_IDLE`; the core's third report is section 10.6's. Read as it is; no change made.

Ten altered copies of `rdcuhdco.c`, each built with `rdcuhdtl` (GCC) and each failing it (log `alts-gcc.log` of the task's scratch, not kept in the tree):

| Copy | The rule broken | Failures of 120 |
|---|---|---|
| `a1_no_attach` | no `PtpSetMode` at the attach | 10 |
| `a2_no_restore` | no `PtpSetMode` at the restore after a reset | 3 |
| `a3_input_type` | the report type output (2), not feature (3), in `wValue` | 9 |
| `a4_len_plus1` | a report's length one more than its own | 9 |
| `a5_two_reports` | the first two reports only, as WINUSB 1.4-pre | 4 |
| `a6_big_buffer` | a 32-byte buffer: the 18-byte report sent | 2 |
| `a7_iface0` | interface 0 in `wIndex`, not the touchpad's | 9 |
| `a8_data_skip_id` | the report ID byte left out of the data | 9 |
| `a9_mode_first_only` | Input Mode alone sent | 9 |
| `a10_ptp_not_touchpad` | a touchpad taken as a mouse | 16 |

## Not read

Two processors; a host with a lock for each instance (the glue's merge of the keyboards is read on the seam's one lock and through `rdcuhdtx.h`); a WDM front end; rdc-usb-dos's image with the core moved; a touchpad on a device; a touchpad whose reports carry no report ID (`PtpSetMode`'s `fr[0]` of 0, its data sent without the ID byte).
