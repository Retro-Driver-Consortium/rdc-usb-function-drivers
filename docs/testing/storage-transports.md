# The storage core's transports

Readings of the change of design record 0004, section 12 (roadmap tasks 3.2 and 3.6; questions 260 to 263): CBI's reset recovery and status, floppy drives (UFI) over CBI and over Bulk-Only, and Bulk-Only's error paths, by a host test. **Build-host readings; no emulator, no guest, no machine and no device.** QEMU has no CBI device, so a CBI drive has been read nowhere; Bulk-Only's own emulator readings are in [storage-core-harness-reading.md](storage-core-harness-reading.md). Single readings.

## What was run

- **This repository:** branch `wt/msxport`, the commit that adds this record. rdc-usb-core at the commit `scripts/core.commit` names, `ff006f817e1d980ae860318822c56687e2487492`, read in place.
- **The test:** `tests/host/rdcumsct.c` (record 0004, section 12, "How it is tested"), by `scripts/test-storage.ps1`, with `rdcumstr.c`, `rdcumstw.c` and `rdcumstl.c` beside it. The device is a model written from the CBI, UFI and Bulk-Only specifications; a fault of the model that agrees with a fault of the core would not be seen.
- **Compilers:** MSVC 6.0 and Open Watcom 2. The run before the change and the altered copies were built with gcc (`-m32`) from the same sources.

## Readings

| Build | Checks | Failures |
|---|---|---|
| Before (`rdcumsco.c` as at `12a57e8`), gcc | 5045 | 1048 |
| Without the completion wait and the failed clears (as at `801aa94`), gcc | 5045 | 417 |
| After, gcc | 5045 | 0 |
| After, MSVC 6.0 | 5045 | 0 |
| After, Open Watcom 2 | 5045 | 0 |

`rdcumstr` 213 checks, `rdcumstw` 331 and `rdcumstl` 294, 0 failures, as before the change, with both compilers; 0 build warnings. Every failure before is on CBI: Bulk-Only's checks, UFI on it included, pass before as after.

What passed after the change:

- **CBI with the completion interrupt** (UFI, SFF-8070i, transparent SCSI): the attach through a unit attention with no 5 s wait; every command block of twelve bytes; 64 KB read and written; a command failed by a stall of the control request, of the bulk endpoint at its data and after its last data, of the interrupt endpoint, and by its status alone, each with its sense data read once and the commands after it good with no reset; UFI's persistent failure, INQUIRY taken while it stands and the sense data taken after it; a status of 11b; a diskette taken out and write protected.
- **Its recovery:** a control request, data in, data out and a status each never answered or ended by a transfer error, a status of one byte, a phase error (not UFI): one Command Block Reset, three endpoints cleared, the next commands good; a device gone at each of these, no reset sent to it.
- **The reset's own ways:** complete at once, after 2 s and after 4.9 s, no endpoint cleared before it; after 8 s, past the wait, the next commands errors and then good; refused twice and not carried out twice, the device as it was and each command an error until one works; each endpoint's clear failing once and three times, no command sent on it until it is cleared, nothing written and nothing taken for written. Each error within its time (record 0004, section 12, "The time of a command").
- **CBI with no completion interrupt** (UFI and transparent SCSI; protocol 01h with and without an interrupt endpoint, which is never polled): REQUEST SENSE after each command, a write failed after its last data seen, its sense given without another command and dropped by the next, RECOVERED ERROR as success with the data untouched, a sense that itself stalls or hangs; the same failures and recovery.
- **Bulk-Only** (UFI and transparent SCSI, one transfer after another and queued): command blocks of 12 bytes for UFI; a wrapper refused, a data stage stalled both ways, a failure at the status, a residue with short and with padded data, a status wrapper stalled, of another tag, never sent or lost to a transfer error, data that never comes, a phase error: reset recovery where the specification asks it, and the next commands good.

**Altered copies:** 60, each one change of the new or the Bulk-Only code (a reset not sent, not padded, its endpoints not cleared, each test of a result left out, the sense not kept, not dropped or read into the data's buffer, the status waited 5 s or 60 s, the reset's completion not waited for, waited for too short or too long or by time alone, a failed clear forgotten at each place, the recovery not run again, the Bulk-Only tag, phase, stall, residue and reset). Each was caught; the copies without the residue rule, with the interrupt not waited on, with a wait for a device gone and with the endpoints not cleared after a refused reset only once checks had been added to the test for them.

`scripts/arrival/storage_arrival.py check`: the range check 0 failures (46 edits), every destination 0 differences. `scripts/build.ps1` passed its 14 steps before the completion wait was added and was not run again in whole; the text check and the storage suite were.

## The completion wait's two fixes

Question 263; record 0004, section 12. **Host-only; not visible in a guest** (QEMU has no CBI device). Single readings.

- **This repository:** branch `wt/cbifix`, the commit that adds this section. rdc-usb-core at the commit `scripts/core.commit` names, `ff006f817e1d980ae860318822c56687e2487492`, read in place.
- **The change:** `CbiResetWait`'s sleep the smaller of 100 ms and what is left of `CBI_RESET_MS`, the clock read once a turn, so that what is left is never taken from a later reading than the one that found time left; a `USB_ERR_NODEV` of the reset's status transfer returned by `CbiResetWait`, and it or one of the reset's request returned by `CbiResetRecovery`, so that no endpoint is cleared and the command is answered `MSC_NODEV`; by an edit of the range map's CBI edit.
- **The test's new cases:** with the completion interrupt, the reset's status transfer failing after 4,950 ms, the command's wait read as exactly 5,000 ms; failing after 4,999 ms with the clock moving 2 ms after each read until the next transfer, the wait at most 5,010 ms; the reset's request answering `USB_ERR_NODEV`, and with the interrupt its status transfer, `Dev->Gone` not set: the command answered as for a device gone (`SRBST_SELECTION_TIMEOUT`), no endpoint cleared, under 1 s; a device gone at the reset (`Dev->Gone` set there) answered the same, where an error was accepted before. The bounds are the record's sums: 58 s, or 89 s with no completion interrupt, for a command (88 s before); 71 s, or 101 s, for one that begins with a recovery left over (101 s for both before).

| Build | Checks | Failures |
|---|---|---|
| The test as it was, the core as it was, gcc | 5569 | 0 |
| The new test, the core as it was, gcc | 5761 | 23 |
| After, gcc | 5761 | 0 |
| After, MSVC 6.0 | 5761 | 0 |
| After, Open Watcom 2 | 5761 | 0 |

With both compilers (`scripts/test-storage.ps1 -Rebuild`), `rdcumstr` 734 checks, `rdcumstw` 265, `rdcumstl` 294 and `rdcumslu` 873, 0 failures; 0 build warnings.

**Altered copies,** each one change of the core, the new test built with gcc:

| Change | Failures | Caught by |
|---|---|---|
| The sleep 100 ms whatever is left | 6 | the wait read as 5,050 ms, and past 5,010 ms with the clock moving, once each for each subclass with the interrupt |
| What is left read from a second reading of the clock | 3 | past 5,010 ms with the clock moving, once for each subclass with the interrupt |
| `USB_ERR_NODEV` of the status transfer taken as a failure to wait out | 9 | the status case: an error, the endpoints cleared, the 5 s waited |
| `CbiError` answering `MSC_ERROR` whatever the recovery returns | 11 | the request's and the status's cases and the device gone at the reset |
| The command's interrupt status waited 35 s, not 20 | 34 | among them the 71 s bound, 9 times, which 101 s lets pass |
| REQUEST SENSE's data waited 21 s, not 20 | 0 | not caught: no case reaches the 89 s bound |

`scripts/arrival/storage_arrival.py check`: the range check 0 failures (50 edits), every destination 0 differences.

**WINUSB 1.4-pre** (named as record 0014, section 1, has it): `src/nt/src/usbmsc.c`, SHA-256 `495758339f9777e0825abf49a2bb7420f41ad75b9246448b61517cc3c38ed799`: its `CbiCommand` (lines 575 to 618) sends no Command Block Reset and it has no `CbiResetWait`, so it has neither defect to solve; the wait is this repository's (record 0004, section 12). Its status transfer answers `MSC_ERROR` for every failure, `USB_ERR_NODEV` among them (lines 609 and 610). `src/core/msc.c`, SHA-256 `9c48b78d418fc5331054ffc476580d8ff703f41c56ff595791271fce3c507714`, takes no CBI interface (lines 372 to 381: protocols 50h and 62h only).

## Not read

A CBI drive, a UFI drive on either transport, any host's path to one, timing of a real diskette, an emulator (QEMU has neither device).
