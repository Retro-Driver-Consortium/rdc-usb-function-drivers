# USB serial ports

`rdcuser.sys`: USB serial adapters (CDC-ACM devices, and FTDI, Prolific PL2303, Silicon Labs CP210x, WCH CH340 and CH341, MCT U232, Belkin and Peracom, ARK3116, OTi6858, Fintek F81232, MosChip and Exar XR21V141x bridges) as COM ports. On Windows 95, rdc-winwdm 1.6 or later loads it through `WINWDM.386`; it is installed there by rdc-usb-windows, not from this kit alone. For a later release, rdc-winwdm loads it through `WDMHOST.SYS` on Windows NT 3.1 to 4.0. Windows 98 first edition, Second Edition and ME load it through its installation file `rdcuser9.inf`, which turns the VCOMM side on; keep `rdcusrpd.vxd` beside it. On x86 Windows 2000 and XP, `rdcuser2.inf` installs the listed MosChip-family bridges and supplies a manual model for other adapters. The x86 package contains `rdcuser.sys`, `rdcuser2.inf` and `rdcuserc.inf`. Stage `rdcuserc.inf` from the same folder before installing the adapter so Windows can install the serial ports as they appear. For Windows XP x64 and 64-bit Windows Vista and 7, an rdc-usb-windows package that carries the 64-bit serial set has it in `USBDRV\serial\nt-x64`: the 64-bit `rdcuser.sys`, both installation files and the catalog `rdcuser.cat`. Its Setup then offers the set, and the two installation files do there what they do on x86. On 64-bit Vista and 7 the driver needs Test Mode.

| System | What it gives the system |
|---|---|
| Windows NT 3.1 to 4.0 (release 2) | Each port as a COM port: the device `\Device\RdcuSerial<n>`, the name `COM<m>`, and its value under `HKEY_LOCAL_MACHINE\HARDWARE\DEVICEMAP\SERIALCOMM`, where terminal programs look for ports. A port is opened by one program at a time. When the adapter is removed, its COM name is removed and a kept number stays reserved for it. A program that still has the port open sees its reads, writes and changes of the port's settings fail until it closes it |
| Windows 95 with rdc-winwdm 1.6 or later, Windows 98 first edition, Second Edition and ME | With `RdcUsbSerialVcomm` 1, each channel appears under Ports and opens by its COM name through VCOMM. Each channel can be opened by one program at a time. Without the setting, the ports appear in the debugger's log only. |
| Windows 2000 and XP, x86; Windows XP x64 and 64-bit Windows Vista and 7 | Device Manager lists the adapter under **Multi-port serial adapters** and its channels under **Ports (COM and LPT)**. Each channel opens by its own COM name. CDC-ACM devices use Windows' own `usbser.sys` through `rdcucdc.inf`. |

On the named-object NT path an adapter with a stable identity keeps its COM number when free. A new allocation uses the lowest free number from `RdcUsbSerialMinPort`. The driver stores one COM number per identified serial channel in the `RdcUsbSerialPorts` subkey under `HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\WDMHOST` when hosted or `HKEY_LOCAL_MACHINE\SYSTEM\CurrentControlSet\Services\rdcuser` when loaded natively. The key stores driver state and keeps the number reserved while the adapter is absent. Delete one value to release its reservation, or delete the key to release all reservations. The change takes effect at the next adapter arrival. When rdc-usb-windows Setup removes the serial driver, it removes that driver's key as well. On a Windows NT 3.1 to 4.0 system that starts through the hosted drivers, Setup keeps the serial driver and its key. If the driver was installed without that Setup, delete the key after uninstalling to clear the assignments. Adapters of the same model with identical serial strings cannot be told apart, so arrival order decides which gets each number.

A supported multi-port adapter provides one COM port per serial channel.
Windows 2000, XP, XP x64 and 64-bit Vista and 7, and the VCOMM Ports path on Windows 95, 98 and ME,
save a COM number for each channel. An adapter with a serial number
keeps its channel assignments when moved to another USB socket. An adapter
without one, or with one that cannot be read, is recognized in one of two
ways:

- On Windows 2000, XP, XP x64, 64-bit Vista and 7 and Windows 98 first edition, and on Windows 98
  Second Edition and ME with the rdc-usb-windows drivers, by its USB
  socket. It keeps its COM numbers in the same socket and gets others in
  another socket.
- On Windows 98 Second Edition and ME with Windows' own USB drivers, by
  the number Windows gives it. A single adapter keeps its COM numbers in any socket.
  Windows numbers two identical adapters in the order it finds them, so
  their COM numbers can change places when they are plugged in the other
  way round. If only one of them is plugged in, it can get the number the
  other one had.

If you change between Windows' own USB drivers and the rdc-usb-windows
drivers, an adapter without a serial number gets another COM number. It
gets its old number back if you change back.

Each channel reuses its saved number when available. A new assignment
uses the lowest available number at or above `RdcUsbSerialMinPort`.
An adapter plugged in again while a program still holds its old port open
can get another number for that connection.
If Windows' own record of an adapter without a serial number cannot be
read, the COM assignment lasts for the connection.
On Windows 98 and ME, a previously installed single-port adapter with a
readable serial number keeps its saved COM number on upgrade when the
number is available.

Windows 98's HyperTerminal offers COM1 to COM4 only. A program that
opens ports by name can reach higher numbers.

## Two adapters can share a saved COM number

On the VCOMM Ports path, two single-channel adapters with different
vendor/product ID pairs share one saved COM-number key if they have
the same serial-number string and interface number. The driver keeps
the key byte for byte from the previous release so upgrades keep
their COM numbers. When one adapter is removed, the other can take
the first adapter's saved number.

If the adapters let you change their serial numbers, give them
different serial numbers. Otherwise, follow these steps before
plugging in the other adapter.

1. Open Device Manager and choose **View > Show hidden devices**.
2. Under **Ports (COM and LPT)**, remove the old entry for the
   adapter you unplugged.
3. Plug in the other adapter.

## Known limits

- On every Windows NT system, data from an adapter other than an FTDI or
  CDC-ACM one that ends exactly at the end of a USB packet (a multiple of
  32 bytes for a CH340 or CH341, of 64 bytes for most others) can wait
  until the adapter sends more data, as in earlier releases.
- On Windows 95, 98 and ME with Windows' own USB drivers on a USB 1.1 port,
  an adapter other than an FTDI one can lose received data without flow
  control above about 115200 baud for a CH340 or CH341, or about 230400
  baud for other adapters. The rdc-usb-windows drivers on USB 2.0 and 3.x
  ports carry at least 460800 baud.

## Settings

`rdcuser9.inf` and `rdcuser2.inf` write them at their defaults, never over a value already there, and `rdcuser9.inf` writes `RdcUsbSerialVcomm` 1 too; a value that is not there reads as its default. Each is read from the adapter's driver key when it starts. A value is a `REG_DWORD`, or its four bytes as a binary value; a value outside its range reads as its default.

| Value | Default | Range | What it does |
|---|---|---|---|
| `RdcUsbSerialMinPort` | 3 | 1 to 255 | The lowest COM number considered for a new assignment |
| `RdcUsbSerialRxTransfers` | 8 | 1 to 16 | Reads from the adapter kept in flight for each port |
| `RdcUsbSerialRxSize` | 4096 | 64 to 16384 | The bytes of each, and the memory set aside for each. A CDC-ACM device's reads are always one USB packet long, and on Windows 95, 98 and ME so are those of every adapter except an FTDI one; those ports set aside one USB packet a read and ignore this value. |
| `RdcUsbSerialVcomm` | none | 1 | Windows 95, 98 and ME only: 1 gives the ports to VCOMM as COM ports; absent or any other value, they are not. Windows NT ignores it, whatever it holds |

Where reads are one USB packet long, the data in flight for a port is at
most `RdcUsbSerialRxTransfers` times the endpoint's maximum packet size.
