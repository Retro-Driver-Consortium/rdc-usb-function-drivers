# The storage core's logical units, partition count and placeholder medium

Readings of `tests/host/rdcumslu.c` (roadmap tasks 3.3 and 3.6; design record 0004, sections 2 and 4) on `src/basic/storage/rdcumsco.c` as it stands; the core is not changed. **Build-host readings against a device model; no emulator, no guest, no machine and no device.** Single readings.

## What was run

- **This repository:** branch `wt/ms36`, the commit that adds this record, on the core of `wt/msxport` at `9fe9615`. rdc-usb-core at the commit `scripts/core.commit` names, `ff006f817e1d980ae860318822c56687e2487492`, read in place.
- **The test** by `scripts/test-storage.ps1`, MSVC 6.0 and Open Watcom 2, with the four others beside it. The device is a Bulk-Only device of up to sixteen logical units (Bulk-Only Transport 1.0, sections 3.2 and 5); partition tables are written by the test.

## Readings

`rdcumslu` 873 checks, 0 failures, 0 build warnings, with both compilers; `rdcumstr` 213, `rdcumstw` 331, `rdcumstl` 294, `rdcumsct` 5045, 0 failures. No defect of the core was found.

- **Several units:** GET MAX LUN answered 0 to 15, 16 and more, stalled, or with no byte; more units than slots; each command, its data and its sense data to its own unit; types, media and write protection apart; a medium put into one unit new there alone; a unit that is not there (peripheral qualifiers 1 and 3, type 1Fh); units back in their slots after the device is plugged in again; slots keeping their type once listed; the four reset entries, a device that is another, a reset that failed and then worked.
- **A slot's answers:** targets and units out of range, INQUIRY, REQUEST SENSE, MODE SENSE and MODE SELECT, reads and writes of 6, 10 and 12 bytes and of up to 192 KB, requests queued and completed in order.
- **The partition count:** blocks of 512 to 4096 bytes, primary, logical and GPT partitions, tables that are none, chains that loop, end early or leave the medium, a medium that cannot be read, counts held to 255; the disk signature; the nine cases of `UsbScsiFixedMode`, its poll and an ejected slot's return.
- **The placeholder medium:** its tables for 2 to 24 partitions read by the core's own count, each answer with nothing sent to the device, and its ends: the last table, data, a write, its time, a slot that is no disk.

**Altered copies:** 104 of the core, built with gcc (`-m32`), each caught, one by ending the test program. Two more were left out as having no effect: GET MAX LUN's count of bytes read as at most 1, the byte being 0 then, and a medium of fewer than two blocks, whose table can name no partition. Nine copies passed at first and were caught once checks had been added to the test.

## Not read

A device of several units, a host's path to one, UAS's units (that path is out of the core since record 0004, section 14), and Windows NT or 2000 on the placeholder or the fixed media.
