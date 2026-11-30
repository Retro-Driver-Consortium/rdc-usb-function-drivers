# The Transcend StoreJet by passthrough: the storage core on the bare-metal harness, reads and writes

A real device read by the storage core (`src/basic/storage`, record 0004) in rdc-usb-core's bare-metal harness, as `tests/storage/run_storage.py` builds it, under rdc-usb-core's EHCI core: the Transcend StoreJet enclosure, `174C:5106`, an ASMedia bridge offering Bulk-Only and UAS alternates, passed by QEMU's `usb-host`. The core bound the Bulk-Only alternate; INQUIRY, TEST UNIT READY and READ CAPACITY passed, reads of 1 block and 64 KB at the start and 64 KB at the end of the disk passed, and a write of 1 block and one of 64 KB near its end were each read back and compared equal in the guest and read once more. QEMU logged no libusb line other than the ignored one. A real device on an emulator machine, a single reading; no task is ticked.

## The session's rules

The maintainers' word on writing to this device, as relayed to the session by the coordinating session (the relay is not kept with the logs): (maintainers: "Yes, both, data may be lost"), for the USB flash stick and this enclosure. The brief required, as that relay gave it: one device passed through, added once by QMP `device_add`; its vendor and product ids and serial number read back from the device after attachment, including its read of block 0, and before the explicit read and write commands; read-only first, then one write of 1 block and one of 64 KB at a high logical block, each read back and compared, on this device only; at most one device reset (none was sent) and no unplug during a transfer; commands one at a time, 2 s apart, no loops; stop at once on any libusb line other than the exact `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]` (counted apart, as `umone-passthrough.md` has it), on 60 s of harness silence, on a USB warning or error naming the device in the host's System log, or on any sign of a crash. The libusb count was taken after each command. The runner did not enforce every part of that brief: TEST UNIT READY and READ CAPACITY ran less than 2 s apart, each write immediately triggered its verification read, and polling and retry loops existed (the wait for the slot after the plug, and up to three TEST UNIT READY tries). Ordinary commands had a 300 s timeout; no separate 60 s silence watchdog or System-log monitor appears in the runner. The host's System log was checked after the session. No CX31993 was present (the host's device check, before and after: "CX31993 absent"), and the host's Bluetooth device `0E8D:7925`, present, was not passed through.

## What was read

| Item | Identity |
|---|---|
| The device | Transcend StoreJet, `174C:5106`, on the build host bound to WinUSB (nothing installed, removed or rebound for this session). Read before and after the session from the host's device check only: status OK, class USBDevice, service WinUSB, instance serial `MSFT30NB202029162975______` |
| QEMU | QEMU 11.1.0, `qemu-system-i386.exe` `dbbf7242e5b0d295e54336c69034a266ee1cc117d7ac6e3060e38bb61651200b`, its `libusb-1.0.dll` `9858e2381221619e26a78a2824e5970c2a7ec48cdb75071c19eb7b61baa268e2`; `usb-host` over libusb's WinUSB back end; TCG |
| The harness | rdc-usb-core at `0e245d28575f936d3fd77eacf5b9bf2ca32eea3b` (its harness, foundation and UHCI, OHCI and EHCI cores) with this repository's storage core and test class at `bfe659d9ce833352e39b29a41d5ebf0fe97fbf85`, built by `run_storage.py`'s own build step with GCC under WSL, 20 units, no compiler output; the kernel `92db88ec2eeb759812a77ae8e26625a8c090fcb3fdf83968d23672e0e3919706`. Its configuration was new for the session and not tracked: QEMU's `usb-ehci` alone, no disk image, the device added by QMP on port 1, with `-trace usb_host_*` beside the suite's own storage trace events. `run_storage.py` was loaded for its build and its parsers only; its configurations were not run |
| The plug | One QMP `device_add` after the harness was ready: `usb-host`, `bus=hc.0`, `port=1`, `vendorid` and `productid` as integers, `pcap=` a capture file. QEMU's `info usb`: "Device 0.0, Port 1, Speed 480 Mb/s, Product StoreJet Transcend" |

## The device and its alternates

Read back from the capture after the first `sls` and before `sinq`: device descriptor `174C:5106`, its serial number string (index 1) "NB202029162975" followed by six spaces, which the host's instance id carries as six underscores after Windows' `MSFT30` prefix; product "StoreJet Transcend". The descriptors QEMU passed are the device's SuperSpeed set, seen on a high speed port: `bcdUSB` 3.00, one configuration of 121 bytes, one interface with two alternates:

| Alternate | Class, subclass, protocol | Endpoints |
|---|---|---|
| 0 | 08, 06, 50h (Bulk-Only) | `81` bulk IN and `02` bulk OUT, `wMaxPacketSize` 1024, each with a SuperSpeed endpoint companion (`bMaxBurst` 15) |
| 1 | 08, 06, 62h (UAS) | `81` bulk IN with the pipe usage "data-in" (3), `02` bulk OUT "data-out" (4), `83` bulk IN "status" (2), `04` bulk OUT "command" (1); `wMaxPacketSize` 1024; the companions give `MaxStreams` 5 (32 streams) on the first three and none on the command pipe |

The core bound alternate 0 ("mass storage, subclass 06 protocol 50, 1 LUN(s), 120 KB per command"); QEMU claimed interface 0 and set no other alternate (no SET_INTERFACE in the trace). A bulk `wMaxPacketSize` of 1024 is not a high speed value; the core and QEMU ran with it, and what QEMU did with it was not read in its source.

## What happened

Before the first command the core attached the device: INQUIRY, TEST UNIT READY, MODE SENSE(10) of all pages, READ CAPACITY(10) and a READ(10) of block 0, after which it logged "slot 0: 2 partition(s), a removable medium". The MODE SENSE asked for 192 bytes and got 40; the device then stalled the bulk IN endpoint for the status, the core cleared the halt (CLEAR_FEATURE, taken by QEMU itself) and read the status wrapper: status 0, residue 152. That stall is the only non-zero completion in the capture and the trace.

| Command | Result | libusb lines other than the ignored one | The ignored line |
|---|---|---|---|
| The plug | "174c:5106 class 00, high speed, EHCI port 1", "StoreJet Transcend", the slot present: `last 125045423 bs 512`, ready | 0 | 32 |
| `sinq` | "type 0 rmb 1 vendor 'StoreJet' product 'Transcend'"; the capture holds one INQUIRY only, the core's at attach, so this answer came from what the core read then | 0 | 32 |
| `stur` | Good at the first try | 0 | 32 |
| `scap` | "last 125045423 bs 512": 125,045,424 blocks of 512 bytes | 0 | 32 |
| `srd` 1 block at 0, 64 KB at 0 | Good, 512 and 65,536 bytes | 0 | 32 |
| `srd` 64 KB at 125,045,296 (the last 128 blocks) | Good; CRC `d7978eeb`, the CRC-32 of 65,536 zero bytes | 0 | 32 |
| `srd` 1 block at 124,979,880 and 64 KB at 124,979,944, before the writes | Good; CRC `b2aa7578` and `d7978eeb`, the CRC-32 of 512 and 65,536 zero bytes | 0 | 32 |
| `swr` 1 block at 124,979,880 (seed 4242) | WRITE(10) and READ(10) good, "verify ok", CRC `dd02c4a6` | 0 | 32 |
| `swr` 64 KB at 124,979,944 (seed 4343) | WRITE(10) and READ(10) good, "verify ok", CRC `2c15af3e` | 0 | 32 |
| `srd` the two regions once more | CRC `dd02c4a6` and `2c15af3e`, equal to what was written (the runner's write pattern for those seeds and sizes gives the same two values) | 0 | 32 |
| `sls`, then QMP `device_del` | Slot 0 still present and ready; at the unplug the core logged "device 0: removed" and "slot 0: device removed" | 0 | 32 |

QEMU's error output holds 32 libusb lines, each the ignored line, and no other libusb line. QMP `quit` ended QEMU; the runner found its process gone, exit 0. In all, 18 commands went to the device by Bulk-Only (the capture's command wrappers): the 5 of the attach, 2 of TEST UNIT READY and READ CAPACITY, 9 reads and 2 writes; each status wrapper gave status 0 and residue 0 but the MODE SENSE's.

The writes changed 129 blocks within the last 65,544 blocks (32 MiB plus 4 KiB) of the disk, which read as zeros before; what the two partitions hold, and whether those blocks lay in one, was not read.

## The host after the stop

Read only, each command alone, the output kept with the logs (below). The host's device check after the session: the StoreJet present, status OK, class USBDevice, service WinUSB, as before; the other devices of the sessions unchanged; "CX31993 absent". The System log, errors and warnings, from before QEMU's start to after the stop: none.

## Logs

Kept outside the repository: the capture `802cdb48afdf7ee3bf3c9fe4d866ca09c20460ef1c43c78a4d45fddbe3761692`; QEMU's trace of `usb_host_*` and the storage events `0951fe67a62dedb037d56163046f14852032795da5639401e1fc20c03d890190`; QEMU's output with its command line and each QMP exchange `a4002a84084986d10bb315a4bb78c694cccc3d5f808d17c54945134a07dbdd53`; the harness's serial log `9878422602dbd40ce9ecd477fe3436af86f6f0d28d610a03ddadd6ce2fcbad72`; the step log with each count `3753ed1617c5bb6854c185ff60238d7fd5445156c9668036c1433bc75a7a0ea3`; the session's runner `6a851a7c78c7be59920e7c2ecc716625ba17ca01e63002758937df14f5abc78e` and its command list `52a6ab5025e8de8cf80c92e11e4256b5bab55b9e7d7a65268268f138e6e683cd`; the host's reads before `e0094112c76b27ab2388afe7d24a463cf0a61195619fcade1a65cc1a8a162c54` and after `b2ce3785192b53ba38c581e722a9927857273c8bf3536601e9a141d35c943883`.

## What this shows and does not

It shows the storage core attaching a real Bulk-Only disk behind a bridge that also offers UAS, by its Bulk-Only alternate, under rdc-usb-core's EHCI core, and moving data both ways with it: reads at both ends of a 64 GB disk, and writes of 1 block and 64 KB read back equal; and the core's recovery from a stalled status stage at attach, the only one met. It does not show the UAS alternate (the core refuses protocol 62h and the class UAS engine is on no harness), a SuperSpeed link (the harness has no xHCI core for storage), large transfers above 64 KB, a device reset, an unplug during a transfer, or any Windows driver. One plug, a single reading.
