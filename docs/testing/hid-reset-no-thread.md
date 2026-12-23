# The HID reset on a host with no thread

Readings of design record 0114 (roadmap tasks 1.6 and 1.7): the bounded wait of `HidClResetBegin` and the stale-holder rules in `src/basic/hid/rdcuhdco.c`, tested by `tests/host/rdcuhdts.c`. These are build-host readings: no emulator and no machine. The HID images are built and are not read in a guest.

## What was run

- `scripts/test-hid.ps1 -Compiler msvc6`: exit 0.
  - `rdcuhdts`: 461 checks, 0 failures.
  - The other HID suites as before: `rdcuhdtr` 358, `rdcuhdth` 97, `rdcuhdtm` 276, `rdcuhcst` 160.
- `scripts/test-hidmini.ps1 -AlterJobs 2`: exit 0.
  - `rdcuhdts`: 461 checks, 0 failures on each leg (MSVC 6.0 `/Od` and `/O2`, Open Watcom 2, WDK 7.1 amd64).
  - Altered copies: 48 of 48 caught.
- The full build of this repository, `scripts/build.ps1` at `82e7e17a` on a second build host with the same kits: exit 0, all 103 steps.
  - `rdcuhdts`: 461 checks, 0 failures with MSVC 6.0, MSVC 6.0 `-J`, Open Watcom 2 and Open Watcom 2 `-j`.
  - `x86\hidclass.sys`: 57,024 bytes, SHA-256 `1148beab6558e20411e0b686fff4e2d5e9a0a44435472bdad8cb87a5d79c16c7`.
  - `x86\rdcuhdu.sys`: 57,088 bytes, SHA-256 `94205c9ca09cfaf94f69ddc2e7310cb385f377a01903c8c5937f154b86601edd`.
  - Both images' imports are within their lists, which are unchanged (`scripts/imports`), and within both Windows 98 floors.

## What the checks read

- **(a) Work parked in its pipe reset.** The fake's pipe reset drains, then parks while the instance's reset runs, then finds its handle closed and sends no clear-halt. The late status is `RDCUCL_E_PARAM` or `RDCUCL_E_KEPT`, and the sleeps answer ELAPSED or, after a detach begun during the wait, CANCELLED. Checked:
  - nothing is armed by the reset's end;
  - the stale Work sends no LED request and arms nothing;
  - no clear-halt reaches either pipe;
  - the holder's settling adds a wake, and the woken Work arms the restored pipe once.
- **A genuine keep.** Work is parked in its LED request while the reset runs beside it, and the reset's close keeps the armed transfer. Checked:
  - the reset's close reports the keep, so ResetRestore is not entered and ResetEnd is given RDCUCL_E_KEPT, as `RdcuClDevReset` makes it; End closes and arms nothing (the restore's own answer, kept, is read by a separate direct call);
  - nothing is submitted again and no pipe is opened;
  - the buffer is untouched after Detach;
  - the instance and its buffer are left allocated.
  - A genuine keep with Work parked in its pipe reset cannot be reached (record 0114, section 4); the case where that late reset answers RDCUCL_E_KEPT and the close reports the keep too is run: `Kept` set by the close, ResetRestore not entered, ResetEnd given RDCUCL_E_KEPT, nothing armed.
- **(b) A submit parked.** The completion's re-arm is parked and refused (`RDCUCL_E_PARAM`, `RDCUCL_E_REFUSED`); Work's own arm is parked; a minidriver's pump is parked and refused. The reset's close finds the old pipe's callback suspended beneath it and does not wait for it (`rdcuclle.h`, the ownership paragraph); the completion's re-arm and the minidriver's pump cases each count that one callback, returning after the close; Work's own arm parks with no callback in progress and counts none. A detach due while the callback is parked, during the wait or at a second park after the nested reset returned, is made only once the callback has returned. A late RDCUCL_OK with nothing queued is a fault injection outside the contract. An accepted submit that parks is excluded: the adapter guarantee of record 0114, section 2.5, rules it out. Each case checks the pipe the transfer names, that nothing is armed before the holder settles, and one arm after it.
- **(c) The bound.** 2000 turns and 2000 ms requested. When a detach begins during the wait, a stall of 100 microseconds is counted for each cancelled turn only.
- **(d) Ordinary resets.**
  - With no holder: no sleep.
  - A holder that resumes beside the wait at turn 5 ends it at 5 turns, is not stale, and the end arms.
  - A second reset while stale makes no sleep.
  - A minidriver's second queued request is not sent in the pass a reset crossed, whether the reset that began inside the first is still running or has ended; the woken Work sends it.
- Throughout: no call out with the lock held, the lock let go, and every allocation given back where nothing was kept.
- **The altered copies of `rdcuhdco.c` the suite fails,** each on its expected check:
  - the unbounded wait, and a turn not counted on CANCELLED: these two stop at the test's own limit of 1,000,000 sleeps;
  - the stale submit leaving `Active` set;
  - the stale pipe reset's keep stored;
  - the stale Work going on;
  - `Stale` not gating the arm;
  - a second reset waiting while stale;
  - `Stale` never cleared;
  - a minidriver's queue run past a reset, running or ended.
