# src/class/printer

The printer core (design record 0040; roadmap task 11.1): USB printers and USB-to-parallel printer cables, printer class interfaces (class 07, subclass 01). The pure part, the engine, the Windows 98 front end and its port monitor.

The older-system upper routes are design record 0058: NT 3.1 to 4.0 uses
the named device with its local spooler port monitor, and Windows 95 uses
the monitor through the hosted driver's Win32 gateway.

| File | What it is |
|---|---|
| `rdcuprco.h` | The pure part's interface: the alternate choice and the quirk rows, the IEEE 1284 device id, the port names, the write's transfer size, the status byte to an error |
| `rdcuprco.c` | The pure part |
| `rdcupren.h` | The engine's interface: the upward interface of record 0040, section 3, and the class table `RdcuPrClass` |
| `rdcupren.c` | The engine over the contract's lower edge, by the rules of usb-wdm-free's `usbprn.c` (record 0040, section 9) |
| `rdcuprwd.h` | The front end's device interface, shared with the port monitor: the `IOCTL_USBPRINT_*` codes and the `UP_TIMEOUTS` and `UP_INFO` forms |
| `rdcuprwd.c` | The Windows 98 front end, `rdcuprn.sys`: one FDO per printer interface, the link and port number, the write's and read's end as the spooler sees them (record 0040, section 10) |
| `rdcuprdi.h` | The printer device's interface, shared by the Windows 98 front end and its port monitor: the public `IOCTL_USBPRINT_*` codes, the private timeouts and info |
| `rdcuprmp.h`, `rdcuprmp.c` | The port monitor's part with no system header: the port set, the write limit from the spooler's two timeouts, the error a short write reports |
| `rdcuprmn.c` | `rdcuprmn.dll`, the Windows 98 print spooler port monitor: ports `USB001` and on over the devnodes' `PortName` values (record 0040, section 11) |
| `rdcuprmn.def` | Its export table, written here |
| `rdcuprgw.h`, `rdcuprgw.c` | The monitor's synchronous transport, opening the ordinary device link first and the version-1 gateway after a direct open fails. Bounded buffered reads and writes use the same front-end directions. |
| `rdcuprn.inf` | Windows 98 first edition and Second Edition: binds class 07/01, protocol 01 and 02, and installs `rdcuprn.sys`, the monitor's file and its key |

`rdcuprco.h` and `rdcuprco.c` arrived from usb-wdm-free by `scripts/arrival-prn`, whose range map is where a change to them is made. The core's upward interface is record 0040, section 3; `rdcupren.c` implements it over the lower edge (section 9) and is written here, no line placed by a map. The Windows 98 upper side's port monitor is written (record 0040, section 11): `scripts/build-prnmon.ps1` builds it and `scripts/test-prnmon.ps1` its part.
The older-system upper routes are design record 0058: NT 3.1 to 4.0 uses
the named device with its local spooler port monitor, and Windows 95 uses
the monitor through the hosted driver's Win32 gateway.

| File | What it is |
|---|---|
| rdcuprgw.h, rdcuprgw.c | The monitor's synchronous transport, opening the ordinary device link first and the version-1 gateway after a direct open fails; bounded buffered reads and writes through the same front-end directions |
