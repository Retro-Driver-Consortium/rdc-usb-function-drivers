# src/manufacturer

The manufacturer set (design record 0011; roadmap questions 78, 83 to 85): drivers, modules and lists bound by vendor and product ids, one folder per device kind. rdc-usb-windows's installer offers them by name for the devices present, unticked, with one unticked box for the rest (question 84); nothing of the set is installed unless ticked.

| Folder | Driver | Systems |
|---|---|---|
| `gamepad/rdcupad` | `rdcupad.sys`, a HID minidriver for Xbox-protocol game pads, from usb-wdm-free's `xpad98` (record 0018) | `rdcupad9.inf` Windows 98 SE and ME; `rdcupad2.inf` Windows 2000; `rdcupadx.inf` Windows XP and Vista, x86 and x64 |
| `storage/rtsxusb` | No driver yet: the Realtek USB card readers 0BDA:0129, 0139 and 0140, from WINUSB 1.4-pre's `rtsxusb.c` and `sdcard.c`, a module of the storage kind whose class table `RdcuRtsxClass` binds a reader's vendor-specific interface and makes its SD card a target unit of the storage unit core (record 0022, sections 6 and 14; roadmap task 13.1). | None yet: no host binds it (record 0022, section 10, step 7) |
| `inf/rdcumidm` | No driver of its own: `rdcumidm.inf`, class-compliant MIDI-only products by their function's id, bound to the class set's `rdcuaud.sys` on 98 SE, ME and 2000 (record 0020, section 9.2, amended by record 0050, section 10) |
| `inf/rdcucdcm` | No driver: `rdcucdcm.inf`, the Windows 2000 whole-device bindings of `rdcucdc.inf`'s composite boards, split out by task 0.11 (record 0011, section 1.1); it binds Windows' `usbser.sys` | Windows 2000, x86 |
