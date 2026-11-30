# USB serial ports

`rdcuser.sys`: USB serial adapters (CDC-ACM devices, and FTDI, Prolific PL2303 and Silicon Labs CP210x bridges) as COM ports. For a later release, rdc-winwdm loads it through `WDMHOST.SYS` on Windows NT 3.1 to 4.0 and through `WINWDM.386` on Windows 95. Windows 98 Second Edition and ME load it through its installation file `rdcuser9.inf`, which turns the VCOMM side on; Windows 2000 and XP, x86, through `rdcuser2.inf`, which lists the manual model alone. Windows 98 first edition support is for release 2.

| System | What it gives the system |
|---|---|
| Windows NT 3.1 to 4.0 (release 2) | Each port as a COM port: the device `\Device\RdcuSerial<n>`, the name `COM<m>` (the lowest free number from `RdcUsbSerialMinPort`), and its value under `HKEY_LOCAL_MACHINE\HARDWARE\DEVICEMAP\SERIALCOMM`, where terminal programs look for ports. A port is opened by one program at a time. When the adapter is removed, its COM name is free again at once; a program that still has the port open sees its reads, writes and changes of the port's settings fail until it closes it |
| Windows 98 Second Edition and ME, plus Windows 95 and Windows 98 first edition in release 2 | With `RdcUsbSerialVcomm` 1: each port as a COM port of VCOMM, `COM<m>`, opened by name (Win32 `CreateFile`, a terminal program). A port is opened by one program at a time. The name stays with the system until it restarts: when the adapter is removed, a program that has the port open sees its writes fail and its reads give what was left, and the name is refused until an adapter is given it again (an adapter that arrives is given the lowest-numbered free name already given). Without the value, nothing to the system: ports are named in the debugger's log only |
| Windows 2000 and XP, x86 | The COM ports of the Windows NT 3.1 to 4.0 row, for the adapter chosen by hand in its installation file's manual model. CDC-ACM devices stay with Windows' own `usbser.sys`, which `rdcucdc.inf` gives them |

On NT the COM number is not kept for an adapter: each arrival takes the lowest free number. On 95, 98 and ME a port takes the lowest-numbered name `rdcuser.sys` has already given that is free, else a new one, the lowest number from `RdcUsbSerialMinPort` it has not given. It does not yet look at the system's other COM ports there: a port can be given the number of a COM port the computer already has, so set `RdcUsbSerialMinPort` above the computer's own ports. Windows 98's HyperTerminal offers COM1 to COM4 only; a port above COM4 is reached there through a program that opens it by name.

## Settings

`rdcuser9.inf` and `rdcuser2.inf` write them at their defaults, never over a value already there, and `rdcuser9.inf` writes `RdcUsbSerialVcomm` 1 too; a value that is not there reads as its default. Each is read from the adapter's driver key when it starts. A value is a `REG_DWORD`, or its four bytes as a binary value; a value outside its range reads as its default.

| Value | Default | Range | What it does |
|---|---|---|---|
| `RdcUsbSerialMinPort` | 3 | 1 to 255 | The lowest COM number a port is given |
| `RdcUsbSerialRxTransfers` | 8 | 1 to 16 | Reads from the adapter kept in flight for each port |
| `RdcUsbSerialRxSize` | 4096 | 64 to 16384 | The bytes of each |
| `RdcUsbSerialVcomm` | none | 1 | Windows 95, 98 and ME only: 1 gives the ports to VCOMM as COM ports; absent or any other value, they are not. Windows NT ignores it, whatever it holds |
