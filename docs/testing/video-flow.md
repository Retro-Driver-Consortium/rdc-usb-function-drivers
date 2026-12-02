# The webcam front end's request policy, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0044, sections 14 and 15: the requests' policy and ownership of the webcam front end (`src/class/video/rdcuvdfl.c`, `rdcuvdfl.h`), its arrival from `uvc98` and its host test. Host test only: no stream class, no system, no camera; the WDM file that uses the policy (record 0044, step 4) is not made, so nothing here runs in a guest.

## What was run

- **This repository:** branch `wt/vdfl`, the commit that adds this record.
- **The source:** usb-wdm-free at `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b`, `src/video/uvc98`'s `uvcown.h`, `uvcflow.h`, `uvcown.c`, `uvcflow.c`, `owntest.c` and `flowtest.c`, as they are in the candidate `candidate/usb-wdm-free/uvc98` (its `ARRIVAL.tsv` names each file's blob and SHA-256).
- **The test:** `tests/host/rdcuvdtl.c` with `tests/host/rdcuvdto.c`, `tests/host/rdcuvdtr.c` and `src/class/video/rdcuvdfl.c`, by `scripts/test-videofl.ps1`.
- **Compilers:** MSVC 6.0 (`cl -W3`); Open Watcom 2 (`wcl386 -w3 -bt=nt`; `wcc386 -w3` for the policy alone). Both x86.

## The arrival check

`python scripts/arrival-uvc98/uvc98_flow.py check`: the map's 6 files, 6 ranges, no rename and 31 edits at 0 failures, and the four destinations (`rdcuvdfl.h`, `rdcuvdfl.c`, `rdcuvdto.c`, `rdcuvdtr.c`) each at 0 differences from the text the map builds; the two under `src` include nothing but `rdcuvdfl.h` and call no C library. `python scripts/arrival-uvc98/uvc98_flow.py self-test`: 16 cases, 0 failures (the map and its destinations as made pass; a wrong pin of a range or an edit, an edit with no reason, a line not placed or placed twice, a file named and absent, a file of the policy dropped from the map, the policy's ranges and edits placed in another file, a destination missing, changed or with LF endings, a system header in the policy with its destination made from that map (which the map's own comparison passes, so that only the include rule refuses it) and a C library call in the policy each fail; a test file's own includes pass). The check also holds each of the six files to its destination, apart from the map. `python scripts/arrival-uvc98/uvc98_arrival.py check --source-repo <usb-wdm-free>`: the candidate unchanged, 51 files, 0 differences.

## The host test

| Compiler | The policy alone | Its two refused copies | Checks | Failures | Build warnings | Altered copies caught |
|---|---|---|---|---|---|---|
| MSVC 6.0 | built with no kit header; DUMPBIN: no external symbol | both caught (a kit header; a call out) | 2,224,125 | 0 | 0 | 25 of 25 |
| Open Watcom 2 | built with no kit header | the one it has caught (a kit header) | 2,224,125 | 0 | 0 | 25 of 25 |

Single readings of each compiler; the test is deterministic (its random runs come from fixed seeds), with no timing and no device. Both programs printed the same counts. `uvc98`'s own cases, carried, printed their own lines: the ownership table's ("100000 sequence operations") and the policy's ("361 flow checkpoints"). The random runs reached 3,615 reads completed with bytes, 19,409 completed cancelled, 3,204 with a failed mapping and 26,117 controls done, over 300 runs of 3,000 steps.

What this step's cases hold the policy to:

- **The interval** (question 890): 100 ms from the start (a read at 100 ms after RUN, not at 99); 0, every held read given at once; 33 ms, due at 33 and not 32; a change while running counted from the next read given; 2^31 and above refused, 2^31 - 1 taken, and the deadline across the tick's wrap.
- **`Fill`** (question 891): set for a read given uncancelled and mapped, the frame counted; clear for a read cancelled while queued (in PAUSE, given at once), a failed mapping, a control and the exit; a read cancelled while the worker has it, and one the worker failed, completed with no bytes.
- **`UvFlowWorkCancelled`** (question 895): 0 with no work in hand, before a cancel, after a cancel of another request and after the finish; 1 after a cancel of the work in hand and after a stop admitted while a read waits, with no change for a control that is not a teardown; in the random runs, for every read finished, 1 exactly when the read completed cancelled or with a failed mapping.
- **Who holds a request at each point:** admitted and not mapped (a duplicate read or control refused, a cancel marking it, no work named until it is ready, even at a later time); finished (out of the table, a late cancel finding nothing, no work given until the notification returns, the same address admitted again from inside it with a new serial, a stale token refused); worked (a cancel marking it, still held, the work not finished twice nor by a stale copy); a teardown admitted (reads refused, those held given back cancelled before it runs); reads refused in STOP and ACQUIRE, taken in PAUSE; the uninitialize (not cancelled, not finished as work, waiting for a read still being mapped, released only with the worker ended and the callbacks run down, nothing admitted or worked after it).
- **The random runs:** admissions, mappings (one in eight failing), controls, cancels of any address, the worker, the notification's return and time, in random order; after each step the ownership table's count equal to the test's; every completion of a request admitted and not yet completed; bytes only for a read given with `Fill` and completed `UVFLOW_OK`; then the uninitialize, all drained, the final completion only with the worker's end and the rundown given, and every request admitted completed exactly once.

The altered copies (`scripts/test-videofl.ps1`), each a copy of `rdcuvdfl.c` with one rule broken, each caught with both compilers: `Fill` set for a cancelled read, never set; `UvFlowWorkCancelled` always 0; the interval ignored for the next read and for the first after RUN, not kept, taken at 2^31, starting at 0; a cancelled read completed with the worker's bytes; bytes given with a failure; work given before the notification returned; a teardown leaving held reads uncancelled; the uninitialize cancelled, released before the worker's end, a teardown run while reads are held; no slot kept for the close; a read worked before its mapping; the newest request worked first; a serial used again; a finished request left in the table; a failed mapping left uncancelled; reads taken in ACQUIRE; `Zero` clearing half; the table admitting an address it holds; a retired entry still found. One rule has no altered copy: the uninitialize's own test that it is the only request held (`rdcuvdfl.c` 340), which the teardown's wait before it makes impossible to satisfy (record 0044, section 13); a copy without it passed every case, read once with gcc on the build host, not with the two compilers of the table.

## Not read

The policy inside the stream class: the class's serialization as its lock, the notification's re-entry on a running system, and every guest reading of record 0044, section 10, wait for the WDM file (step 4).
