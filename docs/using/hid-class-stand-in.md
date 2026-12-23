# The HID class stand-in

Windows 95 retail and OSR2, Windows NT 3.1 to 4.0 and rdc-winwdm-based support are for a later release.

`HIDCLASS.SYS`: the HID class for the systems that have none of their own, Windows 95 (loaded by rdc-winwdm's `WINWDM.386`) and Windows NT 3.1 to 4.0 (loaded by rdc-winwdm's `WDMHOST.SYS`). HID minidrivers, the game pad driver among them, load on it as they load on Windows' own HID class. It is never installed on a system that has a HID class of its own (Windows 98 and later).

| System | What it gives the system |
|---|---|
| Windows NT 3.1 to 4.0 | USB keyboards and pointers through the system's keyboard and mouse class drivers (`kbdclass`, `mouclass`), as a keyboard port and a pointer port; buttons 4 and 5 are not given, and the wheel only on NT 4.0 |
| Windows 95 | Nothing to the system yet: devices are started and read, and their keys and movements are not given upward |

A device whose keyboard or pointer sits beside other collections (a game pad's, a consumer control's) is read, and the other collections' reports are dropped; a device with no keyboard or pointer at all (a game pad alone) is started and not read. No program can open such a collection yet.

On NT 3.1 to 4.0 the keyboard and mouse class drivers must serve more than one port: `ConnectMultiplePorts` 1 under `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\Kbdclass\Parameters` and `...\Mouclass\Parameters`. The stand-in reads them and writes one line to the debugger's log for each that is not 1; it never writes them.

## Settings

No installation file of this repository writes them; a value that is not there reads as its default. A value is a `REG_DWORD`, or its four bytes as a binary value.

| Value | Where | Default | What it does |
|---|---|---|---|
| `RdcUsbHidPollMs` | The key of the HID minidriver that registers first: its service key on NT (`HKEY_LOCAL_MACHINE\System\CurrentControlSet\Services\<minidriver>`), its driver key on Windows 95. Read once, when that minidriver loads | 10 | For a minidriver whose devices are polled: a read every this many milliseconds, 1 to 1000; any other value is taken as 10 |
| `RdcUsbHidMouseInterval` | Each device's `Device Parameters` key, else its driver key. Read when the device starts | 0 | The HID core's setting: read by the HID core's USB side, which a device on the stand-in does not use |
| `RdcUsbHidTouchHoldTime` | As above | 900 | A touch screen's finger held still this many milliseconds is a right click; 0: off |

## The setting in force

The stand-in answers which key it read `RdcUsbHidPollMs` from and the interval it applies, for a program that shows or changes the setting: the device `\\.\RdcuHidClass` on NT 3.1 to 4.0, the same name through rdc-winwdm's gateway on Windows 95 (`src/basic/standin/hidclass/rdcuhcsr.h` gives the request and the record). The answer is for the stand-in loaded now: a value changed in that key is applied, and answered, at the next start. Where Windows has a HID class of its own the device is not there.
