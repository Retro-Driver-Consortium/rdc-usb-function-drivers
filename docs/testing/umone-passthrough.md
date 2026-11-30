# The Roland UM-ONE mk2 by passthrough: the first real-device sessions

Two sessions: the first stopped at the plug by its stop rule; the second, after the maintainers narrowed that rule, ran both legs to the end (the section "The rerun" below). Neither reads a driver of this repository or ticks a task.

## The first session

The first session with a real device under record 0017, section 5.1 ("Rules for every real-device reading"), the first of the four devices in its order: the Roland UM-ONE mk2, `0582:0168` (its TAB switch), USB MIDI 1.0, full speed, bulk OUT `02` and IN `81` of 64 bytes. It was passed by QEMU's `usb-host` to a Windows XP SP3 guest. The session stopped at its first step under its own stop rule (below). What was read is the device's descriptors as the guest's stack asked for them; no MIDI message was sent or received, and leg B was not run. A real device on an emulator machine, a single reading.

It reads no driver of this repository and ticks no task. The drivers of task 7.7 (`rdcuuac1.sys`, usb-wdm-free's `uac2`) do not claim MIDI, and the MIDI core of task 7.9 (`src/class/midi`, record 0020) has no host build yet (its `README.md`).

## The maintainers' choices for the session

As relayed with the plan put to them (the relay is kept with the session's logs, below): the UM-ONE passthrough and descriptor check first (the recommended option), before any isochronous device; the Play! 2, X4 and Brio 100 left plugged in, since the exact vendor and product filter keeps QEMU off them; leg B, under rdc-usb-windows's xHCI test driver, added; no DIN cable, so the session was to be send-only and to say that no byte was proven to go round. Then the word to begin: (maintainers: "Try UM ONe again").

## What was read

| Item | Identity |
|---|---|
| The device | Roland UM-ONE mk2, `0582:0168`, bound on the build host to WinUSB (a libwdi INF from usb-wdm-free's earlier work; no host driver was installed, removed or rebound for this session, rule 5). Read before the session from the host's device list only: status OK, service WinUSB, not `0582:012A` |
| QEMU | QEMU 11.1.0 (commit `e470268ff4`), `qemu-system-i386.exe` `dbbf7242e5b0d295e54336c69034a266ee1cc117d7ac6e3060e38bb61651200b`, its `libusb-1.0.dll` `9858e2381221619e26a78a2824e5970c2a7ec48cdb75071c19eb7b61baa268e2`; `usb-host` over libusb's WinUSB back end |
| The guest | Windows XP SP3 (5.1.2600), xHCI98's base image `winxp-base` (`533887683b6f368cfb6fe5a198b305a6d709ec97f5d3e524ccdffbab01ad236d`), only read, on a qcow2 overlay deleted after; `-machine pc -cpu pentium3 -m 512`, headless |
| Leg A's controllers | QEMU's ICH9 EHCI with its three UHCI companions (`ich9-usb-ehci1`, `ich9-usb-uhci1` to `3`, as rdc-usb-windows's `tests/guests` lays them out); XP's own USB drivers; the device on port 1 |
| The plug | One successful QMP `device_add` after the desktop was up, after an earlier attempt was refused by QEMU for the type of its `productid` argument (given as a string; nothing was attached by it): `usb-host`, `id=umone`, `bus=xh.0`, `port=1`, `vendorid=0x0582`, `productid=0x0168`, `pcap=` a capture file; its other properties at their defaults. QEMU's `info usb`: "Device 0.2, Port 1, Speed 12 Mb/s, Product UM-ONE" |
| Host-side records | QEMU's own error output, its trace of `usb_host_*` events, the `pcap` capture; kept outside the repository: capture `4c30cca7034d368dc7ac5542d6787618a2b11e737a644e58ec659c0166e18aa1`, trace `3fb497acb0580b3e6d3cd340b5bba15dd89fbd3b6fb520f19cb6de06209f76bd`, error output `295c32834bc3be0fa7ec93b5e68d73dd7a7af7259f34c32ff9ba14157618a4e5`; the host's reads after the stop (QEMU's process, the libusb lines, the device list, the System log, the overlay's deletion) `5ff64a223ea969334cf3044cde634de13fc2c4744a11a5e354dd0a041b390e0b`; the maintainers' answers as relayed `5164ad7c4a1b14bb9f5db58a067f3b4621fadc686bd839d7e7376ef2e9ac6de3` |
| The test program | A Win32 console program written for the session (MSVC 6.0, not tracked): MIDI devices and their capabilities; an output port opened, at most 20 short messages at least 500 ms apart, closed; an input port opened for at most 15 s. Only its listing ran: before the plug, no MIDI device at all ("MT OUTS 0", "MT INS 0") |

## What happened

| Step | What was read | libusb lines in QEMU's error output |
|---|---|---|
| Before the plug | The guest's desktop and its command agent; no MIDI device | 0 |
| 1, the plug | The guest's stack enumerated the device (below), set its configuration, and QEMU claimed interfaces 0 and 1; the step ended about 6 s after the plug, when the count was taken | 16, each `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]` |
| Stop | QMP `device_del` 13 s after the plug, the trace recording the release of interfaces 0 and 1; then QMP `quit`, after which the host listed no QEMU process of that id | 16 more of the same line, 32 in all; no other libusb line |
| Steps 2 to 7 | Not run: a check of whether XP bound a driver to the MIDI function, the MIDI listing with the device, the 20 messages, the 10 s listen, the repeat | - |
| Leg B | Not run | - |

**The stop.** The session's stop rule, set with its plan, was: stop at once on any libusb error line (with a guest silent for 60 s, a USB warning in the host's System log, or any sign of a crash). The lines that came were all `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]`, 16 at the claim and 16 at the release. usb-wdm-free's records report the same line on the same host path, 16 for each attach, and call it libusb on Windows having no kernel-driver query (its `docs/testing/<d>-ax88179-9x.md` and `<d>-netopts-rtl8157.md`). That the line is harmless here is inferred from those records and from the trace below, in which no transfer failed for it; it was not read further. Whether the stop rule counts this line was put to the maintainers; the session was not started again (their answer and the rerun: below).

**The host after the stop**, from its device list and its System event log, both only read, the output kept with the session's logs (above): the UM-ONE at status OK on WinUSB, no USB device in error; no error or warning from a USB driver in the System log from before the guest started to after it stopped (one warning in that window, from DistributedCOM, before the plug).

## The descriptors against the captured set

QEMU's trace counts 26 control requests from the guest. 22 went to the device and completed with status 0. 3 were handled by QEMU itself, as its trace marks them emulated: two SET_ADDRESS and one SET_CONFIGURATION. One stalled (trace status -3; the capture gives that completion status -121): GET_DESCRIPTOR for string `0xEE`, the request with which Windows XP asks for a Microsoft OS string descriptor. After it the guest reset the port (one `usb_host_reset`) and enumerated again. No bulk or interrupt transfer was made.

The device descriptor (18 bytes) and the configuration descriptor (101 bytes) as the device returned them in the capture are equal, byte for byte, to the captured set `umtab` (`tests/host/captured/umtab-device.hex` and `umtab-config0.hex`), the set that task 7.6 brought in for the MIDI core's tests. The device descriptor names no serial number (index 0). So the captured set kept for the MIDI core's tests matches the descriptors this device returned in this session; no MIDI core test reads `umtab` yet (`midi-core.md`).

## What this does not show

- No MIDI byte went out or came in; whether XP bound a driver to the MIDI function before the stop was not checked; no DIN loopback cable is available, so even the full session would not have shown a byte going round.
- No driver of this repository ran. Leg B, under rdc-usb-windows's xHCI test driver, did not run.
- One plug, a single reading.

## The rerun

**The rule as narrowed by the maintainers**, as relayed to this session by the coordinating session (no copy of the relay is kept with the logs): the stop rule ignores only the exact line `libusb_kernel_driver_active: -12 [NOT_SUPPORTED]`, which is counted and recorded apart; every other libusb line still stops the session at once; legs A and B to be run again from fresh overlays. Both legs ran in that form, one after the other, each from a new overlay of the same base image, deleted after; the same QEMU, device, plug (one `device_add`, accepted at the first try) and test program as above. The host's reads before, between and after the legs are kept with the logs (`host-after-rerun.txt`, `708e472dc8f74da5226dccb8220df64150ac4cf5de0dfeb177794c54d06c8f4d`).

| | Leg A | Leg B |
|---|---|---|
| Controllers and drivers | QEMU's ICH9 EHCI with its UHCI companions; XP's own USB drivers | `qemu-xhci,p2=4,p3=0`; rdc-usb-windows's xHCI test build (`rdcuxhci.sys` `44eada6cd4cc5cb6f706120dbacea3732b6cd8b9a57a8b9ac8bca4e00c862c1a`, `rdcuxhci.inf` `6b5d0d76b46de04915ce75650a5daa95f47040c722ac83c613ef23ddd8a63734`, `rdcuhlpr.sys` `a1a449bc195706534afd31ce4672944c4f3d0ca65c451a7c71e0a1bd1fe849fe`), installed in the guest before the plug on the controller (`PCI\CC_0C0330`) and its root hub (`USB\RDCUXHCI_ROOT_HUB`), and after the plug on the composite parent (`USB\RDCUXHCI_COMPOSITE`), each by `UpdateDriverForPlugAndPlayDevices`, no restart asked for; each install answered at XP's unsigned-driver prompt |
| The MIDI function's driver | XP's `usbaudio.sys` from `wdma_usb.inf` on `MI_00` (the guest's `setupapi.log`: "Device install ... finished successfully") | The same, started under the xHCI driver (the guest's device list: problem 0, service `usbaudio`) |
| MIDI ports | One out and one in, "USB Audio Device", on the second listing after the plug (the first, during the install, found none) | The same |
| Messages | 20 short messages (note on and note off of middle C, channel 1, alternately) 500 ms apart, every `midiOutShortMsg` returning 0, `midiOutClose` 0; twice | The same, twice |
| Listen | 10 s on the in port: 0 messages, 0 errors; twice | The same, twice |
| Bulk OUT in the capture | 72 transfers of 64 bytes to endpoint `02`, every one completed with status 0: 40 carry the notes (`09 90 3C 40`, `08 80 3C 00`), 32 a controller 64 at value 0 on each of the 16 channels, sent twice, one set at each close of the out port, by XP's driver, not by the program | The same 72, the same bytes, every one status 0 |
| Bulk IN | One transfer to endpoint `81` submitted and never completed (nothing came in) | The same |
| Control requests (trace) | 32: 3 handled by QEMU itself, 28 completed with status 0, 1 stalled (string `0xEE`, as in the first session), after which the guest reset the port once | 13: 3 handled by QEMU itself, 10 completed with status 0, none stalled, no reset |
| The descriptors against `umtab` | Device (18 bytes) and configuration (101 bytes) equal | Equal |
| libusb lines other than the one ignored | 0 at every step (before the plug, after it, after the install, after each send and listen, after the unplug, at the end) | 0 at every step |
| The ignored line, counted apart | 16 after the plug, 32 after the install, 32 at the end | 32 after the plug, 32 at the end |
| The end | QMP `device_del`, then `quit`; the host listed no QEMU process of that id | The same |

Logs kept outside the repository: captures `347ec1e736a62fda0408d4c316d8153304720770f921b1e1fa4a268a7946e0f7` (leg A) and `b12f30bc67b3b58eb57ae7af2263fccb423ac5d7c057a312a0119afa0d0efccc` (leg B); traces `3da615e54893e881125272baf9af4cc4d12f8a254855efcacdee7324d0b012e6` and `286d96a670da66830e389690914752e19ee5cbcb9cf0536c97e98a3393a95ddf`; QEMU's error output of each leg `295c32834bc3be0fa7ec93b5e68d73dd7a7af7259f34c32ff9ba14157618a4e5` (the same 32 lines both times); the step logs `17e7d3066e4708b7a0851d787c42f43a30fad9c0998c5498014b71ab37e52150` and `d383585951959a4a5a6a45146e4c629b920da142f1b88bc1806c3883a348f23a`.

**The host around the rerun**, only read: the UM-ONE at status OK on WinUSB before leg A and after each leg. The System log from before leg A's guest started holds one warning from a USB device and two firewall errors: Kernel-PnP 225, Explorer having stopped the removal of `18A5:0428` (a Verbatim BD drive that arrived on the host about half a minute earlier, its host driver a WinUSB INF from libwdi), before the UM-ONE was plugged into the guest and naming another device; it is recorded here as found, not as this session's. From leg A's end to after leg B, no warning or error.

**What the rerun shows and does not.** The UM-ONE passed through on this host carried XP's own MIDI driver's output, 72 bulk OUT transfers in each leg, with no libusb error other than the ignored line, under XP's own USB drivers and under rdc-usb-windows's xHCI test driver; its descriptors matched `umtab` in both. No byte was shown to reach the DIN socket or to come back: there is no loopback cable. No driver of this repository ran (task 7.7's drivers do not claim MIDI and the MIDI core has no host build), and no task is ticked; leg B is extra evidence for rdc-usb-windows's xHCI driver, which has its own records. Each leg one plug, the sends and the listen twice.
