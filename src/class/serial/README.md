# src/class/serial

The serial core (design record 0013; roadmap Phase 9): CDC-ACM functions, and the USB serial bridges as modules on its hook (`src/manufacturer/serial`). Its pure part came from usb-wdm-free's `usbcom` by the range map `scripts/arrival-serial/serial-ranges.json` (record 0013, section 15):

| File | Holds |
|---|---|
| `rdcusrac.c`, `rdcusrac.h` | The descriptor walk, line coding, the DCB, `SERIAL_STATE` and the modem status, the queues and flow, the COM number |
| `rdcusrch.c`, `rdcusrch.h` | The step generator that gives an operation's control transfers one at a time: its frame, CDC-ACM's own requests, the look-up of the modules |
| `rdcusrmd.h` | The hook: a bridge's table, the list a binary defines, the helpers a module calls |
| `rdcusrif.h` | The upper edge: the entries, the operations, the callbacks, the capabilities and the limits |
| `rdcusrpt.c`, `rdcusrpt.h` | The port engine, written here after `ucio.c` (section 16): the transfers, the queue of operations, the sessions and their runs, sleep and reset |
| `rdcusrcl.c` | The class table `RdcuSrClass` and its entries |
| `rdcusrwd.c`, `rdcusrwd.h` | The WDM front end of `rdcuser.sys` and its side table (record 0038, section 2) |
| `rdcusrnt.c` | The upper side on Windows NT 3.1 to 4.0, its WDM part: a COM port device per port (record 0038, sections 3 to 5), in the x86 image |
| `rdcusrnp.c`, `rdcusrnp.h` | The NT side's part with no system header: timeouts, the requests into the settings form, NT's values (record 0038, section 5.1) |
| `rdcusrvp.c`, `rdcusrvp.h` | The upper side on Windows 95, 98 and ME (VCOMM), its part with no system header: the names added to VCOMM, the port functions, the event that hands operations to the core, the callbacks (record 0038, section 10), in the x86 image |
| `rdcusrvx.c`, `rdcusrvh.h` | The VCOMM side's `int 20h` part, compiled against the Windows 98 DDK's VxD headers, and the plain-C line between it and the rest |
| `rdcusrvw.c` | The VCOMM side's WDM part: its side table, the device that keeps the image, its wait |
| `rdcusrml.c` | The list of modules `rdcuser.sys` is built with |
| `rdcuser9.inf` | The installation file for Windows 98 first edition, Second Edition and ME: the boards' CDC ids, the CDC class and the bridges' ids, the manual model, and `RdcUsbSerialVcomm` 1 beside the three settings (record 0013, section 7.1) |
| `rdcuser2.inf` | The Windows 2000 and XP x86 bridge INF. The MultiPortSerial class offers the manual model and four MosChip-family IDs, and sets the adapter defaults. |
| `rdcuserc.inf` | The Windows 2000 and XP x86 Ports child INF. Matches `RDCUSER\PORT` and binds it to the same `rdcuser` service as the bridge (record 0038, section 3.1). |

The core calls no operating system; the pure part includes no header but its own, the engine the contract's (`src/include`). The front end and both upper sides are in the WDM image (`scripts/build-srfe.ps1`; record 0038, steps 1 and 2). A binary that builds the core defines `RdcuSrModules[]`; with no module in it, it serves CDC-ACM alone. The core's tests are `scripts/test-serial.ps1`'s, the front end's and the upper sides' `scripts/test-srnt.ps1`'s. `rdcuser9.inf`'s ids are held to the modules' tables, `boardids.txt` and `src/class/inf/rdcucdc.inf`, by `scripts/check-serinf.py`, which also checks the NT bridge and child classes, their IDs and their shared service. rdc-usb-windows chooses which files to install (task 11.3).
