# The CD and DVD command set, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0007: the CD and DVD command set of `src/cdrom` (WINUSB 1.2's MMC commands and medium tracking, arrived, and the MMC commands written here), built and run on the build host against a fake drive, with two compilers; and the arrival's checks.

## What was run

- **This repository:** branch `wt/cdrom`, the commit that adds this record: `src/cdrom/rdcucdco.c`, `rdcucdif.h`, `rdcucdmc.c`, `rdcucdmc.h`; `tests/host/rdcucdtm.c`, `rdcucdtf.c`, `rdcucdtf.h`; `scripts/test-cdrom.ps1`. The source files are those of the arrival's commit (`ef5c803`).
- **The source:** WINUSB 1.2, commit `931b07fed072d1234be0c9c70c0760d43a746722`, read with git in rdc-usb-core's mirror.
- **rdc-usb-core:** for the arrival check only, its tools at commit `18a3075` from the sibling checkout (`scripts/arrival-usbnt/ranges.py`, `scripts/arrival/arrival_map.py`, `strip_compare.py`); the host test reads nothing of it.
- **The host test:** `tests/host/rdcucdtm.c` with the fake MMC drive `tests/host/rdcucdtf.c`, linked with `src/cdrom/rdcucdco.c` and `rdcucdmc.c`, by `scripts/test-cdrom.ps1`, as console programs with each compiler's C library. What it checks is record 0007, section 6: the set-up and the medium's state with its throttles and tolerances; unit attentions; READ(10), READ(12), READ CD; READ TOC/PMA/ATIP formats 0 to 5 and change C2; GET CONFIGURATION; MODE SENSE(10) page 2Ah; sense decoding, autosense (change C1), a failing REQUEST SENSE, a transport error; the pass-through, the port driver's medium, eject, load and the lock; MSF and LBA. No audio command.
- **Compilers:** MSVC 6.0 (`cl` 12.00.8804, `-W3`), whose plain `char` is signed; Open Watcom 2.0 beta (`wcl386 -w3 -bt=nt`, the 64-bit host build), whose plain `char` is unsigned. Both x86.

## The host test

| Compiler | Checks | Failures | Build warnings |
|---|---|---|---|
| MSVC 6.0 | 312 | 0 | 0 |
| Open Watcom 2 | 312 | 0 | 0 |

Single readings on the build host; the test is deterministic, its clock the fake drive's.

Seen on the way, and changed before this reading: Open Watcom warned of a parameter not used (`RdcuCdFullTocCount`'s `toc`, now checked for NULL); the first build of the test read 3 failures of the test itself (a read on a new medium asked within the half second the core keeps "no medium", and a length checked after the REQUEST SENSE that followed), the test corrected, the core not changed.

## The arrival

`python scripts/arrival-cdrom/cdranges.py check`: the source part, 1 source file, 17 ranges, 36 edits, 0 failures; `src/cdrom/rdcucdco.c` and `src/cdrom/rdcucdif.h` each 0 differences. `python scripts/arrival-cdrom/cdranges.py --self-test`: 0 failures. `report`: `rdcucdco.c` 7 ranges, 217 source lines, 28 edits; `rdcucdif.h` 2 ranges, 19 source lines, 8 edits; left out, 405 lines of class host-dos and 53 of class audio.

## Read again after changes C3 and C4

Record 0007, section 4: the packet function gives the bytes each command moved and no answer is parsed beyond them (C3), and no read count the command block cannot carry is sent (C4). Branch `wt/cdrom` with class-drivers' `dev` merged into it, the commit that adds this section; the compilers and rdc-usb-core's tools as above. The fake drive gained a length field and a count of bytes moved that a test sets apart (`LenField`, `Transfer`, `TransferOp`), and the test 50 checks (`TestShort`, `TestCounts`).

| Build | Compiler | Checks | Failures | Build warnings |
|---|---|---|---|---|
| The commit's sources with the checks of C3 and C4 taken out (the packet function's `done` kept, since WINUSB's interface cannot give a count) | MSVC 6.0 | 362 | 25 | 0 |
| The same | Open Watcom 2 | 362 | 25 | 0 |
| The commit | MSVC 6.0 | 362 | 0 | 0 |
| The commit | Open Watcom 2 | 362 | 0 | 0 |

The 25 failures before: TOC answers taken at their length field (100 for 4 bytes received, 44 for 20, 44 for 3), the drive's buffer showing a descriptor of the earlier answer, GET CONFIGURATION taken at its length field (52 for 8, 200 for 24 and for 6, 256 for a field of 2 GB), a page 2Ah of 12 bytes parsed, READ CAPACITY of 2 bytes giving a capacity of 1,537 and the medium kept, a REQUEST SENSE of 2 bytes read as no sense, four reads that moved one sector of two taken as read, READ(12) of 100000h and 200001h sectors and READ CD of 913,046 sent (each answering a check condition from the fake drive), READ(12) and READ(10) of 0 sectors sent, and 12 commands sent where none should be. Built by copying the commit's `src/cdrom`, `tests/host` and `scripts/test-cdrom.ps1` to a scratch folder and taking out those lines there; nothing of it is tracked.

`cdranges.py check`: 1 source file, 17 ranges, 41 edits, 0 failures; `rdcucdco.c` and `rdcucdif.h` each 0 differences. `--self-test`: 0 failures. Single readings.

`scripts/build.ps1`, which now runs the CD and DVD host suite and arrival check as its steps 8 and 12, against rdc-usb-core at its recorded commit `ed6dc6d` (`scripts/core.commit`): BUILD OK, 12 steps (storage 97 checks, HID 83 in four builds, UAS 142, CD and DVD 362, each 0 failures; the four arrival checks 0 failures). Single reading.

## Read again: a TOC length field shorter than its header

`RdcuCdReadTocMsf` checked that its 4-byte header arrived but not that the answer's own length field covered it: a field of 0 or 1 with the bytes received returned 2 or 3, where `RdcuCdReadToc` refuses the same answer. The field is now checked first (`if (n < 4) return -1;`, one line added to the range map's edit at `cdrom.c` 368). Three checks added: length fields 0 and 1 with 252 bytes received into the drive's buffer, and a field of 0 to `RdcuCdReadToc`. Branch `wt/cdrom`, the commit that adds this section.

| Build | Compiler | Checks | Failures | Build warnings |
|---|---|---|---|---|
| The commit with that line taken out (in a scratch copy, not tracked) | MSVC 6.0 | 365 | 2 | 0 |
| The same | Open Watcom 2 | 365 | 2 | 0 |
| The commit | MSVC 6.0 | 365 | 0 | 0 |
| The commit | Open Watcom 2 | 365 | 0 | 0 |

The 2 failures before: the two `RdcuCdReadTocMsf` checks, returning 2 and 3; the `RdcuCdReadToc` check passes before and after, as that function already refused the answer. `cdranges.py check`: 17 ranges, 41 edits, 0 failures, both destinations 0 differences. `scripts/build.ps1` against rdc-usb-core `ed6dc6d`: BUILD OK, 12 steps (storage 97 checks, HID 83 in four builds, UAS 142, CD and DVD 365, each 0 failures; the four arrival checks 0 failures). Single readings.

## Read again: the audio commands

Record 0007, section 10 (question 40 answered (a)): WINUSB's audio commands, 371-423, and the STOP PLAY/SCAN of its DOS stop request, 669-674, by the range map, with the play state in the core and changes C3, C4 and C5; READ SUB-CHANNEL in any form with its parsers and PLAY AUDIO (10) and (12) written here. Branch `wt/cdaudio`, the commit that adds this section; the compilers as above; rdc-usb-core's tools and `rdcutypes.h` at its recorded commit `1fbca90` (`scripts/core.commit`), from a detached checkout of that commit. The fake drive gained an audio CD (four audio tracks, a media catalog number, an ISRC each), READ SUB-CHANNEL in formats 1 to 3, the three PLAY AUDIO commands, PAUSE/RESUME and STOP PLAY/SCAN with the audio status of each; the test gained 191 checks (`TestAudio`, `TestAudioShort`, `TestAudioCounts`).

| Build | Compiler | Checks | Failures | Build warnings |
|---|---|---|---|---|
| The new test with the first step's `src/cdrom` (class-drivers' `dev` before this branch) | MSVC 6.0 | - | does not build | - |
| The same | Open Watcom 2 | - | does not build | - |
| The commit's sources with C3, C4 and C5 taken out of the five arrived functions (WINUSB's 53 lines as they stand, the written commands of `rdcucdmc.c` kept) | MSVC 6.0 | 556 | 28 | 0 |
| The same | Open Watcom 2 | 556 | 28 | 1 |
| The commit | MSVC 6.0 | 556 | 0 | 0 |
| The commit | Open Watcom 2 | 556 | 0 | 0 |

With the first step's core the test does not compile: the entries, `RDCU_CD_POSITION`, the `RDCU_CD_SUBQ_*` and `RDCU_CD_AUDIO_*` constants and the fields `paused`, `pstart` and `pend` are not there. The 28 failures with WINUSB's lines as they stand: the play state not set by a play, a pause or a resume (13: the range and the pause not kept, `RdcuCdAudioBusy` answering no play during one, a refused resume clearing the pause, a completion not taken); with no play state `RdcuCdAudioBusy` sends nothing, so a unit attention in a play and a sub-channel read after a transport error never reach the drive (3); sub-channel answers of 3, 15 and 23 bytes, a header alone, and length fields saying no data, 11 and 19 bytes taken as answers (7); a play of no sectors sent, plays that wrap or end past minute 255 sent with the end cut in the block, and the commands counted (5). Open Watcom's warning in that build is of the variable the scratch copy left without a value. Built by copying the commit's `src/cdrom`, `tests/host` and `scripts/test-cdrom.ps1` to a scratch folder and changing those lines there; nothing of it is tracked.

`cdranges.py check`: 1 source file, 19 ranges, 53 edits, 0 failures; `rdcucdco.c` and `rdcucdif.h` each 0 differences. `--self-test`: 0 failures. `report`: `rdcucdco.c` 9 ranges, 276 source lines, 47 edits; `rdcucdif.h` 2 ranges, 19 source lines, 6 edits; left out, 399 lines of class host-dos. `scripts/build.ps1` against rdc-usb-core `1fbca90`: BUILD OK, 13 steps (storage 97 checks, HID 83, 60 and 237 in four builds, UAS 142, contract 123, CD and DVD 556, each 0 failures and 0 build warnings for the CD and DVD suite; the four arrival checks 0 failures). Single readings.

## Read again: a play from the current position, and further audio checks

After a review of the audio step: `RdcuCdPlayAudio10` and `RdcuCdPlayAudio12` refused every play whose starting LBA was FFFFFFFFh as one that wraps, where MMC-4 (PLAY AUDIO (10), PLAY AUDIO (12)) gives that start as the current optical position. It is now sent as it is (`RDCU_CD_PLAY_CURRENT`), the play state recording the start and the end as unknown (record 0007, section 10). The fake drive plays from its position for that start and gained a pregap of 150 sectors before each track from the second; the test gained 74 checks (`TestAudioMore`): both commands from the current position with the drive at LBA 25,000 and 39,000, positions in a pregap and before LBA 0 with their LBAs read as signed, audio status 14h, PAUSE and RESUME repeated, a STOP that fails while the drive plays, and a medium replaced while paused with the drive ready again; one check of `TestAudioCounts` that took FFFFFFFFh as a wrapping start now takes FFFFFFFEh. Branch `wt/cdaudio`, the commit that adds this section; the compilers and rdc-usb-core `1fbca90` as above.

| Build | Compiler | Checks | Failures | Build warnings |
|---|---|---|---|---|
| The test with the sources of the audio step before this change (`RDCU_CD_PLAY_CURRENT` defined in a scratch copy so that it builds) | MSVC 6.0 | 630 | 16 | 0 |
| The same | Open Watcom 2 | 630 | 16 | 0 |
| The commit | MSVC 6.0 | 630 | 0 | 0 |
| The commit | Open Watcom 2 | 630 | 0 | 0 |

The 16 failures before: the two plays from the current position refused with nothing sent, and with them the command blocks, the drive's range, the play state and the busy answer looked for after them, and the check condition of a play from the current position past the medium's end. The other new checks (pregap, status 14h, the repeats, the failed STOP, the replaced medium) pass before and after: they record behaviour the change does not touch, among it the previous disc's pause and range still shown after a replacement (question 48, open). Without the definition the test does not build on those sources.

`cdranges.py check`: 19 ranges, 53 edits, 0 failures, both destinations 0 differences (`rdcucdif.h` changed in a comment only); `--self-test`: 0 failures. `scripts/build.ps1` against rdc-usb-core `1fbca90`: BUILD OK, 13 steps (storage 97, HID 83, 60 and 237 in four builds, UAS 142, contract 123, CD and DVD 630, each 0 failures and 0 build warnings; the four arrival checks 0 failures). Single readings.

## Question 48 answered: the play state cleared at a medium change

The maintainers answered roadmap question 48 (b): the play state (`paused`, `pstart`, `pend`) is cleared by the core on a confirmed medium change or removal, at a unit attention, when the drive says the medium is gone, and at an eject passed through (record 0007, section 10, change C6; three insertions of the range map in `rdcucdco.c`). Branch `wt/q48`, the commit that adds this section; the compilers and rdc-usb-core `1fbca90` as above, from a detached checkout of that commit. The test gained 27 checks in `TestAudioMore`: the medium replaced while paused now shows the play state cleared once the new disc is ready (the pause, the range, and a refused RESUME leaving it unpaused); a medium removed while paused (cleared at the drive's answer of medium not present); a removal answered NOT READY first (the state kept while the medium is still taken as there, cleared once the drive says it is gone); an eject passed through while paused; an eject passed through that the drive refuses while paused, the door locked (the medium, the pause and the range kept; added after a review). The check after a unit attention in a play that recorded the range kept now looks for the state cleared.

| Build | Compiler | Checks | Failures | Build warnings |
|---|---|---|---|---|
| The commit's test with `rdcucdco.c` before this change | MSVC 6.0 | 657 | 7 | 0 |
| The same | Open Watcom 2 | 657 | 7 | 0 |
| The test before this change with the commit's `rdcucdco.c` | MSVC 6.0 | 630 | 4 | 0 |
| The same | Open Watcom 2 | 630 | 4 | 0 |
| The commit | MSVC 6.0 | 657 | 0 | 0 |
| The commit | Open Watcom 2 | 657 | 0 | 0 |

The 7 failures before: the state after a unit attention in a play, the pause and the range after the replacement, the pause after the refused RESUME on the new disc, and the state after a removal, after a removal answered NOT READY first, and after an eject passed through; the refused eject's checks pass before and after, since the code before kept the state whatever the answer. The 4 failures of the earlier test against the change are the checks that recorded the previous disc's state kept (question 48, then open).

`cdranges.py check`: 1 source file, 19 ranges, 56 edits, 0 failures; `rdcucdco.c` and `rdcucdif.h` each 0 differences. `--self-test`: 0 failures. `report`: `rdcucdco.c` 9 ranges, 276 source lines, 50 edits; `rdcucdif.h` 2 ranges, 19 source lines, 6 edits. `scripts/build.ps1` against rdc-usb-core `1fbca90`: BUILD OK, 13 steps (storage 97, HID 83, 60 and 237 in four builds, UAS 142, contract 123, CD and DVD 649, each 0 failures and 0 build warnings; the four arrival checks 0 failures), before the refused eject's 8 checks were added; with them `scripts/test-cdrom.ps1` on both compilers: 657 checks, 0 failures, 0 build warnings. Single readings.

## Not read

A drive, emulated or real, through any transport; the command set built into a host. Those readings come with rdc-usb-dos's Phase 3 and the host's packet function (record 0007, question 42). The audio commands on a drive, and a disc played to its end: the fake drive's audio status is set by the test.
