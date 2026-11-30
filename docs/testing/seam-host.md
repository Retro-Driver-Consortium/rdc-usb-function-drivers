# The seam host over the adapter

Readings of design record 0016, section 15 (its step 3; roadmap task 1.3). Build-host readings on a fake core seam; no emulator and no machine.

## What was run

- **This repository:** branch `wt/seamhost`, the commit that adds this record and the one that adds the adapter's work in a wait and the log's ring, whose readings these are: `src/adapt/rdcuclsh.c` and `rdcuclsh.h`, `tests/host/rdcuclhs.c`, and the services added to `tests/host/rdcuclfs.c`.
- **rdc-usb-core** at commit `ff006f8` (`scripts/core.commit`).
- **Compilers:** MSVC 6.0 and Open Watcom 2, x86, by `scripts/build.ps1`, all 23 steps passing, on the tree after `dev` was merged in.

## The test

Two classes of the test's own, three functions and two devices. Memory and transfer memory; the clock, the stall, the settings by index with their range; the log kept, from a `Deferred` with the worker woken, with the lock held, given in order by the service, inside a wait and by a detach, whole lines kept or dropped and the count given, across the ring's end each byte in its place, and the seam's log never called in deferred context or with the lock held; the wake with the lock not held and held; the sleep and the event waits, inline, and for the sleep across the clock's wrap, a device that leaves, an event of each kind set before, while and between the look and the wait, with the lock held, and another event's; the timer kept earliest, across the wrap, past the horizon, asked with the lock held and asked again by its run; `Work` after an attach, on a wake, at its time, never inside itself, never for a device that left; an attach refused or failed in the ways the test exercises, with nothing left, its timer, a device that leaves inside it; a detach with its timers, its waits, another device's and another class's instances left, a `Deferred` running waited for; a reset asked by the host and by a core's `Work`, every function's entries in order; a transfer, its wait and its drain by the unbind; the adapter's cancel work made by the service, and inside an instance's own wait for a cancel its `Work` asked, one its `Deferred` asked while the worker waits, and one asked so while it sleeps.

| Test | MSVC 6.0 | Open Watcom 2 | Build warnings |
|---|---|---|---|
| `rdcuclhs` | 651 checks, 0 failures | 651 checks, 0 failures | 0 |

## Altered copies of `rdcuclsh.c`

74, each caught with both compilers; "a fault" where a run ended in one after its failed checks or before:

| Copy | The rule broken | Failures |
|---|---|---|
| `sh-wake-lost` | a wake asked with the lock held lost | 2 |
| `sh-wake-inside` | a wake made with the lock held | 26 |
| `sh-wake-again` | a noted wake made at every unlock | 1 |
| `sh-held-kept` | the lock taken as held after its unlock | 6 |
| `sh-wake-unmarked` | a wake that does not ask for Work | 18 |
| `sh-dma-align` | an alignment above a page taken | 4 |
| `sh-dma-power` | an alignment that is no power of two taken | 4 |
| `sh-dma-zero` | transfer memory of size 0 asked | 4 and 1 |
| `sh-sleep-short` | a sleep of one slice | 6 |
| `sh-sleep-whole` | a sleep not cut by a device that leaves | 3 |
| `sh-gone` | a device that leaves not seen in a wait | 9 |
| `sh-cancel-last` | signalled before cancelled | 1 |
| `sh-sync-kept` | a synchronization event not consumed | 6 |
| `sh-notify-consumed` | a notification consumed | 1 |
| `sh-event-any` | a wait ended by any event of the instance | 2 |
| `sh-event-stuck` | the event of the instance not reset before a wait | a fault |
| `sh-event-late` | the event of the instance reset after its word is read | 1 |
| `sh-event-unset` | a set that does not end the wait | 2 |
| `sh-timer-latest` | a later ask taken over an earlier | 11 |
| `sh-timer-first` | an earlier ask not taken | 4 |
| `sh-timer-wrap` | the deadlines compared without the wrap | 3 |
| `sh-timer-horizon` | a delay past the horizon taken | 4 |
| `sh-timer-twice` | the lock taken twice by a timer asked with it held | 24 |
| `sh-config-min` | a value below its least taken | 1 |
| `sh-config-max` | a value above its greatest taken | 1 |
| `sh-config-index` | an index past the table read | a fault |
| `sh-turn-sleep` | the work of the adapter not made in a sleep | 3 |
| `sh-turn-event` | the work of the adapter not made in an event wait | 9 |
| `sh-log-straight` | a line given to the seam where it is logged | 15 |
| `sh-log-locked` | the log given with the lock held | 4 |
| `sh-log-overrun` | a line past the room of the ring kept | 7 |
| `sh-log-cut` | a line that just does not fit kept | 1 |
| `sh-log-uncounted` | the lines dropped not counted | 3 |
| `sh-log-recount` | the lines dropped counted on | 7 |
| `sh-log-taken` | a line dropped answered kept | 4 |
| `sh-log-wrap` | the end of the ring not turned | 1 |
| `sh-log-chunk` | one chunk alone given | 9 |
| `sh-log-service` | the log not given by the service | 1 |
| `sh-log-detach` | the log not given by a detach | 2 |
| `sh-log-unwoken` | the worker not woken for a line of a Deferred | 1 |
| `sh-acwork` | the work of the adapter not made | 13 |
| `sh-log-line` | a line not ended | 7 |
| `sh-version` | a table of another version bound | a fault |
| `sh-restore-alone` | a restore without an end bound | a fault |
| `sh-settings` | settings without their table bound | a fault |
| `sh-bind-left` | the bind left on a failed attach | a fault |
| `sh-host-left` | the handle left on a failed attach | 12 |
| `sh-link-early` | an instance linked before its Attach | a fault |
| `sh-attach-nowork` | no Work after an attach | 26 |
| `sh-attach-nowake` | an attach that does not wake the worker | 1 |
| `sh-unbind-first` | the unbind before the detach | 32 |
| `sh-unbind-never` | the function left bound by a detach | a fault |
| `sh-detach-all` | the instances of every device detached | a fault |
| `sh-detach-nowait` | a Deferred running not waited for | 2 |
| `sh-detach-unbegun` | a detach that does not begin | 4 |
| `sh-detach-deferred` | a Deferred entered once its detach has begun | 2 |
| `sh-detach-asked` | a Deferred asked once its detach has begun | 3 |
| `sh-detach-classes` | the instances of every class detached | 6 |
| `sh-work-again` | Work run at every service | 16 |
| `sh-work-wake-lost` | a wake asked inside Work lost | 12 |
| `sh-work-nested` | Work entered inside itself | 1 |
| `sh-work-gone` | Work of a device that left | 2 |
| `sh-work-early` | Work before its time | 11 |
| `sh-work-wrap` | the time of Work compared without the wrap | 3 |
| `sh-work-idle` | a time kept from an idle Work | 15 |
| `sh-work-unwoken` | the worker not woken for a Work that is owed | 2 |
| `sh-tick-unwoken` | the worker not woken at the time of a Work | 1 |
| `sh-tick-gone` | the worker woken for a device that left | 1 |
| `sh-tick-early` | a Deferred before its time | 3 |
| `sh-tick-once` | a timer not consumed by its run | 17 |
| `sh-tick-locked` | a Deferred entered with the lock held | 122 |
| `sh-reset-begin` | ResetBegin not run | 2 |
| `sh-reset-none` | the reset entries not given to the adapter | 2 |
| `sh-next` | the instances of another class listed | 2 |

## Not read

The seam host over the real seam and a controller; a core on it (steps 6 and 7b); a `Deferred` that ends while a detach waits for it (the test has one processor and sees only that the detach waits); an attach whose reset entries the adapter refuses; more than one processor (question 412).
