# The game pad driver

`rdcupad.sys`, "Game Pad (RDC)": Xbox-protocol USB game pads as ordinary game controllers.

| System | What it serves |
|---|---|
| Windows 98 Second Edition, ME and 2000 | Xbox 360-protocol wired pads, the wireless receiver, Xbox One and Series wired pads |
| Windows XP and Vista, x86 and x64 | Xbox One and Series wired pads |

A pad is served when its id is in the INF. On Windows XP and later, Xbox 360-protocol pads are left to Microsoft's own driver, which can be installed there. The receiver appears as four game controllers, whether or not a pad is switched on.

There is no rumble, no force feedback and no XInput.

## Settings

In the device's driver key (`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Class\HIDClass\nnnn` on Windows 98 SE and ME, `...\Control\Class\{745a17a0-74d3-11d0-b6fe-00a0c90f57da}\nnnn` on the others); a value of the same name in the device's `Device Parameters` key wins. Every INF writes all six at their defaults, never over a value already there. A value is a `REG_DWORD`, or on Windows 98 SE and ME its four bytes as a binary value. A change takes effect when the pad is plugged in again or the device restarted.

| Value | Default | What it does |
|---|---|---|
| `RdcUsbPadLayout` | 0 | 0: the triggers together on Z, the right stick on its own two axes; 1: four axes, the right stick on Z and Rz, the triggers as buttons; 2: each trigger on its own axis |
| `RdcUsbPadTriggerButtons` | FFFFFFFF | 1: the triggers are also buttons; 0: they are not; FFFFFFFF: the driver chooses (buttons in layout 1, and on pads whose triggers are buttons) |
| `RdcUsbPadTriggerThreshold` | 30 | How far a trigger is pressed, of 255, for its button; above 254 is taken as 254 |
| `RdcUsbPadTopUsage` | 5 | 5: shown to Windows as a game pad; 4: as a joystick; any other value is taken as 5 |
| `RdcUsbPadGuideButton` | 1 | 1: the Guide button is button 11; 0: it is left out, and trigger buttons become 11 and 12 |
| `RdcUsbPadDeadzone` | 0 | A dead zone round each stick's centre, 0 to 32767; above is taken as 32767 |

The right stick is on Rz and Slider on Windows 98 SE and ME (Slider and Dial in layout 2), and on Rx and Ry on the others, in layouts 0 and 2. Button order: A, B, X, Y, the two shoulder buttons, Back, Start, the two stick presses, Guide, then the trigger buttons.
