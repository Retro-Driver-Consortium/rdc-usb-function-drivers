# 0058 - Printing on Windows 95 and NT 3.1 to 4.0

**Status: Agreed under the blanket decision.**

## Scope and choices

The printer engine and front end of record 0040 remain the one implementation
of printer class requests and bulk transfers. This record supplies their upper
route on the older systems under rdc-winwdm. It supersedes question 792's
unscheduled older-system part. Questions 1290 to 1296 take their recommended
option under the maintainers' standing instruction.

1290. Recommended: retain rdcuprn.sys and its named USBPRN<n> devices on NT.
The spooler's local port monitor opens a custom port named \\.\USBPRN1
(and the corresponding number for another printer). A second kernel port
driver or LPT emulation would duplicate dispatch and introduce parallel-port
controls that a USB printer does not implement. No NT spooler DLL is added.

1291. Recommended: on Windows 95 retain rdcuprmn.dll and use WINWDM.386's
Win32 gateway when opening the printer link directly fails. This is the
printer's own spooler port route. VCOMM presents serial configuration that
printing does not need; a separate parallel VxD would add another transport.
The monitor first tries the ordinary link on every system. Only a successful
level-1 gateway query and open select the gateway. No version inference.

1292. Recommended: two METHOD_BUFFERED data controls call the same WdBegin
as ordinary read and write IRPs. READ requires read access, WRITE write access.
At most 65536 bytes per call. WRITE requires output capacity at least input
length and returns the original bytes with the transferred byte count; the
wrapper uses an allocated, zeroed buffer for input and output, never the
spooler's source as output. READ also uses owned, zeroed output storage
and returns the bytes received. A zero-length operation succeeds without a transfer. Cancellation,
stop, sleep and removal use the existing direction machinery. A partly sent
write succeeds with its byte count even when cancelled, so Retry cannot send
those bytes again. With no progress, cancellation, stop, sleep and removal
retain their existing failure status. On Windows 95 and 98 a transport fault
or inactivity timeout keeps record 0040's short success with zero bytes, after which the monitor
asks for the status byte.

1293. Recommended: on NT choose the lowest free live port number without
scanning the Windows 9x Enum tree or writing PortName. Named-link collisions
fail the start without deleting somebody else's link. NT port numbers follow
start order and may change when devices are rearranged. The administrator
must check the intended printer when configuring its custom spooler port.
Windows 95 and 98 retain the persistent devnode PortName assignment.
The existing platform helper selects NT from registry-path and selector facts.
An uncertain platform retains the conservative existing allocation.

1294. Recommended: keep ME's usbprint.sys binding and newer systems' own
printing paths. The older-system INF and installer rows belong to
rdc-usb-windows; that repository must carry the driver and, on Windows 95,
the monitor, register the monitor and default setting, and use *WDMKIT or
WDMHOST's hosted-driver keys as its serial and storage routes do.

1295. Recommended: initialize the NT write inactivity limit to 20000 ms,
with the existing 1000 ms read limit. The system local monitor sends no
private SET_TIMEOUTS, so apply these values on every successful bind and
rebind before publishing the host. Keeping zero would let a stopped printer
hold a synchronous spooler write indefinitely; 45000 ms would follow the
Windows 98 monitor's longer default. Windows 95 and 98 keep their existing
monitor-selected limits. Continued progress may run longer than the limit.

1296. Recommended: on NT return STATUS_IO_TIMEOUT for a timeout without
progress, and STATUS_DEVICE_DATA_ERROR for another transport failure without
progress. Nonzero progress still completes success with its count. The
alternative, the Windows 9x success-short-zero mapping, expects rdcuprmn to
ask for status and raise the spooler's error, which NT's local monitor does
not do. Cancellation and removal keep their existing statuses. On Windows
95 and 98 the existing monitor and zero-progress mapping stay together.
Actual NT spooler retry behavior is a reading still owed.

## Interface facts read

This repository was read at fb9636e1. rdc-usb-windows was read at
02049e199a9856aa74675febfd5c88f924b642bc (records 0071 and 0077).
rdc-winwdm was read at fff6d767e0d23f00b3ac3bc509151a1197585253.
Records 0034 and 0038 here and record 0071 of rdc-usb-windows provide the
hosted front-end model. rdc-winwdm's src/include/wk_gate.h and
src/kernel/vxd_gate.c define controls 83372800h (version), 83372804h (open)
and 83372808h (close), version 1, the four-word version reply, access followed
by a NUL-terminated link name, and forwarding of buffered device controls.
The gateway forwards no ReadFile or WriteFile. Its deadline is 30000 ms;
the monitor caps the inactivity timeout below that deadline on this route.
Continued progress can still reach the gateway deadline; its cancellation
therefore must preserve partial success and the count.
No source body from that repository is copied. Windows 95's WINSPLP.H
has the same thirteen MONITOR callbacks and InitializeMonitorEx entry as
the Windows 98 header used to build the existing monitor.

The USB Printer Class specification sections 3 and 4 are already implemented
by the core in record 0040: GET_DEVICE_ID, GET_PORT_STATUS, SOFT_RESET and
bulk OUT/IN. No new class protocol or contract change is made here.
The front end also supplies its driver object to RdcuClAwImage at entry,
as the storage and serial front ends do (record 0031). Without that call
the adapter refuses its first device bind before any printer request.

## Checks and reading

The existing printer host suite must read ordinary dispatch and the new
controls, lengths, partial writes, cancellation, read and NT port assignment.
A host test of the actual gateway wrapper must cover direct opening,
handshake failure, gateway opening, data controls, size bounds and close.
The printer and monitor images must build and pass their import checks.
Check the emulator's device list for a printer class device; use the shared
guest queue for any runtime reading. A non-printer device can only establish
rejection or a failed class request, never a successful print job. Record
exactly which class requests and spooler operations remain unread.
