# The HID class stand-in's own part

Readings of step 2 of design record 0023 (its section 9; questions 618 to 623): the stand-in's own part with no system header, `src/basic/standin/hidclass/rdcuhcsp.c`, over a fake of what its WDM file gives, a fake minidriver with no USB below it and a fake upper side. Host tests on the build host and altered copies; host-only: nothing of the stand-in is in an image yet, so nothing of it is visible in a guest, and none was run.

## What was run

- **This repository:** branch `wt/clsnext16` at `1ed3b14` (`rdcuhcsp.c`, `rdcuhcsp.h`, `tests/host/rdcuhcst.c` and `scripts/test-hid.ps1` as this record reads them), on `wt/clsnext10` at `9838a66` (record 0023, step 1).
- **rdc-usb-core:** `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`): its `src/include`, `src/common` and `tests/host` read from a checkout of that commit.
- **Compilers:** MSVC 6.0 (default and `-J`) and Open Watcom 2 (default and `-j`) by `scripts/test-hid.ps1 -Rebuild`, on a second build host with the same kits; GCC for x86 (`-m32`, a WSL distribution's): `rdcuhcst` at `1ed3b14` built with `-m32 -std=c89 -Wall -Wextra -Wno-unused-parameter -g -fsanitize=address,undefined` against rdc-usb-core's `src/include` at `99a6075` (its `dev`, a later commit than the pin, whose `rdcutypes.h` the part reads), and the altered copies built without the sanitizers (`-m32 -std=c89 -w -g`), against the same.

## The suites

`test-hid.ps1` builds and runs every HID suite each of the four ways: 44 builds, each with no warning, each program exit 0, the script exit 0.

| Suite | Each of the four ways |
|---|---|
| `rdcuhdts` | 83 checks, 0 failures |
| `rdcuhdtw` | 60 checks, 0 failures |
| `rdcuhdtg` | 237 checks, 0 failures |
| `rdcuhdta` | 133 checks, 0 failures |
| `rdcuhdtq` | 41 checks, 0 failures |
| `rdcuhdtd` | 89 checks, 0 failures |
| `rdcuhdti` | 1,264 checks, 0 failures |
| `rdcuhdtr` | 358 checks, 0 failures |
| `rdcuhdtl` | 80 checks, 0 failures |
| `rdcuhdth` | 69 checks, 0 failures |
| `rdcuhcst` | 156 checks, 0 failures (new) |

The first ten are the counts of `docs/testing/hid-report-half.md`, unchanged: no file of the HID core changes in this step. The GCC build of `rdcuhcst` with the address and undefined-behaviour checks gives 156 checks and 0 failures, exit 0, no sanitizer report.

## What the new checks read

`rdcuhcst`: the part linked with the HID core's three files and `src/common`'s helpers; the fake of `RDCUHC_SYS` runs on one thread, and what would run beside a wait (a read whose cancel ends it later, the timer) is run by the fake inside the wait:

- the registration: revisions 2 and 0 refused with nothing kept; no driver object refused; revision 1 kept with its extension size and polling; the four entries kept by place and found by the driver object; a driver object registered twice refused; one past a table of eight refused; the poll period's default, bound and a value within the bounds;
- the start: the minidriver's `AddDevice`, then its start, then the HID descriptor, the attributes and the report descriptor in that order; the upper side told of a keyboard; the work entry asked, the lights last set sent, one read sent with a room of the longest input report; a second start refused; a removal flushed before the minidriver's removal entry runs (read inside that entry); the minidriver's start refused, nothing asked of it; its `AddDevice` refused, nothing kept;
- the start's answers, each failing the start with nothing given upward and nothing leaked: the HID descriptor refused, short (8 bytes), said longer than its room; a report descriptor length of 0; the attributes refused and short (7 bytes); the report descriptor refused, short by one byte and said longer by one; the HID descriptor's request not ended, cancelled after its time, left behind and the start failed, the removal waiting for it to end before the minidriver's removal and every allocation given back; a report descriptor of 4,097 bytes not asked for; one of 4,096 bytes read and its keyboard taken;
- the reads: none sent while one is with the minidriver; a read's end giving its report (a key) and asking the work entry for the next, which sends it; a thousand reads ended inside their sends, the next with the minidriver, the work entry's runs between 31 and 33 (at most 32 reads a run), the sends never nested, never one from a completion, one read at a time, the keys down and up all read; a read ended not connected inside its send, the pump sending no more;
- the stop and the removal: between a read's end and the next send, the stop lets the key go before the upper side is told, then the minidriver's stop, and the run asked before it sends nothing; started again, read again; a removal between a read's end and the next send cancels nothing, lets the key go, tells the upper side, flushes, then the minidriver's removal; a removal with a read in flight cancels it, the read ends, the key let go before the minidriver's removal; a cancel that ends the read only while the stop waits, the removal waiting for it; a read that ends with its report while the stop waits, its key given before the stop is told the last reference went, then let go;
- a polled device: one read, the next at the period (7 ms), not before it; the lights set within the period sent at once, the read kept to the period;
- a failed read: logged once, sent again after 250 ms and not before, the lights set within the pause sent at once and the read kept to the pause, a second failure in a row not logged again; not connected: no more reads asked or sent, nothing cancelled at the removal;
- the lights: sent to a keyboard as its output report (Num Lock and Caps Lock, one byte), none sent to a mouse; a refused write, the reads going on; lights set before a keyboard starts sent at its start; lights set by the upper side while a write of the lights is with the minidriver, the newer sent after it;
- the modes of a touch screen (tests/host/rdcuhdth.c's descriptor): the Device Mode read, written back with multi-input and the rest kept, then the read sent; the read refused, nothing written and the reads begun; the write refused, the reads begun; a mode's read not ended, cancelled after its time and the reads begun;
- two keyboards: the typematic and the lights given to both; a key held on one and then another on the second, the first not repeating and the second repeating; both removed, the keys let go; a typematic set before a keyboard starts given at its start; the report half's timer after the stop giving nothing, and while the stop waits giving no repeat;
- a keyboard and a game pad in one descriptor: the keyboard taken, the read's room its report with its ID, the game pad's report dropped, the keyboard's read; a game pad alone: started, the upper side not told, nothing read, removed;
- an allocation made to fail at each place of an add, a start and a removal of the touch screen (more than five places reached), nothing leaked;
- throughout: no call of the minidriver, the upper side or a wait with a lock held; neither the stand-in's lock nor a report half's taken inside the other; no lower-edge call and no wait of the contract made; every allocation given back.

## Altered copies

34 copies of `rdcuhcsp.c`, each with one rule broken (one breaks the gate's two checks together), each built with `rdcuhcst.c` by GCC and run: each counted caught only when the run ends with its summary line and a failed check (a fault is not a catch). Every one is caught: 34 of 34.

| What it breaks | Caught by |
|---|---|
| the revision not checked | the revisions refused |
| the minidriver's start not called first | the start's order |
| the next read sent from the completion | no send from a completion |
| two reads in flight | none sent while one is with the minidriver |
| a read sent after the gate closed (the work entry's and the pump's checks) | not connected: none sent |
| the reference let go before the completion's work | the stop told before a completion's keys |
| the length bound dropped | the 4,097-byte descriptor not asked for |
| a refused write taken as an error | the reads going on after a refused write |
| the keys not let go before the upper side is told | keys only while the upper side knows the device |
| the removal not flushed | the removal flushed |
| the minidriver's removal before the drain | the minidriver's removal last |
| the flush after the minidriver's removal | flushed when the minidriver's removal runs |
| a removal that drains a started device alone | the removal waiting for the request left behind |
| the lights set and not sent | the lights sent |
| the lights sent at once, outside the work entry | the newer lights sent last |
| the read in flight not cancelled at a stop | a wait with nothing to end it |
| a request waited for not cancelled after its time | a mode's read cancelled after its time |
| an answer longer than its room taken | the HID descriptor said longer than its room |
| a short HID descriptor taken | the HID descriptor short |
| short attributes taken | the attributes short |
| a short report descriptor taken | the report descriptor short |
| a polled device read at once | the period |
| a failed read sent again at once | the pause |
| the read's time not kept when another wake comes first | the read kept to the period |
| a device not connected read again | not connected: no more reads |
| the pump's run not bounded | the runs bounded |
| the repeat not merged | the first keyboard not repeating |
| the typematic not given at the start | the typematic set before the start |
| the lights not given at the start | the lights at the start |
| the modes not set | the Device Mode read and written |
| a registered driver object taken twice | registered twice refused |
| the table of minidrivers not bounded | one past the table refused |
| the timer run after the gate closed | no repeat while the stop waits |
| a game pad alone given upward | the upper side not told |

Not shown by a test: the interleaving of a stop's cancel with a request's waiter and its completion on three processors; the rule that the last owner gives the request back is read in the code, the suite running on one thread.

## Not run

The WDK 7.1 for amd64 (record 0023, section 5, asks MSVC 6.0 and Open Watcom 2 for a part with no system header); any guest: the part is in no image until step 3.
