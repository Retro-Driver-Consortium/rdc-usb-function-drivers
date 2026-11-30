# The helpers of src/common

Readings of design record 0016, section 16 (its step 2; roadmap task 2.2). Build-host readings; no emulator and no machine.

## What was run

- **This repository:** branch `wt/clscommon`, the commit that adds this record: `src/common/rdcuclut.c`, `rdcuclut.h`, `rdcuclsx.c`, `rdcuclsx.h`, `tests/host/rdcuclct.c`, the test's entry in `scripts/test-contract.ps1`.
- **rdc-usb-core** at commit `ff006f8` (`scripts/core.commit`): its `rdcutypes.h` alone; the walk is held to its `usbxfer.c` as the test copies it.
- **Compilers:** MSVC 6.0 and Open Watcom 2, x86, by `scripts/test-contract.ps1`.

## The test

- **The walk** against the seam's at every end of a configuration cut from 0 bytes to its whole, for types 1 through 5, from its start and from an interface; where the seam reads past the end, nothing read: a next descriptor of one byte, of a length below 2, one that runs past the end, a first one of length 0, 1 or past the end.
- **The formatter:** each conversion, widths and the zero flag with a sign, the full range, zero, strings and NULL, a pointer at its width, an unknown conversion and a format cut short, the room cut and none, a width past the room.
- **Bytes and memory,** at odd addresses. **The log** at and above its level, its line end dropped, cut to a line, with the lock held.
- **The transfer waited for,** on the host with no thread: one part; a split at `MaxLength` with the zero-length packet of the last alone; a short part with the flag and without; a failed part; a time-out, with a part before it; a part that ends as its time passes; the detach, also as a part ends, and later calls; another's cancel; a kept transfer and later calls; a refused submit; a transfer of no bytes, with a buffer and with none; refused arguments; a device reset during a part.

| Test | MSVC 6.0 | Open Watcom 2 | Build warnings |
|---|---|---|---|
| `rdcuclct` | 1448 checks, 0 failures | 1448 checks, 0 failures | 0 |

## Altered copies

29, each caught with both compilers:

| Copy | The rule broken | Failures |
|---|---|---|
| `ut-next-short` | a descriptor of a length below 2 walked | 1 |
| `ut-next-past` | a next descriptor whose length runs past the end taken | 20 |
| `ut-find-iface` | a find that walks past the interface | 17 |
| `ut-compare-signed` | bytes compared as signed | 2 |
| `ut-copy-short` | the last byte not copied | 2 |
| `ut-get32` | the high half read big-endian | 1 |
| `ut-putbe` | big-endian written little | 3 |
| `ut-neg` | a negative number without its sign | 4 |
| `ut-zero-sign` | the zeros before the sign | 1 |
| `ut-width` | the width ignored | 2 |
| `ut-room` | the end written past the room | a fault and 5 |
| `ut-null` | a NULL string read | a fault |
| `ut-cut` | a format cut short read past its end | 1 |
| `ut-hex-case` | X in lower case | 1 |
| `ut-level` | a line above the level logged | 3 |
| `ut-line-end` | the line end left in | 1 |
| `sx-split` | a transfer not split at MaxLength | a fault |
| `sx-zlp-each` | the zero-length packet asked of every part | 1 |
| `sx-short-on` | a part after a short one | 2 |
| `sx-no-cancel` | a part left in flight at its time | 9 |
| `sx-timeout-cancelled` | a time-out answered cancelled | 2 |
| `sx-timeout-over` | the time-out over the transfer's own success | 2 |
| `sx-gone-cancel` | the detach set by a transfer cancelled | 3 |
| `sx-detach-on` | a part sent after the detach began | 1 |
| `sx-detach-later` | a later call sent after the detach | 1 |
| `sx-kept-later` | a later call sent after a kept transfer | 1 |
| `sx-kept-unmarked` | a kept transfer not marked | 2 |
| `sx-flags` | a flag of another kind taken | 1 |
| `sx-maxlength` | a MaxLength not of whole 1,024 taken | 1 |

Three more were written and taken out as equivalent: a next descriptor's room checked one byte short (the length byte decides alike), a pointer printed by four bytes (a pointer's width on x86), and a refused part's bytes counted (none, the transfer being cleared before its submit).

## Questions 470 and 471

Readings of record 0016, section 16, questions 470 and 471, on branch `wt/clsq`, the commit that adds this section, with rdc-usb-core's `rdcutypes.h` at `ff006f8` and the same compilers. Host-only; not visible in a guest: the change is in `src/common` and the fake host, which nothing a guest runs links yet.

- **The code:** `SxComplete` sets the event and `Done` in one hold of the instance's lock and the waiter reads `Done` under it; a part whose cancel does not act is waited for by `RdcuClEventWait` in turns of 20 ms, and by stalls only once the waits answer cancelled.
- **The fake host** (`tests/host/rdcuclfh.c`) counts an instance's `RdcuClLock` calls (`Locks`), its `RdcuClEventSet` calls made with its own lock held (`SetsLocked`) and every `RdcuClStall` (`ClFhStalls`), and runs a test's `ClFhStallHook` at each stall, which stands for what another processor would do meanwhile.
- **The new cases:** the last part, a short part and a transfer of no bytes, each ending `RDCUCL_OK` as the detach begins: `RDCUCL_OK`, what moved, `Detached` set; in the last-part case, a later call cancelled with nothing sent; the event set with the lock held and two holds of the lock a part, no violation; a cancel the reset's gate refuses (the fake's reset phase set as a peer's reset on another executor would): the helper parks in the host's wait with no stall, the part still queued, and answers `RDCUCL_E_TIMEOUT` once the drain ends it; the gate as the detach begins: the waits answering at once, the helper stalls until the hook's drain at its hundredth stall, then `RDCUCL_E_CANCELLED`, `Detached`, nothing in flight.

| Test | MSVC 6.0 | Open Watcom 2 | Build warnings |
|---|---|---|---|
| `rdcuclct` | 1497 checks, 0 failures | 1497 checks, 0 failures | 0 |

Five altered copies more, each caught with both compilers; every altered copy of `scripts/test-contract.ps1`, 192, caught with each:

| Copy | The rule broken | Failures |
|---|---|---|
| `sx-detach-over` | a transfer ended by itself as the detach began answered cancelled (question 471) | 3 |
| `sx-detach-last` | a last part ended by itself as the detach began answered cancelled (question 471) | 2 |
| `sx-set-unlocked` | the event and Done written outside the lock (question 470) | 1 |
| `sx-done-unlocked` | Done read outside the lock (question 470) | 1 |
| `sx-gate-stall` | a part the reset drains waited for by stalls (question 470) | 7 |

The fake host's other suites, run without their altered copies: `rdcuclth` 953 checks, `rdcuclnt` 1647, `rdcucltl` 318 (`scripts/test-contract.ps1`), and `rdcumdte` 8783, `rdcumdtp` 461436 (`scripts/test-midi.ps1`), each 0 failures with both compilers; `scripts/test-adapt.ps1`, which does not link the fake host, passed as well.

## Not read

A completion that is paused between its two writes (the event, then `Done`): the test's fakes run one thread and a completion runs whole. That both writes are made with the instance's lock held, and `Done` read under it, is shown by the counts above; that a waiter on another thread cannot then see the event without `Done` is read from the code and the lock's rule, not shown by a test. A host with threads and one processor: none exists to read.

The helpers in a core (steps 6 and 7b); the SCSI command helpers of task 2.2.
