# The storage front ends' SRB part, on the build host

What was run for design record 0029, section 4 (task 5.1, step 1), on the build host: no guest, no machine, no emulator, no device. Host-only; not visible in a guest: nothing that a guest runs calls the part yet. Sources: this branch at `a51b530`, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/basic/storage/rdcumsfs.h` | `b19fc0575cc70d5d16a0059086c730c274bc44d472544126c3e11784f61d91ac` |
| `src/basic/storage/rdcumsfs.c` | `968e68f05ab75c8208c0dbf78445149881fa559f6b2ce8d04b79538f5e27c146` |
| `tests/host/rdcumsft.c` | `5e1a16678346e0d9b7d44b748bb4c2f743bab8b8c2672d753261742bd97d6af3` |
| `scripts/test-msfe.ps1` | `43d338bc5bf52c81698c852508cd36315d0590507f7a2edfc2d88b6c734aa277` |

`scripts/test-msfe.ps1`, one run, every leg built at the run, on a second build host with the same kits (MSVC 6.0, Open Watcom 2, WDK 7.1):

| Leg | Result |
|---|---|
| MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 68 checks, 0 failures |
| the same, C `/Za /O2` | 68 checks, 0 failures |
| the same, C++ `/TP /O2` | 68 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 68 checks, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | 68 checks, 0 failures |
| altered copies of `rdcumsfs.c`, each built with MSVC 6.0 `/Za /Od` | 30 of 30 caught |

What the checks read, by group of `rdcumsft.c`: every SRB function but `EXECUTE_SCSI` (23 values) refused `INVALID_REQUEST` with a cleared plan; a CDB of none, 0 and 17 bytes refused, of 16 and 6 bytes copied, zeros past it; a sense room of 17 and 253 refused, 18 and 252 kept; each direction by the flags, no data whatever the flags, data with no address refused, both bits and neither with and without a kind's direction function (asked once, with the CDB, and not asked when the flags say), the function's "none" and "not known" refused, and a function of `UasCdbDataDirection`'s types given with no cast, which the compilers would refuse were the types not the part's; the timeout at 0, 10 s, 4,294,967 s and past it, held; the queue action with and without its flag; `SRB_FLAGS_BYPASS_LOCKED_QUEUE` carried as `PastHold`, `SRB_FLAGS_BYPASS_FROZEN_QUEUE` not, and nothing on a refused SRB; every status of section 4 passed as its SRB number with the SCSI status, the queue frozen bit dropped, a completion answered pending made an error; the unit core's kept number 3Fh and a UAS number 38h kept, another core's number and no number not kept; the bytes moved held to what was asked, 0 with no data; the sense copy bounded by the SRB's buffer, the caller's room and the core's length, nothing with no buffer, a buffer of 0, autosense disabled, no sense bit or no bytes.

The altered copies each change one rule of the part: the function, the CDB's bounds and its address, the sense room's two bounds, the data's address, the unspecified direction taken as in, a kind's "none" sent, the in bit read first as `ntscsi.c` reads it, the CDB's tail copied, the hold's bypass ignored and always set, the queue action always taken, the timeout's hold and its unit, the plan's clearing, the kept number without a number given and compared with its bits, pending passed, the frozen bit passed, a short success rewritten to `DATA_OVERRUN` (question 590's option (b)), the SCSI status lost, the bytes moved unbounded, and seven of the sense copy's rules.

Earlier runs: builds with gcc while writing, not kept as readings; then two on the second build host: at `828e4f9` the five legs at 66 checks, 0 failures, and 28 of 30 altered copies caught, the two others (`unspecified-in`, `scsi-lost`) not built, each leaving a parameter unused, which `/W4 /WX` refuses; both were changed to keep it read, and at `12a2adf` the five legs at 66 checks, 0 failures, 30 of 30 caught. The direction function's types were then made `UasCdbDataDirection`'s and the two checks of a function of those types added, and the run above is the next. Logs of both runs are kept with the task, outside the repository.

**Not read:** any system, any SRB of a real class driver, any core behind the part (nothing calls it yet; the storage front end's image is step 3 of record 0029, section 6); whether the storage front end's callers send SRBs with no direction in their flags (question 591), read at the upper sides' guest steps.
