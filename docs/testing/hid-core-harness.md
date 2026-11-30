# The HID core in its bare-metal harness, on QEMU

Emulator readings of the HID core of `src/hid` (design record 0005, section 6), through `tests/harness-hid/run_hid.py`. Two readings of the whole set of configurations are recorded below, with the runner as committed; the readings made while the runner was being corrected are described after them and are not counted.

## What was run

- **This repository:** branch `wt/hid`, the HID core as arrived in commit `0cb4acb` (`src/hid`, checked by `scripts/arrival-hid/hidranges.py check`: 0 differences), the harness of commit `a59b296` with the runner's corrections of the commit that adds this record (input to one device at a time, the hub unplugged last; below).
- **rdc-usb-core:** commit `8ab4bcadebf5450c28b2b1c019da0f3b7920096d` (`tests/harness-hid/core.commit`), its files as committed: `src/` (the USB foundation, the class table, the UHCI, OHCI and EHCI cores) and `tests/harness` (`boot.S`, `link.ld`, `os.c`, `main.c`, `stubhc.c`), read in place.
- **WINUSB 1.4 (its NT line, as it stood at 1.3):** 1.3, commit `bf571d257a2d3527edfa154f171f9290072ec799`, the source of `src/hid`.
- **Build:** GCC 15.2.0 and GNU ld 2.46 of a WSL Ubuntu distribution, rdc-usb-core's harness flags (`-m32 -ffreestanding -O2 -Wall -Wextra ...`), one image with the three controllers: 17 units, no warning. The HID core also compiles with `-std=c89 -pedantic` with no warning (`-fsyntax-only`).
- **Emulator:** QEMU 11.1.0 for Windows (`qemu-system-i386`, the version it reports, 11.1.0, commit e470268ff4; https://gitlab.com/qemu-project/qemu), `-machine pc -m 256 -nodefaults`, the PS/2 controller off (`-machine i8042=off`), a VNC server on the loopback address with no client (for the LED trace), one `secondary-vga` per keyboard and tablet (for input routing).

## The configurations

| Name | Controllers | Devices at boot | Plugged in turn on root port 1 |
|---|---|---|---|
| `uhci` | `piix3-usb-uhci` | keyboard on port 1; hub on port 2 with a mouse, a tablet and a keyboard behind it | a mouse, a tablet, the keyboard again |
| `ohci` | `pci-ohci` (3 ports), with `RdcUsbHidMouseInterval=4` | keyboard on 1, tablet on 2; hub on 3 with a tablet, a keyboard and a mouse | a mouse, the keyboard again |
| `ehci-uhci` | `ich9-usb-ehci1` with `ich9-usb-uhci1` to `3` | high-speed keyboard (1), mouse (3), tablet (5) on the EHCI; a USB 1.1 keyboard (4) and the hub (2, with a keyboard and a tablet) on the companions | a mouse, a tablet, the keyboard again (high speed) |
| `ehci-ohci` | `ich9-usb-ehci1` with a six-port `pci-ohci` companion | as `ehci-uhci` | as `ehci-uhci` |
| `ehci` | `usb-ehci` alone | high-speed keyboard (1), mouse (2), tablet (3); no hub (QEMU's hub is full speed) | a mouse, a tablet, the keyboard again |

What each configuration reads (the checks of `run_hid.py`): every device enumerated at its speed on its controller and bound by the core as a keyboard, a mouse or an absolute pointer (its log line and the function bits); the core's counts; for every keyboard, 'a' as usage 04 made and broken, five modifiers with 'b' as usages E0 to E4 and 05 each made and broken once in order, four keys down together and released, Enter, Up, F1, keypad 1 and Pause as 28, 52, 3A, 59, 48; for one keyboard, typematic at the default 500 ms and 30 a second, then at 250 ms and 10 a second set from above; the LEDs Caps, Num, Scroll, all three and none set from above (`HidSetLeds`), seen by QEMU for every keyboard; for every mouse, motion x 10 y -5, left, right and middle buttons down and up, the wheel one detent up and down; for every tablet, four absolute positions and its button; unplug of the first device with a key or a button held, released by the core; the other kinds plugged on that port in turn and unplugged the same way; the first device plugged again and read again; a keyboard behind the hub unplugged with a key held; the hub unplugged with the devices behind it; at the end every device detached and the core's tables empty, no device left, no error line, QEMU's guest error log empty, the QEMU process ended.

## The readings

Two readings, each of the five configurations, the same result both times:

| Configuration | Checks | Passed | Failed | Not read |
|---|---|---|---|---|
| `uhci` | 85 | 85 | 0 | 0 |
| `ohci` | 86 | 86 | 0 | 0 |
| `ehci-uhci` | 94 | 91 | 3 | 0 |
| `ehci-ohci` | 103 | 103 | 0 | 0 |
| `ehci` | 75 | 75 | 0 | 0 |
| All | 443 | 440 | 3 | 0 |

Every QEMU started was killed by its process id at the end of its configuration (ten processes over the two readings).

**What was read, passing in both readings:**

- **Keys as usages.** Every keyboard, on UHCI, OHCI, EHCI at high speed, the companions at full speed and behind the hub: each key made and broken as its usage, with no translation; modifiers as E0 (left Control), E1 (left Shift), E2 (left Alt), E3 (left GUI), E4 (right Control), Shift first made and last broken; four keys held together give four makes and no break until they are let go; Pause (48) made and broken (that the core does not repeat it was not read).
- **Typematic.** At 500 ms and 30 a second: the first repeat 500 to 506 ms after the make, then every 33.0 to 34.1 ms on average, by the harness's clock; at 250 ms and 10 a second set from above (`HidSetTypematic`): 250 to 258 ms, then 100.0 to 101.4 ms. The number of repeats varied with how long QEMU held the key on the harness's clock (30 to 32 makes for 1.5 s on the host's clock, 15 in one reading of `ehci`); the delay and the rate did not.
- **LEDs.** For each of the five values, one SET_REPORT per keyboard present (one to three), each seen by QEMU (`vnc_key_guest_leds caps C, num N, scroll S`) with the bits set from above: `HidSetLeds` 4 gives caps 1, 2 num 1, 1 scroll 1, 7 all three, 0 none; after the keyboard was plugged again, the same with it. Both readings were made with one VNC server, which shows the state of the keyboard bound to its display, not of the keyboard that wrote, so they did not each establish every keyboard's state; the harness of `wt/laned` has a server for each keyboard, and its readings are in `docs/testing/hid-lower-edge.md`.
- **Mice.** Motion x 10, y -5 as one relative event; left, right and middle buttons as their down and up flags (0001/0002, 0004/0008, 0010/0020); the wheel as one detent, +1 up (away from the user) and -1 down, with the wheel flag (0400). The core reports QEMU's mouse as "5 buttons, wheel"; buttons 4 and 5 and the pan were not injected.
- **Tablets.** QEMU's 0..32767 scaled to 0..65535 as the core's `ScaleAbs` gives it: (16384, 8192) as (32768, 16384), (0, 0), (32767, 32767) as (65535, 65535), (1000, 30000) as (2000, 60000), every event absolute; the button down and up at the position. The tablet's position does reach the core's edge (record 0005, section 1, the WINUSB finding).
- **The setting `RdcUsbHidMouseInterval=4`** (`ohci`): logged "mouse polled every 4 ms (RdcUsbHidMouseInterval)" for each of the three pointers at boot (the core's mouse kind covers tablets).
- **Unplug and replug.** Every unplug detected and the device released by the core before the next entry of the class table ran (its slots empty); a key held at unplug released (a break of 14); a button held released (0002); each device plugged again on the same port enumerated, bound and read again; at the end the core's keyboard and pointer counts 0 and every arrival matched by a detach.

**What failed, in both readings: the hub unplugged on `ehci-uhci`.** QEMU stopped at `device_del` of the hub on the UHCI companion, with the tablet still behind it and the keyboard behind it just unplugged: its log says `ERROR:../../../hw/usb/core.c:439:usb_handle_packet: assertion failed: (dev->state == 3)` and the process ended. The three failing checks are that unplug (the hub, the tablet) and the run's end. It happened at that step in seven of the eight readings made of `ehci-uhci` during this work (with the runner as committed and before it), and in none of the other configurations, `uhci` with the hub on a UHCI of its own and `ehci-ohci` with the hub on the OHCI companion included. QEMU asserts on a packet for a device in a state it does not expect; whether rdc-usb-core's UHCI core, driven as a companion, still has a transfer queued for a device that is being detached, or QEMU's companion path alone is at fault, was not read. It is not the HID core's: the HID core's transfers are submitted and cancelled through the foundation. Not read because of it: the hub's own removal on `ehci-uhci` (read on `uhci` and `ehci-ohci`).

**Observed, kept as WINUSB 1.4 has it:** a tablet's button held at unplug is released by an event with `Absolute` 0 and X, Y 0 (`HidReleaseInput`, usbhid.c 648-657 at WINUSB 1.4), a relative event of no motion from an absolute pointer; a host that reads `Absolute` per event sees a release with no position.

## Readings made while the runner was corrected (not counted)

Six earlier readings found faults of the runner, each corrected before the two readings above: QMP's `input-send-event` names a display, not an input device, so events were first refused, then routed to whichever device QEMU's handler list put first (a key held on one keyboard and another unplugged, a mouse button reaching a tablet); keyboards and tablets were bound to displays of their own created before them (the displays at fixed PCI slots, clear of the controllers'), QEMU's `usb-mouse`, which has no `display` property, read only when it is the only mouse present, and the PS/2 mouse switched off; a USB 1.1 keyboard on a UHCI companion's port numbered as the companion numbers it; the count of devices polled at the interval setting taking tablets in. No change of `src/hid` came from them.

## Not read

Buttons 4 and 5, the horizontal pan, touch screens, pens and touch pads (QEMU has none of these HID devices), a keyboard in report protocol with report ids (QEMU's keyboard is a boot keyboard), ErrorRollOver, a device reset, low-speed devices (QEMU's are full or high speed), hubs at high speed. A reading through a host of a real system (NT, DOS) is not made; that is the hosts' (record 0005, section 4).
