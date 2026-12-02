# The SCSI command helpers, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

What was run for design record 0025 (task 2.2, its last part) on the build host: no guest, no machine, no emulator, no device. Host-only; not visible in a guest: no core calls the helpers yet (record 0025, section 3). Sources: this branch, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/common/rdcuscmd.h` | `3dcf1273a1cdd9abebb21471cd2d3cb55dab35e6ae3436fcd5c4a2d42cb3417d` |
| `src/common/rdcuscmd.c` | `2794418dac6f034383c3210637f93f13c10cdf273dd3e922b508a6cfc1f774e1` |
| `tests/host/rdcuscmt.c` | `64e294647075289f04a4765b8ad4eeb5695e84e1d6f87a9716c84f066220a2a2` |
| `scripts/test-scsicmd.ps1` | `3743540a5b61de96020359ce22436abf88bf7d2c6083009e0c70e7d65d8ab8f0` |

`scripts/test-scsicmd.ps1`, one run, every leg built at the run:

| Leg | Result |
|---|---|
| MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 99 checks, 0 failures |
| the same, C `/Za /O2` | 99 checks, 0 failures |
| the same, C++ `/TP /O2` | 99 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 99 checks, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | 99 checks, 0 failures |
| altered copies of `rdcuscmd.c`, each built with MSVC 6.0 `/Za /Od` | 63 of 63 caught |

What the test covers and the two guards no altered copy can catch are in record 0025, section 4. `scripts/build.ps1` runs the suite as one of its host suite steps; the run above is the script's own, not a whole build's.

Earlier runs: two attempts gave no result, each stopped before its first leg had run, with no line written; one run gave the same counts on every leg and 63 of 63 caught, before `rdcuscmd.h` was changed in a comment alone (the section cited for PREVENT ALLOW MEDIUM REMOVAL); the run above is of the file as changed.

**Not read:** any system; any core on the helpers (none uses them yet); any device's answers other than the bytes written in the test.

## The storage core on the helpers (record 0025, section 7)

What was run for record 0025's section 7 (task 2.2, ticked on these readings) on the build host: no guest, no machine, no emulator, no device. Host-only: the blocks a device takes are the same, and the two departures need sense data no guest reading is planned for (record 0025, section 7.4). Sources: this branch, at the working files' bytes (CRLF), with rdc-usb-core at the commit `scripts/core.commit` names:

| File | SHA-256 |
|---|---|
| `src/basic/storage/rdcumsco.c` | `04606439bb0636bb1238b039e937dc03e5433a02effb41dac6ee32c417025a96` |
| `src/basic/storage/rdcumssl.c` | `18e4fcc2a5abbb9cdf7b51feb058c6e2615c44fc7ad614ad317de8217b7edfbc` |
| `src/common/rdcuscmd.c` | `2794418dac6f034383c3210637f93f13c10cdf273dd3e922b508a6cfc1f774e1` (unchanged) |
| `tests/host/rdcumste.c` | `9a3c022b9857e59f3c0629584ae138f30773539fd09267a0c3a794aace965515` |
| `scripts/arrival/storage-ranges.json` | `b17bd0ffe9d6f058656570739b739066d52659f30a15a46b74707de4dd3fcfd7` |

**The same answers before and after.** The storage suites as they stood, before the change and after it, each built at the run:

| Suite | MSVC 6.0 and Open Watcom 2 (`scripts/test-storage.ps1`), before and after | GCC (32-bit, under WSL), before and after |
|---|---|---|
| `rdcumstr` | 730 checks, 0 failures | the same |
| `rdcumstw` | 265 checks, 0 failures | the same |
| `rdcumstl` | 294 checks, 0 failures | the same |
| `rdcumsct` | 5761 checks, 0 failures | the same |
| `rdcumslu` | 876 checks, 0 failures | the same |
| `rdcumsts` | 163 checks, 0 failures | the same |
| `rdcumste`, as it stood | before: 186 checks, 0 failures; after: run only with its new cases (below) | 186 checks, 0 failures, before and after |
| `rdcumsbw`, the Bulk-Only proof (`scripts/test-urbad.ps1`; MSVC 6.0 C at `/Od` and `/O2`, Open Watcom 2) | 356 checks, 0 failures | the same |
| `rdcumsnt`, the NT side, which builds the slot layer (`scripts/test-msnt.ps1`; MSVC 6.0 C at `/Od` and `/O2`, Open Watcom 2) | 2714 checks, 0 failures | not run |

0 build warnings with both compilers. `scripts/test-msnt.ps1` after the change: its altered copies of `rdcumsnp.c` 54 of 54 caught. `scripts/test-urbad.ps1` after the change: its altered copies 74 of 74, 47 of 47 and 8 of 8 caught (the Bulk-Only proof's include one of `rdcumsco.c`); its WDK 7.1 amd64 leg not run (no `RDCU_WDK71` here).

**The change read.** `tests/host/rdcumste.c` with its new cases (record 0025, section 7.4): 258 checks, 0 failures, with MSVC 6.0, Open Watcom 2 and GCC. Built against the unit core and the slot layer as they were before the change: 258 checks, 19 failures, every one a case of the two departures, none a command block's.

**The storage arrival check** (`scripts/arrival/storage_arrival.py check`): 108 ranges, 295 edits, 0 failures; `rdcumsco.c`, `rdcumssl.c` and `rdcumssc.h` 0 differences each.

**Altered copies** of the changed code, 45, each built and run against the seven storage suites until one fails:

| Compiler | Caught |
|---|---|
| MSVC 6.0 (`-W3`) | 41 of 45 |
| Open Watcom 2 (`-w3`) | 41 of 45 |
| GCC (32-bit, under WSL) | 41 of 45 |

The four not caught, the same under each compiler: the count given to `RdcuScmdReadWrite` for READ(16) and WRITE(16) in `SlotReadWrite` (`RwSetCount` writes it again after the builder, as for every block the split sends, so the copy sends the same block); the slot layer's partition read's count (every partition read of the tests is of one block) and its refusal (no partition read asks more than its buffer of 16 KB holds; record 0025, section 7.3); and the key of the slot layer's trace line, which no test reads. The MSVC 6.0 copies ran on `rdcumste.c` before a change to its head comment alone.

**Not run here:** `scripts/build-msfe.ps1` (the images, its source list changed), `tests/storage/run_storage.py` (the harness, its source list changed) and the whole build: they are the batch's.
