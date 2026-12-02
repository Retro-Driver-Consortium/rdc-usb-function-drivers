# 0082 - UAS mapper mode on Windows 98 and ME

Status: policy decided by the maintainers. Build-host and guest readings
are tracked separately in tasks 4.10 and 4.10-R.

## Mode and publication

One rdcuas.sys serves both modes (maintainers). Each Windows 98 or ME
parent selects its child family at installation. The first START latches
the hardware-key value RdcUsbUasMapper for the life of the function
device object. Missing or malformed values select own-IOS. NT ignores
the setting and keeps SRB children.

The original binding plan used a single rdcuas.inf with the own-IOS
model first and the mapper model second, using section Uas.MapDev
(maintainers). The second model is named "USB Attached SCSI Storage,
Windows Map (RDC)" (maintainers). It uses the same binary and sets
USBNTMAP.SYS as the upper filter and the mapper value to one. The
installer selects that model only with a qualified stack and effective
mapper child INF. Reversion to own-IOS is a parent reinstall after the
installer clears the mapper setting and filter.

For 0.1.2.0, [record 0085](0085-uas-single-9x-model.md) specifies a
single shipped own-IOS model. For manual Windows Map binding, point
Have Disk to the lab INF `src/basic/uas/lab/rdcuasmp.inf`. Setup
uses own-IOS for this release (rdc-usb-windows record 0142).

Mapper publication is fixed disks only, with one mode per parent
(maintainers). A successful INQUIRY must report peripheral qualifier
zero, PDT 00h or 0Eh, and RMB clear. The engine supplies INQUIRY only
for successfully probed LUNs (rdcuasxp.c:2947-2973,3540-3564). A
mapper parent is to log and omit optical, removable and unread LUNs
and report the reduced set (maintainers). The front end logs rejected
entries in the engine's list. Failed INQUIRY probes are omitted by the
engine before it hands the list to the front end, so the front end has
no LUN number to log for those probes. The installer declines known
mixed fixed-disk/optical and fixed-disk/removable groups and reports
why (maintainers, rdc-usb-windows record 0142).

The Windows 98 and ME mapper readings cover disks. Optical commands
must report an empty tray, a disc change, short data and sense
correctly. A probe that fails to complete can stall enumeration or
removal. Media polling can miss a disc change or repeatedly probe
the same drive, delaying other I/O. Data and audio use different
sector sizes and track layouts, so assuming disk capacities or
offsets can return the wrong data. Tray locks and eject have to survive resets.
Audio, raw access and burning also depend on command routing and
timing that a readable data disc cannot establish. A long optical
command or a shared transport reset can interrupt a sibling disk.
Card readers can report a direct-access type with RMB set and need
their own checks for media changes, write protection, flush and safe
eject. The ME inbox optical pilot follows the disk work in task 4.11
(maintainers).

## Front end

| Change | xHCI98 comparison |
|---|---|
| One install-selected child family and fixed-disk filter | xHCI98: n/a for mode selection and fixed-disk policy. Its mapper route publishes discovered LUNs (xhciuas.inf:60-76, uas_fdo.c:743-774). |
| PDOs ready before START completes, with VMM enumeration driven by the subsequent BusRelations query | xHCI98: handled by START and BusRelations (uas_fdo.c:776-806,862-880). |
| Zero PDO characteristics under VMM, logical SCSI address 0/0/0/LUN and a 64 KiB advertised transfer cap | xHCI98: handled by PDO creation and address reply (uas_pdo.c:154-185,816-829). The RDC advertisement cap is its own policy. |
| Trace the first 16 incoming execute SRBs per unit before data mapping. Record the incoming MDL flags and state, MDL VA and DataBuffer page offsets, SRB length and the number of other execute SRBs outstanding at admission. Use separate first-16 diagnostics per unit for sizes above the advertisement that pass the size check and for sizes refused before data mapping. | xHCI98: handled by partial MDLs (uas_mem.c:61-85). |
| Gate program SCSI and ATA pass-through and SMART. Log each gated code once and the first 16 unknown codes per unit in mapper mode. | xHCI98: n/a for this gate (uas_pdo.c:830-842). |
| Class budgets and one abort request at the total age, with completion on buffer handback | xHCI98: handled by active SRB aging and TimeOutValue with a 30 s fallback (uas_xport.c:53-73,860-889). RDC uses the class ceilings below. |
| Require a signalled event before rundown frees or reuses storage | xHCI98: handled by UasWaitEvent (uas_entry.c:35-53, uas_fdo.c:823-851). |
| Log the first 16 ABORT_COMMAND arrivals, deadline aborts and cancelled, aborted or timed-out completions per unit, with a separate count for each | xHCI98: same gap in cancel diagnostics (uas_pdo.c:451-466,639-642). |
| Keep synchronous PDO power completion and power-pageable parent and PDO | xHCI98: handled by power-pageable PDOs and the parent power path (uas_pdo.c:183, uas_fdo.c:957-966). |

Ordinary mapper commands have 20 seconds active and 40 seconds total.
START STOP UNIT and the first admitted command after resume have 55 and
75 seconds. SYNCHRONIZE CACHE(10/16) has 60 and 80 seconds, including
when it is the first command after resume. A nonzero SRB TimeOutValue
caps the active allowance. The front-end thread samples interrupt time
and asks the existing engine abort path once when an outstanding
command reaches its total ceiling. The IRP remains owned until the
engine returns the request. The ceiling is an abort threshold, and
upper-layer retries and lower-layer ownership can extend elapsed time.

The mapper still advertises at most 64 KiB. To execute SRBs above
64 KiB, Windows 98 and ME mapper mode sets the engine ceiling to the
smallest of 256 KiB, the bus policy, the pipe capacity and the device
limit (maintainers). Own-IOS keeps its 64 KiB cap for the bounce buffer.
NT keeps its existing command policy. The PDO refuses sizes above the
effective mapper ceiling with SRB_STATUS_INVALID_REQUEST before
resolving or mapping the caller's buffer.

For an unmapped MDL, MmMapLockedPages maps the whole caller MDL, which
can describe more bytes than the SRB. A larger command also increases
the memory needed for the lower driver's per-URB metadata. With a
larger advertisement, the mapper still issued SRBs of at most 64 KiB
and file reads showed no gain. The 256 KiB ceiling gives headroom for
an unexpected larger SRB while limiting the metadata needed per transfer.

Establish on Windows ME and Windows 98 Second Edition whether
MmMapLockedPages returns NULL or stops the system when mapping space
runs out. Establish that it returns NULL before relying on pre-submit
BUSY for a mapping failure. If mapping is unsafe, carry a partial MDL
down to the lower URB, as in xHCI98 src/uas/uas_mem.c:61-85.

The shared SRB translations, pre-submit BUSY rules, existing power
transitions, own-IOS and NT timeout policy, bounded telemetry waits and
thread join keep their existing behavior. The front end issues no
class-SRB retries and installs no IRP cancel routine. The transport
timer and recovery ladder are owned by the engine.

## Readings

The [build-host readings](../testing/uas-front-end.md#mapper-mode-record-0082)
cover the mode latch, publication, address, IOCTL gate,
transfer caps, SRB admission, MDL tracing and timeout classes. Task
4.10-R lists the transfer and failure readings owed. Guest readings
exercise first binding and restart, claim and release, multi-LUN
filtering, read/write integrity,
short replies and sense, pre-submit BUSY, abort and reset, flush,
suspend and resume, removal order and held-buffer rundown. Record the
effective parent and child INFs, MDL state, SRB size and age, cancel vs
ABORT_COMMAND and eventual handback on ME inbox and each NUSB stack.
Repeat own-IOS on plain 98 SE, including new-device model ranking.
