# src/basic/cdrom

The CD and DVD command set: the SCSI MMC commands and the medium's state of a CD or DVD drive, reached only through a packet function its host gives it, kept apart from the mass storage core of `src/basic/storage` (design record 0007, proposed; roadmap questions 11 and 12, adopted for the work).

| File | From | Holds |
|---|---|---|
| `rdcucdco.c` | WINUSB 1.2 `src/core/cdrom.c` 1-6, 58-181, 265-305, 325-423, 669-674 | The commands with their sense fetch and unit attention handling (`RdcuCdCmd`), the medium's state (`RdcuCdReady`), READ CAPACITY, READ(10) and READ CD, the Windows 9x port driver's medium and pass-through, START STOP UNIT, PREVENT ALLOW MEDIUM REMOVAL, READ TOC in MSF, Red Book addresses; the audio commands: READ SUB-CHANNEL into the drive's buffer, a play going on, PLAY AUDIO MSF, PAUSE/RESUME, STOP PLAY/SCAN, with the play state |
| `rdcucdif.h` | WINUSB `cdrom.c` 8 and 35-52, the base types from `rdcutypes.h`, with declarations written here | The drive's state `RDCU_CD` with the play state, the packet function and the clock a host gives, the core's entries |
| `rdcucdmc.c`, `rdcucdmc.h` | Written here, from MMC-6 and SPC-4, the audio commands from MMC-4 | The drive's set-up, READ(12), READ TOC/PMA/ATIP in every format with its parsers, GET CONFIGURATION, MODE SENSE(10) of page 2Ah, the sense data's decoding; READ SUB-CHANNEL in any form with its position, catalog number and ISRC parsers, PLAY AUDIO (10) and (12) |

The names take the `rdcu` prefix, `cd` for the kind and two letters for the role (proposed; record 0007, question 39).

Every line of WINUSB's `cdrom.c` is placed once by `scripts/arrival-cdrom/cdrom-ranges.json`: the command set here, with its audio commands and the STOP PLAY/SCAN of the DOS stop request (record 0007, section 10); the DOS unit slots, the block device and the MSCDEX requests left to rdc-usb-dos (record 0007, section 2). Its edits, each pinned with its reason, and the identifier rows of `renames-cdrom.json` are the only changes of the code: the names, the host's clock and packet function in place of WINUSB's seam, the block device's lines taken out, sense data a transport took itself (change C1), READ TOC kept within its buffer (change C2), the bytes each command moved given back by the packet function with no answer parsed beyond them (change C3), no read or play count the command block cannot carry (change C4), and the play state set by the audio commands the drive accepted (change C5) and cleared when the medium changes (change C6). Record 0073 retired the mirror comparison and kept the range map as provenance.

No operating system's header is included, no operating system is called and no C library is used; only this repository's `src/include/rdcutypes.h`, the base types, is included, with no seam and no host services. The host allocates each drive's state with 256 bytes its packet function can reach, sets it up with `RdcuCdInit`, and calls the entries in work context, one call at a time per drive (record 0007, section 3). Windows NT, 2000 and later, and Windows 98 and ME, have CD class drivers of their own above the storage driver; the hosts of this core are rdc-usb-dos's (record 0007, section 7).

It is read on the build host by `tests/host/rdcucdtm.c` against a fake drive (`scripts/test-cdrom.ps1`; `docs/testing/cdrom-command-set.md`).
