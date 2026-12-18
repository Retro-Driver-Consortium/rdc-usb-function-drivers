# The UAS WDM front end's build-host and guest readings

What was run for design record 0037 (task 4.3, the first step of the UAS WDM front end, record 0030), on the build host: no guest, no machine, no emulator, no device. Later [guest readings](#guest-readings-task-47-r) are recorded below. Sources: this branch at `804403b`, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/basic/uas/rdcuasfd.c` | `99afa6139f4b922e73d54b4c85feba1caf0bcc86e0834c5f8996a42df0422196` |
| `src/basic/uas/rdcuaspd.c` | `a2238614044ca8b88e8410cb27670bc589f781a15cc589b3af8f136c7a438417` |
| `src/basic/uas/rdcuasfe.h` | `dba6bdd9c6df895c3642788708c23fcff211a7ccbf41a0cc0120a4bc395f8e5d` |
| `src/basic/uas/rdcuasfm.c` | `f8728e4f95079f134c2e7933c666a05aa8f12478e0191ad03d49028c53202720` |
| `src/basic/uas/rdcuasfm.h` | `240e7965f4cc838c87f43967bca7c6e123510dd5bc23bc9091dd69d5c9ab825c` |
| `src/basic/uas/rdcuaswp.c` | `410b037b1ac720d10d58fa32c91e529a00da5ea7a10d13275da5fdcd903bfbc4` |
| `src/basic/uas/rdcuaswp.h` | `8640cd3de50d21eaf659aabc17c3709a40dc593569f7acea0b9258f0dbdad911` |
| `src/basic/uas/rdcuas.inf` | `4d2a421d529fe9fb5ee286f722fb9622f990be68a9bc5fc070f1b4465e1dad33` |
| `tests/host/rdcuastw.c` | `37bae783325684c7e1ba957afc933b5be5e548ee12434b6179bb7658c2b08b8e` |
| `tests/host/rdcuastf.c` | `c94f4b11e53a74ee5285469dbbca1bca675e1bf6710e73c75a88b2649e9f0291` |
| `tests/host/rdcuaswt.c` | `9c58ef3de9f87391e00e73098a5861765ce42b60868a8bca0d22cc9b216d9234` |
| `tests/host/uaswdm/wdm.h` | `2694aab67dfc7790ce1e831ae924fa055a6dcf1331c3df2104aae08e246ca001` |
| `scripts/test-uasfe.ps1` | `7d85906553f5f7eb0e0be02c4e9ac7dddc91aebb90a28ec44e93851b5da94352` |
| `scripts/build-uasfe.ps1` | `34efeab0fa36675b42a0acd5f5289c9e00367723a673cbcd2fcbada96b41af4f` |

## The runs

One run of `scripts/test-uasfe.ps1` and `scripts/build-uasfe.ps1` at `804403b`, and of `scripts/test-uas.ps1` at `73b8607` (its files unchanged since), every leg built at the run, on a second build host with the same kits (MSVC 6.0, Open Watcom 2, the Windows 2000 DDK, the Windows 98 DDK's import libraries, WDK 7.1), rdc-usb-core's `rdcutypes.h` at the commit `scripts/core.commit` names:

| Run | Result |
|---|---|
| `scripts/test-uasfe.ps1`, MSVC 6.0 x86, C `/W4 /WX /Za /Od` | `rdcuastf` 70 checks, `rdcuaswt` 849 checks, 0 failures each |
| the same, C `/Za /O2` | the same counts, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | the same counts, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | the same counts, 0 failures |
| altered copies of `rdcuasfm.c` (11), `rdcuasfd.c` (16) and `rdcuaspd.c` (26), each built into the tests that link it with MSVC 6.0 `/Za /Od` | 53 of 53 caught |
| `scripts/test-uas.ps1 -Rebuild`, MSVC 6.0 and Open Watcom 2 | `rdcuastw` (the ids) exit 0 and no build warning on each; `rdcuasti`, `rdcuastd` and `rdcuastx` (1362 checks) exit 0, no build warning; engine mutants 55 of 55 and decision mutants 29 of 29 caught on each |
| `scripts/build-uasfe.ps1`, x86 (MSVC 6.0, the Windows 2000 DDK) | `rdcuas.sys` 45,536 bytes, SHA-256 `372452f2326ee6cfcf3a88480a004dc06d8fa8fb13cfbf01724950e0721e195d`; its headers and imports checked (exit 0): within `scripts/imports/rdcuas.imports` and both Windows 98 lists |
| the same, amd64 (WDK 7.1) | `rdcuas.sys` 61,952 bytes, SHA-256 `36bf05e2aa269de0056e9fcea1c1630600df32a803b3f22991d4b23041f5d72e`; within `rdcuas.amd64.imports` |

The import lists were drafted before the first build and rewritten at `c1c84f9` to the rows the images built at `73b8607` import, as `DUMPBIN /IMPORTS` (x86, 38 rows: 36 of `ntoskrnl.exe`, `KfAcquireSpinLock` and `KfReleaseSpinLock` of `hal.dll`) and `link /dump /imports` (amd64, 34 rows) list them; the images built at `ff7bac3` and at `804403b` import the same rows; every x86 row is in both Windows 98 lists. The images built at `630fd8a` and at `73b8607`, from the same source files, have the same sizes and other hashes, as the storage front end's differ from run to run (`docs/testing/storage-front-end-image.md`).

Beside them, on this build host under WSL with GCC (`-m32 -std=c89 -pedantic -Wall -Wextra`, and again with the address and undefined behaviour sanitizers, leak detection off, since the test keeps a KEPT request's record and devices on purpose), at `804403b`: `rdcuastw` 23 checks, `rdcuastf` 70 checks, `rdcuaswt` 849 checks, 0 failures and no warning each way; and each of the 53 altered copies built with GCC, each ending with a failed check or a fault. `python scripts/arrival-uas/uas_arrival.py check` at `4acde3b`: 0 failures, `rdcuaswp.c`, `rdcuaswp.h` and `rdcuastw.c` 0 differences.

Found by the runs and fixed before the counts above: with the sanitizers, an abort's record read after the engine had completed and freed it inside `RdcuUasAbort` (`UasPdWork` now takes the victim before the call); with the Windows 2000 DDK, `ZwWaitForSingleObject` undeclared (declared as `src/adapt/rdcuclwh.c` declares it); with Open Watcom 2, a comparison always false on x86 in the data's offset check, and the test's short property query not short where enums are one byte. Found by the independent review of `9bf216a` and fixed at `ff7bac3`: a request could join a unit's held list after the function device's stop or the unit's close had emptied it (admission is now checked under the same lock before the hold); the function device's removal deleted a unit whose own removal had not come (it is now cut off and left for its removal); the INF had no x64 install path. Found by the independent review of `49a3383` and fixed at `804403b`: an orphaned unit's removal read its IRP's stack after completing it (the decision now taken before; the test's completion now clears a completed IRP's stack); the bus relations were written into paged pool under the spin lock (gathered on the stack first); a unit's start succeeded where the engine refused to open the unit (it now fails).

## What the checks read

- **The ids** (`rdcuastw.c`): xHCI98's vectors of `UasBuildId`, the enumerator `RDCUUAS` (record 0037, section 4).
- **The field map** (`rdcuastf.c`): an SRB through `RdcuMsFsPlan` with `UasCdbDataDirection` into the engine's request, every field, each queue action with and without its flag, the timeout as given, the sense flag, a CDB of 16 bytes; the answer back with sense bounded by the SRB's buffer, a short transfer, the kept number and the unit core's; both status maps by every row, the two bits masked; the data's place in an MDL at its edges and a sum that would wrap.
- **The function device** (`rdcuaswt.c`): `DriverEntry`'s table; `AddDevice` and its two failures; the start passed down first, the host made with the engine's table and no settings and started with `RDCUCL_WH_IF_MATCH`, the thread made; the start's failures (the bus, the host's create, an attach refused or gone, the thread) leaving no host; two units' devices made and the relations invalidated once; the bus relations added to a list the request carried, each unit referenced, other relations passed down untouched; the stop with a request in the engine, a reset on the thread's list and a held request (each ended `NO_DEVICE`, the thread ended and its object let go, the host stopped and deleted, then passed down); a restart with unit 0 kept with the ids of its making, unit 1 withdrawn and unit 2 new, the thread's object reference made to fail; a withdrawn unit left out of the relations and deleted at its removal; a request after the stop to a unit whose queue is locked answered `NO_DEVICE`, not held; the surprise removal (the thread joined on its handle, the handle closed) and the removal, a unit whose removal had not come left, cut off, and deleted at its own later removal; power by `PoCallDriver`; system control down; another request refused; under VMM no unit device, each unit in the log, the bus relations passed down untouched.
- **A unit's device** (`rdcuaswt.c`): the device, hardware, compatible and instance ids and the description; the location text left with its status; the capabilities and another version refused; the target relation; the start opening the unit, a start the engine refuses failing with the unit left closed, the stop closing it `REQUEST_FLUSHED` and the surprise removal `NO_DEVICE`, its requests (a held one too) ended with that status, a request to the closed unit answered `NO_DEVICE` and not held, the unit admitting again once started; a command through an MDL at an offset (the system address plus the offset, one mapping), a mapped MDL not mapped again, no MDL, data past or before the MDL refused, a failed mapping answered busy, a CDB of 17 bytes refused, the engine's two refusals, no record; success, an error with sense (copied to the SRB's 32 bytes), a short transfer and a timeout, each IRP's status and bytes; a KEPT answer left pending, its record kept and its devices marked, counted in no wait of this driver's, the unit and function device not deleted at the removal; the hold (a request accepted before the lock running as queued, a later one held, a bypass passing, the unlock submitting the held one); an abort of a request in the engine on the thread, of a held request, and of none; the two resets and `RESET_BUS` on the thread, the flush of held and queued requests; claim and release, release queue, flush, shutdown, another function, no SRB; the property queries and the SCSI address; opens, closes and cleanups; no spin lock held over any call out or wait; no memory left but the kept record.

## Read again after the surprise-removal fixes

On the build host, `scripts/test-uasfe.ps1` with MSVC 6.0 (two legs) and Open Watcom 2, the WDK 7.1 amd64 leg not run (no `RDCU_WDK71`): before the change below, 70 and 865 checks with 0 failures on each leg and 56 of 57 altered copies caught, `pd-gone-srb` timing out at 60 s and again at 300 s: that copy lets the requests after the surprise removal onto the thread, and `TestAfterSurprise` then freed them while they were pending. `rdcuaswt.c` now ends the test (a failure, exit 1) where such a request is left pending, and the time limit's kill is followed by a bounded wait that fails the run if the copy is still alive; after it, 70 and 865 checks with 0 failures on each leg and 57 of 57 altered copies caught.

## Read again with the SCSI port number (record 0037, section 13)

On the second build machine, from `wt/uasdx` at `d3c97a5`, rdc-usb-core through a separate worktree at the pinned commit, the kits as `tools\` links: `scripts/test-uasfe.ps1`, `rdcuastf` 70 checks and `rdcuaswt` 1352 checks, 0 failures each, with MSVC 6.0 as C with /Za, with /O2, and with Open Watcom 2; 66 of 66 altered copies caught, none timed out (the nine of section 13 among them); the amd64 leg not run (no `RDCU_WDK71` in that run). `rdcuaswt.c`'s kernel now holds device names and a count of SCSI ports, and allows 16 threads in a run (8 before, which the new tests' function devices would pass). Single readings. An earlier run at `a7d98c8`, whose log was not kept, had two altered copies of section 13 that did not build under /WX (reshaped since) and `pd-hold-ignored` timed out; that the eight-thread limit caused the time-out is inferred, not read.

`scripts/build-uasfe.ps1` on the same machine at `d3c97a5`: x86 `rdcuas.sys` 51,264 bytes (`563f04b94e525c160acaf424d9696b6b33144a6515cee3926af97bfe3185a8a9`) and amd64 71,168 bytes (`a8ba94f6b8b47f47bfca17dc79ac1d742ce9688f083ff7cb669d5482f95dce0c`), both within their import lists, and x86 within both Windows 98 floors; with `-LogE9`, x86 51,328 bytes (`37ac6321056405b5fce2a7a4f82b22a21a34e488444fd1844f647e864782e230`), the image of the guest reading in `docs/testing/class-guest-rig.md`. Not staged.

## Read again with the refusals logged and paging reads taken (record 0037, section 14)

On the second build machine, from `wt/uasdx` at `86c20ae`, the core headers of the pinned commit unpacked beside it: `scripts/test-uasfe.ps1`, `rdcuastf` 70 checks and `rdcuaswt` 1394 checks, 0 failures each, with MSVC 6.0 as C with /Za, with /O2, and with Open Watcom 2; 70 of 70 altered copies caught, none timed out; the amd64 leg not run. An earlier run at `f048ca2` had `pd-hold-ignored` time out: with that copy a request the hold should keep reached the fake engine and the test freed it there (a use after free under the address sanitizer of a gcc build); the hold's and the aborts' tests now leave nothing in the engine before freeing, checked. `scripts/build-uasfe.ps1` at `86c20ae`: x86 51,840 bytes (`7777483e1dcdbcfbdf9b29d7236a951dbb10148e63983accfb94225e9f4025dd`) and amd64 72,192 bytes (`588920d4236cea780ed0723edea39f5097e739a5e41be952ba2649b3c7af8073`), both within their import lists, and x86 within both Windows 98 floors. Single readings.

## Read again with the function device's power (record 0037, section 15)

On the build host, from `wt/uaspwr`, the core headers of the pinned commit unpacked beside it, the kits as `tools\` links or given to the script: `scripts/test-uasfe.ps1` at `9f79f14`: `rdcuastf` 70 checks and `rdcuaswt` 2013 checks, 0 failures each, with MSVC 6.0 as C with /Za, with /O2, and with Open Watcom 2; 91 of 91 altered copies caught, none timed out (the 22 `fd-power-` copies among them); the amd64 leg not run (no `RDCU_WDK71`). An earlier run at `5c10c01` caught 90 of 91: `fd-power-up-not-cleared` did not build under /W4 /WX (an unreferenced parameter), reshaped at `9f79f14`; a run at `5952575` had the same with `fd-power-down-dropped`. `scripts/build-uasfe.ps1` at `5c10c01` (the driver's sources as at `9f79f14`): x86 `rdcuas.sys` 53,408 bytes (`ad9fb1792dd490074cecd600086f26ba6d1c899c3db71d500dddb6278f04ffa2`) and amd64 73,728 bytes (`51ab89b7b757f683774cc33d927f3f53d7d72ae45779b0eddc1c72e4f48a4fc8`), both within their import lists, x86 within both Windows 98 floors; no new import. Under WSL with GCC (`-m32 -std=c89 -pedantic -Wall -Wextra -Werror`): `rdcuaswt` 2013 checks, 0 failures at `5c10c01`, 1731 at `5952575` also with the address and undefined behaviour sanitizers (leak detection off), and each `fd-power-` altered copy ending with a failed check. Single readings; host-only, not read yet in a guest (task 4.3-R tracks the sleep and wake reading).

## Read again after the thread's join on 98 and ME (question 1003)

Record 0037, section 16. `rdcuaswt.c`'s small kernel answers WDM 1.10 or, for the new `TestJoin98`, 1.00 alone, and counts any wait on a thread's object or handle under 1.00 as a failure; a wait from the test on an event not signalled now runs every thread not ended once before it is counted as a failure, so that the thread can set its end event. Read: with 1.10 the stop waits on the thread's object and the surprise removal on its kept handle, once each, with no pause; with 1.00 (a function device under VMM) the stop returns with the thread ended by its event, one pause of 10 ms after the thread's end and before the host's stop, no wait on the object, the object let go; a restart with the object's reference made to fail, then the removal, returns with the thread ended, a second pause of 10 ms, no wait on the handle, the handle closed, the function device deleted.

On the build host, `scripts/test-uasfe.ps1` with MSVC 6.0 (two legs), Open Watcom 2 and the WDK 7.1 amd64 compiler: `rdcuastf` 70 checks and `rdcuaswt` 958 checks, 0 failures and no build warning on each of the four legs; 69 of 69 altered copies caught, none timed out, the eleven new ones (`fd-join-no-object`, `fd-join-98-object`, `fd-join-98-handle`, `fd-join-version`, `fd-join-pause-on-nt`, `fd-join-no-pause`, `fd-join-pause-short`, `fd-join-no-end-wait`, `fd-end-not-set`, `fd-end-not-initialized`, `fd-join-object-kept`, with `fd-join-no-handle` moved to the handle's wait in its new place) among them. A single run. Not read: the join on Windows 98 SE and ME (see the [release 1 test gaps](untested-release-1.md)), GCC under WSL.

## Read again with the later steps (record 0046)

On the build host, from `wt/uasfin` at `2790ab52` (class batch 17's `38ea927` and six commits), the kits as `tools\` links, rdc-usb-core beside the worktree: `scripts/test-uasfe.ps1`: `rdcuastf` 73 checks and `rdcuaswt` 3360 checks, 0 failures each, with MSVC 6.0 as C with /Za, with /O2, and with Open Watcom 2, and 3377 checks with WDK 7.1's amd64 compiler (its native-layout and 32-bit-process cases), 0 failures; 143 of 143 altered copies caught, none timed out. `rdcuaswt.c`'s kernel now has a device's own key, a control transfer on the executor, a program's buffers (the MDLs, their probe and a raise of it) and the IRQL its spin locks raise; its engine holds a unit's queue. The arrived pure part (`rdcuaswp.c`, `rdcuasdc.c`) is built in it at /W3, as its own suite builds it. Runs before the last fixes, each read: 89 of 91 (two copies that did not build under /W4 /WX, reshaped); 138 of 143 (one copy equivalent, removed; a join on a thread's handle no longer read after more starts, and two pass-through copies that a test did not reach, the tests changed).

`scripts/test-uas.ps1` at `2790ab52`, MSVC 6.0 and Open Watcom 2: `rdcuasti` 142, `rdcuastw` 327 (the pass-through and SMART vectors as they arrived), `rdcuastd` 173 and `rdcuastx` 2122 checks, 0 failures, no build warning; 29 of 29 altered copies of the decisions and 102 of 102 of the engine caught on each compiler. `python scripts/arrival-uas/uas_arrival.py check`: 84 ranges, 64 edits, every destination 0 differences, the engine map 0 failures.

`scripts/build-uasfe.ps1` at `2790ab52`: x86 `rdcuas.sys` 64,224 bytes (`df05386849f422872a3d5258e9ddb119796acb60cc72e192713df9df38dda7cc`) and amd64 87,040 bytes (`8761b2e015fdc44e7fe924724cca91bd9fa263f74e77cd198acd159c8b42bf31`), both within their import lists (new: `IoOpenDeviceRegistryKey`, `ZwQueryValueKey`, `IoAllocateMdl`, `IoFreeMdl`, `MmProbeAndLockPages`, `MmUnlockPages`; on x86 also `KeGetCurrentIrql`, `KeGetCurrentThread`, `RtlUnwind`; on amd64 `IoIs32bitProcess`, `__C_specific_handler`), x86 within both Windows 98 floors. Single build-host readings. Later guest readings include the XP pass-through and SMART case below and the [task 4.7-R transfer-policy readings](#guest-readings-task-47-r).

## Read again with the bus's records (record 0037, sections 17.5 and 17.6)

On the build host, from `wt/uaspt` (class `wt/batch21` at `3af9b505` and this branch's commits), the kits as `tools\` links, rdc-usb-core's `dev` checkout given by `-CoreDir`. New: `src/basic/uas/rdcuasbr.c` and `rdcuasbr.h`, the bus's telemetry and failure records and which to send; in `rdcuasfd.c` the thread's pass each second and its send by `IOCTL_RDCU_TELEMETRY` in a request block of its own (`FdTelePass`, `FdTeleSend`, `FdTeleDone`, `FdTeleNew`); `rdcuaspd.c` flags a program's requests `RDCUUAS_RF_PROGRAM`.

`tests/host/rdcuastb.c` (new, 81 checks): the telemetry's 41 words against the bus's layout, its sequence, a counter that moves alone sent, a send that failed sent again, a bus that does not know it ending the sends; the failure record's header, version 2 at 180 bytes, an entry's four words as `UasFailPack` lays them out, its second, a unit's refusal bits at its unit number (5) rather than its place, unwritten entries (event 0) left 0, ten failures with the ring as the core holds it, a count that wraps past 0xFFFFFFFF still sending the eight entries held with their seconds, a send answered busy sent again; the turns: with the telemetry changing at every send, a failure noted on the failures' turn goes at once and one noted just after a failure send goes after one telemetry, 3 failure sends and 17 telemetry in 20; version 2 refused then version 1 (144 bytes, no times, no bits), version 1 refused ending the failures but not the telemetry, an unknown answer ending the failures, a refused telemetry tried again; a new bind sending the telemetry in full and the new empty ring once, the refusals kept.

`tests/host/rdcuaswt.c`'s new `TestTelemetry`, over its small kernel (which now has an interrupt time that moves only as waits end by their timeouts, the thread's one-second wait yielding unless the test lets seconds pass, `IoInitializeIrp`, `IoCancelIrp` and the bus's answers to the request): nothing sent in the first second, even when the thread is woken; then the telemetry with the engine's counts, then the empty ring, then nothing while nothing changes, a pass each second; a failure sent the next second with its second; nothing while the device is set below working; after a stop and start the telemetry in full and the empty ring that replaces the earlier one; a send held below cancelled after 5 s, its cancel completing it, sent again the next second; a send whose cancel never ends given up after 5 s more, the block kept, nothing sent again and the thread's wait no longer bounded, the stop returning with the send outstanding, no block made at the next start, the block freed by the send's late completion after the removal; a bus that is not this project's answering `STATUS_INVALID_DEVICE_REQUEST` sent one telemetry and then nothing.

`scripts/test-uasfe.ps1` (single reading): `rdcuastf` 73, `rdcuaswt` 4,662 and `rdcuastb` 81 checks, 0 failures each, with MSVC 6.0 as C with /Za, with /O2, and with Open Watcom 2; with WDK 7.1's amd64 compiler 73, 4,418 and 81, 0 failures; 197 of 197 altered copies caught, none timed out (`rdcuaswt` has fewer cases on amd64, its 98 side not built there). A first run found `rdcuaswt.c` using a constant suffix MSVC 6.0 lacks and the test kernel's `IoSizeOfIrp` leaving its argument unread, and two earlier altered copies whose fragments the change had moved (`fd-power-resume-while-low`, now unique again by a local of its own name in `FdTelePass`; `pd-pt-past-hold`, now on the request's new flag), and `fd-tele-no-pass` not building (an unreferenced function), now `(void)FdTelePass;`; each fixed before the run above.

Twenty new altered copies, eleven of `rdcuasbr.c`, eight of `rdcuasfd.c` and one of `rdcuaspd.c`, each caught with gcc by a runner outside the repository that applies the script's edits (single readings): `br-no-turn`, `br-bind-not-owed`, `br-v1-never`, `br-off-on-busy`, `br-teleoff-any`, `br-sequence-compared`, `br-ata-by-place`, `br-times-in-v1`, `br-unwritten-packed`, `br-skip-by-count` (the entries chosen by the count, which a wrapped count then hides), `br-sent-count`, `fd-tele-no-pass`, `fd-tele-when-low`, `fd-tele-sooner`, `fd-tele-no-cancel`, `fd-tele-never-given-up`, `fd-tele-orphan-kept`, `fd-tele-not-bound`, `fd-tele-block-kept`, `pd-not-program`. `fd-tele-sooner` was first not caught (a pass comes only after a wake, and the test let no wake come in the first second); the test now wakes the thread then.

`scripts/build-uasfe.ps1` (single reading): x86 `rdcuas.sys` 100,224 bytes (`54226d0e37aa1b1c98054a2b47e9f3da673610d1212c4070fa993954f33ba758`) within its list and both Windows 98 floors, amd64 91,648 bytes (`6a4ca276ac24cf134c735dde8c1c9aa02d07b336e4b9f9fca9923e1c6f730db4`) within its list; no new import. `scripts/test-storage.ps1` (no storage file changed): every suite 0 failures on MSVC 6.0 and Open Watcom 2, `rdcumste` with one build warning on each (this branch changes no storage file; not compared with a run before the branch).

The test kernel runs the completion, the cancel and a late completion one after another; a completion racing the waiter's timeout on another processor is not read. Host-only. The [release 1 test gaps](untested-release-1.md) list the unread guest case `uaspt-xp-xhci-fail`.

## Read again with the class match at a non-zero alternate (record 0029, section 9.8)

On the build host, with the real Transcend StoreJet's descriptors held in `tests/host/rdcusjcf.h` (single readings):

- `scripts/test-mswd.ps1`: `rdcumswt` 1121 checks with 0 failures on MSVC 6.0 (two legs) and Open Watcom 2, 1029 on WDK 7.1 amd64; 76 of 76 altered copies caught, `match-alternate` (the second pass removed) and `match-preference` (one pass over every alternate) among them.
- `scripts/test-uas.ps1`: `rdcuastx` 2261 checks with 0 failures on MSVC 6.0 and Open Watcom 2, the StoreJet passed through the matcher before Attach at SuperSpeed and at High Speed; 118 of 118 altered copies of the engine and 29 of 29 others caught on each.
- `scripts/test-urbad.ps1`: `rdcuclwt` 759, `rdcuclwx` 499, `rdcumsbw` 642 and `rdcumdwt` 558 checks with 0 failures on each leg; `rdcuclwx` reads the match giving interface 0, SELECT_CONFIGURATION at alternate 0 and SELECT_INTERFACE at alternate 1 with four pipes.
- `scripts/test-uasfe.ps1`: `rdcuastf` 73, `rdcuaswt` 4663 (4418 on WDK 7.1 amd64) and `rdcuastb` 81 checks with 0 failures; 197 of 197 altered copies caught. `scripts/test-aufw.ps1` and `scripts/test-videosm.ps1`, which build the matcher too: 0 failures, every altered copy caught.
- `scripts/check-text.ps1`, `check-lists.ps1`, `check-core.ps1` and `check-suites.py` pass.

With `rdcuclwm.c` put back as it was before the change, the new cases fail: six in `rdcumswt` on every leg (the alternate 1 under a Bulk-Only alternate 0, the StoreJet at SuperSpeed and at High Speed, the order among non-zero alternates, a later one within the set, and a table with no rows and no alternate 0 in the set), the StoreJet attach at both speeds in `rdcuastx`, and the StoreJet case in `rdcuclwx`. With one pass over every alternate in configuration order, `rdcumswt` fails only its preference case (alternate 0 of interface 2 before an earlier alternate 1).

`scripts/build-uasfe.ps1` (single reading): x86 `rdcuas.sys` 105,888 bytes (`985475f0c0ce3667fe3b61fc7afa92d698ef2cecc0dccf7871f44317d54feffa`) within its list and both Windows 98 floors, amd64 97,792 bytes (`b6925a92f562f87a6f071030fc01a750afc4f830cdcc2fcfe41e1c3c4da7c5e1`) within its list; with `-LogE9`, x86 106,336 bytes, amd64 97,792 bytes. The later [High Speed guest readings with the real drive](#real-drive-high-speed-passes) passed. Release 2 task 4.8 tracks the physical drive's streamed SuperSpeed UAS readings.

## Read again with the High Speed fit (record 0052)

Build host, the tree of `wt/uasfix2` with rdc-usb-core at `e83c301f` (`scripts/core.commit`); single readings.

- `scripts/test-urbad.ps1`: `rdcuclwt` 777 checks (18 more, `RdcuClAuFitHighBulk`), `rdcuclwx` 510 (the bind of 1024-byte bulk endpoints on a bus that answers High Speed: `SELECT_CONFIGURATION` carries the fitted configuration and the core reads it; no answer and companions leave it), `rdcumsbw` 653 and `rdcumdwt` 569, 0 failures on MSVC 6.0 (C, `/O2`, C++), Open Watcom 2 and WDK 7.1 amd64; altered copies 97 of 97 (six of the fit), the kernel part's 116 of 116 (two of the fit's call), the Bulk-Only proof's 12 of 12 and the MIDI glue's 13 of 13 caught.
- `scripts/test-uas.ps1`: `rdcuastx` 2291 checks with 0 failures on MSVC 6.0 and Open Watcom 2 (the StoreJet's SuperSpeed configuration at High Speed refused with nothing selected, one UAS pipe at 513 refused, a Bulk-Only pipe at 1024 beside UAS pipes at 512 attached); engine mutants 121 of 121 caught on each (three of the High Speed check; `high-512-refused` is caught by the suite's crash once every High Speed attach is refused), 29 of 29 others.
- `scripts/test-uasfe.ps1`: `rdcuastf` 73, `rdcuaswt` 4663 (4418 on WDK 7.1 amd64) and `rdcuastb` 81 checks, 0 failures; 197 of 197 altered copies caught. `scripts/test-mswd.ps1`: `rdcumswt` 1121 (1029 amd64), 0 failures, 76, 7 and 5 altered copies caught. `scripts/test-aufw.ps1` 585 checks and `scripts/test-printer.ps1` 1025 and 10877, 0 failures, their altered copies caught.
- `scripts/build-urbad.ps1`, `scripts/build-uasfe.ps1` and `build-uasfe.ps1 -LogE9`: built, imports within their lists and both Windows 98 floors; x86 `rdcuas.sys` 106,112 bytes (`684335d2536b0740ccc7d71dd2a1e5de20222c36b194cb4552db22b345216786`), amd64 97,792 bytes; the `-LogE9` x86 image 106,560 bytes (`674a039fcdbe863b0c6295c7c40607712ff43af00e2af3329d980194277b6e18`).
- `scripts/check-uasinf.py --self-test`: the INF's check (`docs/testing/uas-inf.md`).

A guest, single reading on an emulator: Windows XP SP3 on QEMU with qemu-xhci and QEMU's `usb-uas` with one `scsi-hd`, the class rig's case `uasf2` (function-drivers' rig at the commit that passes the package installer's exit 3), rdc-usb-windows's release candidate package installed first by its `RDCUINST.EXE` (exit 3, installed with a restart needed), then the branch's `-LogE9` x86 `rdcuas.sys` and an earlier form of its `rdcuas.inf` that also listed eleven drives by hardware id (the list since withdrawn by the maintainers' decision, record 0052, section 2; the class line the same): the INF installed (`install-sys`, `install-inf`), the engine bound with streams, one unit started, a file written and read back on the drive, `RdcUsbUasNoAtaPassThrough` set to 1 and read at a cold start, the pass-through and SMART answers of the setting, no ATA PASS-THROUGH reaching QEMU: every check passed, rig exit 0. `usb-uas` has UAS at alternate 0, so the class line bound it.

This run used the earlier INF and an emulated drive. It did not read the adapter's fit on a bus that reports High Speed with a SuperSpeed configuration. See the later [xHCI guest readings](#guest-readings-task-47-r) and [real-drive EHCI readings](#real-drive-high-speed-passes).

## Remaining first-step guest readings

Question 1341 closed task 4.3-R on the S4 emulator readings. The [release 1 test gaps](untested-release-1.md) list the unread front-end jobs, unchanged-epoch S3 wake, thread exit and telemetry cases. A second processor was outside the first-step readings. The guest disk readings below cover the tested configurations, including the single UAS disk through the I/O Supervisor on each of Windows 98 SE and ME and the [Windows ME mixed-storage readings](#windows-me-mixed-storage-task-46-r). Tasks 4.5-R and 4.6-R track the remaining release 1 settings, pass-through and I/O Supervisor cases. Task 4.7-R records the completed release 1 command-size readings below.


## The policy, device transfer limit and notes (task 4.5)

Record 0046, section 4, questions 1020 and 1240. Completed build-host
runs with the fake lower device and registry, no guest or real drive.

`scripts/test-uasfe.ps1`: `rdcuastw` 406, `rdcuastf` 73, `rdcuaswt` 7323
and `rdcuastb` 81 checks on MSVC 6.0 without optimization and with
optimization, and on Open Watcom 2; on WDK 7.1 amd64 the same except
`rdcuaswt` 6970. All have 0 failures. All 221 of 221 altered copies were
caught, 0 timed out, with the altered copies run one at a time. The run
without altered copies reports the same per-test counts and 0 failures
on each compiler leg.

The front-end cases cover the policy's success, both unsupported statuses,
refusal, transport failure, a malformed success, and a timeout whose cancel
never ends, its reply storage written and completed after start and stop
have returned and that completion freeing the request's own allocation.
They read absent, wrongly typed, wrongly sized, out-of-range and valid
device values, rounding at a tie and a valid value without a bus answer
among them; all five notes and a key that cannot open; the policy source
and counters in the telemetry; and `MaximumTransferLength` against the
64 KiB adapter and a smaller 32 KiB engine. The host test stops at its
first failed check, so that a broken ownership rule does not let later
cases follow freed objects, and keeps system fault dialogs off so that a
faulting altered copy exits.

[Task 4.7-R](#guest-readings-task-47-r) read the device transfer limit
and all five registry notes. On the XP and 7 baseline legs,
`RdcUsbUasCommandBytes` was 2097152, `RdcUsbUasDeviceLimit` and
`RdcUsbUasDeviceLimitWhy` were 0 and `RdcUsbUasCommandSource` was 1
(bus). On the XP override leg, the effective bytes and device limit
were both 1048576, the limit disposition was 1 and the source was 5
(device). The Windows 98 SE and ME registry exports carried the same
five notes with 65536 effective bytes, limit and disposition 0, and
source 1. `RdcUsbUasCommandStatus` was 0 in all five readings.

Task 4.5-R still calls for the XP SP3 settings and SCSI and ATA
pass-through case over xHCI (`uasfin-xp-xhci-f2`). Its other unread
cases are the XP SP3 serial instance id, settings and pass-through
(`uasfin-xp-xhci-f1`), settings from the Windows 98 SE hardware key
(`uasfin-98se-xhci-f3`), and native and 32-bit pass-through on Windows
10 x64 (`uasfin-w10x64-xhci-f4`).

`scripts/build-uasfe.ps1`: one build of both architectures, with the
import checks passing: x86 within its allowlist and both Windows 98
floors, amd64 within its allowlist. The registry imports are in both
held Windows 98 export lists.

| Image | Bytes | SHA-256 |
|---|---:|---|
| x86 `rdcuas.sys` | 107904 | `90182e5496097b80a12e766af317781911fa5becb1e9139b48688756773fe31b` |
| x86 `rdcuasio.pdr` | 6509 | `110418a01dabadc77c091fe76e843d9472dc50cb8d6e8cd736bfeea924a3cc00` |
| amd64 `rdcuas.sys` | 100352 | `5994f1e70a95996cca0bd155241180836969e6ff701a58108412ad00135de846` |

Other completed runs:

| Run | Checks and results |
|---|---|
| `scripts/test-uas.ps1` | MSVC 6.0 and Open Watcom 2: `rdcuasti` 142, `rdcuastw` 406, `rdcuastd` 183, `rdcuastx` 2261, all 0 failures and 0 build warnings; 118/118 engine and 29/29 decision altered copies caught on each |
| `scripts/test-msxp.ps1` | MSVC 6.0 and Open Watcom 2: `rdcumsxt` 113, `rdcuasmt` 93, `rdcumsin` 11 and its UAS-names build 11, all 0 failures; 45/45 altered copies caught, 0 timed out |
| `scripts/test-urbad.ps1` | `rdcuclwt` 759, `rdcuclwx` 499, `rdcumsbw` 642, `rdcumdwt` 600 on each applicable compiler leg, all 0 failures; pure 91/91, kernel 114/114, Bulk-Only proof 12/12 and MIDI glue 15/15 altered copies caught |
| Arrival check | 12 candidate files, 69687 code tokens, 12635 source lines, 0 differences; every arrived destination 0 differences, range check 0 failures, engine map 192 functions placed and 0 failures |
| `scripts/check-text.ps1` | 1075 files, all ASCII with CRLF |
| `scripts/check-lists.ps1` | 58 ticked tasks, summaries agree, every task number held once |
| `scripts/check-settings.py` | Exit 0, no errors |

## The preselection transfer size (task 4.7)

The host readings exercised the unsupported, malformed, refused and
failed policy replies, a valid 512 KiB and 2 MiB reply, and device values
of 65535, 2097120, 1000000 and the 67584 tie. Their effective sizes with
an answered bus were 64 KiB, 2 MiB, 999424 bytes and 69632 bytes,
respectively. The WDM and storage front ends were read with their VMM
probe set for the I/O Supervisor and gave it 64 KiB. The adapter carried
the chosen size through configuration, alternate selection, the query
and stream admission. A 2 MiB transfer went through one URB on a stream.
One byte above the chosen size was refused. The storage unit core split
reads at the chosen size, and the NT virtual port's capability query
reported the matching byte and page limits with one UAS target.

All compiler legs below completed with zero host check failures. Counts
for altered copies follow each script's compiler selection.

| Run | Compiler legs and check counts | Altered copies caught |
|---|---|---|
| `scripts/test-uasfe.ps1` | MSVC 6.0 unoptimized and optimized, Open Watcom 2 and WDK 7.1 amd64: `rdcuastw` 406, `rdcuastf` 73, `rdcuastb` 81 each. `rdcuaswt` 7897 on each x86 leg and 7452 on amd64 | 223/223, 0 timed out |
| `scripts/test-uas.ps1` | MSVC 6.0 and Open Watcom 2: `rdcuasti` 142, `rdcuastw` 406, `rdcuastd` 183, `rdcuastx` 2345 each | 122/122 engine and 29/29 decision copies per compiler |
| `scripts/test-urbad.ps1` | Each applicable MSVC 6.0, Open Watcom 2 and WDK 7.1 amd64 leg: `rdcuclwt` 778, `rdcuclwx` 558, `rdcumsbw` 701, `rdcumdwt` 667 | 97/97 pure, 122/122 kernel, 12/12 Bulk-Only proof, 16/16 MIDI glue |
| `scripts/test-msxp.ps1` | MSVC 6.0 and Open Watcom 2: `rdcumsxt` 131, `rdcuasmt` 93 and both names builds 11 each | 46/46, 0 timed out |
| `scripts/test-msnt.ps1` | MSVC 6.0 unoptimized and optimized and Open Watcom 2: 2966 each | 65/65 |
| `scripts/test-mswd.ps1` | MSVC 6.0 unoptimized and optimized and Open Watcom 2: 4111 each. WDK 7.1 amd64: 1248 | 92/92 front end, 7/7 side and 5/5 port driver |
| `scripts/test-msfe.ps1` | Each MSVC 6.0, Open Watcom 2 and WDK 7.1 amd64 SRB leg: 68 | 30/30 SRB |
| `scripts/test-msis.ps1` | MSVC 6.0 unoptimized and optimized, Open Watcom 2 and WDK 7.1 amd64: 410 each | 137/137 |
| `scripts/test-rtsx.ps1` | MSVC 6.0 unoptimized and optimized, Open Watcom 2 and WDK 7.1 amd64: 536 each | 32/32 |

`scripts/build-uasfe.ps1` and `scripts/build-msfe.ps1` built both
architectures and their x86 port driver files. Both x86 import checks
passed the Windows 98 First Edition and Second Edition lists. Both
amd64 images passed their import lists, and the storage x86 build
passed the Windows 95 shim import check.

The UAS arrival check compared 12 candidate files, 69687 tokens and
12635 source lines, and placed 192 engine functions, with zero
differences or failures. The storage arrival check matched the changed
unit core. Its two differences in the slot layer and its header, for
`UsbScsiSlotUnit`, also occur in the parent tree. The lists, text and
settings checks passed.

## Guest readings (task 4.7-R)

Five single QEMU emulator readings, each with xHCI and one UAS LUN.
On Windows 2000, XP and 7, the `uasbig` case of
`tests/guests/winwdm/run_clswdm.py` used `rdcuas.sys` built with
`-LogE9` from merge `ff7a4248`. The chosen command size was 1 MiB.
The rdc-usb-windows package's `rdcuxhci.sys` had SHA-256
`bfbf7a92453066983f933753d196542b359ac1ee95532b7e04bde017f5a5a506`.
The Windows 98 Second Edition and ME runs used the rig at
rdc-usb-function-drivers dev `b9198b0c`, which reads the UAS disk
through the I/O Supervisor (IOS) bridge.

| Guest | `RdcUsbUasCommandBytes` | SCSI trace after firmware | Content | Log |
|---|---:|---|---|---|
| Windows 2000 | 1048576 | 161 block reads/writes, largest 1048576 bytes | 4 MiB unbuffered copy and compare passed | `uas47-uasbig-2000-xhci.log` |
| Windows XP | 1048576 | 139 block reads/writes, largest 1048576 bytes | 4 MiB unbuffered copy and compare passed | `uas47-uasbig-xp-xhci.log` |
| Windows 7 | 1048576 | 140 block reads/writes, largest 1048576 bytes | 4 MiB unbuffered copy and compare passed | `uas47-uasbig-7-xhci.log` |
| Windows 98 Second Edition | 65536 | 316 commands, 300 block reads/writes, largest 4096 bytes | 1 MiB copy and compare passed on E: | `uas47r-uasbig-98se-xhci-r3.log` |
| Windows ME | 65536 | 312 commands, 305 block reads/writes, largest 4096 bytes | 1 MiB copy and compare passed on E: | `uas47r-uasbig-me-xhci-r3.log` |

On both Windows 9x guests the engine bound with a 65536-byte ceiling
and the IOS child `RDCUUAS\IOSDISK` started with problem code 0.
The rig copied 1 MiB to E: and back with `COPY /B` and verified the
returned file with `FC /B`. The guest I/O reached 4 KiB. No command
reached or exceeded the 64 KiB ceiling.

The earlier Windows 98 Second Edition attempts
(`uas47-uasbig-98se-xhci.log` and `uas47r-uasbig-98se-xhci.log`)
hit harness faults in the installation wizard before the UAS engine
could bind. The rdc-usb-windows harness fixes `481b5046` and `938f9780`
resolved those faults in the earlier `uas47r-uasbig-98se-xhci-r2.log` run.

### The 2 MiB policy and command trace

Five single QEMU emulator readings used the emulated usb-uas device with
one LUN on RDC xHCI. The `uasbig` rig at `9de54601` used `rdcuas.sys`
built with `-LogE9` on `e3137752`, based on development commit
`19ae5b56`. The class image's SHA-256 was
`092efd69fec2541bbedb3771bfed3de61336842839c33a52fa4ee7e2d6f5448f`.
The controller image had the SHA-256 recorded for the 1 MiB readings
above. The queue harness checks QEMU's `ACCEL` lines and requires WHPX on
every boot for the XP and 7 readings. A standalone scorer pass verifies
the registry, command trace and content evidence. The queue verdict
supplies the accelerator check.

On XP and 7 the rig set `RdcUsbMaxTransferKB` to 2048 in the RDC xHCI
controller's driver key and read the value after restart. The override
leg also set `MaximumTransferLength` to 1048576 for `46F4:0003` and
issued the same 2 MiB unbuffered requests as the other NT legs. The
device notes named the bus as the source on the XP and 7 baseline legs and
the device as the source on the override leg. The device note value 0
means the override was absent.

QEMU's trace pairs each Command IU tag with its parsed SCSI length.
To count a completed command at the largest size, the scorer requires
USB data copies totaling that length and successful completion with zero
residue on the same tag. The control runs check the 64 KiB effective cap
against every post-firmware command in the trace.

| Guest | Accelerator | Controller policy (KiB) | Device value (bytes) | Effective cap (bytes) | Largest completed command (bytes) | Content | Queue log lines |
|---|---|---:|---:|---:|---|---|---|
| Windows XP SP3 | WHPX | 2048 | 0 | 2097152 | 2097152, tag 0xe, opcode 0x2a | 4 MiB compare, 2 MiB requests | r1fd-q30-xp-r3.log:97-99 |
| Windows 7 | WHPX | 2048 | 0 | 2097152 | 2097152, tag 0xb, opcode 0x2a | 4 MiB compare, 2 MiB requests | r1fd-q30-7-r3.log:100-102 |
| Windows XP SP3, device override | WHPX | 2048 | 1048576 | 1048576 | 1048576, tag 0xe, opcode 0x2a | 4 MiB compare, 2 MiB requests | r1fd-q30-xp-override-r4.log:97-99 |
| Windows 98 Second Edition | TCG | Not read | 0 | 65536 | 8192, tag 0x2, opcode 0x2a | 1 MiB IOS copy and compare | r1fd-q30-98se-r3.log:109-111 |
| Windows ME | TCG | Not read | 0 | 65536 | 8192, tag 0x3, opcode 0x2a | 1 MiB IOS copy and compare | r1fd-q30-me-r3.log:95-97 |

The XP override also completed a 1048576-byte command and compared the
4 MiB file on TCG. That diagnostic run failed the required WHPX check
(r1fd-q30-xp-override-r3.log:99-110).

The outstanding Windows 95 OSR2, Windows 98 first edition and Windows NT
readings over RDC xHCI are in the [later-release list](later-release.md)
(roadmap question 1345).

## Windows ME mixed storage (task 4.6-R)

Task 4.6-R ([record 0047](../design/0047-uas-units-on-98-and-me.md))
read two UAS units alongside a separate Bulk-Only disk in the G19
`ios-mixed` case (`ios-mixed.py wdm --case uasbig --system me
--controller xhci`). The Windows ME guest booted from an overlay of
`winme-stock-base.qcow2` on QEMU i386 with TCG, machine `pc`, a
Pentium III CPU and 256 MiB of RAM. The RDC xHCI driver
(`rdcuxhci.sys`) bound to `qemu-xhci`. Port 1 held a `usb-uas`
device with LUNs 0 and 1, and port 2 held a separate `usb-bot` disk.
The devices were emulated. Each disk had its own FAT16 backing image.
IOS loaded `RDCUASIO.PDR` for UAS and `RDCUMSIO.PDR` for Bulk-Only.
The rig staged `RDCUAS.INF` and `RDCUASIO.INF`. Its test INFs
`RDCUMST.INF` and `RDCUMSPC.INF` bound the Bulk-Only device and IOS
child. This fixture exercised the RDC BOT driver on ME.

The guest located LUN 0 by the presence of `TESTDATA.BIN` and
compared the `UASLUN1.BIN` and `BOTDISK.BIN` markers on their assigned
drives. It copied the 1 MiB `RAND.BIN` fixture to `UASBIG.BIN` on LUN 0,
copied it back to the system disk as `UASBACK.BIN` and compared it
byte for byte. It wrote and compared the same payload as `RAND2.BIN`
on LUN 1 and as `RAND3.BIN` on the Bulk-Only disk. After the run the
host followed those two files' FAT chains on their assigned images and
compared the bytes to the fixture. The LUN 0 content check was in-guest.

The staged driver images common to the readings used these SHA-256 values.

| Driver | SHA-256 |
|---|---|
| `rdcuxhci.sys` | `bfbf7a92453066983f933753d196542b359ac1ee95532b7e04bde017f5a5a506` |
| `RDCUASIO.PDR` | `110418a01dabadc77c091fe76e843d9472dc50cb8d6e8cd736bfeea924a3cc00` |
| `RDCUMSIO.PDR` | `3657f894ad85fcef1b8499d6bf7b09ce5fac0d72a20ad3b2f4fff3f4a8d2a19c` |

`RDCUAS.SYS` had SHA-256
`ac492b437432b7c89e59a9c09d287537a36e1d15f1f8566084b9b16fe9057dc3`
in all runs below except `sf-g19-me-xhci-ios-mixed-fx-r2`, which used
`fb5e41e7a1141cf052007a273f71337a315ea3458f5e3bd501afec58ff66cff0`.

### Original BOT binary and traces

The original x86 `RDCUMSC.SYS` came from the G22 rtsx package at
`99b593792cecab435520898c3d2c1aa2a5ca5448` (SHA-256
`ec5e680f7e8ee5e46ee6cc7f255e789a5db74c5fbd2c324c494fcda31ef61c3c`).
The IOS probe used an x86 LogE9 build from the same source with
diagnostics added (SHA-256
`a6fc9cf907dd2b8d1b561b09953eae22bef145444b4ae280d609048af504f27a`).
The probe build reproduced the original PDR byte for byte.

Each row is a single emulator reading. All five started both UAS IOS
units and sent commands to both LUNs over streams. The UAS driver
reported a command ceiling of 65536 bytes. All three guest drive and
content checks passed in each run. The readback columns give host
bytes read out of the expected 1048576 per file. The result gives
the rig verdict and queue exit code.

| Guest queue job (log basename) | BOT binary and trace | UAS LUN 0, UAS LUN 1, Bulk-Only | RAND2.BIN | RAND3.BIN | Elapsed | Result |
|---|---|---|---:|---:|---:|---|
| `sf-g19-me-xhci-ios-mixed-fx-r2` | Original | G:, F:, H: | 1048576 | 8192 | 916 s | FAIL (exit 1) |
| `sf-g19-me-xhci-ios-mixed-fx-r2-fix5` | Original | H:, G:, F: | 1048576 | 8192 | 762 s | FAIL (exit 1) |
| `sf-g19-me-xhci-ios-mixed-baseline-trace-fix7` | Original, sector trace | H:, G:, F: | 1048576 | 1048576 | 866 s | PASS (exit 0) |
| `sf-g19-me-xhci-ios-mixed-baseline-trace-r2-fix7` | Original, sector trace | G:, H:, F: | 1048576 | 8192 | 888 s | FAIL (exit 1) |
| `sf-g19-me-xhci-ios-mixed-ios-trace-r3-fix7` | IOS probe, sector trace | H:, G:, F: | 1048576 | 8192 | 785 s | FAIL (exit 1) |

The initial `sf-g19-me-xhci-ios-mixed-fx` run stopped after installation
with a harness argument error. The first IOS probe submission
(`sf-g19-me-xhci-ios-mixed-ios-trace-fix7`) had a missing wrapper command,
and the retry (`sf-g19-me-xhci-ios-mixed-ios-trace-r2-fix7`) was cancelled
before launch. Those attempts produced no mixed I/O evidence.

In the two saved images from the original unmodified fixture runs,
the `RAND3.BIN` root entry at LBA 568 gave size 1048576 and
starting cluster 133. All 1048576 contiguous bytes starting at
LBA 2696 matched the input. Both FAT copies contained zero
allocation entries for clusters 133 through 255 in LBAs 64 and
316. The next sectors (65 and 317) retained the chain from
cluster 256 through 260, with FFFFh marking its end. The FAT walk
stopped after one 8192-byte cluster. The guest showed Disk Write
Error dialogs and IOS logged IOP timeouts. The QEMU trace from
`sf-g19-me-xhci-ios-mixed-fx-r2` recorded 284 successful BOT WRITE(10)
commands, including 263 at 4 KiB, and successful SYNCHRONIZE CACHE
commands.

The first sector-traced run read both files in full despite IOS
IOP timeouts. The repeat traced two-sector writes to LBAs 64-65
and 316-317, followed by two pairs of one-sector writes to LBAs 64
and 316 (tags 0x267/0x268 and 0x26a/0x26b).

In the IOS probe, the early two-sector writes and the intermediate
one-sector pair carried 0086h for cluster 133, pointing to cluster
134. The final one-sector pair to LBAs 64 and 316 carried 0000h
for that entry and BFFFh for the reserved FAT status entry, matching
the saved failed images. QEMU saw the corresponding BOT writes.
The probe saw the stale bytes in the IOS-side bounce buffer before
the unit core submitted the BOT transfers. IOS logged write IOP timeouts at starting LBAs 64,
2680, 2664, 568, 64 and 316 in that order, followed by further
timeouts. The IOS event that made the buffer stale remains
undetermined.

### Replacement BOT binaries

Each row is a single emulator reading. Of the five staged driver
binaries, only x86 `RDCUMSC.SYS` changed from the fix5 fixture.

| Guest queue job (log basename) | BOT source and build | Staged SHA-256 | UAS LUN 0, UAS LUN 1, Bulk-Only | Elapsed | Result |
|---|---|---|---|---:|---|
| `sf-g19-me-xhci-ios-mixed-fx-r2-fix7` | `e770bccfb3e913abcb55229287f13cc26c5635f3`, LogE9 | `35cf075117fec5687eeb00fca6a3df1a9e7cc107e0d5f81e9d29778f6873ab63` | G:, H:, F: | 1176 s | PASS (exit 0) |
| `sf-g19-me-xhci-ios-mixed-g22-ordered-fix7` | `82986bde04b9a151e715f9d543fafabcb37261a7`, G22 ordered build | `9b943ddcbe4c6e9a480e43ee3f5f8e6fc60e0d1abcbdc170a2394b6cbddb99e5` | H:, G:, F: | 1245 s | PASS (exit 0) |

In both readings, the UAS engine bound with streams and commanded
both started IOS units with a reported command ceiling of 65536 bytes.
All three guest drive and content checks passed. Both host readbacks
matched all 1048576 bytes of their inputs.
The guest reached END and requested poweroff in each run. The rig
stopped QEMU after the 420 s shutdown wait and then read the
images. Normal guest poweroff remains unverified.

Both replacement binaries include the bounded scatter transfers
and page-sized bounce fallback from `82986bde`. The IOS path finishes
a split disk IOR before taking later queued requests when the IOR
fits the DCB transfer limit. This IOS change is the leading candidate
for the changed result. Both binaries
also contain other changes since `99b59379`, so the readings
leave the effect of the IOS change in isolation undetermined.

The Windows 98 SE two-unit and coexistence cases remain open.
The guest checks did not trace delivery of each IOS DCB event to both
port drivers. That check remains open on Windows 98 SE and ME.

## StoreJet on Windows XP over EHCI

Three single readings of the real Transcend StoreJet (174C:5106) on
Windows XP SP3 over QEMU EHCI, passed through by `usb-host`. The earlier
`final.realdev.xp-ehci-uas-r2` logged QEMU's default 1.5 Mb/s for an
absent device. The drive had left the host bus before boot b2 and the
usb-host capture was empty.

- `final.realdev.xp-ehci-uas-sj1` used FD dev `68161359`
  (`realdev4-pkg`, `uas-wdm-x86`). QEMU presented the drive at 480 Mb/s with
  its 121-byte SuperSpeed configuration and 1024-byte bulk endpoints.
  `usbhost-b2.pcap` shows alternate 1 selected, then a return to
  alternate 0 before any UAS IU. XP reported problem 10.
  `debugcon-b2.log` says "the UAS engine was not bound, status -11"
  (RDCUCL_E_NOT_SUPPLIED). The adapter inferred SuperSpeed from the
  companions and asked for streams on the High Speed link. EHCI granted
  zero. Commit `45cf578a` corrected the adapter's speed choice.
- `final.realdev.xp-ehci-uas-sj2` used the `45cf578a` image. The -11
  was gone. XP still reported problem 10, now with -3
  (RDCUCL_E_TIMEOUT). The REPORT LUNS Command IU on `0x04` completed,
  but the status IN on `0x83` did not complete within 10 s.
  `usbhost-b2.pcap` shows no READ READY or status IU. The reading
  points to QEMU usb-host passthrough. The drive was physically at
  SuperSpeed in streams mode while QEMU presented it to EHCI at
  480 Mb/s with its SuperSpeed configuration. The streamless command
  received no status.

Early Bulk-Only INQUIRY, READ CAPACITY(10) and READ(10) passed in both
runs. In sj1 DiskPart listed only disks 0 and 1. The rig incorrectly
reported "diskpart gave disk 2 no letter". The fixed rig in sj2
reported "no new disk".

[Record 0052, section 7](../design/0052-uas-inf-binding-and-high-speed-bulk.md#7-a-bus-answer-of-high-speed-takes-precedence)
gives a positive High Speed bus answer precedence,
removes the companions and fits bulk packets to 512 bytes. The host test
in `scripts/test-urbad.ps1` uses the captured descriptors and binds the
UAS engine streamless through REPORT LUNS and INQUIRY. The unanswered
query still leaves the engine requiring streams and returning -11 on
that bus. The adapter and UAS front-end host suites ran with MSVC 6.0,
Open Watcom 2 and WDK 7.1 amd64. The UAS core suite ran with MSVC 6.0 and
Open Watcom 2. The storage rig selftest passed 4577 checks. Running the
disk selection batch against sample lists reported no new disk for an
unchanged list, selected disk 7 when it appeared and refused two new disks.
The x86 trace image built with `scripts/build-uasfe.ps1 -LogE9` passed
the import checks for both Windows 98 editions.

### High Speed repeat

`final.realdev.xp-ehci-uas-sj3` was a single **PASS** with `rdcuas.sys`
from `e1e1e97d`, merged in `f48eb15a`. After the user moved the StoreJet
to USB 2.0, Windows PnP on the host reported its parent as USB 2.0 hub
`05e3:0610`. Before the move, Windows PnP reported USB 3 hub `05e3:0625`
as its parent. In the run log, QEMU `usb-host` passed the drive through
to guest `usb-ehci` port 1 at 480 Mb/s, the same guest-side rate as in
sj1 and sj2. The device and one unit
(`RDCUUAS\DISK&VEN_STOREJET&PROD_TRANSCEND`) started. UAS ran streamless
with no stream IDs on EHCI. Drive-write passed for `RAND1.BIN` and
drive-read passed. No fault occurred, libusb was clean, and the host
device was still OK afterwards. The rig's command-level checks rely on
QEMU's `usb-uas` trace and were not read. Real USB traffic is available
only in the `usb-host` capture. Guest debug output showed harmless
refusals by `rdcuaspd` of SRB function 2 and IOCTL `0x0066001b`.

This completes the XP real-device High Speed reading that stopped in sj2.
The [release 1 StoreJet test record](storejet-release-1.md#streamless-uas-over-usb-20)
lists this pass under the [maintainers' StoreJet decision](../roadmap.md#storejet-release-1-acceptance).
The sj2 build `45cf578a` already had the High Speed path.
The sj3 build `e1e1e97d` added an input guard to the adapter without
changing that path for valid input. The sj3 pass after the hub change
supports attributing the sj2 -3 timeout to SuperSpeed-attached passthrough.

## StoreJet guest setup on Windows 2000 and Windows 7

In the earlier Windows 2000 EHCI attempt
(`final.realdev.w2k-ehci-uas-sj3`), setup reported OK, then b1 and b2 had
empty serial and debug console logs. The b1 timeout screen and the
first cancel screenshot of each boot have the same SHA-256. They show
STOP c000026c loading usbhub20.sys, with status 0xc0000034. The rig's
navy-pixel test mistook the stop screen for Found New Hardware and
sent Escape and Alt+Tab to the stopped guest.

QEMU exposed its EHCI controller during setup and both later boots.
The StoreJet was absent. The controller repository's
`docs/testing/w2k-highspeed-stick-directory-loss.md` records the same
base hash and stop for QEMU's 8086:24CD EHCI installation. The inbox
EHCI INF omits usbd.sys, which usbhub20.sys imports. On the same base,
the StoreJet xHCI comparison reached phase 1 and RDCUINST exited 3.

In a single Windows 7 x86 EHCI setup attempt, the screen showed a
UAC consent prompt for Windows Command Processor after the E: setup
command. COM1 never gave an E0 SETUP reply. The attempt ended during
setup, before staging or attaching the StoreJet.

[Record 0067](../design/0067-storejet-guest-setup.md) stages usbd.sys from
the Windows 2000 guest's own SP4 cache before presenting EHCI, for
both the model and StoreJet. On Windows 7 x86, the rig retries Alt+Y
for elevated setup and records driver staging and the actual StoreJet
binding separately. A failed b1 install emits E0 END with the drive
still disconnected.

The earlier rig passed 4716 `stowdm.selftest` checks with the
controller rig loaded and passed `run_clswdm.py selftest`.
`test_stochecks.py` passed 1603 assertions and caught all 69 altered
copies.

On the build host, the revised rig passed all 4977 `stowdm.selftest`
checks with rdc-usb-windows at `ffdeda76`. This exercised the setup
batch copied from that checkout through medium preparation and faked
the QEMU image and input calls. It checked USBD repair and failure
reporting, Windows 7 consent retries, package staging, and the binding
gate before disk I/O. `test_stochecks.py` passed 1612 assertions and
caught all 72 altered copies. A host wrapper split the 48 alterations
across 12 invocations of `rig_alter.main()` by selecting `ALTER[i::12]`
for group `i`, from 0 to 11. Each invocation had its own unaltered
control. All controls passed and all 48 altered copies failed as expected.
The tracked `rig_alter.py --work <folder> --windows <rdc-usb-windows>`
command runs the full set with one unaltered control.

The single Windows 7 x86 EHCI rerun (`final.realdev.w7-ehci-uas-sj5`,
rig `93272ba7`) booted win7-base with the IDE setup medium and stopped
at 956 s.
`setup-try-dvorak-D.png` shows the missing D: drive, and
`setup-try-dvorak-E.png` shows a file-not-found dialog with a
corrupted E: setup command. The QWERTY attempts landed in Explorer
search. Both setup logs (COM1 and debug console) were empty. The
medium's E0SETUP.CMD matched the Windows rig's source byte for byte.
The mistyped setup command failed at launch, before E0SETUP ran.

This repository's Windows 7 model and device rigs use the same E0
launcher. On win7-base, the Windows matrix run (`win-matrix/r2/7`)
also reported a missing D: drive, then reached consent on E: with
Dvorak and logged E0 SETUP OK nt. Rig commit `006af336` fixed the
launch typing. The rig types the setup command in lowercase with
longer gaps and saves the search field before submission.

With rdc-usb-windows at `4dfcbe29`, `stowdm.selftest` passed 4981
checks, including launch pacing and the inherited paths on XP and
2000. `test_stochecks.py` passed 1612 assertions and caught all 72
altered copies. The host wrapper again split the 48 alterations across
12 invocations of `rig_alter.main()`. Every control passed and every
altered copy failed as expected.

With rdc-usb-windows at `4dfcbe29`, the attempt-tagged setup passed
4983 `stowdm.selftest` checks. The consent test kept retrying while COM1
held earlier replies and stopped at the current reply. Restoring the
old reply condition failed that test. `test_stochecks.py` passed 1612
assertions and caught all 72 altered copies. Across the same 12 groups,
`rig_alter.py` passed all 12 controls and caught all 48 altered copies.
These were host tests.

### Real-drive High Speed passes

Each result is a single guest reading with the real Transcend
StoreJet passed through to QEMU EHCI. QEMU reported 480 Mb/s in both
runs, and the rig reported no fault. In both results, the rig marked
`commands`, `each-lun`, `queued`, `check-condition`, and `abort-task`
as `not_read` because those checks use QEMU's `usb-uas` model trace.
The rig also marked `content` as `not_read` in both results because the
diskpart fallback was not used. The real StoreJet traffic is available
only in the `usb-host` capture.

- Windows 2000, `final.realdev.w2k-ehci-uas-sj4` (rig `4faf17d2`,
  `rdcuas.sys` built from `e1e1e97d`), **PASS**. The drive was on
  USB 2.0 on the host. Installation passed, and the UAS engine bound
  streamless with one unit and a largest command of 65536 bytes.
  The device and its unit started. The write of `RAND1.BIN` to
  guest drive E: and the read passed.
- Windows 7 x86, `final.realdev.w7-ehci-uas-sj6` (rig `04907e26`),
  **PASS**. The guest used inbox `usbehci`. `uas-stage`, installation,
  and `uas-bind` passed. The UAS engine bound streamless and one unit
  started. The write of `RAND1.BIN` to guest drive D: and the read
  passed. `rdcuaspd` refused device controls `0x002d1880`,
  `0x002d9404`, and `0x0066001b` without affecting the result.

The physical StoreJet's EHCI readings are complete on Windows XP SP3,
Windows 2000, and Windows 7 x86. The forced Bulk-Only xHCI readings
passed on the same three systems. Release 2 task 4.8, the
streamed SuperSpeed UAS readings, was dropped for release 2 by the maintainers. [The release 1 StoreJet readings](storejet-release-1.md)

## The WDM bus resume requests (record 0033, section 4)

On the build host the URB adapter's kernel suite ran the UAS engine
against a streamless StoreJet model. The engine read the unit's identity
and flushed its cache before declaring. With the bus epoch unchanged,
resume read no identity and reported SAME. With the epoch advanced it
read the identity and reported VERIFIED. With the serial changed on a
later wake it returned GONE, reported failure and cycled the port. Other
cases read a bus without the request, a pending bus, a refused withdrawal
and a stop with a declaration outstanding.

The adapter's kernel suite passed 658 checks per compiler leg, with all
127 kernel altered copies caught. The UAS front end passed 7,914 checks
per x86 leg and 7,469 on amd64, with 223 altered copies caught. The
storage front end passed 4,131 per x86 leg and 1,248 on amd64, with all
93 front-end altered copies caught. Each suite had zero failures in its
unaltered runs. Both driver images built for x86 and amd64 within their
import lists. The x86 import checks also passed for both Windows 98
export lists.

Later host readings checked completion with the preset IRP status, an
invalid-device-request or invalid-parameter reply, and success with the
request's status untouched. Each gave SAME. A failed initial withdrawal
or declaration also gave SAME. After a declaration, a failed bus state,
a query error after PENDING, a late query answer and a refused withdrawal
each gave LOST. The front-end suites checked declaration before forwarding
and withdrawal before detach. The UAS function suite also queued a new
sleep before the worker handled the completed wake and checked that the
worker resumed, then suspended and declared again.

The later readings passed 698 adapter kernel checks per compiler leg and
caught 132 of 132 kernel altered copies. The UAS front end passed 8,026
checks per x86 leg and 7,581 on amd64, with 225 of 225 altered copies
caught. The storage front end passed 4,141 per x86 leg and 1,248 on amd64,
with 94 of 94 front-end altered copies caught. Both driver images built
for x86 and amd64 within their import lists, and x86 passed both Windows
98 export lists.

### Guest power readings (task 4.3-R)

Each is a single S4 emulator reading with QEMU xHCI, the StoreJet model
on root port 3, and `rdcuas` and `rdcuxhci` bound. The controller was
configured to retain declared devices and re-initialize on wake.
The disk was in use before sleep. The test did not hold a file handle
open across it.

| Guest | Emulator configuration | S4 request and return | Bus report |
| --- | --- | --- | --- |
| Windows XP SP3 x86 | WHPX, Cirrus | b2 to b3, sleep call returned 0 | VERIFIED |
| Windows 2000 SP4 x86 | TCG, ACPI, Cirrus, hibernation file reserved | b3 to b4, sleep call returned 0 | VERIFIED |
| Windows Vista x86 | WHPX with Hyper-V exposure disabled, standard VGA | b3 to b4, sleep call returned 0 | VERIFIED |
| Windows 7 x86 | WHPX with Hyper-V exposure disabled, standard VGA, distinct StoreJet and IDE test-medium disk signatures | b3 to b4, sleep call returned 0 | VERIFIED |

In each run the pre-sleep StoreJet capture ends with INQUIRY, VPD pages
00, 80 and 83, READ CAPACITY (10) and SYNCHRONIZE CACHE (10), all GOOD.
The bus logged WITHDRAW and DECLARE (`02000000`, `01000000`) before S4.
The next start shows xHCI reset and endpoint replay for the retained
StoreJet, then WITHDRAW and REPORT VERIFIED (`02000000`, `03000003`).
VERIFIED requires a RUNNING QUERY reply with an epoch different from
the pre-sleep epoch and a successful identity check. The controller
trace prints neither QUERY nor numeric epochs. The first UAS commands
after wake repeat INQUIRY, VPD pages 00, 80 and 83, and READ CAPACITY
(10), all GOOD, before new file I/O. VPD page 80 returned
`E0STICK0001` on both sides of sleep.

Both RDC bindings and the guest writes and compares passed before and
after sleep on all four guests. Each run's host readbacks of RAND1.BIN
and RAND3.BIN matched its source SHA-256. The Windows 2000 post-S4
keyboard token check failed. The power reading covers the UAS disk.

The earlier emulator configurations gave these results:

- Windows 2000 SP4 x86 ran on TCG with ACPI. The guest advertised S4 but
  reported no hibernation file. The hibernation-file helper printed usage and exited 1, so the guest skipped the sleep call. The S4-labelled bindings,
  writes and compares passed in the same boot. Both written files matched
  the host source. The final S5 shut-down had a GOOD cache flush and a
  WITHDRAW and DECLARE, with no wake, QUERY or REPORT observed. The run
  correctly failed the completed-sleep check.
- Windows Vista x86 and Windows 7 x86 ran on WHPX with standard VGA. Both
  advertised S4 with a hibernation file, and both RDC bindings started.
  Vista passed the baseline file checks and host readback. Windows 7's
  StoreJet disk child started but the test found no volume with its data
  file. On Windows 7 the StoreJet and IDE test medium shared MBR signature
  `BE1AFDFA`, and the System log recorded partition manager event 58.
  Both guests issued the S4 call. The controller saw the S4 query and set,
  and each StoreJet answered SYNCHRONIZE CACHE (10) GOOD before WITHDRAW
  and DECLARE. Each guest powered off and the next start failed before an
  RDC wake was logged. Both crash dumps show stop 0x7E with exception
  0xC000001D at VMMCALL outside the RDC images, called by the Windows
  kernel's `HvlpInitiateHypercall`. The Vista stack includes
  `MiResumeFromHibernate`. The Windows 7 stack includes
  `MmDuplicateMemory` and `PopTransitionToSleep`, and the System log
  recorded that sleep was in progress. Neither start returned from the
  sleep call or showed a wake QUERY, withdrawal, REPORT or UAS identity
  check. A later cold boot reached the test poller. Both completed-sleep failures stand for
  those emulator configurations. The display driver also excluded S3.

#### Unchanged-epoch wake

The project's emulator fixtures cannot produce REPORT SAME. In single
i440fx emulator readings, Windows XP SP3 (WHPX, Cirrus) and Windows 2000
SP4 (TCG, ACPI, Cirrus) refused S3 entry for an unknown reason. Windows
Vista and Windows 7 (WHPX, standard VGA) offered hibernate only. Their
display driver excluded S3.

The fixture's patched QEMU 11.1.2 source (QEMU repository
<https://gitlab.com/qemu-project/qemu>, fixture commit
`6f78fece3e614985fbeb882212e2cd9f91191788`) explains the limit. The PC
firmware offers no S1 (`hw/i386/acpi-build.c:build_dsdt` and
`hw/acpi/core.c:acpi_pm_cnt_write`). On S3 wake, i440fx and Q35 use
`hw/i386/pc.c:pc_machine_wakeup` to reset devices with
`RESET_TYPE_WAKEUP`. `hw/usb/hcd-xhci-pci.c:xhci_pci_reset` cold-resets
the controller, and `hw/usb/hcd-xhci.c:xhci_oper_write` sets the restore
error on a restore request. The controller therefore loses its state
across S3 even if the guest enters it.

Source blobs, in the order cited:
`8837b69687d13ede3c2a809f2cec7a1d5583384e`,
`a6a62a742d11833b1001738e2d4e776fc4e594a0`,
`f064aa2b3e321c8dc2555c0c8258dd1a11c51bf4`,
`a49a0060d13bafea87ac212e89653ece933816dd` and
`1e808399ae461059a1f95c06442371fc8aa25bc5`.

REPORT SAME and matching disk I/O across S3 wake remain untested
because no emulator fixture keeps xHCI state across S3.
The reading needs (maintainers: "a physical machine with a
state-retaining xHCI and working S3, or an emulator model that keeps
xHCI state on wake").

## Windows 98 SE installation wizard (record 0085)

The reported fresh UAS install with treefreeze pkg4 went straight to
Ready to install. With pkg5, the wizard offered a driver choice. The staged
pkg4 98/ME INF had one model for the UAS class ID, and pkg5 had two.
[Record 0085](../design/0085-uas-single-9x-model.md) restores the
single shipped own-IOS model for 0.1.2.0. For Windows Map lab binding,
point Have Disk to the prepared `src/basic/uas/lab/rdcuasmp.inf` from
that record. On the build host, the check of both INFs passed all 161
checks and its self-test caught all 47 altered copies, including a
second UAS match and drift in the shared install content. On MSVC 6.0
and Open Watcom, the core suite
caught 181 of 181 engine copies and 36 of 36 decision copies per
compiler. Its nested mapper suite caught 65 of 65. The front-end suite
passed on MSVC 6.0, Open Watcom and WDK 7.1 amd64 and caught 318 of 318
altered copies. Neither mapper nor front-end altered copies timed out.

The revised INF still needs a fresh Windows 98 SE guest reading to
confirm the wizard path.

## Mapper mode (record 0082)

The build-host WDM fixture supplied direct-access, simplified
direct-access, optical, removable and nonzero-qualifier INQUIRY data.
The Windows 98/ME mapper case reported two fixed children and left
the other units out of BusRelations. STOP and START retained the
original mode after a hardware-key change. A malformed value selected
own-IOS and the NT case ignored the enabled value.

The fake mapper read the zero port/path/target tuple with the unit's
LUN and a 64 KiB adapter advertisement while the engine had a 128 KiB
limit. An SRB one byte over the advertisement reached the engine.
Each of the five refused program IOCTLs logged its first refusal.
Unknown IOCTL, MDL, ABORT_COMMAND, deadline and exceptional completion
diagnostics each stopped after 16 per unit. Ordinary completions
were silent.

With telemetry disabled, the front-end thread's fake clock reached
the 40-second ceiling and issued one abort. The original IRP remained
pending until the engine returned the command. The fixture checked
both tick references at the abort call, reference release after a
failed abort, the submission gate while Submit was on the stack,
and the submit reference across inline completion. Parent REMOVE
drained the command and held abort before the child REMOVE requests.
The mapper skipped the IOS unbind and Gone callbacks. The first
admitted command after a successful wake received the resume
allowance, and a failed wake cleared it. The field-map tests also read
each opcode class, the SRB TimeOutValue cap and smaller advertised
transfer limits. A simulated unsatisfied event wait retried after
one millisecond and consumed the signal before returning.

The front-end suites passed with 11,294 fixture checks on each x86
compiler configuration and 10,832 on amd64. The altered-copy run
caught all 269 copies, including the 44 mapper copies, with no
timeouts. The x86 and amd64 driver builds had zero warnings and
passed their import checks. Windows guest readings were task 4.10-R, dropped for release 2 by the maintainers.

### The 256 KiB mapper ceiling

The build-host field-map and WDM fixtures read the 64 KiB advertisement
and admit 64 KiB, 64 KiB plus 512 bytes and 256 KiB. They refuse
256 KiB plus 512 bytes before mapping the caller MDL or submitting to
the engine. A lower pipe limit below the advertised ceiling also
refuses an SRB before mapping. Separate starts read a smaller device
limit and a bus limit below the configured device value. Own-IOS kept
64 KiB and the NT fixture took the 2 MiB bus setting.

The PDO fixture held an SRB while admitting a second. The trace
reported the earlier request in the queue depth, the incoming flags and
MDL state, both page offsets and the requested length. Each unit's MDL,
above-advertisement and refusal diagnostics stopped at 16. Simulated
NULL mapping and command-record allocation failure returned BUSY and
released the admission. Guest mapping behavior under exhaustion and
mapper BUSY reissue were task 4.10-R, dropped for release 2 by the maintainers.

The front-end suite passed with 12,216 WDM fixture checks on each x86
compiler configuration and 11,754 on amd64. It caught all 290 altered
copies with zero timeouts. The x86 and amd64 WDM builds had zero
warnings and passed their import checks.


## Record 0083, step A host readings

The PDO fixture used two successfully probed LUNs with PDT 00h
and 05h. The buffered and direct CLOSE requests both carried a
caller timeout of 480 s. The fixture read 120 s at the engine
boundary before the change and 480 s after it, with identical
CDBs and caller timeout fields. The fixed-disk SPTI control
kept 120 s. The native writer's 260 s passed before and after.
A native 361 s READ TOC initially reached the engine as 361 s.
Afterward, both 360 and 361 s reached the engine as 360 s.

The transport fixture applied the selected PDO budgets to
delayed final IUs. CLOSE completed GOOD at 300 s and a native
flush completed GOOD at 200 s, without an abort or port reset.
Restoring the old CLOSE clamp ended the request at 120 s and
failed the pending-at-120 and GOOD-at-300 assertions. The 361 s
ordinary control expired at 360 s with GOOD still withheld.
The fixture exercised both FastReset settings and also checked
caller IMMED acknowledgement, exact 02/04/07 and 02/04/08 sense
in later TUR replies, and a final ready response.

The PDO fixture covered native WRITE and READ TOC at 260 s,
both legacy SPTI forms for READ TOC and READ DISC INFORMATION
at 240 s, native and SPTI clamp boundaries, the zero default,
the planned BLANK form, and classification of a mapped FORMAT
without changing the submitted parameter list. The recovery
fixture exercised ABORT-first, the distinction between TMF
silence and negative or intervening status, final-IU grace
and handback, sibling protection, one no-tag reset for a sole
live victim, and retirement of matching slot and marker
generations. It exercised retirement and re-arm as pure
decisions. The shipping qualification table was empty. A test
table matched exact identities, current profiles and forms,
and rejected changed or stale evidence and readiness alone as
a flush predicate.

The old PDO path failed the pre-cancel test. The new path
covered pre-submit, queued and active cancellation, a real
GOOD winning the race, and a direct FORMAT mapping held until
handback. The power query and query-remove checks refused while
a long writer was held. With a withheld engine handback, forced
S3 and actual orderly remove each ended the FD wait at 10 s on
the fixture clock. The latter assertion failed before the FD
rundown was added. The forced set-power avoided the suspend
flush, and the retained request completed once at detach. The
surprise remove control marked the nexus gone before teardown
and sent no abort. Existing mapper, own-IOS, properties,
alignment and KEPT controls ran with the optical cases.

The front-end fixture passed 13,727 checks on each x86 build
and 13,271 on amd64. All 308 altered copies were caught, with
zero timeouts. The MMC policy test passed 359 checks on every
front-end configuration and both CD host builds. The transport
suite passed 3,910 checks on each core host build and caught
all 153 engine and 36 decision altered copies on each. Its
nested mapper suite caught all 65 altered copies with zero
timeouts. The host and compile-only builds reported zero warnings. The
x86 and amd64 WDM images passed their import lists, with the
x86 image checked against both Windows 98 export floors.

These are host readings. Step B still owns exact dispatched
protection and caller IMMED markers, private polling, reserves,
transport-side BLANK and recovery routing, paging admission
and the scoped abort ladder. Task 4.12-R owns the guest legs.

## Record 0083, step B host readings

The NT transport fixture probed PDT 05h and 00h on the same
interface. Before the change it failed five checks across ATA
disable and INVALID COMMAND OPERATION CODE replay. The optical
BLANK reached the target with both settings after the change.
The target's rejection reached the caller and a later BLANK
succeeded even with an independent SAT refusal recorded for A1h.

The streamed recovery fixture observed a sibling ABORT TASK
refusal while CLOSE was still live. The old ladder failed four
checks, sending LUN reset before the writer returned. The
protected path preserved the writer's GOOD and ran the deferred
reset after handback, with both FastReset settings. An explicit
cancel of the protected writer ran its ABORT TASK before the
deferred reset. When a sent TMF went unanswered without
intervening final status, one device reset ended the writer.
An explicit device reset retired the old protection. A later
failed sibling slot got its own automatic reset. The child
close fixture used the inline abort ladder and completed the
writer at handback.
On High Speed a sibling final IU arrived within an unanswered
management wait. That progress left the management tag
quarantined without proving a stalled nexus. The sole live
writer's expiry or cancel then sent one device reset and no
additional management IU. The three-stream fixture also had no
eligible replacement. With four streams, an unused stream
became the management role and an answered abort ended the
writer before repair of the quarantined tag.

The two-optical-LUN and disk fixture failed seven checks before
reserve routing. With the reserve, disk read and cache flush
completed during BLANK on High Speed and SuperSpeed. Both
BLANKs reached GOOD a half second before their three-hour
ceilings. The two optical LUNs remained in order. The
streamless FORMAT fixture
held data-out through two WRITE READY IUs. One transfer owned
data-out while a sibling read completed independently. FORMAT
and WRITE retained the original buffers through handback. The
sibling WRITE finished before FORMAT, which reached GOOD a half
second before its four-hour ceiling. In a separate departure
case the lower edge kept the FORMAT transfer. The transport
returned KEPT once with the buffer preserved and sent no TMF
or reset to the gone nexus.

Three reserve refusal cases failed ten checks before backoff
was wired. Afterward, a transient BUSY retried and succeeded,
sustained TASK SET FULL reached the ten-second cutoff for the
nonpaging request, and the paging request continued to GOOD
past the cutoff. The silent-sibling control read two answered
aborts followed by no new loans, with a queued sibling
completing after the protected generation retired. The next
writer generation lent the reserve again. A held internal
sibling flush timed out before dispatch and did not run when
the hold lifted. An eligible internal flush then completed
during the same writer. The unprotected control initially
failed when the unsent internal command was withdrawn from its
legacy queue. With withdrawal scoped to optical protection,
the original legacy dispatch behavior returned.

The shared-limit fixture initially failed three checks. A
serialized sibling control and two clean refusals established
the restriction only with independent test identity and
profile evidence. That sibling stayed queued beyond ten
seconds and completed on release. The next matching BLANK
used private IMMED. With identical BUSY or TASK SET FULL
traffic and no independent evidence, the transient cutoff
still applied and the next BLANK used its original CDB.

A caller-issued CLOSE with IMMED set acknowledged normally.
Busy progress sense was preserved and held the reset veto.
A later TUR GOOD cleared the matching background generation
and allowed the deferred reset. The PDO fixture also read
the native IRP paging flag at the engine boundary and the
background power and removal veto after the original IRP's
handback.

On an exact two-stream grant, the test-only qualified BLANK
fixture initially failed ten assertions. The private command
used the BLANK IMMED bit on the wire, held the caller through
TUR and disc state, and allowed sibling reads before terminal
completion. A separate FORMAT fixture observed only the
parameter-list IMMED bit change, with a sibling write and
completion gated on capacity evidence. The BLANK variants
read fixed and descriptor deferred sense, a proved pre-execution
field rejection followed by the unchanged synchronous command,
and cancel and expiry between polls without any management
IU. With a live poll, cancel sent one ABORT TASK and no reset.
A one-second poll expiry also used one abort, with later
polling reaching the operation's GOOD. Separate CLOSE and
flush fixtures used the exact CDB IMMED bits and interleaved
disk reads. CLOSE waited for the qualified disc state. Flush
waited through TUR GOOD for the persistence event.
An unmatched profile retained the synchronous CDB and its
sibling stayed queued past ten seconds, then dispatched.

The transport fixture passed 4,618 checks on each core host
configuration. Both configurations caught all 179 engine
altered copies and all 36 decision altered copies. The mapper
suite caught all 65 altered copies, with zero timeouts. The
front-end fixture passed 13,905 checks on each x86
configuration and 13,449 on amd64. All 313 front-end altered
copies were caught, with zero timeouts. The pure MMC fixture
passed 379 checks in every configuration that ran it. The CD
host fixtures passed 657 checks on each core compiler, and the
MMC module built without warnings in the Windows 2000, NT 4.0
and amd64 compile-only configurations.

The x86 and amd64 images built without warnings and passed
their import lists. The x86 image was checked against both
Windows 98 export floors.

| Build output | Bytes | SHA-256 |
|---|---:|---|
| x86 rdcuas.sys | 150784 | 8dff9f85d1b415e623c332f815ff7182e45351e1a15fb86b284923e212430fea |
| x86 rdcuasio.pdr | 7849 | 5e6c01b3815f3c64ed3d0253994d70992cd0b8a2287ad91eedc54ca1c605d3c7 |
| amd64 rdcuas.sys | 132608 | d9cf4e2ad9c3de3e7c1d22378948628d1041176b52021e995657caa47caebdc1 |

The shipping qualification and shared-limit tables contain no
device identities. These are host fixtures. Task 4.12-R tracks
the writer, controller and class binding readings.

The serialization fixture queued a synchronous BLANK and a
following request on one optical LUN while a synchronous CLOSE
or BLANK ran on another. At High Speed and SuperSpeed, the
queued BLANK sent no command IU until the first writer handed
back. The following request stayed in LUN order. A third LUN's
disk I/O completed on the sibling reserve during each writer.
The altered copy that allowed the queued BLANK to take the
reserve failed the wire and completion checks. The streamed
expiry fixture used an ordinary disk command during a healthy
CLOSE, with both FastReset settings.

The transport rerun passed 4,754 checks on each host
configuration and caught all 181 engine and 36 decision
altered copies on each. The front-end and nested mapper
suites passed their unaltered checks and caught all 318
and 65 altered copies, respectively, with zero timeouts.
The host suites reported zero build warnings.

The host reconciliation is complete. Task 4.12 remains open
pending integration of the implementation branch. The sibling
slot amendment still awaits independent review. The emulator
readings and remaining work for task 4.12-R are recorded below.

## Optical rundown and FDO stop

On the original code the streamless host fixture left an unsent BLANK
queued and accepted another during rundown. The WDM fixture also
showed that a stale queued abort could take the live writer's place
during forced S3. The optical hold now returns unsent maintenance
as ABORTED and refuses a racing submit. NT QUERY_STOP vetoes while
protected work is live. Actual STOP fences optical admission and
runs the bounded orderly teardown before unbinding. PDO rundown
keeps the parent linked until admitted dispatches leave.

The WDM fixture also failed when a repeated downward power query was
vetoed below and when a completed abort left the power worker waiting
for a second live optical request. A veto releases the matching query
hold. Forced sleep waits only for the selected abort's victim. The
engine seals a drained hold without a second flush and withholds a
quiet seal while protected work or transport obligations remain.
Forced sleep has no fresh identity proof for a bus KEEP declaration.

The engine fixture exposed shared-limit evidence being accepted for a
writer tag of zero or above the current allocation. The lookup now
checks the tag and both LUN indices before using that evidence.
The task-management entry also rejects an abort tag outside the current
allocation before checking a slot or sending an IU. The host fixture
previously saw both invalid tags reach the transport.

The candidate built for x86 and amd64 without compiler or linker
warnings. The x86 candidate passed both Windows 98 import floors, and
the amd64 candidate passed its import list. The CD/DVD host suite
passed with the Windows 2000, NT 4.0 and WDK 7.1 compile legs.

## Record 0083 optical writer emulator readings

These are x86 emulator guest readings for task 4.12-R, with a QEMU
MMC writer at LUN 0 of a USB UAS function and a disk at LUN 1 of the
same function for the sibling legs. The `-hs` legs use QEMU EHCI
with the inbox EHCI driver. The other legs use QEMU xHCI with the RDC
xHCI driver. The rig installs the stack, cold-boots with the writer
attached and checks the started UAS devnode, the optical PDO's
`cdrom` binding and the driver hashes for the selected controller.
Each row records the last job for its guest, leg and driver after
changes that affected that leg. The rig is in [tests/guests/winwdm](../../tests/guests/winwdm/README.md#the-storage-cases).
The `sibling-blank` jobs used rig revision `dd3a5f28`. The High Speed
reruns used rig checkout `77c094b3`, which includes the pre-boot hash
snapshot. The passing XP and 7 candidate BLANK jobs used the earlier
`5a3c8cf0` rig. The remaining xHCI readings use `dd5c9321` or earlier
rig revisions and the staged helpers identified below.

| Input | Revision or source | SHA-256 |
|---|---|---|
| Shipped `rdcuas.sys` | Tracked `releases/uas/nt-x86` at `77914edf`, release 0.1.2.0 | `69341399c1b6d8754ab51007d8c1fb58d4e86f4043d7ef6dfb1d4235a9579212` |
| `rdcuas.inf` | Same tracked INF for the shipped and candidate legs | `56e45d6323c3128fa796517737e6067d401e181cbc737c7b90f6db78a4febd24` |
| Candidate `rdcuas.sys` used in guests | Built from `8b48672e` | `b882ba6baf1bd50e6e8f70cda27738c36753024651db9cbb7fc153b63311345e` |
| Candidate `rdcuas.sys` rebuilt at `dd5c9321` | Same `src` and `scripts` as `8b48672e`. The x86 image differs only in the PE timestamp and checksum fields | `35c6e581a31e662e07f76285b3abbd6c8906b9d759b664d743df0a7ba1fd962c` |
| RDC `rdcuxhci.sys` | Staged and matched against the installed image | `bfbf7a92453066983f933753d196542b359ac1ee95532b7e04bde017f5a5a506` |
| `qemu-system-x86_64.exe` | uasburn-mmcw `56ce264edb15388cf59a28f2e1138c2d3a6c81b9` | `71ce057eac06ff21bb096c777968c52587925eb664e969f28fb41319d0286a76` |
| `qemu-img.exe` | Same build | `48777adbd42448fc84740b3ee7ad5abca86774f2fa3fd7b6dafdf72db7bc7b46` |
| `qemu-system-x86_64.exe` | Earlier writer build `abb6a489a0950bc875c2b081474578f3b2d9cca5` | `f5f4f3faa9322c544fc5f4bd20d76228ce9108e219b96e67623de6c3566d801d` |
| `qemu-img.exe` | Same earlier build | `155e5e2dff30fed41ac353d2e61a4de9a65dc68690a985636a854dbf365eef4d` |
| `win2k-clean.qcow2` | Windows 2000 SP4, TCG | `6c77e4f02bcdd251b25f2551646a62a5db8cd6f0b6173b15f29838037ccf32df` |
| `winxp-base.qcow2` | Windows XP SP3, WHPX | `533887683b6f368cfb6fe5a198b305a6d709ec97f5d3e524ccdffbab01ad236d` |
| `win7-base.qcow2` | Windows 7, WHPX | `19411f5c7c81ca22d0e1308c6f3529024ee6c04f9622a7c8d2bc11d84e894436` |

The model column follows the executable hash. The launch record
labels the four older-build jobs for XP cancel, XP unplug, 7 IMMED
and 7 unplug as `56ce264`, but their executable hashes match
`abb6a48`. The application burns use the later build for XA Form 1 recording.
The earlier-build readings cover the exercised SPTI forms, CD-RW
erase and transport cases in the table.

The rigs' job logs identify the staged guest programs. For
`rdcubrn.exe` the shipped XP and 7 controls used
`2f0c59b52ba15bdc028eb98e116b61941c66ad32946f511dcb3f74cd17159c86`.
The older model's candidate legs used
`ff7a8ad73ad3df729f93e421ddeee73ca93194dfcfb480dc5325c92e8a3d0387`
or `3d4c5e726ab24f8f90e45b4e44a381f0f66cb02a9abcd2a8bc9f9bea99910716`.
The Windows 2000 c2 passes used the latter helper. The f, g and i
passes used, respectively,
`b54b73fe802d19fc99c6ac791f573758bcdc330b933900ecb4ecc0fc3ca44366`,
`ce315d5819005064e5e422a08f1e03985a5db94fe135b34d2f955a1fdb612093`
and `ff356d6f73ee6ccf21f6d892bd34bf15ebdacc712ab613d58e588e556e6a5cf1`.
The `sibling-blank` passes and all High Speed jobs used
`fd3a756007400214557c9671856b682647baeb6fc87440eacbb78414dd436851`.
The XP application legs used the repository's IMAPI v1 helper
`rdcuimv1.exe` with SHA-256
`a4bdd6af4641dc991d04ba722e4b3f846208734f231f3cf5853e5a691273b826`.
The Windows 7 application legs ran the repository's IMAPI2 script
`rdcubrn.js` against the inbox recording API. The script at the
reading checkout has SHA-256
`9083b2df8e86d98a44325cd153a0185297084d589c199f7a9fe8d91f663aa349`.

### Verdicts by job

An exit of 0 means the rig observed the stated outcome, including
the expected failure in each shipped control. Each final job passed
the binding, installed-image, discovery and writer-log checks.
The model reported no unsupported opcode in any of these jobs.
The USB capture and writer log identify the timed requests by CDB
and status or abort. The verdicts match CLOSE TRACK/SESSION
(5Bh, functions 1 and 2), SYNCHRONIZE CACHE(10) (35h) and BLANK
(A1h, type 1 for minimal BLANK). The IMMED checks use TEST UNIT
READY (00h) and REQUEST SENSE (03h). CD-R (profile 0009h) was used for recording and
the CLOSE controls. CD-RW (000Ah) was used for BLANK, IMMED and erase.

For the shipped controls the guest requested 480 s for non-IMMED
CLOSE TRACK against a 300 s model delay. The guest returned
`ERROR_SEM_TIMEOUT` (121) near 120 s. The rig saw an ABORT TASK naming
that CLOSE tag and the corresponding model abort. The candidate
CLOSE entries completed both track and session with GOOD after
300 s each and verified 512 blocks (1 MiB) and a saved session.

A candidate long FLUSH is non-IMMED and completed after 200 s on
the wire and in the model. A long BLANK requested 9600 s, completed
a 400 s minimal BLANK and left the medium empty in both views.
On the caller-issued IMMED legs BLANK, FLUSH and CLOSE gave prompt
GOOD, advancing REQUEST SENSE progress during the 150 s model
operations, terminal completion and matching readback.

| Guest | Leg | Driver | Job | Machine | Model | Exit | Rig verdict |
|---|---|---|---|---|---|---:|---|
| 2000 SP4 | spti-close-long | Shipped | `uasburn-2000-spti-close-long-0120-f` | This PC | `56ce264` | 0 | Timed out at 120063 ms on the guest clock. Tagged abort and model abort. |
| 2000 SP4 | spti-close-long | Candidate | `uasburn-2000-c2-spti-close-long-e` | This PC | `56ce264` | 0 | 300 s track and session CLOSE by direct SPTI, GOOD and readback. |
| 2000 SP4 | spti-close-buffered | Shipped | `uasburn-2000-spti-close-buffered-0120-f` | This PC | `56ce264` | 0 | Timed out at 120053 ms on the guest clock. Tagged abort and model abort. |
| 2000 SP4 | spti-close-buffered | Candidate | `uasburn-2000-g-spti-close-buffered` | Second machine | `56ce264` | 0 | 300 s track and session CLOSE by buffered SPTI, GOOD and readback. |
| 2000 SP4 | spti-flush-long | Candidate | `uasburn-2000-f-spti-flush-long` | This PC | `56ce264` | 0 | 200 s FLUSH with a 480 s SPTI budget, GOOD and 512-block compare. |
| 2000 SP4 | spti-blank-long | Candidate | `uasburn-2000-g-spti-blank-long` | Third machine | `56ce264` | 0 | 400 s minimal BLANK, GOOD and empty media. |
| 2000 SP4 | spti-immed | Candidate | `uasburn-2000-f-spti-immed` | This PC | `56ce264` | 0 | Prompt GOOD, advancing progress, full model delays and 512-block compare. |
| 2000 SP4 | cancel-mid-close | Candidate | `uasburn-2000-c2-cancel-mid-close` | This PC | `56ce264` | 0 | `ERROR_OPERATION_ABORTED` in 10 ms from cancel, tagged ABORT TASK and model busy-abort. |
| 2000 SP4 | sibling-lun | Candidate | `uasburn-2000-f-sibling-lun` | Second machine | `56ce264` | 0 | 395 guest loops and 3558 traced LUN 1 writes during the 200 s CLOSE TRACK. CLOSE and optical readback also passed. |
| 2000 SP4 | sibling-blank | Candidate | `uasburn-2000-j-sibling-blank` | Third machine | `56ce264` | 0 | 725 guest loops and 6527 traced LUN 1 writes during the 400 s minimal BLANK. BLANK returned GOOD and left empty media. |
| 2000 SP4 | sibling-blank-hs | Shipped | `uasburn-2000-0120-sibling-blank-hs-fb` | Third machine | `56ce264` | 0 | HELD through the 100 s synchronous BLANK. 0 guest loops and 0 captured LUN 1 completions during BLANK. |
| 2000 SP4 | sibling-blank-hs | Candidate | `uasburn-2000-m-sibling-blank-hs` | Second machine | `56ce264` | 0 | 784 guest loops and 7054 traced LUN 1 writes on tag 3 during the 400 s minimal BLANK. BLANK returned GOOD and left empty media. |
| 2000 SP4 | sibling-lun-hs | Candidate | `uasburn-2000-m-sibling-lun-hs` | This PC | `56ce264` | 0 | 377 guest loops and 3396 traced LUN 1 writes on tag 3 during the 200 s CLOSE TRACK. CLOSE and optical readback also passed. |
| 2000 SP4 | unplug-mid-close | Candidate | `uasburn-2000-f-unplug-mid-close` | This PC | `56ce264` | 0 | Removal during live CLOSE, model abort, guest stayed up and returned without GOOD within 60 s. |
| 2000 SP4 | native-writer-260 | Candidate | `uasburn-2000-c2-native-writer-260` | This PC | `56ce264` | 0 | Direct SPTI with a 260 s budget. 200 s FLUSH, close, 512-block compare and saved session. |
| XP SP3 | spti-close-long | Shipped | `uasburn-xp-close-0120b` | This PC | `abb6a48` | 0 | Timed out at 120063 ms on the guest clock. Tagged abort and model abort. |
| XP SP3 | spti-close-long | Candidate | `uasburn-xp-f-spti-close-long` | Second machine | `56ce264` | 0 | 300 s track and session CLOSE by direct SPTI, GOOD and readback. |
| XP SP3 | spti-close-buffered | Shipped | `uasburn-xp-closebuf-0120b` | This PC | `abb6a48` | 0 | Timed out at 120625 ms on the guest clock. Tagged abort and model abort. |
| XP SP3 | spti-close-buffered | Candidate | `uasburn-xp-f-spti-close-buffered` | Second machine | `56ce264` | 0 | 300 s track and session CLOSE by buffered SPTI, GOOD and readback. |
| XP SP3 | spti-flush-long | Candidate | `uasburn-xp-f-spti-flush-long` | Second machine | `56ce264` | 0 | 200 s FLUSH with a 480 s SPTI budget, GOOD and 512-block compare. |
| XP SP3 | spti-blank-long | Candidate | `uasburn-xp-c2-spti-blank-long` | This PC | `abb6a48` | 0 | 400 s minimal BLANK, GOOD and empty media. |
| XP SP3 | spti-immed | Candidate | `uasburn-xp-c2-spti-immed` | This PC | `abb6a48` | 0 | Prompt GOOD, advancing progress, full model delays and 512-block compare. |
| XP SP3 | cancel-mid-close | Candidate | `uasburn-xp-c2-cancel-mid-close` | This PC | `abb6a48` | 0 | `ERROR_OPERATION_ABORTED` in 62 ms from cancel, tagged ABORT TASK and model busy-abort. |
| XP SP3 | sibling-lun | Candidate | `uasburn-xp-f-sibling-lun` | Second machine | `56ce264` | 0 | 388 guest loops and 3491 traced LUN 1 writes during the 200 s CLOSE TRACK. CLOSE and optical readback also passed. |
| XP SP3 | sibling-blank | Candidate | `uasburn-xp-j-sibling-blank` | Second machine | `56ce264` | 0 | 764 guest loops and 6875 traced LUN 1 writes during the 400 s minimal BLANK. BLANK returned GOOD and left empty media. |
| XP SP3 | sibling-blank-hs | Shipped | `uasburn-xp-0120-sibling-blank-hs-fb` | This PC | `56ce264` | 0 | HELD through the 100 s synchronous BLANK. 0 guest loops and 0 captured LUN 1 completions during BLANK. |
| XP SP3 | sibling-blank-hs | Candidate | `uasburn-xp-k-sibling-blank-hs` | This PC | `56ce264` | 0 | 672 guest loops and 6051 traced LUN 1 writes on tag 3 during the 400 s minimal BLANK. BLANK returned GOOD and left empty media. |
| XP SP3 | sibling-lun-hs | Candidate | `uasburn-xp-m-sibling-lun-hs` | This PC | `56ce264` | 0 | 330 guest loops and 2969 traced LUN 1 writes on tag 3 during the 200 s CLOSE TRACK. CLOSE and optical readback also passed. |
| XP SP3 | unplug-mid-close | Candidate | `uasburn-xp-c2-unplug-mid-close` | This PC | `abb6a48` | 0 | Removal during live CLOSE, model abort, guest stayed up and returned without GOOD within 60 s. |
| XP SP3 | imapiv1-burn | Candidate | `uasburn-xp-g-imapiv1-burn` | This PC | `56ce264` | 0 | IMAPI v1 CD-R burn, closed session and two matching files read through the drive letter. |
| XP SP3 | native-writer-260 | Candidate | `uasburn-xp-g-native-writer-260` | Second machine | `56ce264` | 0 | IMAPI v1 CD-R burn, closed session, two file compares and a completed 200 s model FLUSH (IMMED clear). |
| 7 | spti-close-long | Shipped | `uasburn-7-close-0120b` | This PC | `abb6a48` | 0 | Timed out at 120979 ms on the guest clock. Tagged abort and model abort. |
| 7 | spti-close-long | Candidate | `uasburn-7-c2-spti-close-long` | This PC | `abb6a48` | 0 | 300 s track and session CLOSE by direct SPTI, GOOD and readback. |
| 7 | spti-close-buffered | Shipped | `uasburn-7-closebuf-0120b` | This PC | `abb6a48` | 0 | Timed out at 120323 ms on the guest clock. Tagged abort and model abort. |
| 7 | spti-close-buffered | Candidate | `uasburn-7-c2-spti-close-buffered` | This PC | `abb6a48` | 0 | 300 s track and session CLOSE by buffered SPTI, GOOD and readback. |
| 7 | spti-flush-long | Candidate | `uasburn-7-f-spti-flush-long` | Second machine | `56ce264` | 0 | 200 s FLUSH with a 480 s SPTI budget, GOOD and 512-block compare. |
| 7 | spti-blank-long | Candidate | `uasburn-7-c2-spti-blank-long` | This PC | `abb6a48` | 0 | 400 s minimal BLANK, GOOD and empty media. |
| 7 | spti-immed | Candidate | `uasburn-7-c2-spti-immed` | This PC | `abb6a48` | 0 | Prompt GOOD, advancing progress, full model delays and 512-block compare. |
| 7 | cancel-mid-close | Candidate | `uasburn-7-i-cancel-mid-close` | This PC | `56ce264` | 0 | Optical class-path reading. Synchronous cancel attempt, normal GOOD after 200 s, no live CLOSE abort. |
| 7 | sibling-lun | Candidate | `uasburn-7-c2-sibling-lun` | This PC | `abb6a48` | 0 | 367 guest loops and 3317 traced LUN 1 writes during the 200 s CLOSE TRACK. CLOSE and optical readback also passed. |
| 7 | sibling-blank | Candidate | `uasburn-7-j-sibling-blank` | Second machine | `56ce264` | 0 | 741 guest loops and 6683 traced LUN 1 writes during the 400 s minimal BLANK. BLANK returned GOOD and left empty media. |
| 7 | sibling-blank-hs | Shipped | `uasburn-7-0120-sibling-blank-hs-fb` | Second machine | `56ce264` | 0 | HELD through the 100 s synchronous BLANK. 0 guest loops and 0 captured LUN 1 completions during BLANK. |
| 7 | sibling-blank-hs | Candidate | `uasburn-7-k-sibling-blank-hs` | This PC | `56ce264` | 0 | 650 guest loops and 5870 traced LUN 1 writes on tag 3 during the 400 s minimal BLANK. BLANK returned GOOD and left empty media. |
| 7 | sibling-lun-hs | Candidate | `uasburn-7-m-sibling-lun-hs` | Second machine | `56ce264` | 0 | 333 guest loops and 3011 traced LUN 1 writes on tag 3 during the 200 s CLOSE TRACK. CLOSE and optical readback also passed. |
| 7 | unplug-mid-close | Candidate | `uasburn-7-c2-unplug-mid-close` | This PC | `abb6a48` | 0 | Removal during live CLOSE, model abort, guest stayed up and returned without GOOD within 60 s. |
| 7 | imapi2-burn | Candidate | `uasburn-7-f-imapi2-burn` | Second machine | `56ce264` | 0 | IMAPI2 CD-R burn, closed session and two matching files read through the drive letter. |
| 7 | imapi2-erase | Candidate | `uasburn-7-c2-imapi2-erase` | This PC | `abb6a48` | 0 | IMAPI2 CD-RW erase and empty media. |
| 7 | native-writer-260 | Candidate | `uasburn-7-f-native-writer-260` | Second machine | `56ce264` | 0 | IMAPI2 CD-R burn, closed session, two file compares and a completed 200 s model FLUSH (IMMED clear). |

Shipped jobs cover the two CLOSE clamp forms and the High Speed BLANK
sibling control. The XP IMAPI v1 helper and Windows 7 IMAPI2 script
give application burn or erase evidence. Their verdicts carry no
caller-timeout credit. In particular, `native-writer-260` uses an
explicit 260 s direct SPTI request on Windows 2000. On XP and 7 the same leg name denotes application burns. The rig
observed a completed non-IMMED model FLUSH there and did not measure
the kernel ingress path or the caller's timeout.

The drive-letter probes report QEMU MMC Writer, port 2, path 0,
target 0 and LUN 0. The adapter property reported 1048576 bytes,
257 physical pages and alignment mask 0 in the checked probes.
The legacy capability request on the letter returned error 1
and the attempt to open the SCSI port for inquiry returned error 2.
These results establish access through the class drive letter.
Separate port access by bus address remains unverified. The sibling
probe reported the mounted disk at the same port, path and target,
LUN 1. The candidate sibling verdicts combine successful guest
write, flush and read loops with LUN 1 writes completed inside the
optical command interval and matched in the trace and USB capture.

The `sibling-blank` leg sent synchronous minimal BLANK (IMMED clear)
by direct SPTI with a 480 s caller budget. On each guest the 400 s
model delay ended with GOOD on the wire, and the guest and saved
model state showed empty media. The writer used `profile=cdrw`,
`media=closed` and `blank-ms=400000`, with the default
`poll-while-busy=on`. The writer serializes foreground commands at
LUN 0 and permits busy-state probes. The disk at LUN 1 accepts
commands while the writer is busy.

The xHCI rig attaches `usb-uas` to root port 1 with four USB 2 and four
USB 3 ports enabled. Rechecking that attachment with the same
emulator executable reported 5000 Mb/s (SuperSpeed). The guest
verdicts leave the stream grant unmeasured.

The High Speed emulator legs attach `usb-uas` to the host's `usb-ehci`
controller. In all nine jobs the trace showed a High Speed port and
no events with a nonzero stream ID. The writer model is `56ce264`, with the
executable SHA-256 given above and `poll-while-busy=off`. The shipped
0.1.2.0 controls held LUN 1 for the whole 100 s synchronous minimal
BLANK (IMMED clear) on all three guests. Each logged 0 guest loops
and 0 captured LUN 1 completions inside BLANK.

The candidate with SHA-256
`b882ba6baf1bd50e6e8f70cda27738c36753024651db9cbb7fc153b63311345e`
completed sibling reads, writes and flushes during the 400 s
synchronous BLANK and the 200 s synchronous CLOSE TRACK. The trace
identified the reserved sibling tag 3. In Windows 2000 SP4, XP SP3
and 7 order, the guest loops numbered 784, 672 and 650 during BLANK
and 377, 330 and 333 during CLOSE. The candidate BLANKs returned GOOD
with empty media, and the candidate CLOSE legs completed with matching
optical readback.

### Superseded attempts

- The original XP and 7 shipped `close-0120` and `closebuf-0120`
  jobs exited 1. The model lacked the observed REPORT KEY response.
  On XP, aborting a separate busy MODE SENSE request hit a USB
  packet-cancel assertion before the target CLOSE finished. On 7,
  later tag reuse hid a successful abort from the verdict.
  The model fixed packet cancellation, busy probes and REPORT KEY.
  The rig retained the boot captures, collected binding and hashes
  before CLOSE and retired tags on successful ABORT TASK. All four
  `0120b` reruns passed.
- XP's c2 direct and buffered CLOSE verdicts rejected guest-clock
  drift. XP and 7 c2 FLUSH checks had to isolate the scripted FLUSH
  from shutdown traffic and preserve complete captured packets.
  Windows 2000 f BLANK and buffered CLOSE also failed the earlier
  clock comparison. The revised verdict anchors duration to the
  wire and terminal model event and allows the measured guest-clock
  disagreement within its tolerance. The f or g reruns above passed.
  The XP and 7 `cand1-close` passes preceded the recorded CLOSE reruns.
- XP and Windows 2000 c2 sibling jobs did not have a readable
  mounted LUN 1 at the start. Waiting for its volume and assigning
  an unused letter when needed let each f rerun read, write and
  flush during the live CLOSE.
- The c2 XP IMAPI v1 and 7 IMAPI2 application burn failures were
  superseded after the model accepted the observed XA Form 1
  track-at-once write parameters. Both XP f application jobs still
  exited before burning because recorder discovery found no match.
  The g jobs passed after bounded rediscovery by drive association.
- Windows 7 c2 and f overlapped cancellation attempts failed to
  establish a pending request that the helper could cancel. The g
  timer call found no matching request and the CLOSE ended GOOD.
  The h synchronous attempt also ended GOOD and failed the old
  cancelled-handback verdict. The i rerun applies the class-path
  verdict, with full wire and model completion and separate call
  timings. See the [cancel reading below](#windows-7-optical-class-path-cancellation-reading).
- Six staged `-e` jobs on the second and third machines stopped
  before guest install because the emulator keymap was absent.
  Staging the complete emulator tree fixed the launch failure.
  Other replaced submissions were cancelled in the queue, and the
  XP c3 native-writer job was cancelled during boot setup. A dry
  launch also failed on the second machine because its configured
  interpreter was unavailable. The later staging checks and guest
  jobs completed there. These attempts supplied no optical result.

### Final host rerun and outstanding readings

At `dd5c9321` the UAS front-end, UAS transport and CD/DVD host suites,
the UAS front-end build, the import, text and roadmap checks, and the
UAS INF self-test each exited 0. The run reported zero warnings.
The x86 rebuild and import floors, amd64 import list, and step A and
B coverage are recorded above. Integration of the implementation
branch is pending.

Remaining guest work includes Vista, XP Explorer and IMAPI v1 erase,
Windows 7 DVD+RW and raw IDiscRecorder2Ex, and a third-party recorder.
There is no guest FORMAT or post-format reburn, or shipped long
BLANK/FORMAT/FLUSH or unplug control. The removal leg exercised surprise removal
during CLOSE. Orderly removal, replug and media verification, query
and forced power still need guest readings. Sibling service during
synchronous FORMAT at High Speed and SuperSpeed remains owed, along
with the SuperSpeed sibling BLANK control with exactly two streams.
The single-command controls for unqualified and qualified identities
remain owed, including private IMMED and terminal polling with a
qualified identity, profile and operation form. The shipping
qualification table is empty under the recorded decision. Windows 7 has the optical class-path
cancel-attempt reading. A direct-PDO cancel fixture has not been built.

## Windows 7 optical class-path cancellation reading

Task 4.12-R and [record 0083, section 5](../design/0083-uas-optical-burning-nt.md#5-cancel-removal-and-power).
These are emulator readings with the RDC xHCI package and MMC writer
model. The candidate RDCUAS.SYS SHA-256 was
`b882ba6baf1bd50e6e8f70cda27738c36753024651db9cbb7fc153b63311345e`.

- `uasburn-7-i-cancel-mid-close` exited 0 as the optical class-path
  reading. The synchronous IOCTL entered at tick 16114 and
  CancelSynchronousIo entered at 26130, 10016 ms later. Both
  returned at 216139 (190009 ms after the cancel call began).
  Both APIs returned success, and the IOCTL returned SCSI GOOD.
  The USB capture has GOOD on CLOSE TRACK tag 0x000f after
  200001 ms and no ABORT TASK for that live tag. The model ended
  GOOD after 200001 ms without aborting CLOSE. This result reads
  the Windows 7 optical class path. The direct-PDO cancel routine
  has no Windows 7 guest proof.
- `uasburn-7-h-cancel-mid-close`, synchronous SPTI through the
  Windows 7 optical drive letter. The IOCTL entered at tick 14788.
  CancelSynchronousIo entered at 24804, 10016 ms into the IOCTL.
  Both returned at 214813, 190009 ms after cancellation was attempted.
  The cancel API returned success and the IOCTL returned success,
  error 0 and SCSI GOOD. The USB capture shows GOOD on CLOSE TRACK
  tag 0x000e after 200001 ms and no task-management IU. The model
  logged one busy-start and one busy-end with GOOD after 200001 ms
  and no busy-abort or command-abort. The original run failed
  because its verdict and helper required a cancelled IOCTL.
- `uasburn-7-g-cancel-mid-close`, overlapped SPTI. DeviceIoControl
  took 200009 ms to report ERROR_IO_PENDING. CancelIoEx entered at
  tick 23977, 10031 ms into the call, and returned ERROR_NOT_FOUND.
  The log has no separate cancel-return tick. Handback was GOOD.
  The capture shows GOOD on CLOSE tag 0x0010 after about 200 s and
  no task-management IU. The model ended GOOD after 200001 ms.
  The earlier local `uasburn-7-c2-cancel-mid-close` reading also
  completed GOOD after about 200 s on tag 0x000f with no
  task-management IU or model abort.
- `uasburn-xp-c2-cancel-mid-close` and
  `uasburn-2000-c2-cancel-mid-close` used the same candidate.
  CancelIo gave ERROR_OPERATION_ABORTED handback in 62 ms on XP
  and 10 ms on 2000, with an ABORT TASK naming the live tag and
  model busy-abort on each.
  Those legs and the host tests provide the section 5 cancel proof.

Microsoft documents that direct SPTI is routed through an existing
class driver and that legacy SPTI calls are synchronous. CancelSynchronousIo
targets the issuing thread's pending synchronous I/O, and a cancel
routine is called for the particular IRP being cancelled. The readings
support the Windows 7 class path synchronously re-issuing the request:
the application IRP is distinct from the PDO's IRP, and cancellation
of the application request was not propagated to the live PDO request.
The capture shows transport behavior and does not identify the class
stack's internal wait routine or trace the two IRP addresses.

- [Direct SPTI](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntddscsi/ni-ntddscsi-ioctl_scsi_pass_through_direct)
- [Legacy SPTI](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntddscsi/ni-ntddscsi-ioctl_scsi_pass_through)
- [CancelSynchronousIo](https://learn.microsoft.com/en-us/windows/win32/api/ioapiset/nf-ioapiset-cancelsynchronousio)
- [IoCancelIrp](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/wdm/nf-wdm-iocancelirp)

## High Speed writer package hash evidence

The Windows 2000, XP and 7 `uasburn-*-k-sibling-lun-hs` emulator jobs and the
Windows 2000 `uasburn-2000-k-sibling-blank-hs` job failed only
`driver-hashes`. Their results report the candidate UAS digest from the
guest and contain no host function-package hashes. The refresh logs record
removals from the jobs mirror during these runs. The refresh scripts prune
destination-only driver, INF and executable files, and the per-job package
directories were empty after the runs. The logs record removal counts
without file names. Queue refresh pruning removed the live packages on
the other machines. The final `m` jobs in the table supersede those four
`k` jobs. The rerun rig staged live packages outside the refreshed tree
and snapshotted their hashes before boot. All four reruns passed
`driver-hashes` and exited 0.

The host fixture in `tests/guests/winwdm/test_fdrigs.py` snapshots a staged
driver, INF and helpers, removes the package and checks that the guest
driver hashes still pass. It also checks that a missing snapshot entry,
a missing snapshot file and a mismatched guest driver hash fail with the
corresponding reasons. The XP CLOSE and Windows 2000 BLANK dry runs select
EHCI and a package under the VM run-stage directory.

## NT late handback

Record 0086's host tests exercise provisional ownership and final lower
handback. The UAS engine test initially failed on MSVC 6.0 and Open
Watcom 2. With the change, streamless and streamed cases covered read
and write requests, duplicate notifications, an outstanding lower
request with no handback, device loss, and handback after detach.
Each compiler reported 4819 checks and no failures in the engine
suite.

The WDM front-end suite ran on MSVC 6.0, Open Watcom 2, and WDK 7.1
amd64. It observed one failed upper IRP completion and release of both
device references after the unit's parent pointer was cleared. The URB
adapter suite ran on the same compilers. It observed one handback after
unbind or after the provisional callback returned, even when the
lower IRP returned inside that callback. Both cases released all
adapter allocations when the last IRP returned.

The WDM build produced the x86 and amd64 drivers and the x86 IOS PDR.
The x86 import check passed against both Windows 98 export floors. The
PDR link reported zero warnings. No guest or hardware run was made
with these images.


## Field A/B settings

Build-host readings for [record 0087](../design/0087-uas-field-ab-settings.md)
at `a67c39a2`, based on 0.1.2.0 (`f3bf9808`).

| Run | Observed |
|---|---|
| `test-uas.ps1`, MSVC 6.0 and Open Watcom 2 | Each compiler passed 142 IU, 406 ID, 186 decision and 5934 engine checks. Each caught 181 engine and 36 decision altered copies. The fake streamed device ran a burst of 16 reads with a peak of one normal command. With fixed tag enabled it saw tag 1 and stream 1 on status and data, and a separate ABORT TASK tag. |
| `test-uasfe.ps1`, MSVC 6.0 at Od and O2, Open Watcom 2, WDK 7.1 amd64 | 17152 checks per x86 leg and 16077 on amd64, all passed. All 318 altered copies were caught. The fake 9x hardware key supplied binary and DWORD values. The 16 KiB cap reached the IOS splitter, which made five block-aligned READ CDBs covering all 68 KiB. Out-of-range values clamped, and NT retained its normal limit. |
| `build-uasfe.ps1`, ordinary and LogE9 | Both builds passed the Windows 98 first edition and SE import checks, and the IOS PDR linked with zero warnings. No guest or hardware run was made with these images. |
| F1 triage | The fake device kept the writer's pinned management and sibling tags with streamless MaxCommands 2 and 0xFFFFFFFF and with four streams and MaxCommands 4, as with the setting unset. MaxCommands 1 reduced the streamed depth to one. The engine suite caught the altered copy that restored the raw-value gates. Both UAS builds and the storage LogE9 build passed the x86 Windows 98 FE and SE import checks and the amd64 import lists. |


### Machine-wide fallback

At `f95252bf`, the WDM host suite checked each switch with both keys
populated, with just that switch missing from the drive, and with the
drive key unavailable. It checked an explicit zero overriding a
nonzero machine value, a malformed drive value selecting the built-in
default, and the source on each startup log line. The x86 legs reported
17588 checks each and the WDK 7.1 amd64 leg reported 16441 checks, all
with zero failures. The full suite caught all 320 altered copies.

The UAS engine and IOS suites passed. The INF check passed 195 checks
and caught all 48 altered copies. The text and strict lists checks
passed. The ordinary and LogE9 x86 builds both passed their import
lists and the Windows 98 first edition and Second Edition checks.

## Deferred own-IOS disk pieces

| Reading | What it covers |
|---|---|
| [Record 0089 product port](uas-own-ios-async.md) | Build-host tests and ordinary and LogE9 images for deferred Windows 98 and ME own-IOS disk READ and WRITE pieces. The archived Windows 98 SE StoreJet load runs frz11, frz12, frz21, frz30, frz40 and frz50 explain the change and are identified by SHA-256. |
