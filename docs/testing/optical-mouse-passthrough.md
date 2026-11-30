# The Logitech USB optical mouse by passthrough: the HID core on the bare-metal harness

A real device read by the HID core (`src/basic/hid`, record 0005) in rdc-usb-core's bare-metal harness, as `tests/harness-hid/run_hid.py` builds it, under rdc-usb-core's UHCI core: a Logitech USB optical mouse, `046D:C077`, low speed, passed by QEMU's `usb-host`. The core attached it as a mouse with a wheel and read its report descriptor; no input report came in 30 s, nobody moving the mouse; no output report was sent. QEMU logged no libusb line other than the ignored one. A real device on an emulator machine, a single reading; no task is ticked.

## The session's rules

The maintainers' word naming the device, as relayed to the session by the coordinating session (the relay is not kept with the logs): (maintainers: "THere is a USB Optical mouse currently on WINUSB by Zadig"). The brief, as that relay gave it, required: one device passed through, added once by QMP `device_add`; its report descriptor read, then its input reports for 30 s; no output report (no LED, no other SET_REPORT); stop at once on any libusb line other than the exact `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]` (counted apart, as `umone-passthrough.md` has it), on 60 s of harness silence, on a USB warning or error naming the device in the host's System log, or on any sign of a crash. The libusb count was taken after the plug, every second of the 30 s, and after the unplug. The runner polled the harness's worker for up to 60 s after the plug and for the 30 s; no separate silence watchdog or System-log monitor appears in it; the host's System log was checked after the session. No CX31993 was present (the host's device check, before and after: "CX31993 absent"), and the host's Bluetooth device `0E8D:7925`, present, was not passed through.

## What was read

| Item | Identity |
|---|---|
| The device | Logitech USB optical mouse, `046D:C077`, on the build host bound to WinUSB (nothing installed, removed or rebound for this session). Read before and after the session from the host's device check only: status OK, class USBDevice, service WinUSB |
| QEMU | QEMU 11.1.0, `qemu-system-i386.exe` `dbbf7242e5b0d295e54336c69034a266ee1cc117d7ac6e3060e38bb61651200b`, its `libusb-1.0.dll` `9858e2381221619e26a78a2824e5970c2a7ec48cdb75071c19eb7b61baa268e2`; `usb-host` over libusb's WinUSB back end; TCG |
| The harness | rdc-usb-core at `ff006f817e1d980ae860318822c56687e2487492`, the commit `tests/harness-hid/core.commit` pins, its files as committed, with this repository's HID core, glue, adapter and the harness's host side at `bfe659d9ce833352e39b29a41d5ebf0fe97fbf85`, built by `run_hid.py`'s own build step with GCC under WSL, 25 units, no compiler output; the kernel `09dc653cb188d06c4e63734511888a3f8420620ed8334ec25d37c43eadc5f62c`. Its configuration was new for the session and not tracked: QEMU's `piix3-usb-uhci` alone, the device added by QMP on port 1, with `-trace usb_host_*`. `run_hid.py` was loaded for its build only; its configurations were not run |
| The plug | One QMP `device_add` after the harness was ready: `usb-host`, `bus=hc.0`, `port=1`, `vendorid` and `productid` as integers, `pcap=` a capture file. QEMU's `info usb`: "Device 0.0, Port 1, Speed 1.5 Mb/s, Product USB Optical Mouse" |

## What happened

| Step | Result | libusb lines other than the ignored one | The ignored line |
|---|---|---|---|
| The plug | "device 0: 046d:c077 class 00, low speed, UHCI port 1", "Logitech USB Optical Mouse"; the harness: "HIDT arrival dev 0 046d:c077 ... function 04 product 'USB Optical Mouse'"; the core: "hid 046d:c077 interface 0: mouse, 5 buttons, wheel"; `hidinfo`: "keyboards 0 mice 1 buttons 5 wheel 1" | 0 | 32 |
| 30 s of the worker | No "HIDT mouse" line; `hidacct` before and after: "arrivals 1 detaches 0 keys 0 mouse 0 keyboards 0 mice 1" | 0 | 32 |
| QMP `device_del` | "device 0: removed", "HIDT detach dev 0 hid slots held 0" | 0 | 32 |
| QMP `quit` | QEMU ended; the runner found its process gone, exit 0 | - | - |

QEMU's output holds 32 libusb lines, each the ignored line, and no other libusb line.

**The requests, from the capture.** Twelve control requests, each completed with status 0: GET_DESCRIPTOR of the device (8 bytes), SET_ADDRESS, GET_DESCRIPTOR of the device (18 bytes), GET_DESCRIPTOR of the configuration (9, then 34 bytes), SET_CONFIGURATION 1, the language list and two strings ("Logitech", "USB Optical Mouse"), the report descriptor (an interface request for 46 bytes, 46 returned), then SET_PROTOCOL to the report protocol (`21 0B`, value 1) and SET_IDLE with a duration of 0 (`21 0A`, value 0), both on interface 0. No SET_REPORT and no other output went to the device. One interrupt IN transfer was submitted to endpoint `81` and never completed: the mouse sent nothing while it lay still, and QEMU's trace records it cancelled at the unplug.

**The configuration and the report descriptor.** The configuration (34 bytes): one interface, class 03, subclass 01 (boot), protocol 02 (mouse), a HID descriptor naming one report descriptor of 46 bytes, endpoint `81` interrupt IN of 4 bytes, interval 10 ms; bus powered, 100 mA. The report descriptor: a Generic Desktop mouse, a pointer collection; 8 one-bit button fields of Button usages 1 to 3 (absolute); X, Y and the wheel, three 8-bit relative fields from -127 to 127; no report id. The core's "5 buttons" is the five it takes of a report's button fields (its source: "buttons 1-5 of a report"), not a count in the descriptor.

## The host after the stop

Read only, each command alone, the output kept with the logs (below). The host's device check after the session: the mouse present, status OK, class USBDevice, service WinUSB, as before; the other devices of the sessions unchanged; "CX31993 absent". The System log, errors and warnings, from before QEMU's start to after the stop: none.

## Logs

Kept outside the repository: the capture `374499b4bbe0ba6262a1a4ba0132410912045f66b382673cd8f050e2730a4225`; QEMU's trace of `usb_host_*` `a6bc2d3f491bd0f18f61f556cb9688c21f41233dc2e0294f77b26d0e1bc234b5`; QEMU's output with its command line and each QMP exchange `be86706f28e333884c34428eb082b16da218eb709785162cef24b38423f07e8e`; the harness's serial log `a8dd0386c00fbb16916e77a42fb1c88b8f763d978d89e9cd8f52ad058c518664`; the step log with each count `2e268793124cbbba14010a9ad142bd041fbc4e567314b80f580e936540990d9f`; the session's runner `8743feefc8ebdceb73174f8c7afba9db7802d114f8fbcf8d4ab9ee1d6e69dc7b`; the host's reads before `c760aeeea0a54769f61958e3169cac2e04bbbe9601a5b3b5369688b13b8e5682` and after `24dfa00b64d71194f4179b93887a065d57334ee6eae0fe45982524ef90ff26ae`.

## What this shows and does not

It shows the HID core attaching a real low speed mouse under rdc-usb-core's UHCI core, reading its report descriptor and taking it as a mouse with a wheel, and leaving it with no output report. It does not show a single input report: the mouse was not moved, so no motion, button or wheel event was read, and the 30 s show only that nothing came while it lay still. Unplug was read once, by QMP. One plug, a single reading.
