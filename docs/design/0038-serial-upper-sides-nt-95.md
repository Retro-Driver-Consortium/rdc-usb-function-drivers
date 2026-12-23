# 0038 - The serial front end and its upper sides on Windows NT 3.1 to 4.0 and Windows 95, under rdc-winwdm

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The Decided section records the maintainers' rule that the serial front end and its upper sides are in one binary. The record was written before its code; its step 1 (section 9), the front end and the NT side, and its step 2 (section 10), the VCOMM side, are made with their host tests and the image's WDM build, not read yet in a guest.** Twenty questions, roadmap 707 to 716, 727 to 734, 1250 and 1251, each decided under the maintainers' standing instruction by its recommended option, recorded as delegated and not as the maintainers' pick. The single emulator readings of removal under a waiting read are recorded in sections 10.9 and 10.10.

Task 9.5 step 1 implements the image's COM number chooser, per-devnode
VCOMM add and registry hand-over. The build-host readings and the
remaining V4 registry hand-over readings are in
[serial-vcomm-side.md](../testing/serial-vcomm-side.md#task-95-step-1).

Task 9.3 makes the amd64 image the whole driver for Windows XP x64 and
Windows 7 x64, with the NT side and its Ports children (section 13). It
is built and host-tested and has not been read in a guest
([serial-nt-side.md](../testing/serial-nt-side.md#the-amd64-image)).

**Roadmap:** tasks 9.1 and 9.2 (the front end and the upper sides record 0013, section 16.5, left out of the engine's slice); rdc-usb-windows's tasks 17.1 and 25.6, which read the serial drivers on rdc-winwdm's two loaders, and which the maintainers put into the first release.

## Decided

- **The one binary** (maintainers: "One binary (README rule)"; question 176; record 0013, section 7): `rdcuser.sys` holds the core, the modules, the front end, the NT upper side for NT 3.1 to 4.0 and the VCOMM upper side for 95, 98 and ME. Its name, the settings `RdcUsbSerialMinPort`, `RdcUsbSerialRxTransfers` and `RdcUsbSerialRxSize`, the file names of question 178 and the switch `RdcUsbSerialVcomm` are the maintainers' (maintainers: "Accept all (Recommended)").
- **The older systems through rdc-winwdm** (rdc-usb-windows question 493; maintainers: "Retire them. See if WINWDM is capable enough, if not augment it with what we have done."): this project's WDM drivers are loaded on NT 3.1 to 4.0 by rdc-winwdm's `WDMHOST.SYS` and on Windows 95 by its `WINWDM.386`; questions 188 and 189 of record 0013 target them since.
- **Record 0013's choices for the VCOMM side** (questions 180 to 189, decided under the maintainers' standing instruction): the platform check by the registry path's form and the code selector together, the registration once with the reference data VCOMM gives, the named device object that keeps the image, the port kept by VCOMM for the system's life, the core's entries called only from `PortOpen`, `PortClose` and the global-event callback.
- **The platform by fact** (record 0021): `src/common/rdcuplat.c` answers VMM or NT at `DriverEntry`, from the registry path and the code selector, never from a version.
- **The storage front end's shape** (record 0029, sections 9 and 11; questions 630 to 634 and 656 to 665, decided under the maintainers' standing instruction): one WDM image over a core bound by the WDM host (`src/adapt/rdcuclwh.h`) over the URB adapter, a side table chosen at `DriverEntry` from the platform helper's answer, the log side in a side's place until it is made; on NT the side's devices on the image's own driver object, the front end's dispatch asking the side first, the image pinned once the side has begun.

### What was read

- **This repository,** branch `wt/batch12` at `8c5c80d`: record 0013 (all), record 0021, record 0029 (sections 2 and 9), record 0031 (section 11); `src/class/serial` (`rdcusrif.h`, `rdcusrac.h`, `rdcusrpt.h`, `rdcusrcl.c`); `src/basic/storage/rdcumswd.c` and `.h`; `src/adapt/rdcuclwh.h` and `rdcuclwh.c` (`RdcuClSleep`, 221-232); `src/common/rdcuplat.h`; `scripts/build-msfe.ps1`; `scripts/imports/win98-first.exports` and `win98-second.exports`; `tests/vcomm-probe` and `docs/testing/serial-vcomm-probe.md`. Branch `wt/clsnext21` at `fb436c5`: record 0029, section 11 (the NT side's table members `Begin`, `Request`, `Class` and `Pinned`), `scripts/imports/winwdm-surface.exports` (blob `403ddac6375cbadc5d02b723935f27f007c2bd54`, the same blob on `wt/clsnext24` at `6d4d766`). Branch `wt/clsnext22` at `5fe96bc`: record 0034, sections 1 and 2 (what `WINWDM.386` stage 2 gives a WDM image on 95, with its readings of rdc-winwdm's record 0004).
- **WINUSB 1.4-pre,** by reading, nothing run: `src/nt/src/ntserial.c` (SHA-256 `1dc2f18c8d7aac0d7b367b93150201b9151067a9fad7e34208d4d56d536e639a`, 1,280 lines), the whole file, the correspondence model of the NT side (question 211); `src/vxd/ser9x.c` (`51ea22e5f385fc12067edaf3b6dae151675dd876f715766d69284ce3ad6f3b06`), by its head only.
- **usb-wdm-free** at `8f8ad83`, through the candidate: `candidate/usb-wdm-free/usbcom/usbcomv.c`, its function list (the VCOMM side's model, record 0013, section 2).
- **rdc-winwdm** at `2e9d976` (`dev`): `src/host/hdriver.c` 1-8 (a hosted driver has a driver object of its own, so dispatch through a device's driver object reaches the hosted routines) and 150-175 (`IoCreateDevice` for a hosted driver: the device made by the host's driver object and moved to the hosted one's, its name kept).
- **The Windows 2000 DDK's** `inc/ntddser.h` (SHA-256 `707287adc6162093ebe5dd9608b6f4e528b4b94cb0e2caa0df930ecffd4d3b46`), for the serial requests' codes, flags and structures, taken as facts.

- **For step 2** (section 10): `candidate/usb-wdm-free/usbcom/usbcomv.c` whole (blob `291ac74a055c0d7fe6f0f1f4fc72b46fef11972b`), the source of the VCOMM side; `tests/vcomm-probe/rdcuvpx.c` and `rdcuvp.h`, the form of its `int 20h` part; the Windows 98 DDK's `vcomm.h` (`INC_WIN98_VCOMM.H`: `PortData`, `PortFunctions`, `_DCB`, `_COMMPROP`, `_COMSTAT`, the `IE_` errors, the escape functions, the notification codes; it sets `#pragma pack(1)` and does not restore it) and `vmm.h` (`HEAPZEROINIT`), taken as facts; WINUSB 1.4-pre's `src/vxd/ser9x.c` (SHA-256 `51ea22e5f385fc12067edaf3b6dae151675dd876f715766d69284ce3ad6f3b06`), `apply_dcb`, `p_setstate`, `p_close`, `p_msrshadow`, `p_seteventmask`, `p_escape` and `ser9x_event`, for section 10.4.

**Not read:** `WDMHOST.SYS` or `WINWDM.386` running this image; NT 3.1 to 4.0's `serial.sys` (no source of it was read); any program's use of a port on NT 3.1 to 4.0. No code is copied here; the record states no legal conclusion.

## 1. What this record is

Record 0013 designs the serial core and names the Windows parts that use it: the front end `rdcusrwd.c`, the NT upper side `rdcusrnt.c` and the VCOMM upper side `rdcusrvx.c`, all in `rdcuser.sys` (its sections 3 and 7). Its engine slice made the core and left those three out (section 16.5). This record settles what was open about them for the two systems the maintainers now put into the first release through rdc-winwdm, NT 3.1 to 4.0 and Windows 95, and in what steps they are made:

1. **Step 1:** the front end, the NT upper side (its part with no system header and its WDM part), the build of `rdcuser.sys` with its import lists, and their host tests.
2. **Step 2:** the VCOMM upper side, for 95, 98 and ME at once (section 6; made, section 10).

## 2. The front end (question 707)

`src/class/serial/rdcusrwd.c`, the function device on each serial function, the storage front end's shape (record 0029, section 9): `DriverEntry` reads the platform (record 0021) and chooses a side; `AddDevice` attaches; the start request is passed down and waited for, then the core's class table is bound by the WDM host with the settings read from the device's driver key (record 0013, section 10; read as `rdcumswd.c` reads its own, a `REG_DWORD` or a `REG_BINARY` of four bytes); the stop, the surprise removal and the removal each take the ports from the side and then stop the host; power requests pass down; every other request is asked of the side first and passed down if the side does not take it.

**The class table the host binds.** `RdcuSrClass` matches CDC-ACM alone (`rdcusrcl.c`, its one row), and a bridge's interface is vendor-specific, so `RDCUCL_WH_IF_MATCH` with that table would refuse an FTDI or PL2303 before its module is looked for. The core's `Attach` ignores the interface number it is given and looks for CDC functions and the modules' ports in the whole set the host bound (`SrAttach`: "the set is `RDCUCL_DEV_INFO`'s"). The front end binds a copy of `RdcuSrClass` whose match list is empty: the WDM host then attaches at the first interface of the set (`rdcuclwm.h`: "A table with no rows matches every interface of the set"), and which interfaces are serial is the core's to find. Which devices reach the image at all is the INF's.

**The side table,** `RDCUSR_WD_SIDE` in `rdcusrwd.h`, the members of the storage side table that serial needs, with serial's own notices:

| Member | When | What |
|---|---|---|
| `Name` | | For the log |
| `Begin(driver)` | `DriverEntry`, once, the dispatch table set | The side's own setup; its failure fails `DriverEntry` |
| `Request(device, irp, &status)` | First in every dispatch routine | TRUE when the request is on a device of the side's own and the side has taken it |
| `Arrived(fe, info, minPort)` | After the core's `Attach` has returned, once per port, in port order (`RdcuSrPortCount`, `RdcuSrPortInfo`), with the setting `RdcUsbSerialMinPort` | The side makes the port known to its system |
| `Leaving(fe, port)` | At the stop, the surprise removal or the removal, before the host is stopped | The side closes the port's admission and waits for the entries it admitted (record 0013, section 16.2: a host calls `Detach` only once every entry it let begin has returned); its sessions stay open, to be ended by the core's `Gone`. The NT side takes away the port's names here, before that `Gone` (section 5.4) |
| `Left(fe, port)` | After the host is stopped (the core's `Detach` returned) | The side takes away the port's names still standing and lets go a close held back since `Leaving`; that close frees the port block (after `Detach` a close sends nothing and waits for nothing, record 0013, section 5.1) |
| `Pinned` | | TRUE: `DriverUnload` cleared once `Begin` has succeeded |

**Admission.** Every call of a core entry the side makes from outside the core's callbacks (from a request, from its timer's DPC) passes a gate of the port's: under the port's lock, admitted only while the port is open, counted, and the count dropped after the call. `Leaving` closes the gate, stops the timer from being set again, and waits, with no lock held, until the count is 0. A close (`IRP_MJ_CLOSE`) that comes while the gate is closed and `Left` has not come waits for `Left`, then calls `RdcuSrClose`, which then frees the block. Calls made from inside a callback need no gate: they run inside a run the core counts (record 0013, section 16.2).

The log side has no `Begin`, `Request` or `Pinned`, and logs each port's arrival and leaving. `WdSideFor` takes the NT side when the platform helper answers NT and not VMM, in an x86 image (question 708); in step 2, the VCOMM side when it answers VMM and not NT, in an x86 image, serving a device whose switch `RdcUsbSerialVcomm` is 1 (record 0013, section 7.1; section 10.2); the log side otherwise.

**Reuse, not a fork.** The front end uses the WDM host and the URB adapter of `src/adapt` as they are, the platform helper and the log of `src/common`, and `scripts/imports/winwdm-surface.exports` byte for byte as `wt/clsnext21` and `wt/clsnext24` carry it. Its Plug and Play, holds and settings code has the storage front end's form, written again for serial's notices: `rdcumswd.c` is changed by two open branches at once (`wt/clsnext21` and `wt/clsnext22`, the storage NT and 95 sides), and a frame the two front ends share is a change of its own after they land.

**Question 707.** (a) As above: serial's own front end of the storage front end's shape, the shared frame later; (b) a frame shared with `rdcumswd.c` made now, in `src/common`; (c) serial inside `rdcumswd.c`. **Recommended: (a)**: (b) edits a file two open branches edit, (c) puts two kinds in one front end, which record 0029 has as storage's alone.

## 3. The NT upper side: where it runs (question 708)

The side serves NT 3.1 to 4.0 under `WDMHOST.SYS`. It is linked into the x86 image alone, as the storage NT side is (record 0029, section 11): no NT before Windows 2000 runs a 64-bit image. On Windows 2000 and later CDC-ACM stays with Windows' own `usbser.sys` (record 0013, section 7), and the x86 bridge bindings are described in section 3.1. The driver uses the detected NT platform and the binding supplied by the INF.

**Question 708.** (a) The NT side in the x86 image, chosen under NT; the amd64 image with the log side; (b) the NT side in both images; (c) the NT side only on NT 3.1 to 4.0 by a version check. **Recommended: (a)**: the same rule as the storage side, no version asked (record 0021); (b) builds a side no installation reaches.

Section 13 revisits question 708 for task 9.3. The NTamd64 models now
reach the NT side, so it is in both images.

### 3.1 Windows 2000 and XP setup classes

Windows 2000 and XP take the setup class of every model from its INF's
[Version] section. With both models in Ports, a Windows XP reading showed
the bridge taking COM3 and a ComDB claim while the child had no COM number
and Windows opened Found New Hardware.

The x86 package stages two INFs from the same source directory. The
child INF name follows the RDC 8.3 rule and has no match in the
rdc-usb-windows names-to-avoid list. The
MultiPortSerial INF, rdcuser2.inf, offers the manual and MosChip-family
bridge models and writes the adapter settings. Its class keeps the Ports
class installer from assigning a COM number to the bridge. The Ports INF,
rdcuserc.inf, matches RDCUSER\PORT. Stage it before starting the bridge so
Plug and Play can bind each child as it appears. The child PDO reports
SilentInstall in QUERY_CAPABILITIES so Windows installs it silently when
the matching Ports INF is staged. Both INFs copy rdcuser.sys and associate
the same demand-start kernel service, rdcuser.

WdBind publishes the port PDOs. When Plug and Play binds the child to
rdcuser, WdAddDevice calls RdcuSrVwAddChild to attach the serial FDO.
VwStartNt requires that FDO before it can start and publish the port.
The Windows 95, 98 and ME binding in rdcuser9.inf keeps its existing
VCOMM install.

The host check holds the two classes, model IDs, copy source and shared
service to this layout. The native serial INF case stages both INFs, uses
the manual bridge model for the FTDI fixture and lets Plug and Play install
the child. It reads the child COM number, DOS link, SERIALCOMM and ComDB
and checks that the parent takes no COM number.


## 4. The NT upper side: its devices (question 709)

One device object per port, `FILE_DEVICE_SERIAL_PORT`, buffered I/O, exclusive, named `\Device\RdcuSerial<n>` (record 0013, section 7, a draft; never `\Device\Serial<n>`, which is `serial.sys`'s), `<n>` the first number from 0 whose name no device has (`IoCreateDevice` answering `STATUS_OBJECT_NAME_COLLISION` for the others, as the storage side takes its port number, record 0029, section 11.3); the link `\DosDevices\COM<m>`, with `<m>` chosen by section 12, up to 255 (`AC_COM_MAX`); the value `<device name>` = `COM<m>` under `HARDWARE\DEVICEMAP\SERIALCOMM` (`RtlWriteRegistryValue` with `RTL_REGISTRY_DEVICEMAP`, as `ntserial.c` 606-607), where programs look for ports.

The link and the value are taken away at `Leaving`, before the core's `Gone` ends the waiting requests (section 5.4), so a program whose request has ended finds the COM name gone even while it still holds a handle on the old device. The reservation described in section 12 survives removal. The device objects are kept: one whose port has left and whose last handle is closed waits, with no port, for the next port to arrive, which takes it before a new one is made (a free list in the side). Each arrival raises the device's binding number, and the DPC asks the core for what it owes only through the gate with the number it read under the port's lock, so a DPC of the old port that runs late asks nothing of the new port's core; the kicks owed are cleared at the arrival. None is deleted while the image runs (the image is pinned, section 2): a device deleted from inside its own close, or while the I/O manager still holds a handle on it, is the race the list avoids. WINUSB 1.4 makes four devices at `DriverEntry` for the system's run (`NtSerialCreate`, 1216-1265); the side makes them as ports arrive, so no device stands that no port has used.

The NT side remembers the COM number by the port identity as described in section 12.

**Question 709.** (a) As above; (b) every device deleted at its port's last close; (c) a fixed set of devices at `DriverEntry`, as WINUSB 1.4. **Recommended: (a)**: no deletion race and no device that no port uses; (c) caps the ports at a number chosen in advance.

## 5. The NT upper side: its parts

### 5.1 The two files (question 710)

- `rdcusrnp.c` and `rdcusrnp.h`, **the part with no system header**: the timeout plans of a read and a write, the decision whether a waiting read is done, each `IOCTL_SERIAL_SET_*` turned into the core's settings form (`AC_DCB`, record 0013, question 172) and each `GET` back, the events and errors in NT's values, the properties from the port's limits. Its constants are those of `ntddser.h`, written again as facts with `RDCUSR_NT_` names, each held equal to the kit's by a compile-time check in `rdcusrnt.c`.
- `rdcusrnt.c`, **the WDM part**: the devices, the links, the request queues, the timer, the callbacks; it includes `ntddk.h` and `ntddser.h`.

Record 0013, section 7, had the pure functions as `rdcusrnt.c`'s first part; a file of their own lets the host test build them with no kit, as the storage side's part and the HID stand-in's are.

**Question 710.** (a) Two files as above, `rdcusrnp` a new name of the question 178 form; (b) one file, the pure part behind a macro the test defines; (c) the pure part in the core. **Recommended: (a)**: (b) compiles the kit's names into a host test, (c) puts NT's request values into a core that knows no system.

### 5.2 The buffers and the core's edge (question 711)

- **Received bytes** go into a receive ring of 8,192 bytes per port (WINUSB 1.4's `SER_RXRING`, `ntserial.c` 29), an `AC_QUEUE` over the side's memory, filled by the core's `RxData` callback through `AcRxPut`, which applies the settings' XON and XOFF, null stripping and event character as on VCOMM (record 0013, section 5: the queue and flow functions are the upper side's to call on its own queues). What does not fit is answered as not taken, so the core keeps it and resubmits no read (lossless, record 0013, section 6); a read takes bytes through `AcRxGet`, and once it has taken any the side kicks the core (`UCK_RX`, and `UCK_TX` when `AcRxGet` owes the device an XON).
- **Bytes to send** are pulled by the core's `TxPull` callback straight from the write at the head of the queue, with no transmit ring: first a flow character owed (`AC_FLOW.FlowPending`), then the immediate character (`AC_fTximmed`), then, unless an XOFF or CTS holds the transmitter (`AC_fXoffHold`, `AC_fCtsHold`), the write's next bytes. The bulk OUT keeps one transfer in flight (record 0013, section 6), so each pull is answered by the next `TxDone`. The side keeps a ledger of the pull in flight: its count of flow and immediate bytes, its count of the write's bytes, and the write it took them from. `TxDone(sent)` credits the flow and immediate bytes first and then the write's (a pure function of the part with no system header), and the write's bytes not credited are counted as not sent.
- **A write completes when its bytes have reached the device** (`TxDone`), which is what a program waiting for `EV_TXEMPTY` after a write takes it to mean; WINUSB 1.4 completes a write once its bytes are in its ring (`ServeWrites`, 254-277). A `TxDone` of 0 (the core's lost OUT, record 0013, section 16.2) ends the head write with `STATUS_IO_DEVICE_ERROR` and the bytes credited before.
- **A write ended early** (its total time run out, a cancel, a purge, a cleanup, `Gone`) is taken off the head at once: no byte of it is pulled again; if a pull of it is in flight, the side kicks `UCK_PURGE_TX` and marks the pull orphaned, its later `TxDone` credited to no write; the next write is not pulled from until that `TxDone` has come. A purge that reaches the core after `TxPull` has returned and before the core has submitted the transfer finds no OUT busy and cancels nothing, so the orphaned pull's bytes may still reach the device (section 9). The write completes with the bytes credited before (`STATUS_TIMEOUT`, `STATUS_CANCELLED` or `STATUS_NO_SUCH_DEVICE`).
- **`IOCTL_SERIAL_IMMEDIATE_CHAR`** is the flow state's immediate character, sent ahead of the write; one already waiting refuses the next with `STATUS_INVALID_PARAMETER`.
- **CTS:** the transmitter is held while CTS is off for a chip whose CTS the side must watch, by `usbcomv.c`'s rule (`UvCtsHold`, 466-477): a chip with RTS and CTS flow (`UCIF_CAP_FLOW`) that does not hold its transmitter by CTS itself (`UCIF_CAP_CTSFLOW`), with `fOutXCTSFlow` set and not with `fRTSFlow` on a chip of one mode for both (`UCIF_CAP_PAIRFLOW`); held while the last `SERIAL_STATE` says CTS off (`AC_SS_NOCTS`), and, on a chip that reports CTS soon after open (`UCIF_CAP_CTSNOW`), until it first has. Worked out at the open, at each change of the handflow and at each `SerialState`, a release kicking `UCK_TX`; a pure function of the part with no system header.
- **Queue sizes:** `IOCTL_SERIAL_SET_QUEUE_SIZE` is taken and changes nothing, as WINUSB 1.4 (1100-1106); the properties report the receive ring's size and, for the transmit side, the largest OUT transfer, 4,096 bytes (record 0013, section 6).

**Question 711.** (a) As above; (b) WINUSB 1.4's write, completed when its bytes are in a ring; (c) a transmit ring of 4,096 bytes as WINUSB 1.4's, the write's bytes copied in. **Recommended: (a)**: the core's pure flow functions serve NT as they serve VCOMM, a write's completion means what programs take it to mean, and with no ring a write ended early leaves nothing of its own behind to go out after it.

### 5.3 Timeouts (question 712)

`SERIAL_TIMEOUTS` as WINUSB 1.4 reads them (`NtSerialReadWrite`, 909-965, and `ServeReads`, 218-252); `serial.sys`'s own source was not read, so these are the intended semantics, not a reading of it:

| Read time-outs (interval I, multiplier M, constant C) | The read |
|---|---|
| I `MAXULONG`, M 0, C 0 | Done at once with what the ring holds, possibly nothing: `STATUS_SUCCESS` |
| I `MAXULONG`, M `MAXULONG`, 0 < C < `MAXULONG` | Done at its first byte (`STATUS_SUCCESS`), or after C ms with none (`STATUS_TIMEOUT`, 0 bytes) |
| M or C not 0 (other than the rows above) | A total of `M * length + C` ms, the sum held at `MAXULONG - 1` rather than wrapped (WINUSB 1.4 wraps it): done when full (`STATUS_SUCCESS`) or when the total runs out (`STATUS_TIMEOUT`, the bytes taken) |
| I neither 0 nor `MAXULONG` | Also done when I ms pass after the last byte it took, once it has taken one (`STATUS_TIMEOUT`, the bytes taken) |
| All 0 | Done when full |
| All three `MAXULONG` | Refused at `IOCTL_SERIAL_SET_TIMEOUTS`, `STATUS_INVALID_PARAMETER`, as WINUSB 1.4 (1048-1054) |

- A write's total is `M * length + C` of the write values, held the same way; 0 waits for ever. A write ended by it completes as section 5.2 says.
- A read or a write of length 0 completes at once with success, as WINUSB 1.4 (`NtSerialReadWrite`, its length test).
- The time-outs are taken, and a request's time starts, when it reaches the head of its queue: a read or write waiting behind another has not begun. A change of the time-outs reaches the requests that begin after it.
- One timer and one DPC per port, set for the nearest deadline of the head read and the head write, at a resolution of 10 ms, and cancelled when neither has one; the time is the WDM host's `RdcuClClockMs`, from `KeQueryInterruptTime` (`rdcuclwh.c` 195-198), in both Windows 98 lists and among the names both loaders give. The DPC serves the queues and sets the timer again; it calls no core entry but through the gate (section 2), and sets nothing once the gate is closed.

**Question 712.** (a) As above; (b) WINUSB 1.4's arithmetic, wrapping, each request timed from its dispatch; (c) a poll every 10 ms in place of the timer. **Recommended: (a)**: a total that wraps ends a read early, a request timed while it waits behind another can end before it has begun, and a poll keeps a timer running on every idle port.

### 5.4 Requests, locks and the core's entries (question 713)

- **The lock:** one spin lock per port guards its ring, its queues, the ledger, the wait mask and events, and its session and gate state. The core's callbacks take it; the side calls the core's entries with it released, though record 0013, section 5, allows them under a lock of the side's own, since a refusal of `RdcuSrControl` (`RDCUSR_E_FULL`) is answered by waiting at `PASSIVE_LEVEL` (below). Completions are made with no lock held.
- **Cancel:** the cancel routine as the owner's handover. A request is queued under the port's lock: its cancel routine set, then, if `Irp->Cancel` is already set and `IoSetCancelRoutine(irp, NULL)` returns the routine, completed at once as cancelled, else put on its list. Whoever ends a queued request (a completion, a time-out, a purge, a cleanup, `Gone`) does it under the port's lock by `IoSetCancelRoutine(irp, NULL)`: a routine returned means the request is the ender's, taken off its list and completed after the lock; `NULL` means the cancel routine has it or is about to run, and the request is left on its list. The cancel routine releases the cancel spin lock, takes the port's lock, takes the request off its list (it is still there, no ender having taken it) and completes it as cancelled; a cancelled head write is handled as section 5.2 says. The same for reads, writes and the one `WAIT_ON_MASK` (a second refused, as WINUSB 1.4, 1177-1180).
- **Settings and lines, one at a time:** each `SET` request and each request that changes DTR, RTS or break holds a gate of the port's own at `PASSIVE_LEVEL` (a synchronization event, as WINUSB 1.4's `CtlLock`, `ntserial.c` 72) from its start to its answer, retries included, so no two of them interleave on one port; a line change works out the lines it sends from the port's lines of the moment, under the gate, so two of them never start from the same lines. A `SET` builds a candidate copy of the port's `AC_DCB`, gives the changed fields to `RdcuSrSetState` with their mask, and makes the candidate the port's copy only when the core takes it; a refusal (an `AC_IE_*` answer) is answered `STATUS_INVALID_PARAMETER` and leaves the copy as it was. `SET_DTR`, `CLR_DTR`, `SET_RTS`, `CLR_RTS`, `SET_MODEM_CONTROL`, `SET_BREAK_ON` and `SET_BREAK_OFF` are each one `RdcuSrControl` operation, in call order and never coalesced (record 0013, section 5; `serial.md` 7.2), the copy's lines changed when the core takes it, so `GET_DTRRTS` and `GET_MODEM_CONTROL` read it back; a full queue (`RDCUSR_E_FULL`) is waited out in steps of 10 ms, up to one second, then answered `STATUS_DEVICE_BUSY`, the gate held throughout, so no later operation overtakes it. A port gone ends the wait with `STATUS_NO_SUCH_DEVICE`. A request that only reads the settings or the state takes the port's lock alone.
- **Open, cleanup and close:** `IRP_MJ_CREATE` opens a session (`RdcuSrOpen`), exclusive (a second open `STATUS_ACCESS_DENIED`, as WINUSB 1.4, 854-855), records the session under the port's lock before its admission is let go (so a `Left` after it sees the session and leaves the block to this open's close), and gives the whole default settings (`AcDefaultDcb`) to `RdcuSrSetState`, DTR and RTS on, as WINUSB 1.4 does (863); while the last session's close still runs (`RDCUSR_E_BUSY`) the open waits in steps of 10 ms up to two seconds (`usbcom`'s wait, which record 0013, section 5, gives the upper side), then fails `STATUS_DEVICE_BUSY`. `IRP_MJ_CLEANUP` ends every waiting request of the port as cancelled. `IRP_MJ_CLOSE` shuts the DPC's kicks for the session and ends the session's number (each open and close raises it, and the DPC's kicks are admitted only while the session is open, for the binding and the session they were read in), waits for the DPC's kicks already admitted, and then ends the session with `RdcuSrClose(port, RDCUSR_RUN_NONE)` at `PASSIVE_LEVEL`, which waits for the session's runs (record 0013, section 5.1); the core sends the DTR drop as a close's last operation. A close while the gate of section 2 is closed waits for `Left`.
- **A port that leaves:** `Leaving` takes away the link and the value, admits no new open and drains the gate (section 2); the core's `Gone` then ends every waiting request with `STATUS_NO_SUCH_DEVICE`, and reads, writes and every request that would change the port after it are refused the same way, those that only read its settings or state still answered; `Left` lets a held close go; the close frees the port block (record 0013, section 5.1).

**Question 713.** (a) As above; (b) the cancel spin lock as the port's lock, as WINUSB 1.4 (`Service`, 292-318), and settings changed under it; (c) the side's entries called under its lock. **Recommended: (a)**: one lock per port keeps two ports from serialising on the system's cancel lock, the cancel handover leaves every request one owner, and the gate keeps settings and line changes in call order with no spin lock held across a wait.

### 5.5 The request set (question 714)

The `IOCTL_SERIAL_*` requests of WINUSB 1.4's `NtSerialIoctl` (994-1213), with these changes:

- `SET_BAUD_RATE`, `SET_LINE_CONTROL`, `SET_HANDFLOW` and `SET_CHARS` go through the settings form above, so the line's limits are the port's (`UCIF_LIMITS`, `AcCheckLine`); WINUSB 1.4 checks only the line control's ranges and sends any rate.
- `SET_HANDFLOW`'s flags map to the DCB as the Win32 DCB and `ntddser.h` pair them, each mode of a line setting its own bits and clearing the others': the DTR mode 0 to `fDTRDisable`, `SERIAL_DTR_CONTROL` to `fDtrEnable`, `SERIAL_DTR_HANDSHAKE` to `fDTRFlow`, both DTR bits refused; `SERIAL_CTS_HANDSHAKE` to `fOutXCTSFlow`, `SERIAL_DSR_HANDSHAKE` to `fOutXDSRFlow`; `SERIAL_AUTO_TRANSMIT` to `fOutX`, `SERIAL_AUTO_RECEIVE` to `fInX`, `SERIAL_NULL_STRIPPING` to `fNullStrip`; the RTS mode 0 to `fRTSDisable`, `SERIAL_RTS_CONTROL` to `fRTSEnable`, `SERIAL_RTS_HANDSHAKE` to `fRTSFlow`, both RTS bits to `fRTSToggle`; `XonLimit` and `XoffLimit` to the DCB's, a negative one refused. The core's line is DTR and RTS on unless their disable bit is set (`AcDcbToLine`), so the mode 0 is what drops a line. Bits in `SERIAL_CONTROL_INVALID` or `SERIAL_FLOW_INVALID` refuse the request, `STATUS_INVALID_PARAMETER`. Of the mapped bits, the core acts on `fOutXCTSFlow` and `fRTSFlow` (a chip's flow operation, `AcDcbFlow`, and the CTS hold of section 5.2), `fOutX`, `fInX` and `fNullStrip` (`AcRxPut`, `AcRxGet`), and the two disable bits; `fDTRFlow`, `fOutXDSRFlow` and `fRTSToggle` are carried and act on nothing in this step. `SERIAL_DCD_HANDSHAKE`, `SERIAL_DSR_SENSITIVITY`, `SERIAL_ERROR_ABORT`, `SERIAL_ERROR_CHAR`, `SERIAL_BREAK_CHAR` and `SERIAL_XOFF_CONTINUE` have no DCB bit; they are kept in the port's copy of the request, read back by `GET_HANDFLOW`, and act on nothing.
- `GET_COMMSTATUS` reports the errors in NT's values (break, framing, overrun, queue overrun, parity; the core's in VCOMM's, `AC_CE_*`), the receive ring's count and the bytes of the queued writes not yet credited, the hold reasons from the flow state, and clears the errors.
- `GET_MODEMSTATUS` is the modem status the core's last `SerialState` gave (`AcStateToMsr`), its line bits, and before any the status of a `SERIAL_STATE` of 0; either way `CTS` reads as asserted unless a module said otherwise (`rdcusrac.h`, `AC_SS_NOCTS`).
- `GET_PROPERTIES`: the queue sizes of section 5.2, the rates and data bits the port's limits allow (from `UCIF_LIMITS`; WINUSB 1.4 fills fixed values, 967-992).
- Wait masks accept bits 0 through 12. Only the common core event bits pass through. The NT receive ring reports `RX80FULL` when it crosses 80 percent occupancy.
- Manual DTR changes are refused during DTR handshake, and manual RTS changes during RTS handshake or transmit toggle. The checks share the settings gate. Receive flow limits cannot exceed the ring.
- `SET_XOFF` holds transmit data, and `SET_XON` releases the hold and kicks transmit. `GET_STATS` and `CLEAR_STATS` include framing, serial overrun and parity reports.
- `XOFF_COUNTER` queues in write order and sends the selected character in its own transfer, which may also carry an owed flow character. It waits for a pending immediate character. Once the OUT completion credits the byte, the request counts receive bytes after software-flow filtering and includes inserted LSRMST bytes. Cancelling a separate write does not cancel its transfer. The count reaching zero completes with `STATUS_SUCCESS`, a nonzero timeout expiring completes with `STATUS_SERIAL_COUNTER_TIMEOUT`, and the request completes with `STATUS_SERIAL_MORE_WRITES` when the next write or counter reaches the head. It follows the other pended requests on cancel, transmit abort, cleanup and Gone.
- `LSRMST_INSERT` uses its nonzero byte to mark modem and line status and to quote the same byte in ordinary data. A zero byte disables insertion. The records enter the receive ring under the port lock. FTDI status keeps its place at the packet boundary even if several packets arrive together or the ring fills. The packet's parity and framing apply to its data, a break belongs to the final NUL, and overrun has no associated byte. CDC and the other bridges' separate notifications enter the stream as of arrival because their status has no associated data offset.
- `RESET_DEVICE`, `SET_FIFO_CONTROL` and `CONFIG_SIZE` as WINUSB 1.4. Any other code returns `STATUS_INVALID_PARAMETER`.

**Question 714.** (a) As above; (b) WINUSB 1.4's set as it stands; (c) only the requests HyperTerminal and Terminal send. **Recommended: (a)**: the port's limits are the core's to check, and the handflow mapping is the one the settings form already carries; which requests a program sends is not read on NT 3.1 to 4.0 here.

## 6. The VCOMM upper side on Windows 95 (question 715)

Windows 95 has VCOMM, as 98 and ME have. Under `WINWDM.386` stage 2 the image gets what record 0013, section 7.1, read NTKERN give it, by rdc-winwdm's own record (record 0034, section 1, its table, reading rdc-winwdm's record 0004, sections 3.11 and 3.15): the registry path's 9x form and the code selector 28h (R1, so the platform check answers VMM), `int 20h` call sites rewritten in place in pages left writable (R2), and every image kept for the session with `DriverEntry` once (R3, which question 183's device object then only repeats). So the VCOMM side is one side for 95, 98 and ME, entered by record 0013, section 7.1's rule (the platform VMM and `RdcUsbSerialVcomm` 1), the same code; what differs on 95 is the loader below it, not the side.

What is not known for 95, each read in a guest before the side is called done there:

- V1: whether VCOMM on 95 calls `DriverControl` once from inside `_VCOMM_Register_Port_Driver` with devnode 0, as on 98 and ME (question 181).
- V2: whether the global events the side schedules run in the context record 0013, section 7.1, item 5, read on 98 (IRQL 0, an NT spin lock taken there), now that the spin lock is `WINWDM.386`'s (record 0034, section 2.4: an IRQL raise there).
- V3: whether a child devnode of class Ports (question 182) can be made under a device `WINWDM.386` enumerates; until it is read, the side on 95 adds its ports to VCOMM with no child, which question 182's reading found opens do not depend on.

**The step order.** The VCOMM side is step 2 (made: section 10): `rdcusrvx.c` by the correspondence map from `usbcomv.c` (record 0013, section 16.1, `serial-engine-map.json`, where its functions are placed), with the probe's `int 20h` wrappers (`tests/vcomm-probe/rdcuvpx.c`) as the part compiled apart, built after step 1's front end and NT side, which it shares. Its design is record 0013's; this record adds only the 95 points above.

**Question 715.** (a) One VCOMM side for 95, 98 and ME, made as step 2, the 95 points read in a guest; (b) a side for 95 of its own; (c) 95 left to rdc-usb-dos's Windows 95 driver. **Recommended: (a)**: R1 to R3 give the image on 95 what NTKERN gives it on 98, so one side is the README rule kept; (c) is release 2's (rdc-usb-dos's phases 10 and 11 moved out of the first release).

## 7. How it is checked (question 716)

- **The part with no system header,** `tests/host/rdcusrtn.c` (record 0013, question 178's name), by `scripts/test-srnt.ps1`: each read case and the write's, the sums held, the read's done rule at each boundary; the ledger's credit; the CTS hold; each `SET` request into the DCB and back, the invalid bits refused, the core's checks reached; the events, errors and modem status in NT's values; the properties from limits. Built with the WSL compiler while iterating, and with MSVC 6.0 and Open Watcom 2 on the second machine; altered copies of `rdcusrnp.c`, each of which must fail.
- **The front end and the NT side's WDM part,** `tests/host/rdcusrwt.c`, over a small kernel of the test's own and a fake core: the side chosen by the platform's answer, begun once, the image pinned; a port's arrival making its device, link and value, the device taken from the free list on the next arrival; the core bound with an empty match list; an open, settings, a read served by `RxData` and by its timeout, a write completed at `TxDone` and at its timeout with a pull in flight, a wait on a mask, a purge, a cleanup, a close; the cancel handover with a cancel landing before and after an ender's look; a port leaving with requests waiting, completed at `Gone`, and a close held until `Left`; with altered copies.
- **The WDM build,** `scripts/build-srfe.ps1`: `rdcuser.sys` for x86 and amd64, the x86 imports held to `scripts/imports/rdcuser.imports`, both Windows 98 lists, the 98 DDK's import libraries and `winwdm-surface.exports`; the amd64 imports to `rdcuser.amd64.imports`.
- **The readings,** jobs of the shared guest queue: on NT 4.0 and NT 3.51 under `WDMHOST.SYS`, and on Windows 95 OSR2 under `WINWDM.386` (after step 2), a terminal session through QEMU's FTDI adapter (`usb-serial`, record 0013, section 12) and through a PL2303 by `chipemu.py` over usbredir: the port opened by name, settings set, bytes echoed both ways with a checksum, DTR and RTS, a removal while open. The NT and Windows 95 readings move to a later release (roadmap questions 1343 and 1345). None read yet.

**Question 716.** (a) As above; (b) the readings alone; (c) the host tests alone. **Recommended: (a)**: the repository's rule (`AGENTS.md`: new logic comes with host tests). The NT 4.0, NT 3.51 and Windows 95 readings move to a later release (roadmap questions 1343 and 1345).

## 9. Step 1 as made

The front end and the NT side, with their host tests and the image's WDM build; not read yet in a guest (`docs/testing/serial-nt-side.md`).

- **`src/class/serial/rdcusrwd.c` and `rdcusrwd.h`,** the front end and its side table (section 2). Under VMM, in the amd64 image and when the platform is not sure, the log side: the VCOMM side is step 2 (section 10, made since).
- **`src/class/serial/rdcusrnt.c`,** the NT side's WDM part (sections 3 to 5), and **`rdcusrnp.c` and `rdcusrnp.h`,** its part with no system header (section 5.1). `rdcusrnt.c` holds 88 of the part's values and layouts equal to `ntddser.h`'s at compile time (`NT_SAME`), so a value written wrong fails the WDM build.
- **`src/class/serial/rdcusrml.c`,** the list of modules `rdcuser.sys` is built with (`RdcuSrModules[]`, `rdcusrmd.h`): the three bridges, as the engine's test list `tests/host/rdcusrtm.c` has them. The name is a proposal of question 178's form.
- **`scripts/build-srfe.ps1`,** the image's WDM build, of `scripts/build-msfe.ps1`'s form as `wt/clsnext21` has it, with `scripts/imports/rdcuser.imports` and `rdcuser.amd64.imports` and `scripts/imports/winwdm-surface.exports`, the same blob as `wt/clsnext21` and `wt/clsnext24` carry (`403ddac6375cbadc5d02b723935f27f007c2bd54`).
- **`scripts/test-srnt.ps1`,** a step of `scripts/build.ps1`, with `tests/host/rdcusrtn.c` and `tests/host/rdcusrwt.c` over `tests/host/srntk`, and its altered copies (section 7).

**Found while writing it:**

- **Two statuses of one value.** `RdcuSrSetState` answers the contract's statuses and the settings' `AC_IE_*` errors (`rdcusrif.h`), and `RDCUCL_E_GONE` and `AC_IE_DEFAULT` are both -5 (`rdcuclle.h` 118, `rdcusrac.h` 167). The side reads -5 as a refused setting unless the core's `Gone` has come (`NtStatusOf`). A fix in the core's upper edge (statuses apart) is a change of record 0013's, not made here.
- **`RemoveHeadList` is a statement** in the kits of NT 4.0 and 2000 (the Windows 2000 DDK's `wdm.h` 712-714: the head's `Flink`, then a block), so it is not used inside an expression; the test's kernel has it the same way, so a use as an expression fails the host test's build.
- **An orphaned pull's purge can come too early.** The engine marks its OUT busy only after `TxPull` has returned (`rdcusrpt.c` 417-436: the pull made with the lock released, the transfer started after it; the purge, 945-946, collects only an OUT in flight), and a purge (`UCK_PURGE_TX`) cancels only an OUT that is busy, so a write ended early while the core is between its `TxPull` and its submission has its pulled bytes sent all the same. The side cannot take back bytes it has handed over; the fix is the engine's (a purge counted across `TxPull`, the pull dropped and answered `TxDone` of 0 when one came between), a change of record 0013's engine, raised here and not made.
- **The settings read with no installation file yet.** The front end reads its three settings from the driver key as the storage front end reads its own (record 0029, question 634, decided under the maintainers' standing instruction), each value absent reading as its default; `docs/using/serial-ports.md` says so. The installation file that writes them comes with `rdcuser.sys`'s INF, a change of its own.
- **A pull orphaned and the next write.** The ledger's check that a `TxDone` is credited only to the write it was pulled from is not reachable on its own: the next write is not begun while a pull is in flight (section 5.2), so a `TxDone` never finds another write at the head. Both are kept; an altered copy of the check alone is not caught, and none is listed.

**Found by a guest reading:**

- **The COM name outlived the ended read.** The class guest rig's `ser-ftdi` reading on NT 4.0 (single) under `WDMHOST.SYS` (its rig not yet in this tree) unplugged the adapter with a read pending: the read ended with error 2, and then `QueryDosDevice` still found `COM3` naming `\Device\RdcuSerial0`, while after the close the `SERIALCOMM` value was gone; on the plug the port took `COM3` again, so the link had been deleted by then. The cause is the order: the core gives `Gone` from inside its `Detach` (`UcPortStop`, `rdcusrpt.c` 1215-1246, its `Gone` made by the run at 357-360), which the front end calls between `Leaving` and `Left` (`WdUnbind`, `rdcusrwd.c` 284-288), and the side took the names at `Left`, so a program woken by its ended read could look before them (inferred from the code's order; the reading, single, gives no times). The NT side now takes the names at `Leaving` (`NtLeaving`), and `Left`'s call finds none (section 5.4). WINUSB 1.4-pre has the same order (`src/nt/src/ntserial.c`, SHA-256 `1dc2f18c8d7aac0d7b367b93150201b9151067a9fad7e34208d4d56d536e639a`, `SerialDetach`, 745-790: the reads ended at 771-786, `Unpublish` at 788): not solved there. `tests/host/rdcusrwt.c` counts the side's links and values standing when the fake core gives `Gone`, which the code before the change fails, and the altered copy `names-at-left` (the names left to `Left`) is caught by it; not read yet in a guest.

## 10. Step 2: the VCOMM side as made (questions 727 to 734)

The VCOMM upper side of `rdcuser.sys` for Windows 95, 98 and ME, written after `usbcomv.c` by the correspondence map (`scripts/arrival-serial/serial-engine-map.json`), with record 0013's choices for it (questions 180 to 189) and section 6's for 95; built and host-tested, not read yet in a guest (`docs/testing/serial-vcomm-side.md`). Its questions, 727 to 734, are decided under the maintainers' standing instruction by their recommended options (section 8).

### 10.1 Its parts (question 727)

- **`src/class/serial/rdcusrvx.c`, the `int 20h` part:** the VMM and VCOMM services the side calls (`_HeapAllocate`, `_HeapFree`, `Get_System_Time`, `Schedule_Global_Event`, `Cancel_Global_Event`, `Set_Global_Time_Out`, `Cancel_Time_Out`, `_VCOMM_Register_Port_Driver`, `_VCOMM_Add_Port` and the two DCB mappings), the thunks the global event and the time-out enter, and the interrupt lock, from `usbcomv.c` 114-215, 271-272 and 568-585 in the probe's form (`tests/vcomm-probe/rdcuvpx.c`). Compiled against the Windows 98 DDK's `basedef.h`, `vmm.h` and `vcomm.h` without `/Gz`, as the probe's VxD half was. It holds 161 compile-time checks that the side's copies of `vcomm.h`'s layouts (`PortData`, `PortFunctions`, `_DCB`, `_COMSTAT`, `_COMMPROP`) and values (the `IE_` errors, the escape functions, the notification codes, the properties' bits, and the DCB bits, events, errors and holds the core's `AC_` names carry) equal the kit's, so a value written wrong fails the build.
- **`src/class/serial/rdcusrvh.h`:** the line between that part and the rest, in plain C types; every function that crosses it is `__cdecl` by name (`RDCUSR_VXCC`), since the rest of the image is compiled with `/Gz`.
- **`src/class/serial/rdcusrvp.c` and `rdcusrvp.h`, the part with no system header:** the names added to VCOMM, the 23 port functions, `PortOpen` and `DriverControl`, the queue of operations and the global event that hands it to the core, the core's callbacks, and the decision whether the side serves a device. Its copies of `vcomm.h`'s values carry `RDCUSR_VX_` names; it reaches VMM and VCOMM only through `rdcusrvh.h`, so the host test builds it with no kit. Compiled with `/Gz` as the rest of the image; the functions VCOMM calls are `__cdecl` by name.
- **`src/class/serial/rdcusrvw.c`, the WDM part:** the side table `RdcuSrVxSide` (`rdcusrwd.h`), the device object that keeps the image (question 183), and the side's wait (`KeDelayExecutionThread`, 10 ms).

All four are in the x86 image alone (`scripts/build-srfe.ps1`). Of the map's 63 rows that placed `usbcomv.c`'s functions in the upper side, 60 now name the function that carries each in `rdcusrvx.c` or `rdcusrvp.c`, and 3 are left out with their reason: `UvStrLen` (`DriverControl` reads no port name), `UvControl` and `UvCtlTrace` (no DDB and no VxD control procedure: the side is in the WDM image). `serial_arrival.py check` holds, for a front end or upper side row that names its function, that the function is defined in its file, as it does for the core's rows.

**Question 727.** (a) The four parts above; (b) the whole side in `rdcusrvx.c`, as the map first placed it; (c) the side's logic compiled with the VxD headers and without `/Gz`, reaching the core through `__cdecl` wrappers on the WDM side. **Recommended: (a)**: the logic is host-tested with no kit, as the NT side's part is (question 710); (b) builds only with the 98 DDK and tests nothing on the host; (c) wraps each core entry and callback a second time.

### 10.2 When the side serves (question 728)

`DriverEntry` chooses the side by the platform helper (record 0021): in the x86 image, the VCOMM side when it answers VMM and not NT (`WdSideFor`, `rdcusrwd.c`). The side's `Begin` makes `\Device\RdcuSerialVcomm` and never deletes it (question 183), and the side is pinned. At each start the front end reads `RdcUsbSerialVcomm` from the device's driver key beside its settings (a `REG_DWORD` or a `REG_BINARY` of four bytes, as section 2's settings), and `RdcuSrVxDecide` (`rdcusrvp.c`, pure) answers: under VMM, the side serves the device when the value is 1 and is off, with a log line, when it is absent or other; under NT the value is ignored, with a log line when one is there. A device the side does not serve gives its ports to the log side.

A second copy of the image that NTKERN runs all the same finds `\Device\RdcuSerialVcomm` taken, fails its `DriverEntry` and registers nothing (`VwBegin`; read in the host test's kernel, `rdcusrwt.c`, not on a system).

**Question 728.** (a) As above; (b) the value read at `DriverEntry`, from the registry path it is given; (c) no switch, the platform alone. **Recommended: (a)**: record 0013, section 7.1, has the value read at start, and the driver key is open there already; the path `DriverEntry` gets on 9x is NTKERN's relative form, whose opening by `ZwOpenKey` was not read; (c) drops the additional switch section 7.1 keeps.

### 10.3 Names (question 729)

The side registers with VCOMM once, at the first port of a device it serves (question 181): `_VCOMM_Register_Port_Driver` with `RdcuVpDriverControl`, which keeps the reference data of the `DC_Initialize` call with devnode 0 made from inside the registration and reads nothing else; a registration that answers 0 or brings no such call leaves the side's ports unadded, logged. Each arriving port is given a name: the lowest-numbered name the side has added that no port, session or open holds (question 184: a later device is served by the name already added), else the lowest number at or above `RdcUsbSerialMinPort` that the side has not added (`AcChoosePort`), up to 16 names (`usbcomv.c`'s `UV_NAMES`) and COM255. A name is added with `_VCOMM_Add_Port(reference data, PortOpen, name)` once, its text in the side's table for the image's life, and never removed.

The system's other ports (a board's COM3, a maker's driver's) and the number remembered by the port's identity are not looked at in this step: they are the front end's registry part on 98 (record 0013, section 7: `PortName`, `FriendlyName`, `SERIALCOMM` and the child devnode of question 182, from `usbcom.c` 266-446), not made. Until it is, a port can be given a number another port of the system has; `docs/using/serial-ports.md` says so.

**Question 729.** (a) As above; (b) the remembered number and the system's ports looked at now, in this step; (c) a new name for each arrival. **Recommended: (a)**: the registry part belongs to the front end and is a step of its own; (c) would add a name at each arrival, the second add question 184 avoids.

### 10.4 Operations in call order (question 730)

The port functions VCOMM may call at interrupt time record and schedule the global event; the event, `PortOpen` and `PortClose` alone call the core's entries (question 186). The side's queue holds `UCIF_VXD_OPS` (16) operations: a line, break or flow operation as `usbcomv.c` queued them, and a settings entry for each `PortSetCommState`, which the event hands over as `RdcuSrSetState` with the port's settings of that moment and the entry's mask. `PortSetCommState` checks the settings at once on a candidate copy (`AcApplyDcb`, then `AcCheckLine` against the port's limits), refuses with VCOMM's error (`AC_IE_*` are VCOMM's values, held equal in `rdcusrvx.c`) and changes the port's copy only when they pass. When the queue is full the newest settings mask and the newest line state are held back and handed over after the queue, settings first, and a break is dropped (`usbcomv.c` held back its line coding and control lines the same way, 394-457, and dropped a break the same way, 365-376). A line state asked while the one held back is being handed over is newer: it stays held back, and the event it scheduled hands it over (`CtlOwed` a count; altered copy `newer-ctl-cleared`). A port function changes the port's state (the lines, the break, the settings copy) and queues the operation that carries it in one hold of the lock, so a call at interrupt time between the two cannot queue a newer state ahead of the older one (`UvQueueOp`; altered copy `line-queued-apart`); `PortSetCommState` reads, checks and changes the port's copy in that same hold. A full queue of the core (`RDCUSR_E_FULL`) is tried again by a global time-out after 20 ms. A chip's data waits while anything is queued or held back (`UvTxPull`); the event that leaves nothing before it kicks `UCK_TX`, also when it handed over only what was held back, since a pull refused meanwhile asks for no other (altered copy `owed-no-kick`).

**Found while writing it.** In `usbcomv.c` a line coding or line state held back (`LineDirty`, `ControlDirty`) could be overtaken: once the queue had room, the next operation was queued at once and handed over before what was held back (`UvQueueOp` 365-376 and `UvEvent` 523-550), against the call order `serial.md` 7.2 asks. Here nothing is queued while something is held back: the operation joins what is held back, or, a break, is dropped (`UvQueueOp`; altered copy `owed-overtaken`). WINUSB 1.4-pre, read for the same (`src/vxd/ser9x.c`, SHA-256 `51ea22e5f385fc12067edaf3b6dae151675dd876f715766d69284ce3ad6f3b06`, `p_escape` and `apply_dcb`): it keeps no queue of operations; each change of the lines, break or settings sets the port's state (`mcr`, `brk`, `setseq`) and the newest state is sent. Not solved there in the sense of the rule: its form coalesces every change, so it is not the fix here.

**Question 730.** (a) As above; (b) the settings handed to the core from `PortSetCommState` itself; (c) `usbcomv.c`'s queue as it stands. **Recommended: (a)**: (b) calls the core at interrupt time, which question 186 rules out; (c) lets a held-back state be overtaken.

### 10.5 Open, close, the lock and a port that leaves (question 731)

- **Open:** `PortOpen(name, VM, *error)` refuses `IE_BADID` for a name the side did not add or an open by number, `IE_OPEN` while a session is open on the name or an open is under way, `IE_HARDWARE` while no port is behind the name or its admission is shut (question 185), `IE_MEMORY` with no memory; it makes the port's block with the side's own queues (16 KiB and 64 KiB, `usbcomv.c` 289-291), opens the core's session (`RdcuSrOpen`), waiting in steps of 10 ms up to two seconds while the last session's close still runs (`RDCUSR_E_BUSY`, then `IE_OPEN`), and gives the whole default settings, DTR and RTS on, with `RdcuSrSetState`.
- **Close:** `PortClose` stops the session's event and time-out, hands the side's queue to the core with `UCOP_F_CLOSING` and then the settings held back, and calls `RdcuSrClose(port, RDCUSR_RUN_NONE)`, which sends what the core held back, drops DTR and RTS and waits for the session's runs (record 0013, section 5.1). A close that finds admission shut marks the session closed under the side's lock, stops its event and time-out and returns success at once without calling the core. `Left` takes the port from behind the name, then closes such a session with `RdcuSrClose(port, RDCUSR_RUN_NONE)` and frees its port block outside the lock, clearing the slot's session. The session remains behind the name until that cleanup, so an open is refused. Its callbacks check `Closing` and make no VCOMM notification after the close returns (section 10.10, question 1251). A close before `Leaving` or after `Left` keeps its existing path; `Left` with no deferred close is unchanged.
- **The lock and the admission:** the side's lock is interrupts off (`RdcuVxIrqOff`): VMM runs on one processor and the port functions may run at interrupt time. No core entry is called with it held. Each core entry the side makes, but the close after `Left`, passes the name's admission (section 2): counted while the name's port is the session's and its admission open. `Leaving` shuts it and waits, in steps of 10 ms, until no entry is counted; `Left` takes the port from behind the name, which stays with VCOMM.
- **Gone:** the core's `Gone` marks the session gone, cancels its event and time-out, drops the lines in the modem status and raises `EV_RLSD`, `EV_DSR` and `EV_ERR` as the mask allows, and calls the read notification. It discards queued transmit data, sets `CE_TXFULL` and calls the write notification so a blocked write can return. `PortWrite` and `PortTransmitChar` then answer `IE_HARDWARE` and `PortRead` gives what is left, then answers `IE_HARDWARE` (question 185; section 10.9, question 1250).

The waits of `PortOpen` and `Leaving` are `KeDelayExecutionThread` of 10 ms. `PortClose` never waits for `Left` (section 10.10). The probe read IRQL 0 in `PortOpen` and in `PortClose` (record 0013, section 7.1, unknown 5); the open wait was not read on 98 or 95.

**Question 731.** (a) As above; (b) `PortOpen` refusing at once while the last close runs; (c) the close handed to the global event. **Recommended: (a)**: it is the NT side's open and close (question 713) in VCOMM's calls; (b) fails a program that closes and opens again at once; (c) returns from `PortClose` before the session has ended, while VCOMM may free what it gave.

The VCOMM side refuses receive flow limits above the current queue size, reports
57600 and 115200 when the bridge supports them, and answers `RESETDEV` with
success and `GETMAXCOM` with the zero-based id of the highest COM name
registered by this side. The system-wide maximum waits for task 9.5. The modem
status shadow can be detached with a null pointer. The mask supplied by the
caller is kept in `PortData.dwClientEventMask` for event delivery.

### 10.6 The callbacks (question 732)

The core's callbacks run at its deferred level and do what `usbcomv.c`'s did from `USBCOM.SYS`'s: received bytes put into VCOMM's queue with `AcRxPut`, what does not fit left with the core and `UCK_RX` kicked by the read that makes room; bytes pulled from VCOMM's transmit queue with `AcTxPull`, a chip's held while operations are not yet handed over and while the CTS hold (`UvCtsHold`, `usbcomv.c` 466-477) holds them; `EV_TXEMPTY` when no OUT is in flight and nothing waits; the modem status from `SERIAL_STATE`; the client's notifications called from there, each one's function, reference data and trigger set by VCOMM and taken by the side together with interrupts off, the client called with them on; the event mask, the event variable, the modem status shadow and the receive time's address are set and read the same way, and `EV_TXEMPTY` is decided in one hold. `usbcomv.c` called them from `USBCOM.SYS`'s DPC on 98 SE guests (record 0013, section 7.1, unknown 5); in this image, and on 95 under `WINWDM.386` (section 6, V2), not read.

**Question 732.** (a) As above; (b) the notifications handed to the global event. **Recommended: (a)**: it is what ran with `usbcom` on 98 SE, and (b) delays every notification by an event; the 95 point is V2's reading.

### 10.7 On 95 (question 733)

Nothing of the side knows which loader it is under: on 95 it is entered by the same check and switch, and the three points of section 6 (V1 to V3) stay to be read in a guest. The child devnode of class Ports (question 182) is the front end's registry part (section 10.3), made on no system in this step.

**Question 733.** (a) The same side on 95, its points read in a guest (job S4); (b) a 95 branch in the side for V1 to V3 now. **Recommended: (a)**: question 715 has one side, and V1 to V3 are not known until read.

### 10.8 How it is checked (question 734)

- `tests/host/rdcusrvt.c`, the part with no system header over a VMM, VCOMM and serial core of the test's own (events and time-outs run when the test runs them, the interrupt lock a count, each core entry checking that the lock is not held and that the port is not leaving): the decision, the registration and its reference data, names given, served again and new, opens and their refusals, the open's wait, settings checked and handed over in call order, a full queue and a full core, a line state asked while the one held back is handed over, a line change asked where another one's call turns interrupts back on, a pull refused during that hand-over and the kick after it, data both ways, the read notification replaced or turned off where a receive turns interrupts back on, CTS, `Gone`, a close held until `Left`, the close's flush.
- `tests/host/rdcusrwt.c`: the front end's choice of the VCOMM side under VMM, the device that keeps the image, the switch absent, 0 and other (no registration), and 1 (registered once, two names, a VCOMM open and close reaching the core, the names kept across a removal).
- Altered copies of `rdcusrvp.c`, `rdcusrvw.c` and the front end's switch, in `scripts/test-srnt.ps1`.
- `scripts/build-srfe.ps1` compiles `rdcusrvx.c` with its checks and links the four parts into the x86 image; the import checks as before.
- The readings, jobs of the shared guest queue: on Windows 95 OSR2 under `WINWDM.386` (job S4) and on Windows 98 SE, whose path the side changes (the probe's ports become the core's). The Windows 98 SE reading gates release 1. The Windows 95 reading moves to a later release (roadmap questions 1343 and 1345). None read yet.

**Question 734.** (a) As above; (b) the readings alone; (c) the host tests alone. **Recommended: (a)**: new logic comes with host tests (`AGENTS.md`). The Windows 98 SE reading gates release 1. The Windows 95 readings move to a later release (roadmap questions 1343 and 1345).

### 10.9 A read waiting at the removal (question 1250)

**What was read.** The class guest rig's serial session on Windows 98 SE with UHCI (an emulator reading, single; the rig's session program `tests/guests/winwdm/rdcusrss.c`, `CmdGone`) opens the FTDI adapter's port, sets every time-out field to 0, so that a read waits for its bytes, and reads one byte; the adapter is then taken away. The read never ended: no `SR GONE-READ` line came in 90 seconds, after which the rig gave the adapter back. Every other check of the session passed. The side as section 10.5 had it gave a waiting read nothing to end on: `Gone` raised the events alone, the read notification was called only when the queue reached its trigger (`UvNotifyRx`), which no byte would reach now, and `PortRead` answered success with nothing read, on which VCOMM keeps a read waiting. usb-wdm-free's `usbcomv.c` behaves the same (`UvGone` and `PortRead`, release 0.1.12); what was read with it (record 0013, section 7.1, unknown 6: "reads return nothing") was a read with time-outs, which ends on its own.

**The change.** At `Gone` the side calls the read notification, when VCOMM has set one and not turned it off, whatever the queue holds against its trigger; from then on `PortRead` gives the bytes still in the queue as before and, once the queue is empty, answers `IE_HARDWARE` with nothing read, ahead of the comm-error return, so that a read VCOMM holds waiting ends with an error. A program reads what came before the removal first. The NT side already ends a waiting read at `Gone` with `STATUS_NO_SUCH_DEVICE` (section 5.4); the VCOMM side now does the same in VCOMM's terms. The events raised, the write refusals and the close stay as section 10.5 has them.

**How it is checked.** `tests/host/rdcusrvt.c` (`TestGoneAndLeaving`): a read callback with trigger 3 and two bytes received give no notification; the core's `Gone` calls it once; two reads then give the two bytes and a third fails with `IE_HARDWARE` and nothing read; and (`TestLeftWhileOpen`) a read callback with trigger 1, the queue empty and a comm error standing: the core's `Gone` calls it once with interrupts on, and a read made from inside it fails with `IE_HARDWARE` and nothing read. Altered copies in `scripts/test-srnt.ps1`: `gone-read-not-woken` (no notification at `Gone`), `gone-note-when-not-empty` (the notification only with bytes in the queue), `gone-read-succeeds` (no failure once empty), `gone-after-comm-error` (the comm error's success ahead of the failure) and `gone-read-drops-left` (a failure while bytes are left), each caught. The readings, emulator readings, each single: the same session on Windows 98 SE and on ME, each with UHCI, with the image built with the change: the read waiting at the removal ended some four seconds after it began, the removal coming about three seconds in (`SR GONE-READ ok=1 error=0 got=0 ms=4249` on 98 SE, `ms=4642` on ME), and every other check of the session passed, the name refused with error 31, the close, the port opened again and the session's end among them. On Windows 95 OSR2 with UHCI under `WINWDM.386` (single emulator reading), `SR GONE-READ ok=1 error=0 got=0 ms=2911` was followed by `SR GONE-LINK COM3 present`, but no `SR GONE-CLOSE`: the port 0xE9 log ended at the adapter devnode's `REMOVE_DEVICE 00000000`, with nothing after the adapter was given back, and the taskbar's clock stood still for half an hour. The program calls `CloseHandle` after the link's line; a hang in the close is suspected, but its cause and its relation to this change are not established (the earlier 95 sessions wrote no line of their gone step). The later checks of that session gave no result. VCOMM ends the waiting read on the notification but gives the Win32 caller success with nothing read, not the port's `IE_HARDWARE`: the read ends, as on NT, but on VCOMM a program sees the removal as a read that returned nothing and as the refusals that follow. In these readings the rig's `gone-read` check asked for `ok=0` and an error, so it failed; every other check of the session passed on 98 SE and ME. A check on the VCOMM systems that takes a read ended with nothing read, with an error or without one, is a change proposed to the rig, not a result read here; on NT the check keeps asking for the error.

**Question 1250.** (a) As above: the read notification at `Gone` and `PortRead` failing once the side is gone and its queue empty; (b) `PortRead` failing at once at `Gone`, bytes left in the queue dropped; (c) no change, a program to set read time-outs; (d) a comm error (`dwCommError`) set at `Gone` for VCOMM to end the read on. **Recommended: (a)**: it ends the waiting read with an error as the NT side does and loses no byte that came before the removal; (b) drops bytes a program could still read; (c) leaves a program that reads without time-outs, as a terminal does, waiting until it is killed; (d) has no comm-error bit that means a removal, and a program that does not abort on errors would still wait.

### 10.10 A close while the port leaves (question 1251)

**What was read.** A single emulator reading on Windows 95 OSR2 with UHCI under `WINWDM.386`, using a diagnostic image: the USB serial adapter was pulled with COM3 open in a Win32 program. The port 0xE9 order was `SURPRISE_REMOVAL`, `rdcusrwd.c`'s `WdUnbind`, `RdcuSrVpLeaving` (slot found, calls 0, admission shut), `RdcuClWhStop(host)` starting, the core's `Gone`, then `UvGone`'s read notification. VCOMM ended the waiting read; the program called `CloseHandle`, and `PortClose` ran in its thread before the host stop returned. It found admission shut and slept in steps of 10 ms waiting for `RdcuSrVpLeft`. Under this loader, `KeDelayExecutionThread` outside a WINWDM thread busy-waits, passing the scheduler only when not already in a pass. The program's ring-0 wait starved the PnP work that would reach `Left`, and the guest froze. The same session closed on 98 SE and ME (section 10.9).

**The change.** Section 10.5's close no longer waits for `Left`. It sets `Closing` under the side's lock, cancels its event and time-out, then, if admission is shut, records a deferred close on the slot under that lock and returns success without a core entry. It touches no port block after handing that ownership over. `Left` removes the core from behind the name under the lock and takes the deferred session; outside the lock it calls `RdcuSrClose(p->Core, RDCUSR_RUN_NONE)` and `UvFree`, then clears the slot's session under the lock. Keeping the session until cleanup refuses an open with `IE_OPEN`; a name with no session and shut admission answers `IE_HARDWARE`. `UvGone`, the notification helpers and all core callbacks check `Closing`, so neither VCOMM functions nor its client memory are used once the close returns. A close before `Leaving` or after `Left`, and a `Left` without a deferred close, keep their paths. `Leaving` itself runs on the PnP thread and waits only for admitted core entries to return; no program-thread path waits for `Leaving`, and that wait is unchanged.

**How it is checked.** `tests/host/rdcusrvt.c` closes after `Leaving` and `Gone` but before `Left`: success at once, no sleep-hook call and no core close. It invokes the saved core callbacks after close and checks that no notification follows; an open is still refused. `Left` then closes the core exactly once and frees the block and its queues, with allocations equal to frees at the end. A second case closes before `Gone`, with event and time-out pending, and checks their cancellation and the callbacks after close. The existing close before `Leaving` and after `Left` cases remain. Altered copies in `scripts/test-srnt.ps1` restore the close's wait, omit `Left`'s core close or omit its free. The host run counts belong in `docs/testing/serial-vcomm-side.md`; no guest reading of the corrected image is claimed.

**Question 1251.** (a) A close while admission is shut returns success at once, marks the session closed to VCOMM and leaves its core close and port-block free to `Left`; (b) `PortClose` waiting with a yield that runs WINWDM's work; (c) a fix in rdc-winwdm's busy-wait alone. **Recommended: (a)**: no wait in VCOMM's caller on any system; (b) and (c) depend on the loader.

## 8. Questions

The roadmap questions below use the numbers from `docs/roadmap.md` and were decided under the maintainers' standing instruction (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, not a pick of the maintainers.

- **707. The front end** (section 2): (a).
- **708. Where the NT side runs** (section 3): (a).
- **709. The NT side's devices** (section 4): (a).
- **710. The NT side's two files** (section 5.1): (a).
- **711. The buffers and the core's edge on NT** (section 5.2): (a).
- **712. Timeouts** (section 5.3): (a).
- **713. Requests, locks and the core's entries** (section 5.4): (a).
- **714. The request set** (section 5.5): (a).
- **715. The VCOMM side on Windows 95** (section 6): (a).
- **716. How it is checked** (section 7): (a).
- **727. The VCOMM side's parts** (section 10.1): (a).
- **728. When the VCOMM side serves** (section 10.2): (a).
- **729. The names added to VCOMM** (section 10.3): (a).
- **730. Operations in call order on VCOMM** (section 10.4): (a).
- **731. Open, close, the lock and a port that leaves on VCOMM** (section 10.5): (a).
- **732. The core's callbacks on VCOMM** (section 10.6): (a).
- **733. The VCOMM side on 95** (section 10.7): (a).
- **734. How the VCOMM side is checked** (section 10.8): (a).
- **1250. A read waiting at the removal on VCOMM** (section 10.9): (a).
- **1251. A close while the port leaves on VCOMM** (section 10.10): (a).
- **12.1. Who creates the kept-number table?** (section 12): (a), decided by the maintainers.
  AGENTS.md requires the installation file to write values the driver reads.
  (a) Treat the table as driver-owned assignment state written by the driver, as built.
  (b) Have the installation file pre-create the key and have the driver write values only inside it.
  **Recommended (a).** The driver learns the identities and chooses their COM
  numbers at run time, and knows the service path for both hosted and native loads.

## 11. A port driver VxD for VCOMM: ports of the system's own kind (questions 1462 to 1465)

**Status of step 2a.** The VCOMM front end creates Ports PDOs at arrival,
reports them through BusRelations and handles their PnP and power
requests. It reserves each COM number when enumeration makes the child
hardware key available. The number lock covers the read, choice and
publication. The INF supplies DevLoader, PortDriver, PortSubClass,
ConfigDialog, EnumPropPages, Contention and DCB. The image writes
PortName and FriendlyName and publishes the child's SERIALCOMM value.
On removal it closes child admission and drops the mapping before the
parent detaches. An already-open session can close during that interval
without waiting.

**The SERIALCOMM key on Windows 95.** A clean Windows 95 has no
`HKLM\HARDWARE\DEVICEMAP\SERIALCOMM` (nor, possibly, `DEVICEMAP`), and
the host's `RtlWriteRegistryValue` makes no missing parent: the write
answers `STATUS_OBJECT_NAME_NOT_FOUND` or `STATUS_OBJECT_PATH_NOT_FOUND`
and the child stayed unnamed, so VCOMM never loaded the stub. Publication
(naming and rename) therefore writes first; on those two statuses only it
makes each of `Hardware`, `Hardware\DeviceMap` and
`Hardware\DeviceMap\SerialComm`, parent first, with `ZwCreateKey`
(`KEY_SET_VALUE`, not volatile, the handle closed at once), takes
`STATUS_OBJECT_NAME_COLLISION` as the key being there, and writes again.
The keys are persistent because the host keeps a volatile key in a private
store that the driver's own number scan (a read of the native registry)
cannot see; the
values this driver leaves are the stale ones the image already deletes
when it loads. Any other status, and a failed create, fail the
publication as before: the number is released and the child stays unnamed
(a session identity's names are deleted too), and a rename keeps the old
FriendlyName. `ZwCreateKey` is in the Windows 98 first
edition and Second Edition lists and in the host's surface. Tested by
`tests/host/rdcusrwt.c` (the levels missing singly and together, the
collision, a refused create, the rename) with five altered copies in
`scripts/test-srnt.ps1`; the Windows 95 readings are in
`docs/testing/serial-vcomm-side.md`, "Guest readings on Windows 95". Without
the fallback the child there is named and every open fails with error 2. One
case is left: where another driver had made `DEVICEMAP` as a volatile key,
the create is refused and the child stays unnamed.

The serial string is fetched over the lower edge using the index from
RdcuSrPortInfo. Native NT and VCOMM retry an unreadable serial string
once before logging and using the serial-less identity. The two-digit
suffix uses the channel index for a MosChip multi-channel interface
and the communication interface number for single-channel adapters and
other bridges. The interface number distinguishes functions that the
USB bus splits into separate FDOs, each with a port at local index zero.
The core's port identity has no location field. Section 11.10 gives the
identity of a serial-less adapter. When none of its sources can be read,
the parent gets a session identity
in a separate namespace. Its hexadecimal fields encode the absolute
system clock in 100 ns units, the counter tied to time since boot, and
the parent PDO address mixed with the low 32 bits of the system clock.
A driver reload waits for a new counter interval. Before publishing a
new child, the driver checks both live PDOs and persisted Enum instance
keys, using a collision suffix when needed. Native NT can use the Ports
class installer's PortName from the current session child's device key.
ComDB is a bitmap with no owner field. The fresh devnode and its PortName
identify the installer's claim. A matching claim in another live child's
device key or in SERIALCOMM disqualifies the assignment, as does a DOS
link collision. From the configured minimum, the shared chooser skips all
numbers claimed in SERIALCOMM or in live NT children's PortName or FriendlyName
values. For live peer keys and values, only object name or path not found
counts as absence. A different open or query failure, including a value
larger than the query buffer, fails START with that status before creating
a link, publishing to SERIALCOMM or rewriting the child's key. The host
test injects peer open and query failures and an oversized FriendlyName.
A number rejected by a DOS link collision stays taken for that search,
even if the link disappears. When START replaces an installer assignment, it
writes PortName and FriendlyName in the child's device key to match the DOS
link and SERIALCOMM. If writing FriendlyName fails, START tries to restore
PortName and withdraws the link and SERIALCOMM value. If restoration also
fails, START returns that error and a retry must write both names before it
commits. The installer retains control of its ComDB reservation. VCOMM writes PortName for the active devnode and removes it
when withdrawing the child. The VCOMM allocator ignores old Enum claims
in that namespace and still checks live reservations and SERIALCOMM.
Stable identities that coincide while both PDOs exist still receive the
eight-digit collision suffix.

**What was wrong in section 10.** Section 10 adds each port to VCOMM from the image itself (`_VCOMM_Add_Port` with the reference data of the one `DC_Initialize` call made for devnode 0, record 0013, section 7.1, unknown 1). The reading behind it found that VCOMM calls nothing of the image for a child devnode of class Ports that has no `PortDriver`. The result is what `docs/using/serial-ports.md` admits: the number is not coordinated with the system's other COM ports (a port can be given a number the computer already has), is not kept for an adapter, the port has no `PortName`, `FriendlyName` or `SERIALCOMM` entry, and programs that enumerate ports through Device Manager, `serialui.dll`'s pages or the registry do not see it. Record 0013, section 7 (from `usbcom.c` 266-446) called for those entries and section 10.3 left them out. Nothing of the child devnode was ever made in the image (record 0013, section 7.1, "not made").

**The maintainers' answer** (question 1462): a separate stub VxD, `rdcusrpd.vxd`. It revises the answer to question 176 ("One binary (README rule)") for VCOMM alone: "there is no VCOMM port driver of its own beside it" no longer holds, and record 0013's lines that say so, and roadmap task 9.4's condition ("revisit record 0013, question 176"), are read with this answer. All serial logic stays in `rdcuser.sys`; the stub holds no port function, queue or state. The older readings stand as they were written.

**What the reference does** (USBWIN 1.3's `ser9x.c`, `usbwcom.asm` and `USBWINP.INF`, read only, GPL-2.0-only; facts taken, nothing copied; usb-wdm-free's `usbcomv.c` and `USBCOMP.INF` are the maintainer's own and read the same way): each device has a devnode of class Ports with `DevLoader *vcomm` and `PortDriver` a small dynamic VxD. The driver writes `PortName` and `FriendlyName` into the devnode's hardware key. VCOMM loads the VxD when a program opens the port; the 98 DDK's `VCOMM.H` (733-762) says VCOMM is the port driver's devloader, that it calls the driver's initialisation once for each open of each port, that the driver must add the port before returning, and that VCOMM unloads the driver when all its ports are closed. `usbcomv.c` 1390-1393 read the consequence on 98 SE: an add-once version failed every later open with error 2.

### 11.1 The parts

- **`rdcusrpd.vxd`** (name accepted by the maintainers, the names-to-avoid check made: no collision): a dynamic VxD with no device id (no services; no entry in the VxD id registry), no engine, queue, port function or state. Its form: C with a naked control procedure, as `usbcomv.c` is, compiled with the 98 DDK's VxD tools as `rdcusrvx.c` is, so no new assembly and no assembly design record; it answers `W32_DEVICEIOCONTROL` load tests as `usbcomv.c` does. At `Sys_Dynamic_Device_Init` it reads the image's entry (11.2) and calls `_VCOMM_Register_Port_Driver` with it; it answers failure (carry set) when the entry is absent or validation fails, so a load not made for a port of the image (for example `CreateFile("\\.\RDCUSRPD.VXD")` with the image absent) fails cleanly. `Sys_Dynamic_Device_Exit` is refused, as `usbcomv.c` 1419-1432 does, because VCOMM keeps pointers across the call and a reload at another address faulted VCOMM on 98 SE; whether accepting it is safe, since nothing VCOMM keeps points into the stub (the names and the code are the image's), is read in a guest (V7) and the refusal stands until then.
- **The image** (`rdcuser.sys`) keeps everything else, in one place: the core, `DriverControl`, `PortOpen` and the port functions (`rdcusrvp.c`, `rdcusrvx.c`). The registration with devnode 0's reference data and its once-only add (section 10.3) go. `DriverControl` ignores a call for devnode 0 (a load not by VCOMM registers outside its load and gets no per-devnode call; `usbcomv.c` 1373-1379; the image keeps nothing from it), takes the name from either argument order (`usbcomv.c` 1359-1366), and for each `DC_Initialize` that passes the devnode and number checks in 11.4 calls `_VCOMM_Add_Port(reference data, PortOpen, name)`, with no interrupt-off lock held. The name is the image's own stable copy, one buffer for each name for the image's life, never VCOMM's argument (VCOMM keeps the pointer). A `PortName` that differs from the side's choice (a user edited it) is adopted for that port. N opens of a port are N adds with the same pointer (question 184 is amended to this: a name is added at each initialisation VCOMM makes; it is no longer "added once for the life of the system").
- **The Ports-class child devnode, a PDO of the front end** (11.4).

### 11.2 How the VxD reaches the image (questions 1463 and 1469)

The 9x NTKERN loader keeps no PE header for this image in memory, so no
section flags or image size are available. At Begin, after taking the named
device and before creating any serial child, the image publishes to
`HKEY_LOCAL_MACHINE\Software\Retro Driver Consortium\RdcUsbSerial` using
VMM's registry services. It clears the existing callback and tag first,
writes BootTag (DWORD), then writes DriverControl (BINARY). A failed
publication clears any partially written values and fails Begin. The
unload routine clears both values. The VCOMM side stays pinned while
VCOMM can retain its pointers.

At Sys_Dynamic_Device_Init the stub opens the same key. The version 3
binary layout remains 56 bytes. It carries magic, version, size,
DriverControl, IdentityAddress, BootTag and the first 32 bytes of
DriverControl. Both sides run the same validator. It checks magic,
version and exact size, then checks both address spans for wrap and
requires ring-0 addresses before any page query or read.

Freshness rests on order and validation. VCOMM loads the stub for a
child only after Begin has published and the image has created the
child. Missing pages in the probe or identity span reject an absent
image. An address reused by another image is rejected when the
identity magic, relocated callback address or 32 live code bytes differ.
A stale tag is rejected even when both registry values agree, because
the registry tag must also match the loaded identity's copy. The
12-byte identity holds the magic, relocated callback address and
the 32-bit tag formed by XORing the two halves of the system time at Begin.
The tag can collide and does not independently identify a boot. Ring-3
forgery is out of scope. The build checks both the callback and identity
symbols for resident placement.

On Windows 98 SE, ordinary creation under HKEY_DYN_DATA was denied
(status 5). Dynamic creation returned a key, but ring 0 and ring 3
could not read either value (status 1011). V4 now reads BootTag and
DriverControl from the HKLM key in ring 3 and observes publication
before stub registration. V6 follows from child creation order.

Recorded alternative (a): the image's named device `\Device\RdcuSerialVcomm` answers one `DeviceIoControl` with the callback entry, opened by the stub through NTKERN's file services as `usbcomv.c` reached `USBCOM.SYS`. It would need the control device to answer requests (today `WdOther` refuses everything and the side's `Request` is NULL, so `VwKeep` would need a handler: create, cleanup and close succeed, one buffered IOCTL, everything else refused) and, on 95, `_NtKernCreateFile`, `_NtKernDeviceIoControl` and `_NtKernClose` under NTKERN's id from `WINWDM.386`, which risks components that look for NTKERN. Not taken. (The earlier fallback in which the image loads the stub itself does not work: VCOMM's later load of an already-loaded module does not run the init, and a registration outside a VCOMM load gets only the devnode-0 call.)

**Question 1463.** (d) as above; (a) the named device; (b) the image loads the stub. **Recommended: (d)**: one loader-independent path with nothing asked of another repository.

The serial stub's ordinal 1 DDB in LE object 2 is stamped `0400h` in
`DDB_SDK_Version`, and the linker copies that word into the LE header's
version (offset `C2h`). Windows 95's VxD loader refuses an LE header
outside `0300h` to `0400h` with no message; the Windows 98 DDK's own
`DDK_VERSION`, `040Ah`, is outside it. For `0400h` it also refuses, again
with no message, a DDB whose `DDB_Prev` (offset `3Ch`) is not `Prev`
(read in the code of 95's `VXDLDR.VXD`). `VMM.INC`'s form of the block
sets that value; the C declarations of `VMM.H` leave it zero, so the stub
sets it itself. The DDK's plain C declaration also leaves the version
zero, and Windows 98 SE's loader rejected that image.
rdc-usb-windows records read the same refusal of `040Ah` on Windows 95
OSR2, and `0400h` accepted there and on 98 SE and ME (its design record
0029, section 8.7, and `docs/testing/rdcupfw-win95.md`). `VMM.H` calls
the field reserved to VMM; nothing in the stub or the image reads it, and
the device version in the DDB stays the kit's. The stub retains its
other descriptor fields, including an empty service table. The build
checks the DDB's word and the LE header's against that range and against
the value in the source, and `DDB_Prev`, `DDB_Size` and the three
reserved words. The host fixture accepts `0400h` with `Prev` and rejects
zero, `030Ah`, `0401h` and `040Ah` in either place and a zero in any of
those five fields.

### 11.3 The loaders

98 first edition, 98 SE and ME: NTKERN loads the image, VCOMM loads the stub. 95 under `WINWDM.386`: the same, VCOMM being the same component; what `WINWDM.386` must do is the children it already makes for a hosted driver's `BusRelations` (rdc-winwdm record 0004, "Children"): a child whose INF names `DevLoader *vcomm`, started with no function driver. Whether it starts one is not read (V8). If it does not, the request goes to rdc-winwdm's roadmap with that one item and an owner, and 95 stays without ports from this side until it lands; there is no second registration path in the image for 95 (the image does not know its loader). 98 first edition is read in release 2 with the rest of its readings (9.2-R).

### 11.4 The child devnode, names and numbers (question 1464)

**The child PDO** (front end, `rdcusrwd.c`; model: `tests/vcomm-probe/rdcuvpw.c`, which made one for the probe). One PDO per port the side serves. `BusRelations` on the parent's FDO answers the list; each PDO is made at the port's arrival and reported with `IoInvalidateDeviceRelations`.
- Ids: device id `RDCUSER\PORT` (accepted), hardware id the same, compatible none. The instance id is made unique by the image itself, with `UniqueID` TRUE, so that it depends on neither loader qualifying a shared id (read only for `WINWDM.386`, rdc-winwdm record 0004, and not for NTKERN on 98 and ME): a hash of the port's serial number (`iSerialNumber`, from the core's port identity, `RdcuSrPortInfo`) when it can be read, else of the one source section 11.10 gives. The readable single-channel serial form retains the old serial-byte hash and communication-interface digits, so its saved COM number is kept across upgrade. The location form and the MosChip multi-channel serial form include the vendor and product ids. A MosChip multi-channel interface uses two hex digits for the channel index. A serial identity follows the adapter to another port. Without a source the child uses the session identity described above. The collision suffix keeps matching concurrent PDOs distinct. Host test: two identical serial-less adapters at once (two children, two numbers), the same adapter again on the same port (the same child) and on another port with and without a serial number. Guest legs on 98 SE and ME: two identical adapters at once, then a replug on the same port and on another port. The user-document draft says the same. `QUERY_CAPABILITIES`: Removable, SurpriseRemovalOK, no wake. `QUERY_DEVICE_TEXT`: the port's `FriendlyName`.
- Dispatch: the PDO completes its own PnP and power IRPs (never passes them down); `START`, `QUERY_REMOVE`, `REMOVE` and `SURPRISE_REMOVAL` are handled; the PDO returns STATUS_NOT_SUPPORTED for WAIT_WAKE and completes the other power requests with success. REMOVE keeps a present PDO and closes its admission. START reopens admission when the slot has no deferred close. A deferred close stays with the parent detach. QUERY_STOP refuses an open or opening session and blocks new opens until CANCEL_STOP or START. STOP keeps opens blocked until START. On native NT, parent QUERY_STOP returns STATUS_DEVICE_BUSY while any child is started and named, since a parent restart alone does not restart the children. A reported PDO retired by parent STOP can be reclaimed on parent START before its final REMOVE, with its instance and hardware key intact. REMOVE deletes a PDO that still has no current parent. On 98 and ME,
CONFIGMG can send child REMOVE before parent REMOVE without sending
SURPRISE_REMOVAL. A child removed while still reported stays available
for START, which clears its removal flag. The final parent removal
deletes any of its children that already received REMOVE. Every PDO
on the child list reserves its instance id. An overlapping replug
receives a distinct instance and hardware key until the old PDO is
deleted. The host checks both overlapping replug and reuse after PDO
deletion, with and without a serial number. A request that is not one of these completes with `STATUS_NOT_SUPPORTED` or the status it carried.
- Order: arrival, `IoInvalidateDeviceRelations`, the child enumerated, `PortName` and `FriendlyName` written into its hardware key at the child's enumeration before its start (the order the probe read), VCOMM starts it as devloader. Removal: the children go first, then the parent's `Leaving`.
- **Removal with a port open.** An orderly removal (Device Manager, eject) may be vetoed by VCOMM at the child's query-remove while the port is open, which vetoes the parent's. On a surprise removal the child is removed before the parent's `Leaving` and VCOMM may call `PortClose` from CONFIGMG's thread while the admission is still open, so the close must be safe in either order: the deferred close of section 10.10 is extended to "the child removed first", and the PDO's removal does not wait for the session. Host tests: child removed before `Leaving` with a session open; `PortClose` before `Leaving`; the removal vetoed while open.

**The number.** Chosen when the child is first made, under one side-wide lock held at passive level across the read, the choice and the write (two devices arriving together do not take one number):
1. an adapter whose child's hardware key already holds a `PortName` keeps it, if the number is not now taken by a port that is not its own;
2. otherwise the lowest number at or above `RdcUsbSerialMinPort` that is not in use. In use means: the value of `COMn` form in any `SERIALCOMM` value, and the `PortName` of every devnode under `Enum`, whatever its class (modems carry `PortName` too), parsed as `COM` followed by digits only (the Ports class holds `LPT` names as well; they are not numbers here); and the names this side holds. Written to `PortName` at once.
The scan counts the matching `Enum\RDCUSER\PORT\<instance>` key and
the matching `SERIALCOMM` value as the child's own claims. The kept number
comes from that child's hardware key. Naming and rename both require a NUL
within the recorded PortName data. The host test supplies an unterminated
COM2 with a minimum of 3 and checks that naming selects COM3.
Siblings have separate keys,
`SERIALCOMM` values, reservations and open sessions. The slot is reserved while the PDO
writes the chosen name. CONFIGMG's Get_Device_ID identifies the child
from the devnode on each callback. The first DC_Initialize must also
match the slot's reserved name. The callback returns without Add_Port
and logs the refusal if it cannot identify the child or the first name
does not match. VCOMM reports that as error 2. A later callback for the
bound devnode may adopt an unclaimed edited name once its session is
closed. The side verifies PortName in the hardware key and checks the same
claims used when choosing the number. If the edit is free, it updates
FriendlyName and SERIALCOMM, and then moves the in-memory reservation
before Add_Port.

On Windows 98 first edition with hosted-free NTKERN, CONFIGMG starts
the Ports child through VCOMM's INITIALIZE without a child START IRP.
INITIALIZE serves as the start signal for a newly reserved port. A pending
QUERY_STOP or QUERY_REMOVE blocks INITIALIZE before START. A stopped port
also refuses INITIALIZE until START.
The host checks INITIALIZE before START, during QUERY_REMOVE, after
CANCEL_REMOVE and CANCEL_STOP, and after START as on Windows 98 SE and ME.

On native NT, all PDOs for a parent START are prepared before the
driver reports any of them, including reclaimed PDOs. A failed allocation
fails that START and withdraws the prepared set. A child START creates the
link and writes its number to the hardware key before opening admission.
A failed write withdraws the link. Only a name collision permits trying
another number. Other link errors fail START with the saved number intact.
CREATE retries in the NT port side are
admitted only for the generation in which the CREATE began, even when
the same child FDO has already restarted.

When a Ports PDO cannot be created on VCOMM, the image logs the
failure and leaves the channel unpublished.

The side's own `SERIALCOMM` values are named so that they identify this side's port (the value name carries the child's instance), are excluded when the kept number is tested, and the stale ones are cleared by value name at `Begin`. Whether VCOMM writes a `SERIALCOMM` value itself for a port loaded through `PortDriver`, before the side writes its own, is read in a guest (L5; the side writes none if VCOMM does). A number stays reserved for an adapter that is not present, as Windows does; the user document says so.
The pure chooser (`AcChoosePort`) gains the list of numbers in use; the registry reads are the front end's and are tested over the test kernel's fake registry: the kept number, a number taken by another, a modem's `PortName`, an `LPT` name, a stale own value, two arrivals together.

**The child's keys.** `DevLoader *vcomm`, `PortDriver rdcusrpd.vxd`, `PortSubClass 01`, `ConfigDialog serialui.dll`, `EnumPropPages serialui.dll,EnumPropPages`, as USBWIN's INF has them, plus the two keys question 182 decided and `usbcom` used and USBWIN omits, `Contention *vcd` (kept: it tells VCOMM the port has no I/O resources that VCD should arbitrate; read in a guest, V9: whether VCOMM refuses a port without it) and the default DCB value `usbcom`'s INF writes for `serialui.dll`'s page (kept, so that the page shows the port's settings).

**Question 1464.** (a) As above; (b) the number chosen by the side alone as now. **Recommended: (a)**: (b) is the shortcoming this section removes.

### 11.5 The switch, Win16 and the DOS box (question 1465)

- **`RdcUsbSerialVcomm`** stays as the additional switch of question 728: the platform check still gates the side, and the value 1 (written by `rdcuser9.inf`) turns it on; with it off no child devnode is made, so VCOMM never loads the stub.
- **Win16 `COMM.DRV`** opens by name through VCOMM as Win32 does, so a port added this way should be reached; not read. The range of port numbers `COMM.DRV` accepts (believed 1 to 9 by its id scheme) is read in a guest and documented; a guest leg opens COM10 or above from a 16-bit program. Numbers kept for adapters grow over time, so the answer matters.
- **A program in a DOS box:**
  1. **INT 14h is served** (the maintainers' scope: "proper over deferring", and the system routes INT 14h only to the BIOS, which drives UART registers VCD traps, so a port with no I/O range is never reached otherwise). The image hooks V86 INT 14h in the VM (`Hook_V86_Int_Chain`, from its int 20h part), serves the COM numbers the BIOS data area does not claim, and calls VCOMM's ring-0 client services (`_VCOMM_OpenComm`, `_VCOMM_ReadComm`, `_VCOMM_WriteComm`, `_VCOMM_SetCommState`, `_VCOMM_GetModemStatus`, `_VCOMM_EscapeCommFunction`, `_VCOMM_CloseComm`), with BIOS functions 00h to 03h and the FOSSIL functions of record 0013, section 8. The register decode and the function table are one pure dispatcher in the serial core, shared with rdc-usb-dos's INT 14h handler (record 0013, section 8): it is written once, in `src/class/serial`, taking a small set of port operations from its host; rdc-usb-dos's side is asked by request text through main, not forked. Blocking functions (02h waiting for a byte) wait in the VM through VMM's blocking services, not by spinning at ring 0. Tests: the dispatcher as section 8 lists them; a guest leg with a BIOS-only and a FOSSIL program in a 98 SE DOS box. Design of the hook (VM-blocking, per-VM state, the number space) is its own subsection to write before its code, task 9.6.
  2. **Direct UART register access** (a program that reads and writes the 16550's ports) is not provided, by the maintainers' decision (maintainers: "not supported"); USBWIN 1.3 does not offer it either. It is a decided scope limit, not a technical impossibility (a virtual 16550 over VCOMM is a known VxD technique). The user document says "not provided".

**Question 1465.** (a) INT 14h and FOSSIL served in DOS boxes by a V86 hook over VCOMM, one shared dispatcher in the core; direct UART access not provided by the maintainers' decision; Win16 by the same port driver; (b) neither. **Recommended: (a)**.

### 11.6 The installation file

`rdcuser9.inf`: a `CopyFiles` of `rdcusrpd.vxd` to the system's VxD folder; the child's model for `RDCUSER\PORT` with the keys of 11.4 (its own section, as the child is not bound to the USB device ids); the existing ids, model and `RdcUsbSerialVcomm` unchanged. `scripts/check-serinf.py` holds the new lines to the code. The stub's build joins `scripts/build-srfe.ps1` (98 DDK) and its import check is its service list: `_VCOMM_Register_Port_Driver` and the registry services, checked against Windows 98 first edition and Second Edition.

**Step 2b status.** The stub, the Ports child model and the service check
are written. The VxD build links the publisher's pure entry and image
validation without the port engine.
The build-host results are in `docs/testing/serial-vcomm-side.md`.
The serial build stages all three x86 INFs with the SYS and VxD. The
aggregate build records the VxD's size and hash and checks every
CopyFiles source of the serial INFs in the staged image tree.
The loader, registry publication and opens remain guest readings.


### 11.7 How it is checked

Host, red first: the chooser (kept number, taken number, modem and LPT names, stale own value, two arrivals); the child PDO over the test kernel (ids, `BusRelations`, `PortName` written before start, removal order, `PortClose` before `Leaving`, the veto, and replug through VCOMM using the name read from the child's hardware key); `DriverControl` (devnode 0 ignored, either argument order, N opens give N adds with one stable pointer, an edited `PortName` adopted); the published entry (magic, version, size, range); the control device unchanged; the INF check; the INT 14h dispatcher. The stub: built, imports checked, its refusals tested by the build host's loader model where one exists. Guest legs for main to schedule on box 3, 98 SE and ME at least (98 first edition in release 2, 95 when V8 is answered): the port in Device Manager's Ports class with its `PortName`; a Win32 `CreateFile` open and a loopback session, opened, closed and opened again five times; a Win16 `OpenComm` open, also at COM10 or above; a second port already holding COM3 (QEMU's second serial port), the adapter taking another number; the number kept across a restart and a replug; the surprise unplug with the port open and closed, the removal through Device Manager open and closed, replug; a BIOS-only and a FOSSIL program in a DOS box.

### 11.8 Windows 95 under `WINWDM.386`

The port opens, echoes and returns with its number after a replug and a
restart on the first release and OSR2 (`docs/testing/serial-vcomm-side.md`,
"Guest readings on Windows 95"). It needs rdc-winwdm 1.6: 1.5's
`WINWDM.386` does not ask the child again once CONFIGMG has its handle, and
the child gets no COM name. VCOMM starts the child when its installation
ends, with no restart.

When the adapter is pulled, `WINWDM.386` sends `IRP_MN_REMOVE_DEVICE` to
the child and then to the adapter, in each of those readings, and the
replugged adapter gets the same child. An arrival that overlaps the removal
was not read. If the reported child still awaits its removal then, the new
arrival receives a collision suffix.

The sentences on Windows 95 in `README.md`, `docs/using/README.md`,
`docs/using/serial-ports.md` and `docs/using/release-notes.md` are approved
as written (maintainers).

### 11.9 The modem status shadow call and the 16-bit open

A 16-bit Windows program that opened one of these ports stopped Windows 98 with a fatal exception (invalid opcode) at a low address, and the system hung. Cause: VCOMM calls `PortSetModemStatusShadow` for a 16-bit open, and it passes two arguments, the port and the address of the Win 3.1 style modem status byte. The Windows 98 DDK's serial sample implements it that way (`SERFUNC.ASM`, which reads the second argument as the shadow address, although its own comment and `vcomm.h`'s documentation list the event mask as the second and the byte as a third). This side read a third argument, an unrelated stack value (an address inside VMM's code), kept it as the shadow address and wrote the modem status bytes through it, which broke VMM's code.

The two-argument callback uses the shadow address only when it is in the shared arena [0x80000000, 0xC0000000) on a present page. The 16-bit open on Windows 98 SE supplied shadow address `804f07cd` and event word address `804f07aa`. Windows ME supplied `804eeb6d` and `804eeb4a`. On both systems the shadow is 35 bytes after the event word in the shared arena.

The page-table service is called before interrupts are disabled because the DDK does not list it as callable with interrupts disabled. COMM.DRV keeps the event structure fixed until CloseComm, and the Windows 98 DDK serial sample writes the shadow at interrupt time without another page check. PortClose restores the target to the port's own byte before closing the core.

For NULL, an address outside the arena or an absent page, the call succeeds and the port updates its own `PortData` byte. The accepted shadow is initialized to the port's current status and follows later changes. The client event mask remains owned by `PortSetEventMask`. Each open
channel keeps its own shadow target. Closing or stopping one child
leaves the other channels' targets and event masks in place.

**Read licence note.** USBWIN 1.3's `ser9x.c` and `usbwcom.asm` state GPL-2.0-only; this record takes facts from them only.

- **1462. A port driver VxD, the child devnode's `PortDriver`** (section 11.1): (a) the stub VxD as above, the maintainers' answer.
- **1463. How the VxD reaches the image** (section 11.2): (d), recommended.
- **1464. Names and numbers** (section 11.4): (a).
- **1465. The switch, Win16 and the DOS box** (section 11.5): (a).

- **1466 to 1468.** The maintainers' answers: the common bridges bind by id on 98 and ME, the extra ids of the supported chips are added, and the families MCT U232, Belkin and Peracom, ARK3116, OTi6858, Fintek F81232, MosChip and Exar are added (roadmap questions 1466 to 1468).

### 11.10 The identity of an adapter without a serial number

The identity is a pair of 32-bit hashes over one source. The first starts
from 2166136261 XOR (vendor ID << 16 | product ID), the second from 5381.
Each takes the source's tag as a
32-bit number, then its UTF-16 text without a terminator. The first
source in this order is used, alone:

| Tag | Source | When |
|---|---|---|
| 4 | The bus's raw instance id, `<route>-<controller location>-<sequence>` with a colon in the location, without its sequence | No loader or bus driver is known to give this form for an adapter without a serial number: rdc-winwdm's `WINWDM.386` passes on the bus's own id and qualifies the devnode's instance with a hash of the parent, and `WDMHOST.SYS` numbers its PDOs. The form was seen on Windows 95 only as the serial number QEMU makes up for its own adapter. Skipped for an adapter whose serial number exists but cannot be read, since the id can then be that number |
| 5 | The instance name of the adapter's own devnode, in capitals: the last part of `Enum\<device id>\<instance>` | Windows 95 under `WINWDM.386`, 98, ME, 2000 and XP |

The devnode is the one under the bus's device id whose `Driver` value
equals `DevicePropertyDriverKeyName`. One devnode alone holds a driver
key. The search uses `ZwOpenKey`, `ZwEnumerateKey` and `ZwQueryValueKey`
at PASSIVE_LEVEL and changes nothing. It reads at most 4096 keys
(`ID_DEVNODE_SEARCH` in `rdcusrid.c`), counting the ones that overflow
its buffer or do not match. A device id has one instance for each socket
it has met, far fewer; without the bound a key whose entries never end
would hold the arrival for good. At the bound the search gives up as a
failed enumeration does: no source, so a session identity, and one
information line in the log.

What the instance name says depends on who made it. The rdc-usb-windows
drivers on 98 to XP, and Windows' own on 98 first edition, 2000 and XP,
give a port and do not call it unique. Windows then qualifies it by the parent's path, so
the name states the hub, the controller and the port. Windows' own hub
driver on 98 SE and ME gives `Inst n` and calls it unique. The number is the
lowest one free among the attached adapters with the same vendor and
product IDs. One adapter thus keeps its identity at every start and in
any socket. Two identical adapters are told apart by the order in which
they arrive, also by Windows itself. One of the two plugged in alone gets
`Inst 0` and so the COM number the other can have had.

Windows' own USB drivers and the rdc-usb-windows drivers give one adapter
different instance names. Changing between them changes the COM number of
an adapter without a serial number, and changing back restores it, since
the earlier child's entry is kept. The maintainers approved the wording of
this and of the two identical adapters in the user documentation.

**What it replaces.** The identity mixed every parent property that could
be read with the raw instance id. Traces on ME and hashes recomputed for
98 SE show that `DevicePropertyBusNumber` can hold another value there at
each arrival (28h, then 68h, in one socket within one start). Every other
input was identical. The COM number changed with it. The other
inputs could not be kept either. `DevicePropertyLocationInformation` is
absent on ME and holds the adapter's product string on XP, the same text
for every adapter of the model. The raw instance on 2000 and XP is the
port alone, equal on two hubs.

**Not taken: the port chain on Windows' own 98 SE and ME drivers.** The
adapter's hub and port can be asked for there through
`IOCTL_INTERNAL_USB_GET_PARENT_HUB_INFO`. The Windows 98 DDK does not
document it, and the chain needs one such request for each hub and a
search for the root hub's devnode. If a later release adopts it, or
changes a tag or a source's text, the COM numbers of the serial-less
adapters concerned change once.

The form is fixed with its first release. No released version had
serial-less Ports children. A computer that ran a test build keeps that
build's hidden Ports entries and their reserved COM numbers. No cleanup
is made for them; Device Manager removes them.

Adapters with a readable serial number do not use this section, and
their identity is unchanged byte for byte. The channel digits of a
MosChip adapter follow the same adapter identity, so its channels had
the same defect and have the same correction.

`TestPlaceIdentity` in `tests/host/rdcusrwt.c` holds each source's hash
to a value worked out apart from the driver. It runs with the paths of
98 and of NT. A fake bus number changes at every read, and location text
is absent and then present. Every other property the driver does not
read answers too, with another value at each read: the PDO name, the
hardware and compatible ids, the description, friendly name,
manufacturer, class name and GUID, bus type GUID, enumerator name,
address, UI number and legacy bus type. An altered copy that hashes the
PDO name fails. The vectors cover another socket, another
controller with the same raw id, another model, Windows' own `Inst n`, a
route whose sequence changes and ids that only resemble a route. An
unreadable devnode, a `Driver` value of another type and a failed
enumeration give a session identity. So does a device key whose entries
never end, each an overflow or a devnode without a driver: the search
stops after exactly 4096 enumerations and logs it. The fake ends a search
at twice that with a failed check, so a copy without the bound fails
instead of hanging.

### Queue and event corrections

The NT and VCOMM sides consume software flow characters from held spans
as described in record 0013. VCOMM tests inject removal before the
transmit queue lock. PortWrite and PortTransmitChar check removal while
holding that lock. NT reports parity, framing and overrun through EV_ERR.
NT receive statistics count bytes admitted to the ring. The NT host
vectors check the masks for each error and query the counter after
EV_RXCHAR and again after reading.

Cleanup closes admission to reads, writes, waits and XOFF counters under
the lock that drains the queues. The next open restores admission.
Synthetic receive overruns are marked so the NT side can insert them
even for bridges that normally report status at packet boundaries.

### VCOMM name handling

The VCOMM chooser and callback use the same bounded, terminated COM
name parser. The name holds one to four decimal digits and denotes
COM1 through COM255. DriverControl checks the candidate's readable
pages before reading the name in either argument order. VCOMM's edited
names and the stable copies handed back to it follow the same path
as before.

Host checks cover names outside the parser's bound, a missing NUL and
both callback orders with a full-width sentinel. Altered copies check
the name length, the terminator and the candidate page check.

## 12. Keeping the COM number on NT

This section applies to the named-object NT path. Native NT child ports
keep their numbers through `PortName` as described in record 0013, section 20.3.

The NT side hashes the USB serial string with the vendor and product IDs.
For an adapter without a serial string, NT prefers a bus instance of the
form route-controller location-decimal sequence, with a colon in the
controller location. NT hashes the route and controller location without
the sequence or LocationInformation. If the instance is unqualified or
absent, NT hashes LocationInformation in full when available. Without
either source, the driver chooses a temporary number without writing a
kept assignment. The Ports children of VCOMM and native NT use section
11.10 instead, from the same file, `rdcusrid.c`.
The communication interface contributes two hex digits. On a shared
MosChip interface, the channel index supplies those digits.

The arrival log at INFO records the identity source, LocationInformation,
the raw instance, the hashed instance portion and the USB serial string
when read. The host test changes both LocationInformation and the instance
sequence on a replug at the same qualified route and checks that the
number is kept. An altered copy hashes LocationInformation again and
must fail that check.

When a live NT port already holds the identity, the later port takes the
first unused collision suffix. Adapters of one model with identical serial
strings cannot be distinguished. If both are unplugged, the first to return
takes the first one's number, regardless of which adapter it is.

The driver chooses the table once on NT startup. It uses
HKLM\SYSTEM\CurrentControlSet\Services\WDMHOST\RdcUsbSerialPorts when the
loader's registry path is under WDMHOST. A native load uses the
RdcUsbSerialPorts subkey under the rdcuser service key. The first write
creates the subkey under the existing service key. Each adapter identity
has one REG_SZ assignment with the COM name as data. This is state the
driver keeps. The build follows
option (a) of question 12.1, which the maintainers decided: state the driver
keeps for itself is allowed, is documented with its location and how to reset
it, and is removed at uninstall (AGENTS.md covers settings, not this state).

Absent adapters' numbers stay reserved. To release a reservation, delete
its value or delete the subkey to release all reservations. The change
takes effect at the next arrival. rdc-usb-windows Setup's uninstall
removes Services\rdcuser\RdcUsbSerialPorts with the native serial driver
and Services\WDMHOST\RdcUsbSerialPorts with the hosted one. Where it keeps
the hosted driver, because the system starts through the hosted drivers,
it keeps the table too. On a system where the driver was
installed without that Setup, the user deletes the subkey after the
uninstall, as above.

A port's own kept number wins when
free. A new allocation takes the lowest free number from RdcUsbSerialMinPort.
Other valid table entries, other SERIALCOMM claims and DOS link collisions
exclude numbers. A SERIALCOMM value for the same reusable device name
can survive a failed deletion. The new port can overwrite that value.
A surviving DOS link still excludes the name. A failed SERIALCOMM write
prevents a kept table write. A missing scan key is an empty table. Any other scan failure
is logged. The driver uses the values it read to choose a number and skips
writing this arrival's kept assignment.

A single NT-side lock at PASSIVE_LEVEL covers the identity claim, registry
scans, choice, link and registry writes. Leaving removes the link and
SERIALCOMM value before ending pending requests. It releases the live identity
claim and leaves the persistent assignment in place.

Host checks cover both service keys, partial scans, case-insensitive value
names, missing location data, VID/PID, duplicate serial strings and their
arrival-order limit, reservations, collisions and concurrent arrivals.
Host checks also cover reversed arrivals on the same route across two
controllers, the route identity of a Ports child through the shared
code, a stale live value after an open
handle spans removal, and a failed SERIALCOMM write. Each NT arrival
reports its identity, number selection and registry write results.
At INFO, the NT side reports an unsupported or no-effect control code
once per successful open, within the request trace limit. The two-adapter
verdict requires ordered phase markers.

### 12.2 Empty registry scans and synchronous NT reads

An existing empty SERIALCOMM key can report one callback with a NULL name,
REG_NONE and NULL data. The query callback ignores nameless values and
values of other types before comparing names.

For WOW callers that need the byte count at dispatch return, a read with
an empty read queue and no pending XOFF counter can complete in dispatch.
The port lock holds the queue and ring stable while the read plan checks
whether the bytes already present suffice. Immediate mode also succeeds
with an empty ring. The dispatch and DPC paths use the same receive copy,
flow-control and completion accounting, and both log the read at INFO.
An inline read returns success without marking the request pending.
Writes and reads that need to wait keep the queue path.

Host checks cover the empty registry callback, both immediate-mode
outcomes, a full read, a first-byte read, read order and ring accounting. They also cover an already cancelled
immediate read, queued and active XOFF counters, and the absence of a
DPC request for an empty inline read with no work owed. Altered copies
exercise each of these branches.

## 13. The amd64 image (task 9.3; questions 708 and 728 revisited)

Task 9.3, the maintainers' decision for release 2, asks for the serial
driver on 64-bit Windows: Windows XP x64 and Windows 7 x64 (the bridges,
CH340 and PL2303 among them; the inbox `usbser.sys` serves CDC-ACM there,
as on 32-bit Windows 2000 and later). Until this section the amd64
`rdcuser.sys` held the core, the modules and the front end with the log
side alone (question 708 (a)), and no installation file offered it.

**Questions 708 and 728, revisited for task 9.3.** Question 708 put the
NT side into the x86 image alone, its option (b), the NT side in both
images, refused because it "builds a side no installation reaches". Task
9.3 brings that installation: the NTamd64 models of `rdcuser2.inf` and
`rdcuserc.inf`. So the NT side is now in both images, (b), with the same
choice at `DriverEntry`: the NT side when the platform helper answers NT
and not VMM (record 0021); the log side otherwise. Question 728, when the
VCOMM side serves, is unchanged for x86; the amd64 image has no VCOMM
side, so `RdcUsbSerialVcomm` is not read there and `rdcuser2.inf` does
not write it, as before.

### 13.1 What each image holds

`rdcusrwd.h` names what an image holds, and the files test the names, not
the processor:

| Name | x86 | amd64 |
|---|---|---|
| `RDCUSR_HAS_NT_SIDE` | 1: NT 3.1 to 4.0 and Windows 2000 and later | 1: XP x64 and 7 x64 |
| `RDCUSR_HAS_VCOMM` | 1: Windows 95, 98 and ME | 0: no VMM loads a 64-bit image |
| `RDCUSR_HAS_WDMHOST` | 1: the named COM devices under `WDMHOST.SYS` | 0: no WDMHOST runs a 64-bit image |

Any other processor stops the build. The amd64 image is built from the
x86 image's sources less `rdcusrvp.c`, `rdcusrpd.c` and `rdcusrvx.c`:
`rdcusrnt.c`, `rdcusrnp.c`, `rdcusrid.c` and `rdcusrvw.c` join it.
`rdcusrvw.c` holds both the VCOMM side's WDM part and the Ports children
of the NT side on Windows 2000 and later (`RDCUSER\PORT`, section 3.1);
its VCOMM part (the VCOMM registry and names, `VwBegin` and the device
that keeps the image, `VwNameChild` and the VCOMM side's Plug and Play
calls into `rdcusrvp.c`, the side table `RdcuSrVxSide`) is built only
with `RDCUSR_HAS_VCOMM`. In `rdcusrwd.c` the choice of side, the child
ports and their relations and stop veto follow `RDCUSR_HAS_NT_SIDE`, and
the VCOMM switch and unload follow `RDCUSR_HAS_VCOMM`.

`WdNativeNtPnp`, which tells a load under `WDMHOST.SYS` (its
`Services\WDMHOST\Drivers\<name>` registry path) from a native one, is
built only with `RDCUSR_HAS_WDMHOST`. In the amd64 image every NT load is
native and the NT side's ports are always Ports children. The named-device
path of section 4 and the kept-number table of section 12 are still
compiled into the amd64 image, because the children use the same request
code in `rdcusrnt.c`. The amd64 image never chooses that path. The
`WDMHOST` name match in `NtBegin` stays, and no 64-bit registry path
contains it.

### 13.2 64-bit correctness

What was checked in the NT side's files for an amd64 build:

- **Pointers kept in 32 bits.** `NT_ULONG` and `NT_PTR` keep byte counts,
  reasons and a COM number, all ULONG values, in a request's
  `DriverContext` slots. They never carry a pointer. `rdcusrid.c` folds
  the parent device's address into a session identity, so only its low
  half is needed. Every pointer the side returns through
  `IoStatus.Information` (the relations, the IDs and the device text) is
  cast through `ULONG_PTR`. The receive ring's address is `AC_UPTR`,
  which is 64 bits under `_WIN64` (`rdcusrac.h`). WDK 7.1's amd64
  compiler, with `/W3 /WX` in the image build and `/W4 /WX` in the host
  test, gave no truncation warning.
- **No processor-specific code.** The NT side's files have no inline
  assembly and no x86 intrinsic: the `int 20h` wrappers are
  `rdcusrvx.c`'s, and that file is x86 only. The interlocked operations
  work on `LONG`. `KeQueryInterruptTime` is the kit's own form for each
  processor.
- **Alignment.** Each registry read buffer is a `ULONG` array for
  `KEY_VALUE_PARTIAL_INFORMATION` (4-byte fields). `KEY_BASIC_INFORMATION`,
  with its `LARGE_INTEGER`, sits in a union in `rdcusrid.c` that takes
  its alignment.

### 13.3 32-bit programs on 64-bit Windows (WOW64)

Terminal programs on XP x64 and 7 x64 are mostly 32-bit. Their
`IOCTL_SERIAL_*` buffers reach the driver as they were sent, and the I/O
manager converts nothing for a device control. Every buffer of the set
the side handles (section 5.5) has the same layout for a 32-bit caller as
for a 64-bit one:

- `SERIAL_BAUD_RATE`, `SERIAL_LINE_CONTROL`, `SERIAL_HANDFLOW`,
  `SERIAL_CHARS`, `SERIAL_TIMEOUTS`, `SERIAL_STATUS`, `SERIAL_COMMPROP`,
  `SERIALPERF_STATS` and `SERIAL_XOFF_COUNTER`, and the single `ULONG`
  or `UCHAR` of the mask, purge, modem and immediate requests, hold
  `UCHAR`, `USHORT`, `ULONG`, `LONG`, `BOOLEAN` and `WCHAR` fields alone.
  None of them holds a pointer or a field of a pointer's size.
- Reads and writes are byte buffers. The count returned in
  `IoStatus.Information` is a request's length and fits the 32-bit
  caller's field.

So the side calls no `IoIs32bitProcess` and keeps no second layout.
`rdcusrnt.c` holds each of those nine sizes to the size the 32-bit kit
gives (4, 3, 16, 6, 20, 20, 64, 24 and 12 bytes), in both images. A layout
that changed size in a 64-bit build would then fail that build.

### 13.4 Windows 7 against XP

The Ports child does the same things on each system. The `msports` class
installer gives the child a `PortName` in its device parameters key when
Windows installs `rdcuserc.inf`. `VwStartNt` reads that number as the one
to keep and writes the chosen number back to `PortName`. The NT side
makes the link `\DosDevices\COM<m>` and the `SERIALCOMM` value. ComDB
stays the installer's: the side reads `SERIALCOMM` and its own live
children and does not write ComDB (section 12). This record found no
call that differs between XP and 7. One difference is outside the
driver: 64-bit Windows 7 loads only a signed kernel image. A test-signed
package therefore needs a catalog. Both INFs name `rdcuser.cat` with
`CatalogFile.NTamd64` alone, the rule rdc-usb-windows's
`scripts\make-packages.ps1` and `scripts\sign-test.ps1` hold the 64-bit
packages to (`scripts/check-infcat.py`). XP x64 does not require the
signature. The NTamd64 models also match 64-bit Vista, which task 9.3
names; Vista is not read here.

### 13.5 The installation files and imports

`rdcuser2.inf` (MultiPortSerial, the manual and MosChip-family bridge
models) and `rdcuserc.inf` (Ports, `RDCUSER\PORT`) gain
`[Models.NTamd64]` with the same rows as `[Models.NTx86]`. The same two
files are staged beside each image, and each copies the `rdcuser.sys` of
its own folder. `scripts/build-srfe.ps1` stages them in its `amd64`
folder. `scripts/check-serinf.py` holds both files to the three models
sections and the catalog line. No string changed.

The amd64 image's imports, `scripts/imports/rdcuser.amd64.imports`, are
exactly what the image imports. Each is in WDK 7.1's `lib\wnet\amd64`
`ntoskrnl.lib` or `hal.lib`, the Server 2003 SP1 base that XP x64 shares,
and in `lib\win7\amd64`. The NT side added 17 rows to the 36 of the log
side: `IoCreateSymbolicLink`, `IoDeleteSymbolicLink`,
`IoGetDeviceProperty`, `IoInvalidateDeviceRelations`,
`IoReleaseCancelSpinLock`, `KeAcquireSpinLockAtDpcLevel`,
`KeInitializeTimer`, `KeReleaseSpinLockFromDpcLevel`,
`ObfReferenceObject`, `RtlDeleteRegistryValue`, `RtlInitUnicodeString`,
`RtlQueryRegistryValues`, `RtlWriteRegistryValue`, `ZwEnumerateKey`,
`ZwEnumerateValueKey`, `ZwOpenKey` and `ZwSetValueKey`. The x86 image's
imports did not change.

### 13.6 How it is checked

- **The build,** `scripts/build-srfe.ps1`: the amd64 image with the NT
  side, its PE header (amd64, subsystem 5.02, native) and its imports
  against `rdcuser.amd64.imports`. The compile also checks the WOW64
  sizes of section 13.3.
- **The host tests,** `scripts/test-srnt.ps1`, the leg `wdk64`:
  `rdcusrtn` and `rdcusrwt` built with WDK 7.1's amd64 compiler as the
  amd64 image is, with no VCOMM unit. `rdcusrwt` leaves out its VCOMM
  checks (`RDCUSR_HAS_VCOMM`) and its named-device checks
  (`RDCUSR_HAS_WDMHOST`). It runs the side choice, the front end's early
  waits, the request checks (open, settings, lines, reads, writes, CTS,
  cancel, XOFF, insertion, cleanup) on two native Ports children, their
  removal with their parent, and the native child, identity and number
  checks. Its kernel puts the pool, the device objects and the requests
  above 4 GB, so a pointer cut to 32 bits points at nothing of the
  test's. The test's `ULONG_PTR` is 64 bits there. Its registry counts
  every request for `RdcUsbSerialVcomm`: the amd64 leg checks that the
  image opened the driver key and never asked for it.
- **Altered copies** of the amd64 leg, each caught by a named check and
  passed by the x86 legs. One puts the NT side back behind the x86 test.
  One turns the native children off. One cuts the bus relations' pointer
  to 32 bits. One reads `RdcUsbSerialVcomm` in the amd64 image again.
- **The readings owed:** XP x64 and 7 x64, test-signed, with a CH340 and a
  PL2303: the bridge and its Ports child installed from the two INFs, the
  port opened by name from a 32-bit and a 64-bit terminal program,
  settings set, bytes echoed both ways, DTR and RTS, and a removal while
  open. Read once on XP x64 with an FTDI adapter and the unsigned image
  (`docs/testing/serial-nt-side.md`, "Guest reading on Windows XP x64").
  7 x64, the CH340 and the PL2303 are not read yet.
