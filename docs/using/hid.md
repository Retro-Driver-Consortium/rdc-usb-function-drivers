# USB keyboards, mice, tablets, touch screens and touchpads

The HID core reads USB HID devices of the kinds a machine needs for input: keyboards, mice, tablets and other absolute pointers, touch screens and pens, and precision touchpads. It is not a driver by itself. rdc-usb-dos builds it into its USB drivers. For a later release on Windows 95 and NT 3.1 to 4.0, this project's HID minidriver, `rdcuhdu.sys` (name approved by the maintainers), carries a device's reports to the HID class stand-in, which reads them with the core's report half; the stand-in and what each of those systems is given are in [hid-class-stand-in.md](hid-class-stand-in.md). On Windows 98 and later the minidriver is not staged: Windows' own `hidusb.sys` serves the class.

The game pad driver is separate ([game-pad-driver.md](game-pad-driver.md)). A game pad, a consumer control or a vendor collection is not read by this core.

## What is served

1. Keyboards, in the boot protocol and the report protocol. Each key is given as its HID usage, and the lock keys' lights are sent to the keyboard.
2. Mice: relative motion, up to five buttons, the wheel and the horizontal pan.
3. Tablets, touch screens and pens: absolute positions, their buttons, contact and range, a multi-touch screen's contacts, and a touch screen's tap, drag and hold.
4. Precision touchpads: their gestures given as mouse events. A host sees a touchpad as a mouse of five buttons with a wheel.

Each HID interface is one instance of the USB form. It takes an interface of class 3 whatever its subclass and protocol, and decides the kind from the interface's subclass, protocol and descriptors. A composite device's HID interfaces are bound one by one.

The core has two forms. The USB form is bound to an interface, reads its reports and makes its requests; it takes one kind an interface. The report form is fed a report descriptor and its reports by a HID class: a keyboard beside a pointer or a touchpad is read as well, at most one keyboard and one pointer or touchpad from one descriptor.

## Boot and report protocol

1. An interface with subclass 1 and protocol 1 is a keyboard read with the boot protocol. Its report descriptor is not read.
2. Otherwise, except for a Wacom PenPartner, the interface's report descriptor is read, where it has one, and parsed. The USB form takes a precision touchpad first, else a pointer, else a keyboard.
3. An interface with subclass 1 and protocol 2 that gave nothing is read as a boot mouse.
4. An interface that gives none of these is not bound; the log names it as not supported.
5. A subclass 1 interface is sent SET_PROTOCOL: the boot protocol while the core reads it, the report protocol otherwise. SET_IDLE is sent with 0 to every interface.
6. A report-protocol keyboard's report is turned into the boot layout and read; a boot keyboard's eight-byte report is read as it comes.
7. A boot mouse's report is at least three bytes: its buttons, and X and Y as signed bytes. A fourth byte, where the report has one, is the wheel.

A report of ErrorRollOver (too many keys at once) still counts the modifier byte and gives no key.

## The wheel and the extra buttons

- A pointer has up to five buttons. A report-protocol pointer's buttons may come in one field or two, for example 1 to 3 and then 4 and 5; buttons above the fifth are not read.
- The wheel and the horizontal pan are read where the descriptor gives them. A wheel step is given in detents, positive away from the user.
- A boot mouse's first byte carries its buttons, bits 3 and 4 being buttons 4 and 5 on the mice that have them; its fourth byte is the wheel.
- A precision touchpad gives the wheel from two fingers moving up or down and the horizontal pan from two fingers moving sideways. Its three-finger sideways swipe is buttons 4 and 5: back to the right, forward to the left.

## Absolute pointers

- A tablet, a touch screen or a pen gives a position of 0 to 65,535 across its logical range; the core scales the range its descriptor gives.
- A touch screen's position is given only while it is touched. A pen's is given while it is in range, or, where it has no In Range, while a switch is pressed. Otherwise the last position is kept and every button is up.
- The tip switch is the left button. The barrel switch and the eraser are the right button. The secondary barrel switch is the middle button. A contact with Confidence 0 (a palm) is no touch.
- A pen's own buttons beyond the tip are read; a touch screen's Button page buttons are not.
- A multi-touch screen's followed contact is one contact, by its Contact Identifier or, without one, by its slot. The other contacts are not read. A frame may come in several reports; a contact missing from a whole frame is let go at the next frame.
- A touch screen's tap is a left click where the finger was. A finger that moves more than a sixtieth of the screen drags with the left button. A finger held still for `RdcUsbHidTouchHoldTime` milliseconds is a right click and gives no left button; with 0 the touch is the left button at once.
- A pen and a touch screen in one interface, in reports of their own, are read together, and one set of buttons is given for both.
- A digitizer the core reads because the device has no mouse collection is asked for multi-input: its Device Mode feature report is read, set to multi-input where the report offers it (otherwise single input, where it offers that), with every other bit kept, and sent back. A failure leaves the device as it is. A device with a mouse collection is read through that collection and is not asked.
- A Wacom PenPartner (`056A:0000`) is put in its tablet mode and read from its own reports 1 and 2; its side switch is the right button and its tip the left.
- An absolute X or Y needs a logical range with a maximum above its minimum; a collection without one is not taken as a pointer. A report shorter than a field an absolute pointer reads is not read.
- A pointer's transfer may hold several reports; each is read on its own.

## Precision touchpads

- A report descriptor with a Touch Pad collection is switched from mouse mode to touchpad mode by its feature reports: Input Mode 3, and its surface and button reporting on. The switches are sent again after a device reset.
- One finger moves the pointer. A tap is the left button, a two-finger tap the right, a three-finger tap the middle. A second tap at once is a double click. A touch that follows a tap at once drags with the left button while the finger moves.
- Two fingers moving up or down turn the wheel; sideways they turn the horizontal pan.
- A three-finger sideways swipe is buttons 4 and 5, back and forward, once for each touch.
- The pad's own button is the left button, or the right with two fingers on the pad. A clickpad's thumb in its bottom sixth does not count.
- A contact without Confidence (a palm) is ignored.
- The gesture figures are fixed, not settings: 8 pointer counts a millimetre, a wheel notch every 2.5 mm, a tap within 300 ms and 3 mm, a single tap's click held 300 ms, other clicks 50 ms, and a swipe over 12 mm.
- A touchpad is bound only where its host allows one. A pad whose report descriptor the touchpad parser refuses, or whose report is longer than 1,024 bytes, is read as a pointer only where the pointer parser accepts the descriptor, such as through a mouse collection or a Touch Pad collection with X and Y spans of 1 to 32,767 units. An interface from which the core takes no kind is not bound; one with subclass 1 and protocol 2 is read as a boot mouse instead.

## Key repeat and the lights

- Every key is given as its HID usage: modifiers 0xE0 to 0xE7, other keys by their Keyboard/Keypad usage. Each host turns them into what its system uses.
- A key held repeats: 500 ms after it went down, then 30 times a second. A host may set a delay of 100 to 2,000 ms and a rate of 2 to 50 a second; a value outside is not taken. A repeat is a further make of the same key.
- Pause and Print Screen are not repeated.
- A key held when its keyboard is reset or removed is let go; a report of no key lets go every key the keyboard held.
- Where a host merges keyboards, a key that begins a repeat stops the others', and the last keyboard whose key began one repeats.
- The lock keys (Num Lock, Caps Lock, Scroll Lock) are sent to the keyboard as its output report: one byte for a boot keyboard, and for a report-protocol keyboard a report built from its descriptor's LED usages, with its report ID and length. The state is sent once when the keyboard starts and when it changes; a send that fails is not made again unless the device is reset.

## Settings

No installation file of this repository writes them; a value that is not there reads as its default. `RdcUsbHidMouseInterval` and `RdcUsbHidTouchHoldTime` are read when a pointer is bound; `RdcUsbHidReportWheel` is read by the glue each time it is asked whether the pointers give a wheel. The HID class stand-in's document gives where it reads its settings from, and its own setting ([hid-class-stand-in.md](hid-class-stand-in.md)).

| Value | Default | What it does |
|---|---|---|
| `RdcUsbHidMouseInterval` | 0 | The polling interval of a mouse, a tablet or another pointer, in milliseconds: 1 to 32, a larger value taken as 32; 0 keeps the interval the device asks for. On a high-speed device only 1, 2, 4, 8, 16 and 32 ms are possible: the value is taken as the smallest of them at or above it, and a value above 16 is taken as 32 ms. Read by the core's USB form when a pointer is bound |
| `RdcUsbHidTouchHoldTime` | 900 | A touch screen's finger held still this many milliseconds is a right click; 0 makes the touch the left button at once. Read by the core when a pointer is bound |
| `RdcUsbHidReportWheel` | 1 | Read by the glue when a host asks whether its pointers give a wheel: with no pointer reporting one, 1 (or any value but 0) answers yes and 0 answers no |

## Limits

- Up to five buttons on a pointer.
- A keyboard report is read as the boot layout's six keys. A key array with more slots keeps its first six; a bitmap keyboard gives ErrorRollOver at its seventh key.
- The USB form reads a transfer into a buffer of at most 1,024 bytes. A report form reads a report descriptor of at most 4,096 bytes, and does not open one with no input report.
- A precision touchpad's X and Y spans (each a logical maximum less its minimum) must be 1 to 32,767 units; a Touch Pad collection outside it is not taken as a pointer. Unless the descriptor gives another pointer or a keyboard that the core takes, or the boot mouse applies, its interface is not bound.
- On a host that uses the core's glue: at most sixteen HID instances, four of them on one device, and at most six touchpads; a further interface is refused and a further touchpad is read as a pointer where the pointer parser takes it.
- A game pad, a consumer control or a vendor collection is not read.
- Through the HID minidriver on Windows 95 and NT 3.1 to 4.0, the boot protocol and the PenPartner are not used; a device that offers only the boot protocol is not served.
