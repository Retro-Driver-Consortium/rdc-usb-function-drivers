# The HID core's instances

Readings of step 7a of design record 0016 (section 3, question 304): the typematic repeat, its delay and rate, the lock state asked for and the touchpads' state each instance's, still on rdc-usb-core's interim seam. Host tests on the build host and one configuration of the bare-metal harness (single emulator readings). No device and no host of a system was read.

## What was run

- **This repository:** before, `src/basic/hid` at `0a942db`; after, `src/basic/hid` of the commit that adds this record. Branch `wt/hid7a`.
- **rdc-usb-core:** for the host tests `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`); for the harness the tree of `8ab4bcadebf5450c28b2b1c019da0f3b7920096d` (`tests/harness-hid/core.commit`) exported with `git archive`, the runner given `--any-core` as it could not confirm the commit itself.
- **Compilers:** MSVC 6.0 (default and `-J`) and Open Watcom 2 (default and `-j`) by `scripts/test-hid.ps1`; GCC for x86 (`-m32`, a WSL distribution's) for the altered copies, the trace and the address and undefined behaviour sanitizers.

## The suites before and after

| Suite | Before | After | Edited for the change |
|---|---|---|---|
| `rdcuhdts` | 83 checks, 0 failures | the same | no |
| `rdcuhdtw` | 60 checks, 0 failures | the same | its keyboard put in the table and given the delay and rate, which were the image's |
| `rdcuhdtg` | 237 checks, 0 failures | the same | `ptp_new`'s third argument, `ptp_tick`'s arguments |
| `rdcuhdta` | 133 checks, 0 failures | the same | no |
| `rdcuhdtq` | 41 checks, 0 failures | the same | as `rdcuhdtg` |
| `rdcuhdtd` | 89 checks, 0 failures | the same | no |
| `rdcuhdti` | - | 982 checks, 0 failures | new |

Each of the four ways, no build warning, the output of the six the same line for line. All seven with the sanitizers: no report (`rdcuhdti` with its freed blocks given back, leaks checked).

## One instance, unchanged

A trace of one instance, run against both cores: 180 runs (60 seeds, a boot keyboard, a boot mouse and a precision touchpad) of 3,000 steps each, a step one of a report, up to 800 ms of ticks, a service, the locks or the typematic set, a device reset, a removal and an attach, a transfer failed; every event to the host with its time, every control request, every step's wakes and every wait written. 372,424 lines, byte for byte the same before and after (243,933 key events, 80,500 pointer events, 19,174 control requests). The trace was a scratch program on `rdcuhdti.c`'s fakes and is not tracked.

## Altered copies

53 altered copies, each run with `rdcuhdti`; every one fails: the others not stopped; RdcuHidStopRepeat does nothing; the presser stopped too; Pause and Print Screen stop the others; a modifier stops the others; ErrorRollOver stops the others; the others stopped in a later hold; the others stopped before the hold; the repeat flag shared; a removal stops every keyboard; the lock taken with another's held; repeat given under the lock; a later keyboard not given the delay; a later keyboard not given the rate; a later keyboard not given the locks; an attach: the settings read in an earlier hold; typematic not given to the instances; typematic given in a later hold; the delay not kept for later; instance delay unchecked; instance rate unchecked; the delay shared; the delay fixed; the rate fixed; locks not given to the instances; locks given in a later hold; the glue's locks not kept; locks global in the service; no wake by the instance; no wake by the glue; a wake an instance, in the hold; locks not sent after a reset; the tick goes on with the instance removed; the limit of touchpads dropped; limit 5; limit 7; no memory for the touchpad read as a mouse; no memory not said; no memory said to nowhere; touchpad left on refusal; ptp_free frees nothing; touchpad left when no pipe; touchpad left with no buffer; touchpad left with no place in the table; touchpad left with no place in the device; touchpad left with no instance; touchpad left at a removal; the first touchpad alone ticked; the touchpads not ticked; lock kept by the touchpad tick; tap ended at any tick; interval lost over a reset; interval not honoured.

One more was left out of them as it cannot fail: the release's own `RdcuHidStopRepeat` taken out. The report of no key that follows it lets go every key the instance holds, the one repeating among them, which clears the repeat; the call stays as it stood.

## What the test reads

Two keyboards: a key on one stops the other's repeat, a modifier, Pause, Print Screen and an ErrorRollOver report do not, a key let go, a removal and a reset do not (question 320); `RdcuHidStopRepeat`; the delay and the rate, for every keyboard, a later one and one alone; the locks the same, the wakes counted; two touchpads at once, the limit of six, every failed attach after the touchpad's parse; the polling interval over a reset; a removal made inside a tick's event; two calls at once, the second made at every step of the first where the lock is free (two keys that begin a repeat, two lock states, two delays and rates, an attach beside a setting and a setting inside an attach): one key repeats, and every instance has what the glue has; no event, request or wait with the lock held, the lock never taken twice.

## The harness

`tests/harness-hid/run_hid.py --only uhci`, QEMU, GCC of a WSL distribution: before, 85 checks passed, 0 failed; after, 85 passed, 0 failed (single emulator readings). The other configurations were not run.

## Sizes

Open Watcom 2 with rdc-usb-dos's own flags (`-mf -zp4 -ox -wx -we`), no warning; its `rdcuhid.c` compiles unchanged against the header.

| | Before | After |
|---|---|---|
| An instance | 2,796 bytes | 2,816 bytes |
| A touchpad | a slot of 7,008 bytes held for six | 1,168 bytes, allocated with it |
| `rdcuhdco.c` code | 10,681 | 11,157 |
| `rdcuhdtp.c` code | 8,423 | 8,329 |
| Uninitialized data of the two | 7,082 | 68 |

## Not read

Two processors: the calls at once above are made on one. A touchpad on a device; rdc-usb-dos's image on a guest.
