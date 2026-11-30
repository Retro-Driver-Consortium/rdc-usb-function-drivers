# 0024 - The CD and DVD command set read through the storage core: the packet function over the storage request, in the bare-metal harness

**Status: Proposed, written before its code; the test host and its runner made (`tests/cdrom`), and read (section 5).** Five questions, roadmap 530 to 534, each decided under the maintainers' standing instruction by its recommended option, recorded as delegated and not as the maintainers' pick; an independent review still to check them.

**Roadmap:** task 3.4 (begun; not ticked by this record, question 533), and question 42.

## Decided

- **The CD and DVD command set is here, apart from the mass storage core** (question 11, (a)), drawn from WINUSB's `cdrom.c` by responsibility (question 12), as `src/basic/cdrom` (questions 39 and 81; record 0007).
- **The packet function is the host's** (record 0007, section 3): one command block of 12 bytes, `len` bytes with `RDCU_CD_OUT` for data to the drive, within `ms`; it answers 0 for GOOD, 1 for CHECK CONDITION, 2 for CHECK CONDITION with the sense data the transport took itself (question 41, (a)), -1 for any other end, and gives the bytes moved in `done`. A transport may outlast `ms` where ending the command would leave the device in the middle of it, every stage finitely bounded (rdc-usb-dos question 185).
- **How a CD logical unit of the storage core reaches the CD core** (question 42; maintainers: "(c) first, (a) if heavy (Recommended)"): the host builds the packet function over the storage core's request interface as it stands, `UsbScsiQueue` and `SCSI_REQ` with its sense data, the storage core unchanged; a pass-through entry of the storage core, (a), only if that proves too heavy.
- **The CD core is untouched by the cores' move off the interim seam** (record 0016, section 5, "The other kinds"): rdc-usb-dos's packet function stays over `SCSI_REQ` and `UsbScsiExecute`; the slot layer keeps today's calls.
- **The storage core in rdc-usb-core's bare-metal harness** (record 0004, section 6): `tests/storage`, whose kernel takes rdc-usb-core's harness, its foundation and controller cores, and this repository's storage core, booted in QEMU; its readings are emulator readings (`docs/testing/storage-core-harness-reading.md`).
- **Emulator readings count** (questions 237 and 288; `AGENTS.md`, "How work is done").

### What was read

- **This repository** at `a091751` (`dev`): `src/basic/cdrom` (`rdcucdif.h`, `rdcucdmc.h`; `rdcucdco.c`, SHA-256 `0190085be8ee71e82918030cc16a81d950629ea4cd62fdcaf3d2173fcba59f07`, `RdcuCdCmd` 48-76, `RdcuCdReady` 90-133, `RdcuCdReadBlocks` 157-169; `rdcucdmc.c`, `b2b5fefe6ea305979fd1719d119fef5abe17ea6feeea5645147bd8b506926920`); `src/basic/storage/rdcumssc.h` (`062f802103b9313f7277a3b8b771b360989e2cf316d2365d35502f1e837dcb12`), `SCSI_REQ` 45-74; `src/basic/storage/rdcumsco.c` (`902e3f372dc904604ea5e3a0c7d28d5a9628eb7f0c6f612fee8a7c9a812b304a`), `ExecuteOnSlot` 1611-1756 (its REQUEST SENSE from the slot's kept sense, 1636-1648; the commands it answers or splits itself, 1676-1755), `MscMediaService` 2003-2012 and `UsbScsiExecute` from 1758; and again at `06d2baf`, this branch with `dev`'s record 0016 step 5 merged into it, which puts the slots over a unit core: `src/basic/storage/rdcumssl.c` (`67c31cc558e2d42e68a7328b08ad5245d88ac23c5f65ef7e09a91e12cb1d850a`), `ExecuteOnSlot` 639-699 (a slot's requests handed to its unit, `SlotToUnit`, REQUEST SENSE among them), `UsbScsiExecute` from 701; `src/basic/storage/rdcumsco.c` (`85000a9433f6b271b87aea67f953b3fc3fcb3b0d73d8f1a68d0e51e77aaf4ed8`), `UnitExecute` 1237-1373 (REQUEST SENSE from the unit's kept copy 1263-1276; `SlotPassThrough(r, s, cdb, r->CdbLength, FALSE)` 1351 and 1370; `SyncNotKnown` 1360), `RdcuMsUnitWork` 1620-1626, which returns at once for a unit that is not a disk's (`UnitDisk`); `rdcumssc.h` unchanged; `tests/storage/rdcumstc.c` and `run_storage.py`; records 0004 (sections 6, 9, 10), 0007 and 0016 (sections 5 and 6).
- **rdc-usb-core** at `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`): `tests/harness` (`tclass.h`, `harness.h`, `run_harness.py`'s `Guest`, `CFLAGS`, `LDFLAGS`).
- **QEMU's source**, its mirror's master branch, not the commit the readings ran (QEMU 11.1.0, `e470268ff4`, whose files could not be fetched by that short commit): `hw/scsi/scsi-bus.c` (`6953ece8f559dcea44d4f4a88c271b50665d42ab0a80c23f693188bd344d94ae`), `scsi_cmd_xfer_mode` (from 1391; `UNMAP` 1426); `include/scsi/constants.h`, `UNMAP` 42h (90); `hw/usb/dev-storage.c` (`b9908f53a606e8cf6528e02cdbcac091d76206aae6f675f222696c688dd6b94e`), `usb_msd_transfer_data` (242-250); `hw/scsi/scsi-disk.c` (`b2eced77f3755218d62a1f3a281322bff0ce7066513ffdd9b321aa120cd0da38`), `scsi_get_configuration` (1085-1125), `scsi_disk_emulate_read_toc` (1451-1482), `scsi_disk_emulate_start_stop` (1484-1512). That the run's QEMU behaves as these files is inferred from the readings (section 5), not read in its own source.

## 1. What is missing, and why a harness

Task 3.4's line says what is not done: "a drive read through a host (question 42; rdc-usb-dos's Phase 3)". The CD core has been read only against the fake drive of `tests/host/rdcucdtf.c` (`docs/testing/cdrom-command-set.md`); the storage core has been read in the harness with disks only. No host here or in rdc-usb-dos builds the packet function over the storage core yet, so question 42's option (c) has not met a drive, and nothing has shown whether its "(a) if heavy" applies.

A test host in rdc-usb-core's harness answers that before the first real host is written: the real storage core, the real CD core, a packet function over `UsbScsiExecute`, and QEMU's `usb-bot` with `scsi-cd` drives, on EHCI and UHCI. It is a host of the build's own kind, like `tests/storage/rdcumstc.c`, and changes no core.

## 2. The design

### 2.1 The test host and its runner (question 530)

`tests/cdrom/rdcucdtc.c`, the harness's test class: it registers the storage core and starts it as `rdcumstc.c` does (`TClassInit`, `UsbClassRegister`, `UsbScsiInit`, the upcall `OsScsiMediaChange`), keeps one `RDCU_CD` and its 256-byte `small` per slot (the state the host allocates, record 0007, section 3), and answers commands that call the CD core's entries on a slot and print what they answer and what the core keeps (`media`, `blocks`, `changed`, `gen`, `locked`, the sense and its class, `got`), and one line per packet sent. `tests/cdrom/run_cdrom.py`, the runner: it builds the kernel from the storage harness's unit lists, read from `tests/storage/run_storage.py` so that the two kernels take the same files (the storage core's slot layer of record 0016's step 5 came in with them), with `src/basic/cdrom` beside them; boots each configuration; drives it through the commands and QEMU's monitor; judges. `--kernel` runs a kernel built before, so a machine without the cross compiler can run the readings; `--self-test` judges recorded lines and altered copies of them, with no build and no QEMU.

The packet function stays in the test host (question 530, (a)): question 42 leaves it to the host, and the first real host is rdc-usb-dos's, whose body has its own bounce buffer and waits (record 0007, section 7). A shared module over the storage request would be a new interface between the two cores, a record of its own once a second host needs it.

### 2.2 The packet function over the storage request (questions 531 and 532)

One `SCSI_REQ` per command block, to the drive's slot (`Target`, `Lun` 0), through `UsbScsiExecute` in the worker's context, as the harness's command loop is; a request that completes later is waited for by running the worker (`UsbWorkerIteration`), as `rdcumstc.c` does.

| `SCSI_REQ` | From the packet |
|---|---|
| `Cdb` | The 12 bytes |
| `CdbLength` | The operation code's group (SPC-4, "Operation code"): group 0 six bytes, 1 and 2 ten, 4 sixteen, 5 twelve; the reserved and vendor-specific groups 3, 6 and 7 the packet's 12 (question 531) |
| `Direction`, `Data`, `DataLength` | `len` without `RDCU_CD_OUT`: none when 0, out with `RDCU_CD_OUT`, else in; `buf` by its address (`Pfn` NULL) |

| The request's end | The packet function's answer |
|---|---|
| `ScsiStatus` GOOD, `SrbStatus` success or data overrun (a short answer) | 0, `done` = `Transferred` |
| CHECK CONDITION, `SRBST_AUTOSENSE_VALID`, at least 14 bytes of sense, a `sense` buffer given | 2, the sense data copied (up to 18 bytes) |
| CHECK CONDITION otherwise | 1; the CD core then sends REQUEST SENSE, which the storage core answers from the kept copy (`rdcumsco.c` 1636-1648 at `a091751`; the unit core's, 1263-1276, at `06d2baf`) |
| Anything else, or no completion within the harness's bound | -1 |

`CdbLength` by group, not 12 for every block (question 531, (a)): the storage core passes `r->CdbLength` through as the command block's length (`SlotPassThrough(r, s, cdb, r->CdbLength, FALSE)`, `rdcumsco.c` 1734 and 1753 at `a091751`, 1351 and 1370 at `06d2baf`) and judges SYNCHRONIZE CACHE's refusal by it (`SyncNotKnown`, 1743; 1360); the CD core's blocks are of the standard groups, and `rdcumstc.c` gives the length so for a disk. (b) would give the storage core a length the block does not have for every 6- and 10-byte command.

The CD core's `ms` is not applied (question 532, (a)): the storage core bounds each stage of its transport itself (record 0007, section 3, and rdc-usb-dos question 185), and the harness waits at most 120 s for a request that completes later; one still incomplete when the wait ends is answered -1 and printed unfinished; a request the storage core completes within the call is timed, not bounded, by the harness. Each packet's time beside its `ms` is printed and recorded, not judged. (b), the host ending the request at `ms`, would leave the device in the middle of a Bulk-Only command, which is what question 185 rules out.

### 2.3 The sense data, both ways (question 534)

The storage core takes the sense of every failed request itself (record 0007, change C1), so a host over it can answer 2; a host whose transport keeps no sense answers 1 and the CD core sends REQUEST SENSE. Both are read (question 534, (a)): a command `cnoauto` makes the packet function answer 1 where it would answer 2, and the runner counts the REQUEST SENSE packets sent, none with the sense given, one for each try without, the same sense either way. (b), the first way alone, would leave the storage core's kept copy, the path a host without autosense depends on, unread with a drive.

### 2.4 The configurations and the checks

`ehci`: QEMU's `usb-ehci`; on root port 1 a `usb-bot` with one `scsi-cd` (a 64 MB image, a CD to QEMU); on port 2 a `usb-bot` with a `scsi-hd` as LUN 0 and a `scsi-cd` of 800 MB as LUN 1 (past QEMU's CD size, so a DVD to it). `uhci`: `piix3-usb-uhci` with one `usb-bot` and `scsi-cd` on port 1, at full speed. Every image is seeded random bytes made new for each run (the DVD's first 12,288 sectors and 32 sectors at 400,000, the rest zero), and every read of the image's sectors checked for its data (section 2.4's READ(10), READ(12) and READ CD checks, the reads after the load and of the new disc) is compared with the image by CRC-32; the read after the refused reads is checked for its status alone.

On each drive: the logical units the storage core finds, of type 5 beside a disk of type 0; the CD core's set-up (`RdcuCdInit`) with the medium and its capacity; the storage core's slot with 2,048-byte blocks and the last block; READ(10) of 1, 32 and 4,096 sectors (8 MB, which the storage core splits) and READ(12) equal to the image, and on the DVD a read past the CD size; READ CD raw; READ TOC formats 0 (LBA and MSF), 1 and 2, and WINUSB's `RdcuCdReadTocMsf`; GET CONFIGURATION's profile (CD-ROM 0008h, DVD-ROM 0010h) and features; MODE SENSE(10) page 2Ah. On the first drive of each configuration: a read past the last sector, with the storage core's sense data and without (section 2.3), and a good read after. On `ehci`'s first drive: PREVENT ALLOW MEDIUM REMOVAL; the eject while locked refused and the refusal reaching the caller (record 0004, section 10); the eject, the tray open, the port driver's medium query, the load, the medium marked changed; PLAY AUDIO MSF and a play of no sectors (question 47); READ SUB-CHANNEL, last. On both first drives: the disc changed by QEMU's monitor (`blockdev-change-medium`), the change seen, the new disc's capacity and data, the storage core's slot following it; the disc taken out (`eject`), no medium; the first disc put back. On `uhci`: the drive unplugged (`device_del`), the slot emptied, the host told, the CD core answered no medium on the empty slot. For the whole run: every packet's command block length its group's (question 531), none at the harness's bound (question 532), QEMU's guest-error log empty, every QEMU ended by its process id.

### 2.5 What it closes (question 533)

Nothing is ticked (question 533, (a)). Task 3.4's line names a drive read through a host, and Phase 3's exit "rdc-usb-dos's Phase 3 records Bulk-Only disks and CD and DVD drives read through the core"; the harness's test host is neither rdc-usb-dos's nor a host a user runs. The reading is recorded as the emulator reading of question 42's option (c), the line's "Begun" says so, and the tick stays for rdc-usb-dos's reading at its pin. (b), ticking 3.4 on the harness under question 288, would read that rule as letting a test host stand for the host the line names; question 288 lets an emulator stand for hardware, not one host for another.

## 3. The questions

Numbered in the roadmap, 530 to 534, each decided under the maintainers' standing instruction by its recommended option:

- **530. Where the packet function over the storage core is written.** (a) In the harness's test host alone, `tests/cdrom/rdcucdtc.c`; (b) a shared module beside the CD core that every host over the storage core links. Recommended: (a) (section 2.1).
- **531. The command block length given to the storage core.** (a) By the operation code's group (SPC-4), 12 for the groups it leaves reserved or vendor specific; (b) 12 for every block. Recommended: (a) (section 2.2).
- **532. The packet's `ms` over the storage core.** (a) Not applied, the storage core's stage bounds standing; the harness waits at most 120 s for a request that completes later, and one still incomplete when the wait ends is answered -1 and printed unfinished; a request completed within the call is timed, not bounded; the late packets recorded; (b) the request ended by the host at `ms`. Recommended: (a) (section 2.2).
- **533. What the reading closes.** (a) Nothing ticked, task 3.4's line saying the reading of question 42's option (c) is made in a test host; (b) task 3.4 ticked on it. Recommended: (a) (section 2.5).
- **534. The sense data's two ways.** (a) Both read, with the storage core's sense data and without; (b) with them alone. Recommended: (a) (section 2.3).

## 4. What it changes

New files only: `tests/cdrom/rdcucdtc.c`, `tests/cdrom/run_cdrom.py`, `tests/cdrom/recorded.txt` (lines of a reading's serial log, the self-test's input), `tests/cdrom/README.md`; this record; `docs/testing/cdrom-storage-harness.md`; rows in `docs/design/README.md` and `docs/testing/README.md`; task 3.4's "Begun" and questions 530 to 534 in `docs/roadmap.md`. No core, no contract header, no build or check script changes. The whole build does not run the harness (as `tests/storage` and `tests/harness-hid` are not run by it).

## 5. What the reading found, for question 42

Emulator readings, each configuration twice, before and after record 0016's step 5 was merged in, with the same results; the counts, the commits and the altered copies are in `docs/testing/cdrom-storage-harness.md`.

- **Option (c) works as it stands for what was read.** Every command the CD core sent went through `UsbScsiExecute` and came back with the status, the bytes moved and the sense data the packet function needs: to the drive, but for REQUEST SENSE, which the storage core answered from its kept copy (`rdcumsco.c` 1263-1276 at `06d2baf`); nothing of the storage core's request interface was missing, so (a), a pass-through entry, is not called for by these readings. The storage core took each drive into a slot of type 5 with its block size and last block at attach, and its slot gave a new disc's last block once the CD core's READ CAPACITY had passed through it.
- **The sense data both ways** (question 534): with the storage core's sense data, a refused read cost one packet a try and no REQUEST SENSE; without them, the CD core's REQUEST SENSE was answered by the storage core from its kept copy with the same sense; an altered host answering 1 throughout passed every other check, the disc changes' unit attentions among them.
- **The medium is the CD core's to watch:** the storage core's medium service skips a unit that is not a disk's (`MscMediaService`, `rdcumsco.c` 2010, at `a091751`; `RdcuMsUnitWork`, 1625, at `06d2baf`), so a changed disc reached the test host only through the CD core's unit attention, as record 0007's correction to question 42 has it; the storage core called `OsScsiMediaChange` for the unplug alone.
- **The emulator's limits, not the cores':** QEMU's `scsi-cd` refuses READ CD, answers READ TOC format 1 with its descriptor's bytes all zero, and has no audio play; and QEMU's source takes operation code 42h for UNMAP, data to the device, on every device type, so READ SUB-CHANNEL, data from the device, stopped its `usb-storage` (`usb_msd_fatal_error`), as the storage harness's first reading found for a command whose direction the device takes the other way (`docs/testing/storage-core-harness-reading.md`, "Not read"). Those parts of the command set are not read on a drive here.
