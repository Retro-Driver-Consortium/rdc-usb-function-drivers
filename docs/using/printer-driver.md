# The USB printer driver (RDC)

The maintainers approved the names and wording on this page (`AGENTS.md`, "Names"; "User-visible strings").

## What it gives

A USB printer or USB-to-parallel printer cable, on Windows 98 Second Edition, is given a port of its own: `USB001` for the first printer, `USB002` for the second, and so on, up to `USB064`. To print, add a printer in the Printers folder, choose the port the printer is on, and install the printer's own driver from its maker. Windows 98 first edition support is for release 2.

A port keeps its number while Windows knows the printer, so unplugging the printer and plugging it back in returns it to the same port. `USB001` becomes free again only when the printer's USB device is removed in Device Manager.

The driver is `rdcuprn.sys`; the ports come from its port monitor, `rdcuprmn.dll`, which Windows' print spooler loads.

## Printer status and retries

A print job that stops moving (the printer is out of paper, is switched off, or has a fault) is held, and Windows offers Retry, which prints the job again when the printer is ready. A job that is deleted while printing can also be made to reset the printer first; see the setting below.

## The setting

`RdcUsbPrinterResetOnCancel`, a number under the port monitor's key, `HKEY_LOCAL_MACHINE\System\CurrentControlSet\Control\Print\Monitors\USB Printer Port (RDC)`:

- `0` (the default): a job deleted while printing leaves the printer as it is.
- `1`: a job deleted while printing resets the printer first.

The setting applies to every USB printer port. The installation writes it at `0` and never over a value already there. To change it, open the printer's Properties, the Details or Ports tab, and choose Configure Port for a `USB00n` port; the dialog also shows the printer's name and its state (ready, out of paper, offline or not connected).

## Windows 95 under rdc-winwdm (later release)

The printer driver uses the same USB ports and port monitor on Windows 95.
Install rdc-winwdm first. The printer installation must bind rdcuprn.sys
through *WDMKIT and register rdcuprmn.dll with the spooler. Choose USB001
or the printer's other USB port in the Printers folder and install its
maker's printer driver as on Windows 98.

The monitor first opens the printer's ordinary device link. Where that is
unavailable, it opens rdc-winwdm's Win32 gateway and requires its version 1
interface. Data is sent in pieces of at most 64 KB. An inactive operation
has a maximum timeout of 20 seconds on that route; the gateway can also end
an operation at its own deadline. Retry resumes after the bytes already
accepted by the printer.

## Windows NT 3.1 to 4.0 under rdc-winwdm (later release)

Install rdc-winwdm and bind rdcuprn.sys through its hosted-driver route.
Use the system's local port monitor: add a local printer port named
`\\.\USBPRN1` for the first printer, or the corresponding number for
another printer, then choose that port for the printer's maker's driver.
rdcuprmn.dll is not installed on these NT systems.

On NT a write that makes no progress for 20 seconds returns a timeout.
A transport failure without progress returns an error. A write that already
sent bytes returns their count so the accepted bytes can be accounted for.

These NT port numbers follow device start order. They can change after a
restart, unplug or rearrangement. Check which printer a port reaches before
sending a job when more than one printer is attached. A name already held
by another driver prevents that printer from starting; it is not replaced.
The port monitor setting above applies to the Windows 95 and 98 monitor,
not the system's NT local port monitor.

## Windows ME and later

Windows ME carries its own USB printing driver, `usbprint.sys`, and port monitor, `usbmon.dll`, but no installation file that binds them to a printer; `rdcuprnm.inf` of this project does that, and this page's driver and monitor are not used there. Windows 2000 and later bind their own; nothing of this project is installed there for printers.
