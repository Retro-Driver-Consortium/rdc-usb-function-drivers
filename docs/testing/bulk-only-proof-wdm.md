# The first proof of the contract, Bulk-Only, WDM half, and the imports of the built images

What was run for roadmap task 2.4 (the first proof of the contract, Bulk-Only: one command, stall and reset recovery, a timeout and a detach), its WDM half, and for task 0.10 (the imports of the class images that are built), on the build host: no guest, no machine, no emulator, no device. Host-only; not read yet in a guest. Single readings.

## What was there, and what was added

The DOS half of the proof is `tests/host/rdcumste.c` (design record 0016, section 6, step 6; run by `scripts/test-storage.ps1`): the storage core's Bulk-Only transport through the seam host and the adapter over rdc-usb-core's device layer, on a fake core seam. It was not run again for this record.

For the WDM half, three suites existed and none read the Bulk-Only transport through the URB adapter's kernel part:

- `tests/host/rdcuclwx.c` reads the kernel part and the WDM host's services over the test's own kernel and fake bus (`tests/host/urbwdm`), with transfers of its own: the generic bulk transfer, a stall, a cancel, a reset, a timeout, an unbind, but no command block wrapper and no status wrapper.
- `tests/host/rdcumswt.c` reads the storage WDM front end with a host and a core of its own in place of the real ones: no command is run.
- `tests/host/rdcumste.c` runs the real core, over the other adapter.

Added: `tests/host/rdcumsbw.c`, the real storage unit core (`src/basic/storage/rdcumsco.c`, with `src/common/rdcuclsx.c` and `rdcuclut.c`) over the real kernel part and WDM host services (`src/adapt/rdcuclaw.c`, `rdcuclwh.c`, `rdcuclau.c`, `rdcuclwm.c`), on `rdcuclwx.c`'s kernel and fake bus, which it includes and runs first (its own 240 checks again, so that the bus and the kernel are read before they are used), with a Bulk-Only device of its own behind the bus: it takes a command block wrapper, moves the data, answers a status wrapper (USB Mass Storage Class Bulk-Only Transport 1.0, sections 5 and 6), one logical unit of 256 blocks of 512 bytes, and does as the test arms it to do to the next command. The test runs the entries of `RdcuMsClass` and the core's requests on its one thread, in turn, as the executor would run them; no thread is made. `scripts/test-urbad.ps1` builds and runs it (a leg of the step `scripts/build.ps1` already runs), and runs its altered copies. No file of `src/` changed.

| File | SHA-256 |
|---|---|
| `tests/host/rdcumsbw.c` | `7051b4ddb4d1860e60efea0cbe39a348db5eea339c0928840704525c4c727032` |
| `scripts/test-urbad.ps1` | `81c34a26f0643f8aa491c8a2914ebf90c8b26713cee381a6657ef6c067fbde83` |
| `tests/host/rdcuclwx.c` | `c4e1df43ca32bd0e976ac45e5d5d90d65d55a6c2f207d2f7362d36a042978472` |
| `src/basic/storage/rdcumsco.c` | `0d50b9dbbd557cb297fbf44ea871909e424b98e414c557b27bb9699a8ffb798b` |
| `src/adapt/rdcuclaw.c` | `143f8cfdd4c715b9f975d199b24f7d840b9d1607d8ab03106efa05ad09421b5d` |
| `src/adapt/rdcuclwh.c` | `9e196cba3698cafa34089763ba1071c7b0453541c25fe52bc942a0b4ad8a4150` |
| `src/adapt/rdcuclau.c` | `654964c04dd7f28025b563bedc336084324087ef1ea61bc73d0deebd1580e346` |
| `src/adapt/rdcuclwm.c` | `90f1932dc525c5911c02ee1e527433b86406fd9a72579246e3c9328c969fd857` |

Sources of the proof: this branch at `145c730`, at the working files' bytes (CRLF), rdc-usb-core's `rdcutypes.h` from a dev clone on the build host at `ef1986f` (a checkout at `scripts/core.commit` was not used: single reading, stated).

## What was run

`scripts/test-urbad.ps1`, one run, every leg built at the run, on a second build host with the same kits (MSVC 6.0, Open Watcom 2, WDK 7.1), exit 0:

| Leg | Result |
|---|---|
| the pure part's test `rdcuclwt.c`, MSVC 6.0 (C `/Za /Od`, C `/Za /O2`, C++ `/O2`), Open Watcom 2, WDK 7.1 amd64 | 561 checks, 0 failures each |
| its altered copies | 74 of 74 caught |
| the kernel part's test `rdcuclwx.c`, MSVC 6.0 (`/Za /Od`, `/Za /O2`), Open Watcom 2, WDK 7.1 amd64 | 240 checks, 0 failures each |
| its altered copies | 47 of 47 caught |
| **the proof `rdcumsbw.c`**, MSVC 6.0 `/W3 /WX /Za /Od` and `/Za /O2`, Open Watcom 2 `-w3 -we -ox`, WDK 7.1 amd64 `/W3 /WX /O2` | 356 checks, 0 failures each (240 of them `rdcuclwx.c`'s, run first; 116 the proof's own) |
| **the proof's altered copies** of `rdcuclaw.c` (5), `rdcuclwh.c` (1), `rdcuclau.c` (1) and the storage core's `rdcumsco.c` (1: the data moved before a data stage's stall dropped), each built with MSVC 6.0 `/W3 /WX /Za /Od` | 8 of 8 caught, each by a failed check or a fatal stop after the line the proof prints when `rdcuclwx.c`'s run is over (a copy that only `rdcuclwx.c`'s own part caught does not count) |

The proof's legs are held to `/W3 /WX`, as the front end's image is built (`scripts/build-msfe.ps1`): at `/W4` MSVC 6.0 and WDK 7.1 report C4244 and C4701 in `rdcumsco.c` (lines 979, 1003, 1173, 1225, 1291 and 1770), which this record does not change (question 745). Earlier runs, not kept as readings: gcc under WSL (`-m32 -std=gnu89 -Wall -Wextra`, AddressSanitizer and UndefinedBehaviorSanitizer), 341 checks, 0 failures, with altered copies first chosen, of which those that only `rdcuclwx.c`'s own part caught were replaced by ones the proof's own part catches; then, with the short data stage below, 356 checks, 0 failures, and the altered copy of `rdcumsco.c` caught by two of the proof's checks (the same copy passed the proof before the short data stage was modelled, 341 checks, 0 failures).

## What the proof reads

Each case is a request of the core (`RdcuMsExecute`, `RdcuMsSubmit` and the class table's `Work`) and, beside its answer, what the device saw in order, written from the specification and the core's rules, not from what the adapter did: `C` a command block wrapper, `D` a data transfer, `S` a status wrapper, `!` an answer that stalled, `?` a transfer the device kept without an answer, `ri` and `ro` the reset of the IN and OUT pipes (`RESET_PIPE`), `i!` an IN transfer the device's halted Bulk-In pipe stalled, `ai` and `ao` the abort of a pipe (`ABORT_PIPE`), `X` the Bulk-Only Mass Storage Reset, `M` GET MAX LUN. The expected sequence of each case is compared whole, except the read past the last block, of which the request's answer alone is read. Each bulk URB's direction and short-transfer flags are checked at the device (IN with both, OUT without the IN direction) and read at every teardown.

- **The attach:** `M C D S C S C D i! ri S C D S` (GET MAX LUN, then INQUIRY, TEST UNIT READY, MODE SENSE and READ CAPACITY, each a wrapper, its data stage, if any, and a status wrapper; MODE SENSE's data 8 bytes of the 192 asked for, so the device stalls Bulk-In after it, as below, and the core resets the IN pipe and reads the status); one unit given to the host, Bulk-Only, 512-byte blocks, 256 of them, ready, not protected, the INQUIRY's answer kept, 240 blocks the largest command of a high-speed device; no Bulk-Only reset and no other stall.
- **One command:** a READ(10) of a block is `C D S`, three transfers, the wrapper's tag, length and direction as the command's, the block the device's; a WRITE(10) of four blocks is `C D S` and the blocks are on the device's medium and read back; a read of 64 KB is `C D D S` (two data transfers of 32 KB between one wrapper and one status); a request given by `RdcuMsSubmit` sends nothing and completes nothing until `Work` runs it, then completes once; a failed command is `C D! ri S C D S` (the data stage stalled as the specification asks of a failed command with no data, the IN pipe reset, the status read, REQUEST SENSE by the core's own command), the request an error with CHECK CONDITION and the device's sense data (MEDIUM ERROR 11h; ILLEGAL REQUEST 21h for a read past the last block), no Bulk-Only reset.
- **Less data than asked for (section 6.7.2, case 5, Hi > Di):** the device sends what it has, may end it with a short packet and stalls Bulk-In, which stays halted until the host clears it; the host keeps the data received, clears the pipe and reads the status, whose residue says how much counts. 100 bytes of a READ(10) of one block, ended by a short packet: `C D i! ri S`; 512 bytes of two blocks with no short packet, the stall ending the transfer: `C D! ri S`; 32 KB of a 64 KB read, the device's data ending with the first of the pipe's two parts, the second stalled: `C D i! ri S`. Each: the request an error (a read short of its blocks; SCSI status GOOD checked in the first two) with the bytes received counted and kept (100, 512, 32,768), one pipe reset, no Bulk-Only reset, a good READ(10) after it; no halt left at the end. The text read is the USB-IF's Bulk-Only Transport 1.0 document, section 6.7.2, the device's requirements for cases 4 and 5 ("The device may end the transfer with a short packet. The device shall STALL the Bulk-In pipe.") and the host's ("On a STALL condition receiving data, then: The host shall accept the data received. The host shall clear the Bulk-In pipe.").
- **A stall:** the data stage's (`C D! ri S C D S`, one pipe reset, no Bulk-Only reset, the sense given); the status wrapper's once (`C D S! ri S`, the command a success); the status wrapper's twice (`C D S! ri S! ri X ri ro`: the pipe reset after each stall, then reset recovery); a good READ(10), `C D S`, after each.
- **Reset recovery (section 5.3.4):** a phase error (`C D S X ri ro`), a status wrapper of another tag (`C D S X ri ro`) and a command block wrapper stalled (`o! X ri ro`, the halt gone), each failing the request, the Bulk-Only reset before the two halts are cleared, the IN pipe's first; a good READ(10) after each.
- **A timeout:** a data stage never answered with the host's bound of 3 s (`C D? ai X ri ro`: the kept transfer ended by the pipe's abort, then reset recovery; the clock moved 3 s to under 6 s); a status wrapper never answered (`C D S? ai X ri ro`); a command block wrapper never answered with no bound asked, the core's 5 s (`C? ao X ri ro`); a data stage never answered with no bound asked, the core's 20 s for a stage (the clock moved 20 s to under 40 s); each failing the request, nothing left kept on the bus, a good READ(10) after it.
- **A detach:** the device gone at the command block wrapper (`C-gone`, the request answered as no device, no reset and no halt cleared after the answer that said gone, a later request answered as no device with nothing sent), while the data stage waits (`C D? gone`: the bus ends the kept transfer with the device, no recovery tried, a later TEST UNIT READY answered as no device with nothing sent), and at the status wrapper (`C D S-gone`); then the core's `Detach` and the adapter's unbind: the unit given back to the host, and in each case no memory, no lock, no queued DPC and no transfer left on the bus. A detach with the device still there leaves the same.
- **The kernel's own checks** run through all of it: no IRP sent or waited for with a lock held, an IRP never completed into the adapter with a lock held, a wait that could never end, a wait of more than an hour.

## Not read

- A second thread: the test's kernel makes none, so the executor's and the deferred thread's own behaviour is not read here, nor a detach begun while a wait is parked (the host's threads), nor `RdcuClWhStart` and `RdcuClWhStop` with this core.
- A reset of the device (`RdcuClDevReset`) with a command in flight, and the core's reset entries; the Bulk-Only proof reads reset recovery, which the class resets and halts of section 5.3.4 are, not a port reset.
- A real stack's answers: whether Windows 98's `RESET_PIPE` clears the device's halt (record 0031 has it as a guest reading), a bus driver's error codes for a stall or a gone device other than those the fake bus answers with; any system.
- A device that ends less data than asked for with a short packet and does not stall Bulk-In, which section 6.7.2 does not allow (case 5: "The device shall STALL the Bulk-In pipe"): the model did so at `1f633bc` and the attach read it then (`M C D S C S C D S C D S`, 341 checks, 0 failures), but no case arms it now.
- The CBI transport, UAS, more than one logical unit, a device of another speed, and the command sets of other peripheral device types.

The device model is the test's own and answers what the specification says; it is not any device's.

## The WDM host's own executor

Added to `tests/host/rdcumsbw.c`, for the recorded CD request of `storage-probe-98-me.md`, reading 14 (record 0034, section 2.12; question 956): `TestExecutor`, which starts the WDM host as a front end does, `RdcuClWhStart` over the URB adapter and the Bulk-Only device above, so that the executor `WhWorkThread` of `src/adapt/rdcuclwh.c` runs `RdcuMsClass`'s Attach, Work and Detach and its deferred thread runs as well. The test's kernel makes the two threads in this case alone: its `PsCreateSystemThread`, `PsTerminateSystemThread`, `ObReferenceObjectByHandle`, `ObDereferenceObject`, `ZwWaitForSingleObject` and both waits are replaced in `rdcumsbw.c`, the kernel's own kept under other names and called while no thread is made, so every other case runs as before. Each thread runs on a stack of its own (`tests/host/rdcuclfw.c`: Windows fibers, or `ucontext` under gcc), switched to only when the test's stack waits and the thread can go on (not yet started, or its wait satisfied or due), in turn; a thread whose wait is not satisfied parks and gives the test's stack its turn; when none can go on, the test's time passes to the first due. So the run is the same at every run, and threads never run at once.

What it reads, the requests given by `RdcuMsSubmit` from the test's stack as the storage side gives them (`rdcumsis.c`, `IsReq` and `IsSubmit`: no data where none moves, 18 bytes of sense room), each waited for on the test's stack for up to 30 s of the test's time, which only the executor's run of Work can end:

- the host started: Attach on the executor, the unit given to the host, two threads made;
- a READ DVD STRUCTURE (ADh) the device refuses: completed once, on the executor, CHECK CONDITION with ILLEGAL REQUEST 20h, the sense read from the device and kept by the core;
- the recorded request, REQUEST SENSE (03h) with an allocation length of 18, `Data` NULL and `DataLength` 0: completed once, on the executor, GOOD with no data moved and nothing sent to the device; the kept sense cleared by it (a REQUEST SENSE with a buffer after it says NO SENSE); the same with an allocation length of 0; and a REQUEST SENSE with a buffer after a refused READ DVD STRUCTURE given the kept ILLEGAL REQUEST 20h;
- a READ(10) after them, good, on the executor;
- `RdcuClWhStop`: both threads ended and joined, the unit given back at the detach, no memory, lock or DPC left.

| Leg | Result |
|---|---|
| `rdcumsbw.c`, MSVC 6.0 `/W3 /WX /Za /Od` and `/Za /O2` (`rdcuclfw.c` built apart, `/W3 /WX` without `/Za`), Open Watcom 2 `-w3 -we -ox`, WDK 7.1 amd64 `/W3 /WX /O2` | 374 checks, 0 failures each (240 of them `rdcuclwx.c`'s) |
| the same under gcc 32-bit (WSL, `-std=c89 -pedantic -Wall -Wextra -Werror -Wno-unused-parameter -Wno-long-long -D_XOPEN_SOURCE=600`) | 374 checks, 0 failures |
| `scripts/test-urbad.ps1`, every leg and altered copy | exit 0: `rdcuclwt.c` 561 checks and `rdcuclwx.c` 240 checks, 0 failures each, on every leg; altered copies 74 of 74, 47 of 47 and 12 of 12 caught |

The Bulk-Only proof's altered copies now count twelve: the eight before, and four this case catches: `submit-no-wake` (`RdcuMsSubmit` queues and wakes nothing), `wake-no-work` (`RdcuClWakeWork` sets the event and asks no Work), `work-no-complete` (Work runs a request and completes nothing) and `sense-kept` (REQUEST SENSE leaves the kept sense standing).

So for this request the unit core and the WDM host's executor answer on the build host, as the code reads; the first bullet of "Not read" above is read for the executor, the deferred thread, `RdcuClWhStart` and `RdcuClWhStop`, with threads that take turns at their waits. Still not read: threads that run at once; the storage side's IOP and the callback into the I/O Supervisor in `rdcumsiv.c` (`IvDone`), which only a guest runs (the side's completion up to its environment's `Done` is `rdcumsit.c`'s, over a fake core); a CD drive's own answers; where the guest of reading 14 waited. The CD leg has not passed in a guest.

## Task 0.10, read again for two images

`scripts/build-msfe.ps1` and `scripts/build-hidclass.ps1`, one run each on the same host, with the Windows 2000 DDK, the Windows 98 DDK's import libraries and WDK 7.1, rdc-usb-core's dev clone, this branch at `5cfc503` (the files these two scripts read are the same at `cf12716`: only the proof's test and script changed after it); each exit 0.

| Image | Size | Imports (counted from the image's table by a script of the scratch folder, not by the build) | The build's own check |
|---|---|---|---|
| `rdcumsc.sys` x86 | 33,728 bytes, SHA-256 `f78a424ac5451e2ba23c03e31387fea56b8d2b0ac595a7ddd712f647d1981afb` | 38 (`NTOSKRNL.EXE` 35, `HAL.DLL` 3, the name of the module in two spellings) | "OK: import check: 1 binaries within their lists and both Windows 98 floors" |
| `rdcumsc.sys` amd64 | 46,080 bytes, SHA-256 `680461a724b33a4e530bbfd4a60fbfc012a04d08e226edeb46340fa137b4936b` | 34 | "OK: import check: 1 amd64 binaries within their lists" (its own list; the Windows 98 lists are not read for amd64) |
| `hidclass.sys` x86 | 47,520 bytes, SHA-256 `63b5d6c88cb90e816e7a6813a028e0ed1fe2ddf1bab61e3f51fff64d664ce888` | 38 (`NTOSKRNL.EXE` 33, `HAL.DLL` 5) | "OK: import check: 1 binaries within their lists and both Windows 98 floors" |

Each link stamps its time, so the hashes are of these builds only. The check is `scripts/check-imports.ps1`, the two Windows 98 lists being `scripts/imports/win98-first.exports` and `win98-second.exports`; for `hidclass.sys` the build's other checks (the exports, every import declared by the Windows 98 DDK's own import libraries, every import a name both of rdc-winwdm's loaders give) are the script's own, as its header says; their output was not kept apart from the exit code 0. The earlier readings of `rdcumsc.sys` at an earlier commit are in `storage-front-end-image.md` (38 imports on x86 and 34 on amd64, the same counts).

Task 0.10 stays open: the images of the UAS and serial front ends are not built (and `rdcuuac1.sys`, `rdcupad.sys` and the VCOMM probe are as `import-lists.md` holds them). The images that are built now and held to both Windows 98 lists and their own lists are `rdcumsc.sys` (x86; amd64 against its own list), `hidclass.sys`, `rdcuuac1.sys`, `rdcupad.sys` and the probe's `rdcuser.sys`.
