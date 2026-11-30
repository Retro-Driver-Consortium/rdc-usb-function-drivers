# 0062 - Trace the real UM-ONE MIDI start

Status: proposed. Question 1330, finding F5, task 7.9-R.

## Evidence

On Windows 2000/OHCI, XP/UHCI, XP/OHCI and XP/EHCI with UHCI companions,
the standalone rdcumidi model installed by hand on 0582:0168 MI_00
reports CM_PROB_FAILED_START (10), started=0 and no MIDI ports. The
cold-plug service query reports state 4 (SERVICE_RUNNING) and the driver
image path. The service can be running while its device start fails.
Microsoft's usbaudio reported started=1 on the same MI_00 child before
the forced installation in all three XP legs. The XP debug-console files are empty and SetupAPI was not collected.

Each cold-plug USB capture has a successful 101-byte configuration
descriptor read on the bus (two interfaces) and a successful
SET_CONFIGURATION(1), with no subsequent SET_INTERFACE or MIDI I/O.
This establishes physical-device enumeration. Usbccgp can answer child
configuration requests from its own data, so the wire capture cannot
show which descriptors or pipes the MIDI PDO returned. The host suite's
captured descriptor, partial select answer and AC-only cases use a fake
bus and do not run PortCls.

## Start path and next reading

Problem 10 reports failure of IRP_MN_START_DEVICE somewhere in the
device stack. The installation and image path do not give its NTSTATUS.
A missing import belongs to image load. Check DriverEntry and AddDevice
first, then PortCls's START dispatch and callback. The callback allocates
the adapter and calls Prepare, which creates the WDM host and binds over
the child's lower stack. The adapter reads the device and configuration
descriptors, selects the returned interfaces and reselects an interface
at alternate zero if its expected pipe handles are absent. The host
then matches MIDIStreaming and attaches the MIDI engine. The glue maps
an unclassified host/USB error to STATUS_UNSUCCESSFUL and a missing
interface match to STATUS_NO_SUCH_DEVICE. If Prepare succeeds, PortCls
can still fail at port creation, initialization, subdevice registration
or power registration. The callback uses the supplied resource list for
port initialization and has no resource assignment of its own.

Use build-midi.ps1 -LogE9 for the x86 rerun with the standalone class
INF, midiinst.exe and midigd.exe. Run the MIDI leg with
--device umone --standalone on XP; on 2000 the rig's real-device leg
stages rdcumidm.inf before the first plug and binds rdcuaud.sys whatever
--standalone says, as Windows 2000's own usbaudio.sys install at that
plug stops the guest. The probe uses the WDM host's existing
debug-console transport. Read the first failed or missing stage in
debugcon-b2.log and debugcon-b3.log alongside logs/setupapi-install.txt
and logs/setupapi-cold.txt. Trace values are eight-digit hexadecimal:
URB completion records include IRP NTSTATUS and USBD status, descriptor
records show type and requested/returned sizes, and selection records
show interface and expected pipe counts. The resource field at Start
entry says whether PortCls supplied a resource-list pointer.

F5 stays open until the failing call and its return are observed.
The standalone probe leaves the manufacturer INF policy from record
0059 in place. Verify the normal and probe image builds and imports,
the MIDI and URB host suites and the guest rig selftest.

## References

- [Microsoft: CM_PROB_FAILED_START](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/cm-prob-failed-start)
- [Microsoft: Selecting a configuration for a composite device](https://learn.microsoft.com/en-us/windows-hardware/drivers/usbcon/how-to-select-a-configuration-for-a-usb-device)
- [Microsoft: PortCls startup sequence](https://learn.microsoft.com/en-us/windows-hardware/drivers/audio/startup-sequence)
- [Microsoft: SetupAPI logging levels](https://learn.microsoft.com/en-us/windows-hardware/drivers/install/setting-setupapi-logging-levels)
