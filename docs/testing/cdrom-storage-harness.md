# The CD and DVD command set through the storage core, in the bare-metal harness

Emulator readings of design record 0024: the CD core of `src/basic/cdrom` (record 0007) sent to QEMU's `scsi-cd` drives through the storage core of `src/basic/storage` (record 0004), by the packet function a test host builds over `UsbScsiExecute` and `SCSI_REQ` (roadmap question 42, option (c)), in rdc-usb-core's bare-metal harness. Each configuration read twice. Roadmap task 3.4 is not ticked by them (question 533).

## What was built and run

- **This repository** at commit `abfa151` (branch `wt/cdlane`): `tests/cdrom/rdcucdtc.c` and `run_cdrom.py` as committed there; `src/basic/storage` and `src/basic/cdrom` as on `dev` at `a091751`, unchanged.
- **rdc-usb-core** at `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`), a worktree at that commit, read only: `tests/harness` and `src`, as `tests/storage` takes them.
- **One kernel**, 21 units (the storage harness's, with `tests/cdrom/rdcucdtc.c` in place of `tests/storage/rdcumstc.c`, and the CD core's two), built on the build host with GCC 15.2.0 and GNU ld 2.46 (a WSL Ubuntu distribution) by `run_cdrom.py --build-only`, rdc-usb-core's harness flags, the three controllers in it: no unit gave a warning. `kernel-cdrom.elf`, SHA-256 `7f69993485ee8e155cbf498d94293ba00f7acf629545f37c3038e9a8ad9bb560`.
- **QEMU** 11.1.0, commit `e470268ff4`, on a second build machine, which ran the kernel by `--kernel` (its SHA-256 the same there) with Python 3.14: `python tests/cdrom/run_cdrom.py --kernel <kernel> --core <rdc-usb-core> --qemu <qemu-system-i386> --work <folder> --vm <folder> --runs 2`. That machine had no git checkout of either repository, so the runner's commit fields are empty there; the commits are those above.

## The configurations

As `tests/cdrom/README.md` gives them: `ehci` (`usb-ehci`; a `usb-bot` with a `scsi-cd` of 64 MB on root port 1; a `usb-bot` with a `scsi-hd` of 16 MB as LUN 0 and a `scsi-cd` of 800 MB as LUN 1 on port 2) and `uhci` (`piix3-usb-uhci`; a `usb-bot` with a `scsi-cd` of 64 MB on port 1). Every image seeded random bytes made new for each run (the 800 MB image's first 12,288 sectors and 32 sectors at 400,000, the rest zero), and a second CD image of 16 MB for the disc changed to.

## What was read

| Configuration | Run 1: checks, pass, FAIL, not read | Run 2 |
|---|---|---|
| `ehci` | 74, 69, 0, 5 | 74, 69, 0, 5 |
| `uhci` | 44, 42, 0, 2 | 44, 42, 0, 2 |
| Total | 118, 111, 0, 7 | 118, 111, 0, 7 |

236 checks over both runs, 222 passed, 0 failed, 14 not read; the same checks gave the same result in both runs.

**Passed in both runs** (each drive unless it says otherwise):

- The storage core took each drive into a slot of type 5 by Bulk-Only (protocol 50h), the two LUNs of port 2 as a disk slot (type 0) and a CD slot, each device at its place and speed (high on EHCI, full on UHCI); at attach, before the CD core sent anything, each CD slot already had 2,048-byte blocks and its last block (32,767; 409,599).
- The CD core's set-up (`RdcuCdInit`): TEST UNIT READY, READ CAPACITY, the medium and its capacity (32,768 and 409,600 sectors); a forced TEST UNIT READY ready.
- READ(10) of 1, 32 and 4,096 sectors (8 MB, one request, which the storage core split into commands of its largest size, 120 KB on EHCI and 64 KB on UHCI) and READ(12) of 32, each equal to the image by CRC-32; on the 800 MB drive also 32 sectors at 400,000, past a CD's size. 8 MB in one packet: 744 and 774 ms on EHCI, 9,751 and 9,777 ms on UHCI (the packet lines' times).
- READ TOC format 0 in LBA (track 1, a data track, at 0; the lead-out at the capacity) and in MSF (the lead-out at the capacity's MSF); format 1's 12 bytes with session 1 of 1; format 2 with four entries and the lead-out (A2h) found; WINUSB's `RdcuCdReadTocMsf`, 20 bytes.
- GET CONFIGURATION: the current profile CD-ROM (0008h) on the 64 MB drives and DVD-ROM (0010h) on the 800 MB one, the Core (0001h) and Removable Medium (0003h) features there and current. MODE SENSE(10) page 2Ah parsed, the lock and the eject there.
- On the first drive of each configuration: READ(10) past the last sector refused with sense 5/21/00, the range class (`RDCU_CD_SENSE_RANGE`), after three tries; with the storage core's sense data (answer 2) no REQUEST SENSE sent; without them (answer 1, `cnoauto 1`) one REQUEST SENSE a try, 18 bytes each, answered by the storage core from the slot's kept copy, the same sense; a good read after.
- On `ehci`'s first drive: the lock (PREVENT ALLOW MEDIUM REMOVAL) taken; the eject while locked refused with 5/53/02 (medium removal prevented), the refusal reaching the caller as record 0004, section 10, has it for a CD slot, the medium still there; unlocked; the eject done; then no medium (2/3A/00), `RdcuCdMedia` 256 (no medium, one change); the load done; the medium and its capacity again, the medium marked changed, a read equal to the image. PLAY AUDIO MSF refused by the drive with 5/20/00, the refusal reaching the caller; a play of no sectors refused by the core with nothing sent (question 47).
- On both first drives: the disc changed by QEMU's `blockdev-change-medium`; the CD core saw the change (the drive's unit attentions 6/3A/00 and then 6/28/00, each taken by the storage core's sense data), the new disc's capacity (8,192 sectors) and a read equal to its image; the storage core's slot gave the new disc's last block (8,191) once the CD core's READ CAPACITY had passed through it. The disc taken out by QEMU's `eject`: no medium, NOT READY 2/3A/00; a read with no medium refused, the medium checked first. The first disc put back: its capacity again.
- On `uhci`: the drive unplugged (`device_del`): the storage core emptied the slot and called `OsScsiMediaChange` for it; the CD core then answered no medium on the empty slot, with the storage core's 2/3A/00.
- For the whole run: 66 packets on `ehci` and 38 on `uhci`, each command block the length of its operation code's group (6 for 00h, 03h, 1Bh, 1Eh; 10 for 25h, 28h, 42h, 43h, 46h, 47h, 5Ah; 12 for A8h, BEh); no packet past its own `ms` and none left unfinished at the harness's 120 s wait; QEMU's guest-error log empty but for its storage device's trace; every QEMU the runner started ended, killed by its process id.

**Not read, in both runs (emulator limits):**

- **READ CD (raw, 2,352 bytes):** QEMU's `scsi-cd` refuses it, 5/20/00 on the drive of LUN 0 and 5/25/00 on the drive of LUN 1 (the cause of the second answer not read). Its user data are not compared.
- **READ TOC format 1, the first track of the last session:** QEMU's answer has the descriptor's bytes all zero (track 0 at 0), where MMC-6 has track 1 at 0 for a disc of one session; QEMU's source writes the header alone (`scsi_disk_emulate_read_toc`, "only a single session defined").
- **READ SUB-CHANNEL** (`ehci`'s first drive, sent last): QEMU's `usb-storage` logged `usb_msd_fatal_error` for it, once each run, and the storage core logged "bad CSW" and "reset recovery"; the CD core answered -1. QEMU's source takes operation code 42h for UNMAP, data to the device, on every device type (`scsi_cmd_xfer_mode`), and its `usb-storage` stops at a data-in command it holds for data-out (`usb_msd_transfer_data`), taking no command block until a USB port reset, as the storage harness's first reading found (`storage-core-harness-reading.md`, "Not read"). So READ SUB-CHANNEL, and the audio play state it would report, are not read on a drive here.

**Seen, not judged:** a disc changed by QEMU gave two unit attentions (6/3A/00, then 6/28/00), and the CD core's `gen` rose by one for each, two for one change (WINUSB's `cmd` counts every unit attention, `rdcucdco.c` 68-74); its `changed` mark was set once. The storage core's `MediaGen` of a CD slot stayed 1 through every disc change, and it called `OsScsiMediaChange` only for the unplug: its medium service skips a unit that is not a disk's (`MscMediaService`, `rdcumsco.c` 2010, at `a091751`), so the CD core is what sees a CD slot's medium.

## Read again after record 0016's step 5

`dev` moved while this work was made: record 0016's step 5 (the storage core's unit core, with today's slots a layer over it, `src/basic/storage/rdcumssl.c`) was merged into it, and `dev` was merged into this branch, `06d2baf`. The storage harness's unit lists took `rdcumssl.c`, and so did this kernel, read from them: 22 units, no unit gave a warning; `kernel-cdrom.elf`, SHA-256 `64b8d831d7651fa3c15f5480675198be0eae736d6566205424908a0a4218d1c8`, the same rdc-usb-core and QEMU, run on the second machine as above, `--runs 2`.

- **Result:** 236 checks, 222 pass, 0 FAIL, 14 not read; each run `ehci` 74, 69, 0, 5 and `uhci` 44, 42, 0, 2, the same checks not read as above, with the same evidence.
- 8 MB in one packet: 768 and 770 ms on EHCI, 9,748 and 9,717 ms on UHCI; 67 and 66 packets on `ehci`, 38 on `uhci`. `usb_msd_fatal_error` once in each `ehci` run, at READ SUB-CHANNEL; `OsScsiMediaChange` for the unplug alone; a CD slot's `MediaGen` 1 through every disc change. The unit core's work returns at once for a unit that is not a disk's (`RdcuMsUnitWork`, `rdcumsco.c` 1625 at `06d2baf`), as the slots' medium service did before.
- The runner's self-test at `06d2baf`: 20 cases, 0 failed. The two altered copies of the test host were not built again on this tree; what they alter is the test host's alone.

**At `feae75c`**, after an independent review's fixes (a request completed within `UsbScsiExecute`'s call no longer taken for one left unfinished, the 120 s wait now for a request that completes later; READ TOC format 1 judged not read only when the descriptor's eight bytes as received are all zero, which the session line now prints; the play of no sectors checked for no packet sent; the lock checked for the `locked` state; the runner refusing an empty selection): one kernel, 22 units, no unit gave a warning, SHA-256 `0e0c9873c80ea17e8565e5c925d37b58cbf5b31113d52c094463a70ab86063f2`, run on the second machine as above, `--runs 2`.

- **Result:** 236 checks, 222 pass, 0 FAIL, 14 not read; each run `ehci` 74, 69, 0, 5 and `uhci` 44, 42, 0, 2, the same checks not read with the same evidence, READ TOC format 1's descriptor bytes `0000000000000000` on both drives of `ehci`. 8 MB in one packet: 794 and 666 ms on EHCI, 9,707 and 9,789 ms on UHCI; 67 and 66 packets on `ehci`, 38 on `uhci`, none printed unfinished; `usb_msd_fatal_error` once in each `ehci` run, at READ SUB-CHANNEL. (A kernel at `6182006`, between the two reviews, read the same: 236, 222, 0, 14.)
- `tests/cdrom/recorded.txt` taken again from this reading's `ehci` run 1. The runner's self-test at `feae75c`: 28 cases (the recorded lines and 27 altered copies), 0 failed. The two altered copies of the test host below were made at `abfa151` and not made again.

## The checks bite

- **The runner's self-test** (`python tests/cdrom/run_cdrom.py --self-test`, on the build host, no QEMU): `tests/cdrom/recorded.txt`, then lines of `ehci` run 1's serial log of the first reading, judged by the runner's own functions (READ TOC, the read past the end both ways, the lock and eject, the audio commands, the packets' lengths): 27 checks, all passing but READ TOC format 1's first track, judged not read as in the reading; then 19 altered copies of those lines, each changing one answer, each failing the one check it alters and no other. 20 cases, 0 failed; at `feae75c`, over that reading's lines, 27 altered copies, 28 cases, 0 failed (above).
- **Two altered copies of the test host**, each built and run on `ehci` once on the second machine, the rest of the tree as at `abfa151`: (A) the packet function giving the storage core 12 as every block's length: 74 checks, 68 pass, 1 FAIL, 5 not read, the FAIL the command block length check (question 531); (B) the packet function answering 1 where it would answer 2: 74 checks, 68 pass, 1 FAIL, 5 not read, the FAIL "no REQUEST SENSE sent" (REQUEST SENSE packets 1 before the read past the end, 4 after). In (B) every other check passed as in the reading, every CHECK CONDITION's sense, the unit attentions of the disc changes among them, coming through the storage core's kept copy.

## Not read

- A real drive (task 3.4's line); rdc-usb-dos's host, whose packet function is its own (question 533).
- Audio play on a drive (QEMU's `scsi-cd` has none), READ SUB-CHANNEL, READ CD, a disc of several tracks or sessions, CD-TEXT, the ATIP and the PMA (formats 3 to 5), a DVD's own structures.
- A drive behind a hub, OHCI, the EHCI companion, xHCI (the harness's xHCI is a stub), the storage core's queued requests (`UsbScsiQueue`) for a CD slot, a device reset, a packet that times out.
- The CD core's host test (`scripts/test-cdrom.ps1`) was not run again: no file it builds changed.
