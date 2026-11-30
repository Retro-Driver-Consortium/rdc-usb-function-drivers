# The Verbatim BD drive by passthrough: not enumerated

A real device meant for the storage core (`src/basic/storage`, record 0004) and its CD and DVD commands (`src/basic/cdrom`, record 0007) in rdc-usb-core's bare-metal harness, as `tests/storage/run_storage.py` builds it, under rdc-usb-core's EHCI core: the Verbatim 4K BD RW drive, `18A5:0428`, passed by QEMU's `usb-host`, read-only. QEMU opened the device on the host, but each request the guest sent for its device descriptor came back from QEMU with status -1 and no data, and the core logged "cannot read device descriptor"; the device never reached the storage core, and no SCSI command reached the drive. QEMU logged no libusb line other than the ignored one. A real device on an emulator machine, a single reading; no task is ticked.

## The session's rules

Read-only by nature: no write command and no eject were in the plan. The brief the coordinating session gave required: one device passed through, added once by QMP `device_add`; INQUIRY, TEST UNIT READY (up to 3 tries, 2 s apart) and READ CAPACITY; READ TOC and GET CONFIGURATION as raw commands; a READ(10) of 1 block and of 64 KB only if a disc was in; commands one at a time, 2 s apart, no loops; stop at once on any libusb line other than the exact `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]` (counted apart, as `umone-passthrough.md` has it), on 60 s of harness silence, on a USB warning or error naming the device in the host's System log, or on any sign of a crash. The libusb count was taken after each command. The runner did not enforce every part of that brief by itself: it polled the harness's worker for up to 60 s after the plug, each command had a 120 s timeout, and no separate 60 s silence watchdog or System-log monitor appears in it; the host's System log was checked after the session. No CX31993 was present (the host's device check, before and after: "CX31993 absent"), and the host's Bluetooth device `0E8D:7925`, present, was not passed through.

## What was read

| Item | Identity |
|---|---|
| The device | Verbatim 4K BD RW drive, `18A5:0428`, on the build host bound to WinUSB (nothing installed, removed or rebound for this session). Read before and after the session from the host's device check only: status OK, class USBDevice, service WinUSB. Whether a disc was in was not known |
| QEMU | QEMU 11.1.0, `qemu-system-i386.exe` `dbbf7242e5b0d295e54336c69034a266ee1cc117d7ac6e3060e38bb61651200b`, its `libusb-1.0.dll` `9858e2381221619e26a78a2824e5970c2a7ec48cdb75071c19eb7b61baa268e2`; `usb-host` over libusb's WinUSB back end; TCG |
| The harness | rdc-usb-core at `0e245d28575f936d3fd77eacf5b9bf2ca32eea3b` (its harness, foundation and UHCI, OHCI and EHCI cores) with this repository's storage core and test class at `bfe659d9ce833352e39b29a41d5ebf0fe97fbf85`, built by `run_storage.py`'s own build step with GCC under WSL, 20 units, no compiler output; the kernel `5862ea314c7f4e9a201b666093cc16545d8796a11c05e9522651762fff8fd40c`. Its configuration was new for the session and not tracked: QEMU's `usb-ehci` alone, no disk image, the device added by QMP on port 1, with `-trace usb_host_*` beside the suite's own storage trace events. `run_storage.py` was loaded for its build and its parsers only; its configurations were not run |
| The plug | One QMP `device_add` after the harness was ready: `usb-host`, `bus=hc.0`, `port=1`, `vendorid` and `productid` as integers, `pcap=` a capture file; accepted. QEMU's `info usb`: "Device 0.0, Port 1, Speed 480 Mb/s, Product USB Host Device", a name QEMU gives when it has not read the product string (the Brio 100 and the StoreJet, read beside this session, each showed their own) |

## What happened

QEMU's trace: the device opened on the host ("open_success"), its configuration parsed from what libusb held (one interface, alternate 0, a bulk IN endpoint `81` and a bulk OUT endpoint `02`), then 9 control requests from the guest, each GET_DESCRIPTOR of the device descriptor (`0x8006`, value 256), each completed with "status -1, length 0". No SET_ADDRESS, SET_CONFIGURATION or interface claim followed. The capture holds the 9 submissions and no completion. The harness's serial log has, three times, "usbnt: device 0: cannot read device descriptor (-2)", and no line of the device enumerated; the storage core's slots stayed empty.

| Command | Result | libusb lines other than the ignored one | The ignored line |
|---|---|---|---|
| The plug, then 60 s of the harness's worker | No slot present; "cannot read device descriptor (-2)" three times | 0 | 16 |
| `sls`, `sinq 0`, `stur 0` three times, `scap 0`, READ TOC (`43`, 804 bytes) and GET CONFIGURATION (`46`, 256 bytes) by `sraw 0` | Answered by the core for its empty slot 0, not by the drive: INQUIRY from the slot's defaults ("vendor 'USB' product 'Removable Disk'"), each other command CHECK CONDITION with sense 2/3A/00, the answer the storage suite reads for a request to an empty slot | 0 | 16 |
| The two reads | Not sent: TEST UNIT READY and READ CAPACITY had not passed | - | - |
| QMP `device_del`, `quit` | Accepted; the trace records the close; QMP `quit` ended QEMU, the runner found its process gone, exit 0 | 0 | 16 |

QEMU's error output holds 16 libusb lines, each the ignored line, and no other libusb line, so the stop rule was not met; the session ran its plan to its end and was not repeated. Why each control request failed was not read: libusb printed nothing, and what QEMU's status -1 stands for and which libusb call returned it were not read in QEMU's source. Another QEMU holding the drive is not likely: at the end of the session the host's five other QEMU processes named no `usb-host` on their command lines (a read of their command lines only; a device added to one of them by its monitor would not show there).

## The host after the stop

Read only, each command alone, the output kept with the logs (below). The host's device check after the session: the drive present, status OK, class USBDevice, service WinUSB, as before; the other devices of the sessions unchanged; "CX31993 absent". The System log, errors and warnings, from before QEMU's start to after the stop: none.

## Logs

Kept outside the repository: the capture `03cfafdaa1b58e4b7051e331d32c2301f61c27f3ef32fc4893ce3b22cd1d5d65`; QEMU's trace of `usb_host_*` and the storage events `5e006db6c90ea1f69c405c47704d7708299a1c91383709012ea9a309b992663b`; QEMU's output with its command line and each QMP exchange `bbeaf20b0f919afc58197f5e4b9ed0910df3bd6b5c6aa5aed85cd1899c05bb47`; the harness's serial log `6b83b94ab8765ac7951a84b8fc3b95194e8818321419284582b2a04aeb33f962`; the step log with each count `faf7ef587ca9a256d3073935facd1670d7af775cf86b212b5a2093877d508c79`; the command list `4ad909299561697d0cb70e04501cc2df56e464f05e1718b4d173de31895505ee`; the host's reads before `599d605240c7ca96223bc242f46a0fcd4b0ee47840099ecf4cabc2c1836357ec` and after `b7d52dfb03a6059cac1b0a51d1b8535bc966b4d224a26dc81378296a3629677f` (both written again from the device check's output, their first transcription having turned a backslash and digits into a control byte). The session's runner was changed after this session (a capacity substitution and an identity check for the next device); it is not kept in this session's form.

## What this shows and does not

It shows the drive's device descriptor not reaching a guest through QEMU's `usb-host` on this host, at the first request, while the same QEMU on the same host passed the Brio 100 before this session and the StoreJet after it; and the storage core and its test class answering for an empty slot as the suite expects. It does not show anything of the drive: no INQUIRY, no MMC command and no read reached it. Where the requests failed (the drive, WinUSB, libusb or QEMU) is not known. One plug, a single reading.
