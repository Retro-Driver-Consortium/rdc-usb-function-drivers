# The storage core in the bare-metal harness: first reading

Emulator readings, each configuration read twice. What was run, on what, and what was read, for design record 0004 (proposed), section 6, and roadmap tasks 3.1 to 3.3 (begun; none ticked).

## What was built

- **This repository** at commit `d937bdd` (`tests/storage/tstor.c` and `run_storage.py` as committed there; `src/storage` as arrived in `b26537b`).
- **rdc-usb-core** at commit `8ab4bcadebf5450c28b2b1c019da0f3b7920096d`, its sibling checkout, read only: `tests/harness` (`boot.S`, `link.ld`, `harness.h`, `os.c`, `main.c`, `stubhc.c`, and `run_harness.py`'s `Guest`), `src/include`, `src/common`, `src/uhci`, `src/ohci`, `src/ehci`, as they stand.
- **One kernel**, 16 units, with GCC 15.2.0 and GNU ld 2.46 (a WSL Ubuntu distribution on the build host), rdc-usb-core's harness flags (`-m32 -ffreestanding -O2 -Wall -Wextra ... -Wdeclaration-after-statement -DUSB_HARNESS`), the three controllers in it (`HAVE_UHCI`, `HAVE_OHCI`, `HAVE_EHCI`): no unit gave a warning.
- **QEMU** 11.1.0 (https://gitlab.com/qemu-project/qemu, commit e470268ff4), `qemu-system-i386 -machine pc -m 256`, the kernel by its multiboot loader.

The command: `python tests/storage/run_storage.py --cc "wsl -e gcc" --ld "wsl -e ld" --work <folder> --vm <folder> --runs 2`.

## The configurations

As `tests/storage/README.md` gives them: `uhci` (`piix3-usb-uhci`; a stick on root port 1, a hub on 2 with a stick on its port 1), `ohci` (`pci-ohci`, the same devices, `RdcUsbOhciOutPackets=32`), `ehci` (`usb-ehci`; sticks on 1 and 2, `usb-bot` with two `scsi-hd` LUNs on 3, `usb-uas` with a `scsi-hd` on 4; `RdcUsbStorageMaxDisks=8`), `ehci-uhci` (`ich9-usb-ehci1` with three UHCI companions; a stick at high speed on 1, a hub on 3 handed to a companion with a stick on its port 1; `RdcUsbStorageMaxTransferKB=16`). Every image 48 MB of seeded random bytes, made new for each run.

## What was read

| Configuration | Run 1: checks, pass, FAIL, not read | Run 2 |
|---|---|---|
| `uhci` | 70, 68, 0, 2 | 70, 68, 0, 2 |
| `ohci` | 70, 68, 0, 2 | 70, 68, 0, 2 |
| `ehci` | 188, 186, 1, 1 | 188, 186, 1, 1 |
| `ehci-uhci` | 85, 84, 0, 1 | 85, 84, 0, 1 |
| Total | 413, 406, 1, 6 | 413, 406, 1, 6 |

The same checks gave the same result in both runs.

**Passed in both runs, on every configuration** (each logical unit, unless it says otherwise):

- The storage core started, registered in rdc-usb-core's class table, and bound every stick: Bulk-Only (protocol 50) on UHCI, OHCI, EHCI and the companion; two LUNs of one `usb-bot` as two slots (`msc 2`, "2 LUN(s)"); `usb-uas` as UAS without streams ("mass storage, UAS, no streams, 1024 KB per command"). Each device at its place and speed, the stick behind the hub on UHCI, OHCI and the companion included.
- INQUIRY (36 bytes, a disk, QEMU's vendor), TEST UNIT READY, READ CAPACITY(10) (the image's last block, 512-byte blocks).
- READ(10) of 1 block, 64 KB and 8 MB, the CRC-32 of what was read equal to the image's; on EHCI, by address and by page frames (the core's `UsbTransferPages` path), on the two sticks, both LUNs and the UAS device.
- WRITE(10) of 1 block, 64 KB and 8 MB (by address, and on EHCI by page frames too), read back and compared in the guest, and every write found in the image after QEMU had ended: 3 writes a stick on UHCI and OHCI and on each LUN, 6 (by address and by page frames) on each EHCI stick and the UAS device, 6 on the `ehci-uhci` EHCI stick and 3 on its companion stick.
- The settings by their proposed names: `RdcUsbStorageMaxDisks=8` gave 8 slots (the fifth logical unit, the UAS device, took slot 4; with WINUSB 1.4's default of 4 an earlier development run logged "no free disk slot (RdcUsbStorageMaxDisks=4)"); `RdcUsbStorageMaxTransferKB=16` gave "16 KB per command", the slots' largest command 16,384.
- A refused operation code: CHECK CONDITION, sense 5/20/00, then TEST UNIT READY good; a READ(10) past the last block: sense 5/21/00 (on the Bulk-Only sticks and the UAS device).
- A READ(10) sent with data OUT (the CDB reads, the request writes) on the first Bulk-Only stick of each configuration: the request fails, the core logs "bad CSW (r=-1 got=0)" (the CSW stalled, read again after clearing the halt, stalled again) and "reset recovery" (the Bulk-Only Mass Storage Reset and both halts cleared, `BotResetRecovery`).
- A device reset through the four reset entries (`sreset`): result 0, and a good READ(10) after it, on the Bulk-Only sticks and the UAS device.
- An unplug during an 8 MB WRITE(10) queued through `UsbScsiQueue` on the second stick (behind the hub on UHCI, OHCI and the companion; on a root port of EHCI): the request ended with SRB status 04, the core logged "reset recovery" for it, the slot was emptied ("slot 1: device removed"), the host's `OsScsiMediaChange` was called for the slot, the foundation removed the device, a request to the empty slot ended with sense 2/3A/00. Plugged again on the same image (`drive_add`, `device_add`): the core took it into the same slot by its identity, and the 64 KB written before the unplug read back equal to its pattern. The write ended 3,034 to 27,025 ms after it was queued. The request's `Transferred` is 0, as the core reports every transport error (`CompleteFromDevice`, WINUSB 1.4 `usbmsc.c` 1270-1272); how much of it reached the image was counted afterwards, in run 2's images only (run 1's were made new): 4,992 of its 16,384 blocks on `uhci`, 7,296 on `ohci`, 6,144 on `ehci`, 4,416 on `ehci-uhci`, each the leading blocks of the request, so the unplug fell during the transfer in each.
- Eject (`UsbScsiEject`) on UHCI, OHCI and EHCI: "ready for removal", then sense 2/3A/00.
- QEMU logged no guest error (its `-D` log less the trace lines of its storage devices), and every QEMU the runner started ended, killed by its process id.

**8 MB times** (ms, as the request's line gives them; reads and writes of the first stick, run 1 and run 2): UHCI about 9,700 (full speed, 64 KB per command); OHCI 760 read, 6,500 write (the OUT budget of 32 packets); EHCI 740-1,180 by address (120 KB per command), 280-310 by page frames; UAS 630-920 by address, 39-54 by page frames; the `ehci-uhci` EHCI stick 2,160-21,190 (16 KB per command, the setting), its companion stick behind the hub 11,050-47,210.

**FAIL, in both runs: UAS after a command that never completes.** On the UAS device, the READ(10) sent with data OUT does not end: QEMU's trace has the command (`usb_uas_command ... tag 0x1`) and no completion, and the core gives up after its UAS timeout (the request's line: 30,005 ms) and logs "UAS recovery" (`UasRecover`: every pipe cancelled and drained, the halts cleared). The next READ(10) then ends with SCSI status 02 and no sense, and QEMU's trace has no `usb_uas_command` for it: the core's recovery does not abort the task on the device (no task management request, no reset), and the core issues its next command with the same tag 1, which it always uses without streams (`UasCommandNoStreams`, WINUSB 1.4 `usbmsc.c` 855, `&m->Tags[0]`), while QEMU still holds tag 1. After the device reset that follows (QEMU: `usb_uas_reset`), the READ(10) is good. This is WINUSB 1.4's UAS path as it arrived; record 0004, question 1 (roadmap question 28), concerns it.

**Not read, in both runs:**

- **A good READ(10) after Bulk-Only reset recovery** (first stick of each configuration): emulator limit. QEMU's `usb-storage` logged `usb_msd_fatal_error` for the command whose direction contradicts its CDB, and took no CBW after the core's reset recovery: its trace has no `usb_msd_reset` from the fatal error until the USB port reset of the device reset, after which the read is good. The Bulk-Only Mass Storage Reset the core sent did not clear QEMU's state; whether it is accepted as the Bulk-Only specification has it is not read here. A development run traced every `usb_msd_*` event and showed the same: `usb_msd_fatal_error`, the next CBW never submitted, `usb_msd_reset` only at the port reset.
- **`usb-uas` on a full-speed controller** (`uhci`, `ohci`, a probe of QEMU, not judged): QEMU accepted `device_add` behind the full-speed hub and no device appeared to the core.

**Seen once in a development run, not since:** on `uhci`, before the runner set the core's debug level for the whole run, the 64 KB READ(10) of the stick behind the hub ended once with SRB status 04 after 32 ms and nothing moved; QEMU's trace has a cancelled command (`usb_msd_cmd_cancel`) on that stick then. The next request (8 MB) was good. It did not come in the two `uhci` runs before it nor in the four after it (two development runs and the two above, all at the core's debug level); its cause is not known.

## After the UAS path out

Design record 0004, section 14 (record 0016, section 6, step 4). Emulator readings, each configuration read twice. What changed in the runner for it: the `ehci` configuration's `usb-uas` (a UAS interface alone, protocol 62h) is judged as refused by the core, the device enumerated and no slot; and the kernel's lists take rdc-usb-core's `src/common/usbsched.c`, `tests/harness/stubxhci.c` and `tests/harness/osfence.c`, without which the kernel did not link at the core's pin (`UsbSchedPlace` and the rest of the periodic schedule, `XhciOps`, `OsPciBusMasterOff` undefined).

- **This repository** at commit `c6af75f`; **rdc-usb-core** at `ff006f817e1d980ae860318822c56687e2487492` (`scripts/core.commit`), a worktree at that commit, read only. One kernel, 19 units, GCC 15.2.0 and GNU ld 2.46 (WSL Ubuntu), QEMU 11.1.0, commit `e470268ff4`. The command: `python tests/storage/run_storage.py --cc "wsl -e gcc" --ld "wsl -e ld" --work <folder> --vm <folder> --runs 2`.
- **Result:** 740 checks, 728 pass, 0 FAIL, 12 not read. Each run: `uhci` 70 checks, 68 pass; `ohci` 70, 68; `ehci` 145, 144; `ehci-uhci` 85, 84.
- **The UAS device**, both runs: enumerated ("device 3: 46f4:0003 class 00, high speed, EHCI port 4 depth 0, addr 4"), and the core's line "device 3: mass storage protocol 62 not supported", no slot. The first reading's FAIL (above, UAS after a command that never completes) has no path left to run.
- **Not read, both runs:** the good READ(10) after Bulk-Only reset recovery on the first stick of each configuration, the emulator limit of the first reading; `usb-uas` behind the full-speed hub on `uhci` and `ohci`, the probe not judged, QEMU answering `device_add` and no device appearing to the core.
- Every other check as the first reading lists them, on the Bulk-Only sticks and both LUNs: passed.

## Not read

- CBI and floppy drives (UFI): QEMU has no CBI device.
- UAS with streams (SuperSpeed, which needs the xHCI core), and the queued Bulk-Only form `BotCommandQueued`, which the core uses only where a controller sets `QueueOk`; no controller core of rdc-usb-core sets it.
- NT 3.x/4.0's placeholder medium and Windows 2000/XP's fixed-medium mode: no system side switches them on here.
- A stall of the data stage alone: QEMU's `usb-storage` pads a short data-in stage and gives the residue in the CSW (the read past the last block), and stalls only after a fatal error.
- Low-speed devices, devices behind a high-speed hub (QEMU's hub is full speed), several requests at once, power management.
- Compiles of `src/storage` with MSVC 6.0 and the NT 4.0 and Windows 2000 DDKs, WDK 7.1 and Open Watcom 2 (roadmap question 17): not made, the kits not being set up on the build host for this work. `usbmsc.c` compiles with GCC 15.2 as C89 with `-pedantic`, with no warning.
- Host tests: none exist yet for the storage core (record 0004, section 6).
