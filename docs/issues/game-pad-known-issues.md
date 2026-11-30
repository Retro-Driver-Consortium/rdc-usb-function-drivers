# The game pad driver: known issues

As usb-wdm-free records them for `xpad98` at commit `8f8ad83c33aa0f3f916b4b37bfa3caf1bdbee30b` (its `README.md`, `docs/status.md`, `docs/design/gamepad.md` and its record of the first guest legs). 1, 2, 3, 5 and 6 are as `docs/testing/game-pad-driver-guests.md` read them where it did (under `rdcuxhci.sys` the whole selection of 2 is taken); 11 and 12 were found there.

| # | What usb-wdm-free records | On what |
|---|---|---|
| 1 | Read with its simulator only; no real pad | Windows 98 SE to Vista SP2 x64, emulated |
| 2 | The wireless receiver's eight endpoints refused and the wired 360-protocol pad's seven refused until the driver selects the pad's own interfaces alone; the receiver works under xHCI98 3.2.0.0 | Windows 98 SE, xHCI98 3.1.0.0. How rdc-usb-windows's drivers take the selection is to be read |
| 3 | No rumble and no force feedback | Every system |
| 4 | Layout 2 on 98 SE and ME puts the right stick on Slider and Dial, not read | Windows 98 SE, ME |
| 5 | The right stick's WinMM letters differ: R and U on 98 SE and ME, U and V on 2000, R and U on XP and Vista | By system, under `JOYTEST` |
| 6 | Whether a fresh 98 SE that never had a HID device has `hidclass.sys` and `hidparse.sys`; the INF does not copy them | Windows 98 SE, not read |
| 7 | The pad's lit segment need not be its WinMM joystick number | Every system, by design |
| 8 | The x64 image is unsigned; Vista x64 needs test signing or a signature | XP x64, Vista x64 |
| 9 | A 360-protocol pad may be shown as "USB Composite Device" before the INF is chosen | Windows 98 SE, its own UHCI driver |
| 10 | Elite paddles, the Share button and the profile button are not read | Xbox One and Series pads |
| 11 | Found here: an axis nothing has moved yet reads 0, not its middle | An empty slot of the receiver, 98 SE and ME, emulated |
| 12 | Found here: readings stood still for up to 4.2 s in the first run after the receiver was plugged; not in the second; not isolated | ME, Windows' UHCI, emulated, once |

Of its host test, read here: no check of the host test compares the table of the 25 ids `x360c` lists one by one (since question 337 the INF check compares its own list with the table's, as `ids x360c` prints it), and no check sends a start packet's vendor id alone wrong (the product id's is caught).
