# The storage core's capacity at attach, write protection for each medium, flush after a unit attention, removable units polled, safe removal and media past 2 TB

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of the changes S2, S3 and S5 of design record 0009, section 4, for rdc-usb-dos's parity with WINUSB 1.2's `msc.c`: READ CAPACITY at attach sent once more after a unit attention, a medium whose capacity cannot be read left not ready; the write protection read by MODE SENSE(10) and, where that is refused, MODE SENSE(6), at attach and for each new medium; SYNCHRONIZE CACHE sent once more after a unit attention. A host test on the build host, before and after the changes. No guest and no emulator was used. Single readings.

## What was run

- **This repository:** branch `wt/winusbgap`, the commit that adds this record. Before: `src/storage/rdcumsco.c` as at `a5592e7` (the commit the branch starts from), put in place for the build (`git show a5592e7:src/storage/rdcumsco.c`, compared with `git diff --quiet` before the build) and then restored. After: `src/storage` of the commit that adds this record.
- **rdc-usb-core:** the commit `scripts/core.commit` names, `1fbca9085b74d03bff78d8cff3590734262b19fe`, a detached checkout read in place: `src/include`, `tests/host/fakeseam.c` and `fakeseam.h`, `src/common/usbclass.c`, `usbxfer.c`, `usbenum.c`, `usbhub.c`, `usbutil.c`, `dmapool.c`.
- **The host test:** `tests/host/rdcumstw.c`, which includes `rdcumsco.c` and puts a model of a Bulk-Only device behind a fake controller, each operation code made to fail a number of times with given sense data (record 0009, sections 4.1 to 4.3, "Test"), by `scripts/test-storage.ps1`, before and after, with `tests/host/rdcumstr.c` beside it.
- **Compilers:** MSVC 6.0 (`cl -W3`) and Open Watcom 2 (`wcl386 -w3 -bt=nt`), before and after. No build warning in any build.

## Readings

| Build | `rdcumstw` checks | Failures | `rdcumstr` checks | Failures |
|---|---|---|---|---|
| Before, MSVC 6.0 | 50 | 19 | 166 | 0 |
| Before, Open Watcom 2 | 50 | 19 | 166 | 0 |
| After, MSVC 6.0 | 50 | 0 | 166 | 0 |
| After, Open Watcom 2 | 50 | 0 | 166 | 0 |

The 19 failures before, the same with each compiler, as the test printed them:

- **S2, the capacity at attach, 7:** a first READ CAPACITY failed with UNIT ATTENTION (29h): one READ CAPACITY sent where two were expected, the capacity and the block size 0 where 131,071 and 512 were expected; a READ CAPACITY failed with MEDIUM ERROR: the medium ready (1) where not ready was expected, then a host's TEST UNIT READY did not mark the medium to be read again, and the media service gave no capacity and no new `MediaGen`.
- **S3, the write protection, 4:** MODE SENSE(10) refused: no MODE SENSE(6) sent, the medium read as not protected where it was; a card reader's second card, not protected, still read as protected after the first, and after the card was taken out the empty slot still read as protected.
- **S5, the flush, 8:** after one unit attention for a medium change (28h) and for a reset (29h), `UsbScsiSync` answered `USB_ERR_IO` with one SYNCHRONIZE CACHE where `USB_OK` with two was expected, and the medium change did not mark the medium to be read again; with two unit attentions, one command sent where two were expected; `UsbScsiEject` after one unit attention failed and left the slot.

Every other check passed before: a unit whose capacity reads at once; MODE SENSE(10) answering the protection, with no MODE SENSE(6) after it; both forms refused; a third card, protected, after a second (the protection before the change never cleared, so it read right by chance); MEDIUM ERROR on the flush, one command and `USB_ERR_IO`; no PCI, port or memory-mapped register service of the fake host called.

After, every check passed with both compilers.

**The arrival:** `python scripts/arrival/storage_arrival.py check`: the candidate check 0 differences; the range check 0 failures, 13 edits; `src/storage/rdcumsco.c` and `rdcumssc.h` 0 differences. The whole build, `scripts/build.ps1`, every step passed (the host suites of every core and every arrival check).

## A medium change while the protection is read

Record 0009, section 4.2, "A medium change while the protection is read": a medium change (UNIT ATTENTION, 28h) that the device reports to MODE SENSE(10) or MODE SENSE(6) makes the core read the medium again from its capacity, keeps the attention for the slot's next request, and leaves a medium still changing to the next pass. `tests/host/rdcumstw.c` gains `TestChangeDuringWp` (29 checks; the device model's capacity changes with the injected attention). Branch `wt/winusbgap`, the commit that adds this section; rdc-usb-core at the commit `scripts/core.commit` names, a detached checkout read in place. Each build by `scripts/test-storage.ps1`, the core's file put in place for the build and then restored. Single readings.

| `rdcumsco.c` as at | Compiler | `rdcumstw` checks | Failures | `rdcumstr` checks | Failures |
|---|---|---|---|---|---|
| `a5592e7`, before record 0009 | MSVC 6.0, Open Watcom 2 | 79 | 38 each | 166 | 0 |
| `08ba8ea`, record 0009's first changes | MSVC 6.0, Open Watcom 2 | 79 | 20 each | 166 | 0 |
| this commit | MSVC 6.0, Open Watcom 2 | 79 | 0 each | 166 | 0 |

The 20 failures against `08ba8ea`, the same with each compiler, all in `TestChangeDuringWp`: with 28h injected into MODE SENSE(10) at the media service, one READ CAPACITY where two were expected, the old capacity kept (131,071 where 262,143), one MODE SENSE(10) and a MODE SENSE(6) after it, the attention not kept, and the host's next command sent to the device and answered GOOD where the core's UNIT ATTENTION, 28h, was expected (4 checks); the same with 28h injected into MODE SENSE(6) (the old capacity, the protection read once and lost, the attention not kept); a medium answering every MODE SENSE(10) with 28h read once, `Rescan` cleared, the attention not kept; at attach, MODE SENSE(10) sent once and the medium read as not protected. The 38 against `a5592e7` are the 19 of the first changes (section above) and 19 of `TestChangeDuringWp`'s: the core before record 0009 sent no MODE SENSE(6), so two of the 20 above passed there and one more failed (the protection after the medium change).

`storage_arrival.py check`: 13 edits (11 of `usbmsc.c`, 2 of `usbscsi.h`), 0 failures, every destination 0 differences.

## Two medium changes while the protection is read at attach

Record 0009, section 4.2: when both readings of the protection at attach report a medium change (28h), attach leaves `Rescan` set and keeps the attention for the slot's next request, and the media service reads the medium at its next pass. `tests/host/rdcumstw.c` gains 16 checks in `TestChangeDuringWp` (two attentions at attach; the host's first command answered UNIT ATTENTION by the core and its second sent, with no second attention; the next pass). Branch `wt/winusbgap`, the commit that adds this section; rdc-usb-core at the commit `scripts/core.commit` names, a detached checkout read in place; each build by `scripts/test-storage.ps1`, the core's file put in place for the build and then restored. Single readings.

| `rdcumsco.c` as at | Compiler | `rdcumstw` checks | Failures | `rdcumstr` checks | Failures |
|---|---|---|---|---|---|
| `3221cba` | MSVC 6.0, Open Watcom 2 | 95 | 8 each | 166 | 0 |
| this commit | MSVC 6.0, Open Watcom 2 | 95 | 0 each | 166 | 0 |

The 8 failures against `3221cba`, the same with each compiler: after two attentions at attach `Rescan` and `UnitAttention` clear; the host's first command sent to the device and answered GOOD where the core's UNIT ATTENTION was expected (2 checks), and its second sent as well (one command too many); the next pass reading nothing (no MODE SENSE(10), the protection lost, no new `MediaGen`).

`storage_arrival.py check`: 15 edits (13 of `usbmsc.c`, 2 of `usbscsi.h`), 0 failures, every destination 0 differences.

## Removable units polled and safe removal

Record 0009, section 5: change S1, the host setting `UsbScsiPollMs` (the media service polls every removable disk unit at that interval, and a medium-change attention the poll takes is kept for the slot's next request; 0 polls nothing beyond the fixed-medium poll), and change S4, `UsbScsiRemove` and the internal request 3 (flush, allow removal, then stop and eject a removable medium; a refusal with ILLEGAL REQUEST success on a disk slot, `USB_ERR_IO` on a CD slot with the sense kept). `tests/host/rdcumstw.c` gains `TestPoll` (38 checks) and `TestRemove` (49 checks); the device model gains a peripheral type, the RMB bit, an empty slot and the order of the commands it receives. Branch `wt/s1s4`, the commit that adds this section, with the code of `db19999`; rdc-usb-core at the commit `scripts/core.commit` names, a detached checkout read in place; each build by `scripts/test-storage.ps1`, MSVC 6.0 (`cl -W3`) and Open Watcom 2 (`wcl386 -w3 -bt=nt`), no build warning. Single readings.

| `src/storage` as at | Compiler | `rdcumstw` checks | Failures | `rdcumstr` checks | Failures |
|---|---|---|---|---|---|
| `e28cb49`, before S1 and S4 | MSVC 6.0, Open Watcom 2 | does not build | | 166 | 0 |
| `e28cb49`, with `UsbScsiPollMs` and `UsbScsiRemove` supplied by the test | MSVC 6.0, Open Watcom 2 | 182 | 34 each | 166 | 0 |
| `db19999` | MSVC 6.0, Open Watcom 2 | 182 | 0 each | 166 | 0 |

Before the change the test does not build: the core has neither `UsbScsiPollMs` nor `UsbScsiRemove`. For the second row a scratch copy of the test defined both after its include of the core, the setting doing nothing and `UsbScsiRemove` calling `UsbScsiEject`; nothing of it is tracked. Its 34 failures, the same with each compiler: with 1,500 ms set no TEST UNIT READY sent at the interval, so the card put in, its capacity and protection, the changed card, the kept attention and the next card after a removal were not seen (14 checks); `UsbScsiRemove` sending SYNCHRONIZE CACHE alone, with no PREVENT ALLOW and no START STOP (with LoEj), so a CD drive's refusals were not reported, the slot was marked and the host told, the refusal's sense was not kept, and a disk's eject failing otherwise still marked the slot (15 checks); the internal request 3 answered as a command to the device, not as a removal (5 checks). The checks of the setting 0 and of the fixed-medium poll keeping no attention passed before, as they should.

**Mutants:** 21 changes of the new code, each built alone with MSVC 6.0 in a scratch copy and run: the poll never made under the setting; the interval ignored; the interval off by one (`>` for `>=`); the poll made with the setting 0; a device without RMB polled; the attention not kept; the attention kept under the fixed-medium poll too; a CD drive's refusal taken as success; a disk's refusal taken as a failure; no medium taken as a failure; a failed flush ignored; no flush; START STOP sent to a fixed medium; START STOP without LoEj; PREVENT ALLOW sent with Prevent 1; the refusal's sense not kept; the slot not marked; the host not told; the internal request 3 calling `UsbScsiEject`; the internal request 3 not served; the removal going on after a failure. Every one failed the test (1 to 14 failures each).

`storage_arrival.py check`: the candidate check 0 differences; the range check 20 edits (17 of `usbmsc.c`, 3 of `usbscsi.h`), 0 failures, `src/storage/rdcumsco.c` and `rdcumssc.h` 0 differences. The whole build, `scripts/build.ps1`, with both compilers: every step passed (the host suites of every core and every arrival check).

## The removal behind the device's earlier requests

Since record 0004, section 14 (record 0016, step 4), the UAS path is out of the core and this wait with it, and the UAS cases below are no longer in `rdcumstw.c` (`storage-core-rules.md`, "The UAS path out"); what follows is the reading as it was. Record 0009, section 5.2, "The removal behind the device's earlier requests": the internal request 3 to a slot of a UAS device waits, at the end of the device's waiting list, while a UAS command of the device still runs or a request waits for a tag, and `UasService` runs it when none is running; requests to the slot while it waits are refused (NOT READY, 04h/07h; an internal request `SRBST_ERROR`); `UsbScsiRemove` called alone while a UAS command runs answers `USB_ERR_BUSY`. `tests/host/rdcumstw.c` gains `TestRemoveOrder` (56 checks). The device model gains completions that come later: a Bulk-Only status wrapper held until the core's next wait, and the same device as a UAS device with streams (USB Attached SCSI 1.0, sections 6.2 and 6.3) whose commands of one operation code are held until the test ends them; the model's waits now run the transfers' completions, which the core's transfer layer gives at its next poll (`UsbPollAll`), as a controller's would. Branch `wt/s1s4`, the commit that adds this section; rdc-usb-core at the commit `scripts/core.commit` names, a detached checkout read in place; each build by `scripts/test-storage.ps1`, MSVC 6.0 and Open Watcom 2, no build warning. Single readings.

| `src/storage` as at | Compiler | `rdcumstw` checks | Failures | `rdcumstr` checks | Failures |
|---|---|---|---|---|---|
| `db19999`, the first change | MSVC 6.0, Open Watcom 2 | does not build | | 166 | 0 |
| this commit | MSVC 6.0, Open Watcom 2 | 238 | 0 each | 166 | 0 |

Against `db19999` the test does not build: the slot has no `Removing`. Its behaviour, the removal run at once, is the first of the mutants below.

**Mutants:** 10 changes of the wait, each built alone with MSVC 6.0 in a scratch copy and run: no wait at all (32 failures); the wait not for a running UAS command (19); the wait not for a request waiting for a tag (5); `UasService` running the removal while a UAS command runs (28); later requests not refused (10); the slot's wait not cleared after the removal (2); the slot's wait not set (11); `UsbScsiRemove` alone not refused while a command runs (2); a taken tag not counted as running (21); the waiting removal not completed (4). Every one failed the test. The 21 mutants of S1 and S4 above were not run again.

**A removal asked for inside a completion.** `TestRemoveOrder` gains 11 checks: a write's completion asks for the removal itself, so the request comes after `UasFreeTag` has cleared the tag's `Busy` and while `UasXferDone` still holds the tag's `Callbacks`. The removal is held (`UsbScsiExecute` FALSE, nothing sent from the callback), and after the callback has ended the worker's next pass sends the flush, the allow and the eject and completes the removal after the write. `rdcumstw` 249 checks, 0 failures with MSVC 6.0 and Open Watcom 2. A mutant whose `UasRunning` ignores `Callbacks` fails it (3 failures: the removal run inside the callback, its three commands sent from there, and its request never completed through the queue).

`storage_arrival.py check`: the candidate check 0 differences; the range check 24 edits (21 of `usbmsc.c`, 3 of `usbscsi.h`), 0 failures, `src/storage/rdcumsco.c` and `rdcumssc.h` 0 differences.

## Media past 2 TB

Record 0009, section 5.3: change S6 (READ CAPACITY(16) when READ CAPACITY(10) answers FFFFFFFFh; `LastLba` held at FFFFFFFFh at or past 2 TB and the full address in `LastLbaLow` and `LastLbaHigh` at the end of `SCSI_SLOT_INFO`; READ(16) and WRITE(16) split with their 64-bit address, a ten- or twelve-byte request cut at block FFFFFFFFh and the rest sent as READ(16) or WRITE(16); the partition count's block count held to FFFFFFFFh) and questions 95 to 97. A test of its own, `tests/host/rdcumstl.c` (250 checks at first), in `scripts/test-storage.ps1`: a Bulk-Only device model whose medium has a 64-bit last block, which answers READ CAPACITY(10) and (16), answers a read with blocks that name their own address, checks that each written block names the address it goes to, logs each read and write command's form, address and count, and refuses a block past its last (ILLEGAL REQUEST, 21h); the core's largest command 64 KB, 128 blocks. Its cases: the places of `SCSI_SLOT_INFO`'s fields (`LastLba` at 48, `MediaGen` at 64, the new two at 68 and 72, 76 bytes); a medium of last block 1FFFFh (no READ CAPACITY(16), `LastLbaLow` 1FFFFh, `LastLbaHigh` 0, one partition, READ(10), WRITE(12) and READ(16) split in their own form); last block 1_2345_6789h (one READ CAPACITY(16), `LastLba` FFFFFFFFh, `LastLbaLow` 23456789h, `LastLbaHigh` 1, the partition counted, kept through a host's READ CAPACITY(10); READ(16) of 300 blocks at 1_0000_0010h as three READ(16); READ(16) across the boundary in its form; READ(10) of 256 blocks at FFFFFFA0h as READ(10) of 60h blocks, then READ(16) of 128 and 32, DPO kept; WRITE(12) of 32 blocks at FFFFFFF0h as WRITE(12) of 16 and WRITE(16) of 16, FUA and the control byte kept, each block to its address; WRITE(16) of 200 blocks split; the last block read and the one past it refused; READ(10) below the boundary in its form; a READ(16) showing a medium; a unit attention to READ CAPACITY(10) at attach, then READ CAPACITY(16)); last block exactly FFFFFFFFh (READ CAPACITY(16) sent, `LastLbaLow` FFFFFFFFh, `LastLbaHigh` 0, the partition counted; READ(10) of the last two blocks as one command; READ(10) of two blocks at FFFFFFFFh cut into READ(10) of one and READ(16) of one at 1_0000_0000h, refused by the device); a drive refusing READ CAPACITY(16) (sent once, its sense taken, the medium ready, `LastLba` and `LastLbaLow` FFFFFFFFh, `LastLbaHigh` 0, the first 2 TB read). Branch `wt/s6`, the code of `9c1da2c`; rdc-usb-core at the commit `scripts/core.commit` names, a detached checkout read in place; each build by `scripts/test-storage.ps1`, MSVC 6.0 (`cl -W3`) and Open Watcom 2 (`wcl386 -w3 -bt=nt`), no build warning. Single readings.

| `src/storage` as at | Compiler | `rdcumstl` checks | Failures | `rdcumstw` checks | Failures | `rdcumstr` checks | Failures |
|---|---|---|---|---|---|---|---|
| `74358da`, before S6 | MSVC 6.0, Open Watcom 2 | does not build | | 249 | 0 | 166 | 0 |
| `9c1da2c` | MSVC 6.0, Open Watcom 2 | 250 | 0 each | 249 | 0 | 166 | 0 |

Before the change `rdcumstl` does not build: the slot and `SCSI_SLOT_INFO` have no `LastLbaLow`, and the core no `SCSIOP_READ16`. What the core did before is among the mutants: the partition count given `LastLba + 1` blocks, READ(16) and WRITE(16) passed through whole, no READ CAPACITY(16), no cut at the boundary.

**Mutants:** 22 changes of the new code, each built alone with MSVC 6.0 in a scratch copy and run: `LastLba` not held at FFFFFFFFh (8 failures); no READ CAPACITY(16) (17); its halves swapped (16); READ CAPACITY(16) sent for every medium (2); a refusal's sense not taken (1); a refusal leaving the medium not ready (2); the partition count given `LastLba + 1` (3); no cut at the boundary (17); no carry into the high half (18); the sixteen-byte form's high half not written (12); the converted form's flags dropped (2), its control byte dropped (1), always READ(16) (1); READ(16) and WRITE(16) passed through whole (26); the sixteen-byte count read at byte 6 (29) and written at byte 6 (36); the sixteen-byte address read from byte 2 (16); `UsbScsiGetSlot` without `LastLbaHigh` (3) and without `LastLbaLow` (7); a host's READ CAPACITY(10) of FFFFFFFFh losing the full address (4); the reading after a unit attention not taken through `SlotCapacityRead` (5); a READ(16) showing no medium (2). Every one failed the test.

`storage_arrival.py check`: the candidate check 0 differences; the range check 41 edits (37 of `usbmsc.c`, 4 of `usbscsi.h`), 0 failures, `src/storage/rdcumsco.c` and `rdcumssc.h` 0 differences. The whole build, `scripts/build.ps1`, with both compilers: every step passed (14 steps: the host suites of every core and every arrival check).

**Partial transfers, READ CAPACITY(16) failures and the group number.** Three corrections, made in the commit that adds this paragraph: a split request that fails after some of its commands completed reported 0 bytes moved (`CompleteFromDevice`, WINUSB 1.4's), now the completed commands' bytes, the sense data the failed command's; READ CAPACITY(16) kept the first 2 TB after any failure, now only after a refusal with ILLEGAL REQUEST, any other failure leaving the medium not ready with its capacity cleared (question 96 as refined); the converted sixteen-byte form dropped the group number, now kept (bits 4-0 of byte 6 or 10 into byte 14). `rdcumstl` gains 38 checks, 288 in all: the bytes reported for READ(10) of two blocks at FFFFFFFFh (512) and for a READ(16) of 256 blocks at 1_2345_6700h whose second command runs past the last block (128 blocks, the sense 21h); a group byte F3h in READ(10) across the boundary (13h in each READ(16), the first command as written) and 0Ah in WRITE(12) (0Ah in WRITE(16)); READ CAPACITY(16) refused with ILLEGAL REQUEST 24h (as 20h), and failed with NOT READY 3Ah, MEDIUM ERROR and the device gone (the medium not ready, `LastLba`, `LastLbaLow`, `LastLbaHigh` and the block size 0). With MSVC 6.0 and Open Watcom 2: `rdcumstl` 288 checks, `rdcumstw` 249, `rdcumstr` 166, 0 failures, no build warning. Single readings.

**Mutants, again:** 30 changes of the code, the 22 above (the two of READ CAPACITY(16)'s failure rewritten for the new code) and 8 new, each built alone with MSVC 6.0 in a scratch copy and run: any failure keeping the first 2 TB (13 failures); a refusal leaving the medium not ready (13); the failure's capacity kept (9); the failure leaving the medium ready (3); the group number dropped (3), taken from byte 6 for the twelve-byte form (1), unmasked (2); a failed split reporting nothing moved (2), or the whole request (3). Every one failed the test.

`storage_arrival.py check`: the range check 42 edits (38 of `usbmsc.c`, 4 of `usbscsi.h`), 0 failures, both destinations 0 differences. The whole build, `scripts/build.ps1`, with both compilers: every step passed (14 steps).

**ILLEGAL REQUEST narrowed.** A correction, made in the commit that adds this paragraph: READ CAPACITY(16)'s first 2 TB were kept after any ILLEGAL REQUEST, LOGICAL UNIT NOT SUPPORTED (25h) among them, which a unit gone between the two commands answers; now only after ASC 20h (an invalid command operation code) or 24h (an invalid field in the CDB), every other ILLEGAL REQUEST leaving the medium not ready with its capacity cleared (question 96 narrowed). `rdcumstl` gains 6 checks, 294 in all: READ CAPACITY(16) failed with ILLEGAL REQUEST 25h (one command, the medium not ready, `LastLba`, `LastLbaLow`, `LastLbaHigh` and the block size 0). With MSVC 6.0 and Open Watcom 2: `rdcumstl` 294 checks, `rdcumstw` 249, `rdcumstr` 166, 0 failures, no build warning. Three mutants of the narrowed condition, each built alone with MSVC 6.0, fail the test: any ILLEGAL REQUEST keeping the first 2 TB (4 failures), ASC 20h alone (6), ASC 24h alone (7); the 30 above, run again against this code, each fail it still (33 of 33). `storage_arrival.py check`: 42 edits, 0 failures, both destinations 0 differences. `scripts/build.ps1`: every step passed (14 steps). Single readings.

## Not read

- A real device: a card reader with cards of either lock switch, a device that refuses MODE SENSE(10), a unit whose first READ CAPACITY fails. The harness of `tests/storage` was not run for these changes.
- rdc-usb-dos's host built with the changed core: that host takes the changes up in its own repository and records its readings there.
- A real UAS device removed safely while writes run; the UAS path is switched off on every host until question 28's change (record 0004, section 8).
- A real device for S1 and S4: a card reader polled with cards put in, changed and taken out; a stick, a card reader and a CD drive removed safely, and a CD drive that refuses the unlock or the eject.
- A real medium past 2 TB, a drive that refuses READ CAPACITY(16), or a bridge given a ten-byte command across block FFFFFFFFh; a host that reads `LastLbaLow` and `LastLbaHigh` (rdc-usb-dos's and rdc-usb-windows's hosts take S6 up in their own repositories and record their readings there).
