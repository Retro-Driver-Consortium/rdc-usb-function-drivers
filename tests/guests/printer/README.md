# Printer transport reading

Design record 0058. model.py is a simulated class 07/01/02 printer, with
GET_DEVICE_ID, GET_PORT_STATUS and SOFT_RESET and a test-only bulk echo.
It imports the serial simulator's redirect framing from local Git history.
run_printer.py supplies that model to the hosted class guest rig and
checks its printer outcomes. It is run only through the shared guest queue.
Its --self-test runs without a guest, including missing-evidence cases.

The package uses the serial rig's file slots: rdcuser.sys contains the
printer image, and rdcusrss.exe is built from probe.c with rdcuprgw.c and
rdcuprco.c. These are temporary aliases, never installation names. The
probe opens USBPRN1, checks all three class requests, writes a known byte
string and reads the model's echo. A successful result proves the
transport path, not a spooler job or printed output.

NT uses case ser-pl2303 and Windows 95 case ser-ftdi of the existing rig;
the wrapper replaces the device and the hardware ids and records its own
printer-result.json. The base disks stay read-only; only overlays change.
The ordinary class rig's --base, --pkg, --run, --windows, --qemu and --port
arguments name the inputs. No compiler runs in a guest leg.
