# The Verbatim BD drive: why passthrough found no device

Why the Verbatim 4K BD RW drive, `18A5:0428`, was not enumerated when QEMU's `usb-host` passed it to rdc-usb-core's bare-metal harness on EHCI: each of the guest's 9 GET_DESCRIPTOR requests for the device descriptor came back from QEMU with status -1 and no data, and the core logged "cannot read device descriptor (-2)". The cause is on the build host. Windows lists the drive's device as bound to WinUSB, but the driver running on it is still Windows' own USB storage driver, and the device is flagged as needing a restart. libusb cannot open a WinUSB session on it, and QEMU fails every control request it is given. Nothing in this repository or in rdc-usb-core is at fault. After the host restarted, the drive's device ran WinUSB, and the same passthrough session read it (section "After the restart"). Each reading is a single one.

## What was read on the host

All of it was read only. Each command ran alone, and the device check (status, class and service of each session device) ran before and after with the same output. No driver was installed, removed or rebound, and no device was restarted.

| Read | What it showed |
|---|---|
| The device check | The drive present, status OK, class USBDevice, service WinUSB, before and after; "CX31993 absent"; the host's Bluetooth device `0E8D:7925` present and not opened |
| The drive through libusb, by a script written for this reading (not tracked) that loads the same `libusb-1.0.dll` QEMU loads (`9858e2381221619e26a78a2824e5970c2a7ec48cdb75071c19eb7b61baa268e2`, which reports libusb 1.0.30.12037), with libusb's debug log on | Bus 1, address 8 (QEMU's trace named it "dev 1:8"); high speed; port path 1.1, behind a hub `05E3:0610` (high speed, bcdUSB 2.10) whose port 3 has the Sound Blaster Play! 2, so the hub is not part of the drive. Device descriptor as libusb holds it: bcdUSB 2.10, class 00/00/00, bMaxPacketSize0 64, bcdDevice 01CD, one configuration; one configuration descriptor of 32 bytes (one interface, two bulk endpoints, as QEMU's trace parsed it). Then `libusb_open` succeeded; a GET_DESCRIPTOR of the device descriptor with no interface claimed (as QEMU sends it before the guest's SET_CONFIGURATION) returned `LIBUSB_ERROR_NOT_FOUND`; the claim of interface 0 returned `LIBUSB_ERROR_ACCESS`, libusb logging "could not access interface 0: [50] The request is not supported."; GET_DESCRIPTOR of the device, configuration and BOS descriptors after that each returned `LIBUSB_ERROR_NOT_FOUND`. No request reached the drive's endpoint 0: each failed in libusb before it was sent |
| The device's properties in Windows, by a read-only script (not tracked), beside the Brio 100 and the Play! 2, both also on WinUSB | All three: service WinUSB, driver provider libwdi, the same WinUSB INF version, no upper or lower filters (none on the class either). The drive's driver stack: `\Driver\USBSTOR`, `\Driver\ACPI`, `\Driver\USBHUB3`, with a child `USBSTOR\CdRom&Ven_HL-DT-ST&Prod_BD-RE_BU40N&Rev_1.05`. The Brio's and the Play! 2's stacks have `\Driver\WINUSB` where the drive has `\Driver\USBSTOR`, and no child. The drive's devnode status is `0x0180610A`, the other two `0x0180600A`: the drive alone has bit `0x100`, which `cfg.h` of the NT 4.0 DDK names `DN_NEED_RESTART` ("System needs to be restarted for this Devnode to work properly") |
| The host's System log, errors and warnings of the last 60 minutes, after the reads | None |

So the drive's device has WinUSB recorded as its driver, but the USB storage driver that ran before the rebinding is still the one loaded, and Windows is waiting for the device to restart. Why it was not restarted at the rebinding was not read; that the storage driver's CD-ROM child (and whatever holds it open) kept it from stopping is likely but not read.

## How that becomes status -1

Read in reference sources (kept outside the repository: QEMU version 11.1.0, `hw/usb/host-libusb.c` `2d8800a97aed333db7476584db0b7f51e3d35a018fad90ac8b173b9cf2d9e9b7` and `include/hw/usb/usb.h` `a2d04e9d5d0c33c897b39fbe2c6ef310764a0d1288ee7284b6c82b8309362471`; libusb version 1.0.30, `libusb/os/windows_winusb.c` `1f6d600a0c579d2d7b13a86997e8fbe3ef47f2a5b0f014842e2143a4714f82fc`). The running QEMU build identifies commit e470268ff4; the reference files were not verified against that commit.

1. QEMU claims the device's interfaces only when the guest sets a configuration (`usb_host_set_config`, `usb_host_claim_interfaces`); the guest's first GET_DESCRIPTOR goes out with none claimed (`usb_host_handle_control`), and the session's trace has no claim line.
2. libusb's WinUSB back end needs an interface for a control transfer, so it claims one itself (`winusbx_submit_control_transfer`, `auto_claim`). Its claim of interface 0 calls WinUSB's `Initialize` on the device's handle. On the drive that call fails with error 50, the claim returns `LIBUSB_ERROR_ACCESS` (`winusbx_claim_interface`), no interface can be claimed, and the submission returns `LIBUSB_ERROR_NOT_FOUND`. That is the sequence the host read logged.
3. In `usb_host_handle_control`, a submission that fails with anything but `LIBUSB_ERROR_NO_DEVICE` sets the packet's status to `USB_RET_NODEV` and returns at once: that is -1 (`usb.h`), with no data. This explains the trace's "status -1, length 0" on each of the 9 requests, and the session's capture (`03cfafdaa1b58e4b7051e331d32c2301f61c27f3ef32fc4893ce3b22cd1d5d65`, read again here) holding 9 control submissions on endpoint 0 and no completion.
4. The core gets no answer to any of its descriptor requests and logs "cannot read device descriptor (-2)". It never gets as far as SET_ADDRESS. The storage core's slots stay empty, and the commands of the session were answered by the core for an empty slot, as its suite expects.

Why QEMU printed no libusb line: on that path QEMU itself prints nothing. libusb's own warnings and errors were not printed either, by the order in `usb_host_realize`: `usb_host_init` sets libusb's log level from a static `loglevel` before the device's `loglevel` property (default `LIBUSB_LOG_LEVEL_WARNING`) is copied into it, so at the first `usb-host` device the level set is 0. This is read in the source only, not tested. It means a stop rule that counts libusb lines in QEMU's output sees only the lines QEMU prints itself (as `libusb_kernel_driver_active`), not libusb's own.

## Whose it is

- **The build host's binding:** the cause. The drive's device needs a restart to load WinUSB. After that, its stack should read `\Driver\WINUSB` with no `USBSTOR` child. Before the host restart, the drive's stack contained `USBSTOR` and its devnode had `DN_NEED_RESTART`. After the host restart, the stack contained `\Driver\WINUSB` and had no children. Unplugging and plugging it in again, and disabling and enabling it in the Device Manager, were not tested.
- **QEMU:** it works as written, but its answer hides the cause. A failed submission is answered "no device" and nothing is logged.
- **rdc-usb-core and this repository:** no defect. The core treated a device that never answered as no device; the storage core answered for an empty slot.
- **Not the cause:** a SuperSpeed device behind EHCI (the drive is high speed, bcdUSB 2.10, so QEMU's xHCI is not needed); a hub inside the drive (the hub `05E3:0610` also has the Play! 2); a composite device bound on one interface only (one interface, bound at the device).

## What this shows and does not

It shows, on the build host, that the drive's device runs the USB storage driver while Windows records WinUSB for it, and that libusb (the same DLL as QEMU's) cannot claim it and fails a GET_DESCRIPTOR in the same way the session's trace shows. It does not show the drive enumerating after a restart, nor anything of the drive's MMC commands. The before-restart readings ran no guest. The after-restart session is in the next section.

## After the restart

The host restarted, which restarted the drive's device. The properties read again showed `\Driver\WINUSB`, `\Driver\ACPI`, `\Driver\USBHUB3`, no children, devnode status `0x0180600A` (no `DN_NEED_RESTART`), the same as the Brio 100 and the Play! 2. The libusb read, run again, opened the drive, returned the device descriptor (`12 01 10 02 00 00 00 40 a5 18 28 04 cd 01 01 02 03 01`) with no interface claimed, claimed interface 0 (return 0), returned the configuration descriptor (32 bytes, one interface, class 08 subclass 06 protocol 50, two bulk endpoints) and the BOS descriptor (42 bytes), and released the interface. So the cause named above is the one: with WinUSB running, the same DLL and requests that failed now succeed.

The passthrough session was then run again, unchanged (rdc-usb-core's bare-metal harness with the storage core of this branch, the drive by `usb-host` on EHCI port 1, added once, a plan of read-only commands one at a time, with a 2 s delay after ordinary commands and none after a successful readiness check; no write, no eject, no reset; the stop rule on any libusb line other than `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]`). Results, from its step log:

| Step | Result |
|---|---|
| Plug | QEMU's `info usb` listed "Verbatim 4K BD RW" at 480 Mb/s; the core logged the device as `18a5:0428`, high speed, EHCI port 1, mass storage subclass 06 protocol 50, 1 LUN, 120 KB per command; slot 0 type 5 ("HL-DT-ST BD-RE BU40N") |
| `sinq` | srb 01, scsi 00, 36 bytes, no sense |
| `stur` | srb 01, scsi 00, sense 0/00/00 at the first try |
| `scap` | srb 01, last LBA 2295103, block size 2048 |
| READ TOC (`43`) and GET CONFIGURATION (`46`) by `sraw` | srb 01, scsi 00, no sense; 24 and 256 bytes transferred (the contents were not decoded here) |
| READ(10), 1 block at LBA 0, then 32 blocks (64 KB) at LBA 16 | srb 01, scsi 00, no sense; 2048 and 65536 bytes transferred (the data was not compared or decoded here) |

The libusb lines counted: 32 of the ignored form and none other, after the plug and after every step and after the unplug. The drive was removed with `device_del`, QEMU quit with exit 0 and its process was gone, and the device check after the session listed the same lines as the one before it. The ready drive and the capacity show a medium in the drive; which kind was not read. A single reading; no task is ticked by it.

## Logs

Kept outside the repository: the libusb read's report `5169d13f2671ade6d90402419eed4086e34fc36a7dd36f00849f03a2102ba57e` and its debug log (486 lines) `d5acebe59e9f06af1abcc9824af744b67dc6ddac3f15439c878ede5de978dcf6`, its script `8a134d995f10d1bd72096eebbe9438a1e04054893dc82f5297a981c21fb12155`; the device properties `3df7af8e5d0cf4c5177b338a4edf22d0cc2d71dd877aa2ffdbfcbe19bbf90f0e` and their script `1aa7ab48335f0e3fbec48f63675a5b0d12c239d4cea93a4bb8400a797fc1b972`; the System log read `cff8b905492d323c7306665ebda3c501495fc706de5b1ccd5bb9ddbf2354d0d1`; the device check before and after (the same output) `e7d39a41326a735dc5704c16c1e68f8bf3a40fefe269b2d040070a3fc5f5529b`; the NT 4.0 DDK's `cfg.h` read `ff59c55d8c80b7b7aa8eeb7c30bc59df3745804e5b1bfc5623c53be3d1ca3244`. The session's own logs, read here: its trace `5e006db6c90ea1f69c405c47704d7708299a1c91383709012ea9a309b992663b`, QEMU's output `bbeaf20b0f919afc58197f5e4b9ed0910df3bd6b5c6aa5aed85cd1899c05bb47`, the harness's serial log `6b83b94ab8765ac7951a84b8fc3b95194e8818321419284582b2a04aeb33f962`.

The after-restart readings, also kept outside the repository: the device properties `542f3a7cf399215937f5f1713b58a1d603a061a64d214cf6db727f0a59a71f0f` and the libusb read's report `2ac395c30d97d6bdfd8eb0e2268bad207cd190129eb6f7db678b6b29a71b70fa`; the session's step log `971e85508c1ce459e03937732649ce2036dcdf8a9811b531e6a17d09575b2139`, QEMU's output `d0659e2ab43024716612ecc24292d91e181fac3dc9f78002c17580442dd66bb6`, its trace `fa78bdef29b18c2c685f9429073d1f911b1424a5b6c05eba5e5723b81eb645d4`, its capture `0eb2183f31663fcb7503060d8ac38544c1da7be130cf9402e2ce95933b228a65`, the harness's serial log `f8a7095af9b7f0fb2467ccb914ff7c442cdaf56884c2c7a55b78da2aeaa59a67`; the device check before and after the session (the same output) `612585cabffb8e72265f7219f11b422dddba75a39c7d69b09390e80695d19d1d`.
