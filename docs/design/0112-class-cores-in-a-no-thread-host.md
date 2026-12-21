# 0112 - The storage, CD and HID class code in a host with no thread

Status: proposed under the blanket agreement, review pending. Tasks 1.5
(this record), 1.6 (the HID reset wait) and 1.7 (the contract clauses for
an adapter that copies and for ownership at the entry of Complete);
sections 5.1, 5.3 and 7. The maintainers agreed to tasks 1.6 and 1.7.

rdc-usb-dos Phase 7 runs the storage, CD and HID class code of this
repository inside its Windows 3.x enhanced-mode VxD, a host with no
thread (rdc-usb-dos record 0010, sections 20.3 and 21.5). That host
needs the class code to say, per call: in which context it runs, what it
waits on, how its transfers complete and what status and count it
returns. This record answers those four questions from the code.

## 1. What this answers, and what it does not

**Commit.** The record answers at function-drivers branch `0.2.0.0`,
commit `29197a025e7df57632920facd8128fc084bcadb1` (`29197a02`), which
contains task 1.3 and the UAS validator (record 0111). Every
`file:line` below is at that commit and relative to `src/`, except the
references to rdc-usb-dos, which are to its commit `60cb08f4` and
relative to its repository. Nothing is
stated that the code at that commit does not show. A rule that is a
requirement the code makes of its host says so; it is not a design
preference.

**Scope.** The named interfaces: the storage slot layer
(`basic/storage/rdcumssc.h`, `rdcumssl.c`, the hooks of `rdcumssn.h`),
the storage unit core under it (`rdcumsco.c`, `rdcumsun.h`), the CD
command set (`basic/cdrom/rdcucdif.h`, `rdcucdmc.h`, `rdcucdco.c`,
`rdcucdmc.c`) and the HID core (`basic/hid/rdcuhdin.h`, `rdcuhdco.c`),
with the contract headers `include/rdcuclle.h`, `rdcuclsv.h` and
`rdcuclen.h` and the transfer helper `common/rdcuclsx.c`. The UAS core
(`basic/uas`) is outside this record. Both class tables carry NULL
Suspend and Resume (`basic/storage/rdcumsco.c:4142-4146`,
`basic/hid/rdcuhdco.c:2209-2213`); the first link calls neither, so
neither is covered.

**Outside the link.** The enhanced-mode first link calls neither Suspend
nor Resume; rdc-usb-dos's resident APM stop and restart are outside it
(rdc-usb-dos record 0010, section 21.5, `60cb08f4`).

**Not this record's.** rdc-usb-dos owns its `src/adapt` adapter, the
binding and presentation, `AbsentDone`, the drain and kept handling,
the storage and HID glues, `src/common/rdcucdl.c`, the V86 hold and
the fixtures in `tests/win386`; the move of its class pin to
`29197a02` belongs to its release pin work. This record says what the
class code requires of those parts and cites where; it does not design
them. Function-drivers record 0051 and rdc-usb-dos record 0040 carry
the adapter placement agreement of task 1.3.

**Form of the decisions.** Each of the four decisions has options (a)
and (b), (a) recommended. Each is decided under the maintainers'
standing instruction (maintainers: "If agent raises a question or you
need to make a decision, you may take the recommended option and consult
[an independent review] with it."; the words in brackets stand for the
reviewing tool the instruction names, which this repository does not
name): the recommended option is taken, pending that review, and is not
a pick of the maintainers. The four decisions are roadmap questions
1458 to 1461. Where the code does not
satisfy what the DOS host needs, section 7 says so and names the
smallest change as its own task.

## 2. The two commits

rdc-usb-dos's checked-out class pin is `1c21f9df`, on the branch
`dos-keylog-pin`. It and `29197a02` have no common ancestor: each line
is its own sequence of release squashes. The differences that touch the
four questions:

| Part | Difference at `29197a02` | Effect on the answers |
|---|---|---|
| `include/rdcuclen.h` | The contexts paragraph says "on one thread at a time for an instance, ordinarily the executor" (19-22); the earlier text said "on the executor that runs Work". Attach says that on failure the pipes close, the host drops the timer and kept transfers follow the ownership rules of `rdcuclle.h` (169-176); the earlier text said a failed Attach leaves no pipe open and no memory held. Detach names late handback (177-183). | The executor is no longer stated as fixed; a failed Attach may leave memory that holds a kept transfer. No entry's code changes. |
| `include/rdcuclle.h` | Statuses -17, -18 and -19 (141-143); the late handback paragraph (280-285); the ownership sentence names RDCUCL_E_KEPT_PENDING (299-301). | Decision 3. |
| `common/rdcuclsx.c`, `.h` | `RdcuClSyncTransferEx` and a `submitted` flag; performance-trace lines under `RDCU_IOS_PERF` only. | Same waits and statuses; `RdcuClSyncTransfer` keeps its behaviour. |
| `basic/storage/rdcumssl.c`, `rdcumssc.h` | NT 3.x and 4.0 placeholder state (`PhSeen`, `PhAttention`, `PhDeferred`); `SCSI_SLOT_INFO.Pad` is `PlaceholderSeen`, same size; a poll clause that needs `PhParts` non-zero, a unit that is a disk and no ready medium (`SlPoll`, 208-210; it does not test the slot's `Ph`), and placeholder flags changed by `SlotToUnit` (`PhDeferred` cleared when data moved, 250-254), `ExecuteOnSlot` (`PhSeen`, `PhAttention`, 741-750), `SlReadyMedium` and `SlRestorePlaceholder` (503-525), `PhEnd` (611-617), `RdcuMsUnitLeft` (1133-1151) and initialized by `UsbScsiPlaceholder` (530-546). The attention for a medium a file system may still hold mounted is raised by `SlReadyMedium` after the unit core's call returns (511-526, 1183, 853); at the old pin `RdcuMsUnitArrived` raised it. | Two separate conditions. `PhParts` is written only by `UsbScsiPlaceholder` (`rdcumssl.c:530-546`); `PhSeen`, `PhAttention`, `Ph` and `PhDeferred` change in `ExecuteOnSlot` (742-750, under `Frozen`), `SlReadyMedium` and `SlRestorePlaceholder` (503-525). The attention for a possibly mounted medium is raised only after `UsbScsiFreeze` (907-925; 521-524), with or without a placeholder. Two more differences under a frozen placeholder: at the old pin the media service skipped a slot with both `Ph` and `Frozen` set (`rdcumssl.c:797` at `1c21f9df`), and at the target it visits it, may run device commands and may process a medium change and notify the host (839-859); and at the target an unready disk returns from `SlReadyMedium` before the `MaybeMounted` check, so a frozen arrival's attention can wait until the medium is ready (511-525). DOS's list names neither call; the carry conclusion holds while the DOS glue uses neither a placeholder nor the freeze. |
| `basic/storage/rdcumsco.c`, `rdcumsun.h` | Timed and scoped requests, qualification, asynchronous disk pieces, the host-supplied transport engine, write-dirty tracking (record 0103). | The slot layer sets none of the timed, stamped or asynchronous request flags (`rdcumssl.c:224-256`). Changed functions with an effect on the slot path: `CompleteFromDevice` (timed statuses only), `SlotReadWrite` (dirty tracking; the 64 KB retry now needs the command dispatched), `UnitQuiet`, `RdcuMsFlush` (an ejected unit with a write after the eject is flushed; DATA PROTECT 27h/00h-02h on a clean unit is success), `RdcuMsRemove` (the same ejected-dirty rule), `BotCommand` and `CbiCommand` (native submission evidence: the slot layer receives none as a field, but the storage core uses it for the 64 KB retry and for the dirty accounting that decides later flush and removal, `rdcumsco.c:1452-1464`, 1994-2018, 2032-2039, 3086-3094; the order of `BotResetRecovery`'s steps is unchanged), `UnitRun`. `SlotPassThrough`, which a request reaches only for the commands `UnitExecute` sends as one command (the predicate: READ CAPACITY; MODE SENSE(10) and MODE SELECT(6) of a unit that is not a disk, 2284-2299; START STOP UNIT, PREVENT ALLOW MEDIUM REMOVAL, SYNCHRONIZE CACHE and VERIFY(10), 2300-2321; any other op code, 2322-2324; and a READ or WRITE whose block count is 0, whose data length is 0, or whose data length is not a multiple of its block count, 1934-1937; READ and WRITE variants otherwise take `SlotReadWrite`, so the cooked CD READ(10) is subject to the `SlotReadWrite` exceptions and raw READ CD to this one: `rdcumsco.c:2248-2324`, 1934-1937), also marks a write-class command dirty before dispatch and restores the flag conditionally (`rdcumsco.c:1791-1807`, 1849-1867), so a pass-through can change the later result of `UsbScsiSync` and `UsbScsiRemove`; the retry gate tests the core's own dispatch evidence, which for CBI is the conservative assumption that a control request was submitted before the lower call is made (431-438, 1020-1031, 1452-1459), and for Bulk-Only the accepted command block (698-700). `UsbScsiSync` reaches the changed flush; `UsbScsiRemove` returns before the unit core on a prepared slot (`rdcumssl.c:1056-1060`), so the already-ejected change of `RdcuMsRemove` (3212-3214) is not reached through that entry; the visible change in `UsbScsiRemove` is that `RdcuMsFlush` now counts a DATA PROTECT answer on a clean unit as success (3132-3137), where the flush failed and the removal stopped before unlock and eject at the old pin. The sync helper has an optional performance path through `RdcuIoPerfSubmit` under `RDCU_IOS_PERF` (`rdcuclsx.c:72-77`), not built for DOS. The split limit takes `XferCeiling` when it is not 0 (`SlotReadWrite`, 1907); only `RdcuMsUnitLimitXfer` sets it (`rdcumsco.c:2787-2796`) and DOS does not name it; if set, `UsbScsiGetSlot.MaxXfer` shows the ceiling (2778; `rdcumssl.c:952`). |
| `basic/hid` | `rdcuhdco.c`, `rdcuhdin.h`, `rdcuhdtp.c`: comment lines only. | None. |
| `basic/cdrom` | `rdcucdco.c`, `rdcucdif.h`: comment lines only; `rdcucdmc.c`, `.h` unchanged; `rdcuomc.c`, `.h` added (not named). | None. |

Which answers carry to `1c21f9df`:

- HID: every answer about the core's own code carries; the code is the
  same. CD: the command set's code is the same and its answers carry
  as local results; what its callers see through `cd_packet` is the
  slot layer's status and count (`rdcucdl.c:117-134` of the pinned DOS
  link), so a CD answer that depends on a storage result carries only as
  far as that storage result does (below), and only if DOS takes the
  slot-only path. What does not carry is the contract text around them:
  the drain text gained the late handback paragraph, and the three
  statuses are absent at `1c21f9df` and present on the release line since
  0.1.2.0 (`f3bf9808`) and at `29197a02` (section 5.3).
- Storage, carried because the function text is identical in both
  commits: `UnitExecute`, `MscAttachLun`, `RdcuMsUnitWork`, `SlotPoll`
  (the unit core's), `MscFree`, `MsClResetBegin`, `MsClResetRestore`,
  `MsClResetEnd`, the class table and match row (`MsClWork` changed in
  its worker branches, `Xport`, `Attaching` and the qualification pass,
  none of which a slot-only host reaches: its pass finds an empty queue
  and returns RDCUCL_WORK_IDLE), and every
  `RdcuClSleep` call (the one in `CbiResetWait` takes its length from
  `MscStageLeft`, which returns the same value when no timed request is
  running, as the slot layer never starts one) and the constants
  `MSC_STAGE_MS`, `MSC_PIPE_MAX`, `MSC_CMD_MAX`, `MSC_RESET_WAIT_MS`
  and `CBI_RESET_MS`. The slot layer's mapping of a request's status
  (`SlotToUnit`) is the same apart from lines that keep placeholder
  state.
- Storage, not carried without a re-read: the status and count of
  `RdcuMsFlush` and `RdcuMsRemove` in the ejected-after-write and
  DATA PROTECT cases, the Dirty flag, the 64 KB retry's condition,
  the slot layer's `SlPoll` and arrival attention (above), and
  everything involving timed requests. The statuses of `RdcuMsFlush`
  and `RdcuMsRemove` are what changes there; they return a status and no
  count. Line numbers differ between the pins in the files that changed;
  use the lines cited here at `29197a02` (a file such as `rdcucdmc.c` is
  unchanged and has the same lines).

## 3. Decision 1: the class entries and their contexts

### 3.1 The rules the contract states

- Every entry but Deferred is a work entry: called outside every lock,
  on one thread at a time for an instance; it may wait through
  `RdcuClSleep` and `RdcuClEventWait`, which a host with no thread
  serves on the calling entry's own stack (`include/rdcuclen.h:19-29`).
  The deferred entry of the instance may run inside such a wait, never
  a work entry (`include/rdcuclsv.h:138-140`).
- The host stops admitting Deferred when the detach begins and waits
  for a Deferred already running to return before it enters Detach;
  completions of the instance's transfers continue until its pipes are
  closed (`rdcuclen.h:30-41`).
- Deferred is never inside another Deferred of the instance and never
  once the host has begun to detach it; a run asked inside Attach is
  made only after Attach has returned RDCUCL_OK (`rdcuclen.h:30-47`;
  `rdcuclsv.h:187-195`).
- The instance's lock is not reentrant and no core holds two instances'
  locks at once (`rdcuclsv.h:34-39`). `RdcuClXferSubmit` never waits and
  is called in work or deferred context with the lock released
  (`rdcuclle.h:428-437`); the pipe operations that wait are those of
  section 4.5.
- With the instance's lock held a core calls only `RdcuClUnlock`,
  `RdcuClClockMs`, `RdcuClStall`, `RdcuClEventSet`, `RdcuClEventReset`,
  `RdcuClWakeWork`, `RdcuClTimerAt` and `RdcuClLogLine`, and no lower
  edge operation (`rdcuclsv.h:34-40`).
- A reset (`RdcuClDevReset`) runs ResetBegin, ResetRestore and
  ResetEnd of every instance bound on the device inside the call, on
  the calling thread; for the calling instance they are nested inside
  its own suspended work entry, for a peer beside whatever the peer
  runs or has parked; no other work entry of an instance is entered
  inside its reset entries; a detach due meanwhile waits until the
  reset has returned (`rdcuclen.h:48-83`; `rdcuclle.h:505-551`).

- The reset in three steps (`rdcuclle.h:505-545`): the gate marks every
  pipe of the device draining, so every submit is refused
  RDCUCL_E_REFUSED; each function's ResetBegin runs, the caller's last,
  and inside it only the function's own `RdcuClPipeCancel` and
  `RdcuClPipeClose` pass the gate, every other operation answering
  RDCUCL_E_BUSY; every pipe is drained and closed, the port reset (a
  cycle instead has the device leave and the instance detached) and the
  configuration set again; each function's ResetRestore runs, still
  gated, in the order bound, the first failure ending the restores;
  the gate is lifted and each function's ResetEnd runs with the result,
  after a failure too, so a ResetBegin entered is always followed by its
  ResetEnd (`rdcuclen.h:72-83`); on RDCUCL_OK a function's transfers are
  admitted again, on a failure it closes what it has, so the lifted gate
  is not permission to resume data I/O after a failed reset (`rdcuclle.h:529-537`). Read-only operations (`RdcuClVersion`,
  `RdcuClDevInfo`, `RdcuClDevQuery`, `RdcuClStreamsQuery`) pass at every
  step; in the restores `RdcuClIfSelect`, `RdcuClPipeOpen`,
  `RdcuClDevControl` and `RdcuClStreamsOpen` pass too (`rdcuclle.h:529-545`).
  A failure of the first stage, a kept transfer included, skips the
  restores, and a kept transfer keeps the port from being reset. A reset
  the host makes itself runs the same entries through the adapter's reset
  upcalls (`rdcuclen.h:66-71`). The reverse of the detach rule holds as
  well: once the host is about to enter Detach, no reset of the device
  begins until the instance is unbound, so no reset entry is entered once
  Detach has been (`rdcuclen.h:72-84`); the host fences the admission of a
  reset as it fences Deferred. The reconfiguration puts every interface
  at alternate 0 before the restores (`rdcuclle.h:524-533`). A detach
  that falls due during a reset is made once the reset has returned, its
  beginning may be marked meanwhile, and a cycle runs no reset entries:
  the device's absence, which a cycle brings, is where Detach may be
  entered for any absence (`rdcuclen.h:72-84`). A call the gate refuses
  (`RdcuClPipeClose` answering RDCUCL_E_BUSY, nothing done, the handle
  still valid, `rdcuclle.h:421-424`) is not a drain that acted. Deferred
  may run beside the reset entries, under the instance's lock
  (`rdcuclen.h:63-66`).
- `RdcuClTimerAt` keeps the earliest asked run only, never runs it
  early, cannot cancel it, takes at most `RDCUCL_TIMER_MAX`, does nothing
  once the detach has begun, and an ask inside an Attach that fails is
  never run (`rdcuclsv.h:186-200`; `rdcuclen.h:42-47`).

None of the cores named here calls `RdcuClDevReset`, `RdcuClXferCancel`,
`RdcuClIfSelect` (storage calls it only when `Alt` is not 0, and `Alt`
is always the alternate 0 descriptor's, `basic/storage/rdcumsco.c:3559`,
`4015-4016`), `RdcuClStreams*`, `RdcuClBusFrame`, `RdcuClDmaAlloc` or
`RdcuClTimerAt` (storage). A device reset therefore comes to these
cores only from the adapter or from another core bound on the same
device.

### 3.2 Bind and presentation

| Core | Match row | Attach refuses with |
|---|---|---|
| Storage `RdcuMsClass` | One row, Fields = class, class 08h, any subclass and protocol (`rdcumsco.c:4128-4130`, `4143`). | RDCUCL_E_PARAM: `RdcuClDevInfo` failed or no alternate 0 descriptor of the interface (3525-3527); protocol other than 50h, 01h or 00h, which refuses UAS 62h (3529-3534); no bulk IN or no bulk OUT endpoint (3450-3452). RDCUCL_E_NOMEM (3537, 3557). Any pipe open status; the pipes already opened are closed (3561-3565, `MscFree` 3483-3488). After the units' probe the result is read from the core's flags under the lock, `Kept` first: RDCUCL_E_FAILED when a transfer was kept, else RDCUCL_E_GONE when `Gone` is set, else RDCUCL_OK (3604-3612). `Gone` is set only by `MscSeen`, for a lower edge status RDCUCL_E_GONE or a wait the probe saw answer CANCELLED (291-305; the readiness sleep passes its CANCELLED to `MscSeen`, 3319-3322); the host's mark that the detach has begun changes how the waits answer (`rdcuclen.h:30-40`) and writes no flag of the core. So an Attach during which the departure began, but whose probe made no wait or saw no answer of it, returns RDCUCL_OK, and the host still owes that instance its Detach. A unit that answers no INQUIRY or is not a present device is simply not announced (3278-3294). |
| HID `RdcuHidClass` | One row, class 03h, any subclass and protocol (`basic/hid/rdcuhdco.c:2204-2206`, `2209-2213`). | RDCUCL_E_PARAM: `RdcuClDevInfo` failed, no interface descriptor or no interrupt IN endpoint (1479-1500), no kind taken (1540-1543). RDCUCL_E_NOMEM (1531, 1547, 1623; the last closes the pipe, 1618-1622). The PenPartner mode status (1566-1573). The pipe open status (1612-1617). A failed first submit does not fail Attach (1638-1641); Work arms the pipe again. |
| CD command set | None: it is not a class table. DOS binds a CD to the storage unit whose INQUIRY type is 05h; the unit's type reaches DOS in `SCSI_SLOT_INFO.DeviceType` (`rdcumssl.c:939`). | Not applicable. |

The host compares the match rows and gives the first interface of a
function to Attach (`rdcuclen.h:107-118`, `169-176`).

Which interface descriptor each core reads, and the alternate it needs
selected. `RdcuClPipeOpen` takes an endpoint of a selected alternate
(`rdcuclle.h:406-416`), and neither core selects an alternate at Attach.
Storage takes the interface descriptor with the given number and
`bAlternateSetting` 0 (`MscFindIf`, `rdcumsco.c:3464-3478`, called with
`Alt` 0 at 3525) and opens bulk and interrupt endpoints found after
it, before the next interface descriptor (`BotCbiSetup`, 3432-3459;
`RdcuClUtFindDesc` stops at an interface descriptor,
`common/rdcuclut.c:128-140`). HID takes the first interface descriptor
with the given number in the configuration, whatever its
`bAlternateSetting` (`HidFindIf`, `rdcuhdco.c:1372-1386`, used at 1479),
and the first interrupt IN endpoint after it in the same way (1490-1500),
then opens it (1612-1617). So DOS presents each interface to Attach at
alternate 0, as `SET_CONFIGURATION` leaves it, and for HID the first
interface descriptor of that number in the configuration copy must be
alternate 0's: the reconfiguration of a device reset puts every interface
at alternate 0 (`rdcuclle.h:524-533`), and HID reopens the endpoint it
saved at Attach (`h->Ep`, 1557; `HidOpenIn` from ResetRestore,
1743-1746, 1359-1368), which must be an endpoint of the restored
alternate. A device whose first-listed descriptor of a HID interface is
not alternate 0 is outside what the HID core supports at this commit; DOS
refuses it at bind or shows that its supported devices list alternate 0
first.

HID keeps a pointer
to its endpoint descriptor inside the configuration and reopens the pipe
through it at ResetRestore (`rdcuhdco.c:1493-1499`, 1551-1557,
1743-1746); the configuration is the lower edge's read-only copy, valid
until Detach or a cycle, and the exact interface set limits pipe opens
and selects (`rdcuclle.h:170-182`, 406-416). So the copy and its
endpoint descriptors must stay valid across a port reset; storage reads
`RdcuClDevInfo` again at its restore (`rdcumsco.c:4005-4014`).

Storage makes one instance per interface and one unit per logical unit
(GET MAX LUN only for protocol 50h, `rdcumsco.c:3586-3593`); each unit
is announced to the host by `RdcuMsUnitArrived`, from inside Attach
(3382), with no lock held.

### 3.3 What each entry calls

Storage (`RdcuMsClass`):

- Attach (`MsClAttach`, 3512-3613), work: `RdcuClDevInfo`,
  `RdcuClMemAlloc`, `RdcuClEventInit` (through `RdcuClSyncInit`, 3549),
  `RdcuClPipeOpen` for bulk IN, bulk OUT and, for CBI with interrupt
  (protocol 00h) when an interrupt IN endpoint is found, the interrupt
  pipe, each with `Transfers` 1, `MaxPackets` 0,
  `Interval` 0 and `MaxLength` 0x8000 (bulk) or 0x400 (interrupt)
  (3421-3461, constants 80-81); `RdcuClConfigGet` with the setting
  index `MSC_SET_MAXKB` (3569): the core passes an index, and the host
  resolves it to the name `RdcUsbStorageMaxTransferKB` from the class's
  settings table (`RdcuMsSettings`, 4122-4126; `rdcuclen.h:134-144`); `RdcuClDevControl` for GET MAX
  LUN (1000 ms, 3589) and the serial string descriptor (1000 ms, 3395);
  per unit the synchronous commands of `MscAttachLun` (3257-3383) and
  `RdcuClSleep` of 100 ms in its readiness loop (3319). A CBI probe sends
  its command blocks as class control requests of 5000 ms
  (`CbiCommand`, `MscCtl`, 1020-1025; the ordinary stage default of
  20,000 ms, 83 and 3548, is for the data and status stages), and a failed probe stage reaches the
  transport recovery, which sends pipe cancels and resets and the
  Bulk-Only or CBI class reset (447-455, 546-578, 864-907). The lower edge
  must therefore accept a bulk pipe whose `MaxLength` is 32,768; the
  core does not query `RDCUCL_Q_MAX_TRANSFER`.
- Detach (`MsClDetach`, 4049-4056), work: sets Gone under the lock, then
  `MscFree` (3483-3508): `RdcuClPipeClose` of each open pipe (a drain),
  `RdcuMsUnitLeft` for each standing unit, every queued
  `RdcuMsSubmit` request answered `RDCUMS_S_NO_DEVICE` through its own
  Complete, and the memory freed unless a transfer was kept (3502-3504).
- Work (`MsClWork`, 3927-3962), work: the `RdcuMsSubmit` queue, the
  qualification pass (only after a host calls `RdcuMsStartQualification`)
  and the media work of units whose host asked for it by
  `RDCUMS_POLL_WORK` (3880-3923). The slot layer does not set that flag
  (`rdcumssl.c:211-217`) and does not use the queue, so with the slot
  layer alone Work finds nothing, returns RDCUCL_WORK_IDLE and asks no
  time. The media work is the slot layer's service (section 3.5).
- ResetBegin, ResetRestore, ResetEnd (3977-4044): section 3.4.
- Deferred, Suspend, Resume: NULL.

HID (`RdcuHidClass`):

- Attach (`HidClAttach`, 1460-1642), work: it allocates and frees ordinary
  memory (the instance, the input buffer, a report descriptor held while
  it is parsed, the parser and mode state: `RdcuClMemAlloc` and
  `RdcuClMemFree`, work or deferred, lock not held, never waiting,
  zeroed and not paged, `rdcuclsv.h:71-79`; 1516-1532, 1545-1550,
  1612-1623); storage relies on the same allocation (`rdcumsco.c:3535-3553`,
  where it clears its unit array itself and the rest by the allocation's
  zeroing). A boot keyboard (subclass 1,
  protocol 1) takes the boot path before any report descriptor is read; a
  boot mouse (subclass 1, protocol 2) is the fallback when the report
  descriptor gave no kind (1503-1538); `RdcuClDevInfo`,
  `RdcuClDevQuery(RDCUCL_Q_MAX_CONTROL)` (1490; no answer, or above
  0xFFFF, is taken as 0xFFFF, and a report descriptor longer than that
  is not read, so the interface may fall back to the boot protocol's
  kinds, 1512-1538), `RdcuClDevControl` for
  GET_DESCRIPTOR of the report descriptor (1521), SET_PROTOCOL (1560),
  SET_IDLE (1565), the PenPartner mode (1241-1264), up to three of a touchpad's feature reports, sent only for positive
  lengths (`PtpSetMode`, 1222-1232) or a digitizer's read and write (1272-1308),
  each 1000 ms; `RdcuClConfigGet`
  with the setting indexes `HID_SET_TOUCHHOLD` (1446) and
  `HID_SET_INTERVAL` (1580), which the host resolves to
  `RdcUsbHidTouchHoldTime` and `RdcUsbHidMouseInterval` from
  `RdcuHidSettings` (2197-2202; `rdcuclen.h:134-144`), each asked only
  when the kind taken is `HID_MOUSE`, never for `HID_TOUCHPAD` or a
  keyboard; `RdcuClPipeOpen` of the interrupt IN endpoint
  with `Transfers` 1, `MaxLength` the buffer size (8 to 1024) and
  `Interval` 0 by default, or the setting (1 to 32 ms) given in `bInterval`
  units: as is at low and full speed, and encoded as a power of two of
  125 us at high speed and above (1577-1593; `rdcuclle.h:343-355`);
  `MaxPackets` 0 (1359-1368). The buffer size is the
  endpoint's packet size up to 1,024, raised for a long report of a
  non-boot mouse to a whole number of packets up to 1,024 (1597-1610);
  the pipe's `MaxLength` and the allocation have a floor of 8 bytes
  (1364, 1618) and the transfer submitted has the unfloored size
  (1165-1168). The first
  `RdcuClXferSubmit` (1638); `RdcuClWakeWork`.
  `RdcuHidPadAllowed` is called from Attach (1410), work, lock not
  held.
- The calls the DOS glue makes: `RdcuHidSetLeds`, `RdcuHidSetTypematic`
  and `RdcuHidInfo` are called in any context, work or deferred and never
  a hardware interrupt, the instance's lock held or not
  (`rdcuhdin.h:74-93`; `rdcuclsv.h:29-31`). `RdcuHidSetLeds` stores the
  wanted state without the lock and calls `RdcuClWakeWork`
  (`rdcuhdco.c:1991-1995`); `RdcuHidSetTypematic` writes each of two fields without the lock only
  when its argument is in range (2000-2008); `RdcuHidInfo` reads fields fixed at
  attach (2020-2037). None waits.
- Detach (`HidClDetach`, 1803-1819), work: Gone and Paused under the
  lock, `RdcuClPipeClose` (a drain; every completion runs before it
  returns), then the keys and buttons held are let go through
  `RdcuHidKeys` and `RdcuHidPointer`, so those two host calls are also
  made in work context, lock not held (1645-1682; ResetBegin does it
  too, 1719-1720), then the touchpad state is freed and the instance and
  its buffer are freed unless a transfer was kept, in which case those
  two are retained.
- Work (`HidClWork`, 1859-1942), work: it returns RDCUCL_WORK_IDLE at
  once for an instance that is Gone, Paused or Kept (1873-1876), and in
  the same hold takes the reset count `gen` (1879); it takes
  `RdcuClPipeReset` after a stall (1896) and returns on RDCUCL_E_KEPT
  (1903-1904), with no test of `gen` after that call; for a keyboard
  whose wanted lock state differs from the one sent it sends the LED
  output report as a control transfer of 1000 ms (1912-1913, 1313-1326,
  1212-1215) and then, inside that branch only, compares `ResetGen` with
  `gen` and returns, asking a wake, if a reset began since the entry
  began (1915-1925). A reset during the `RdcuClPipeReset` is therefore
  not seen before the LED request, and a Work entry that takes no LED
  branch reaches the arm with no test of `gen` at all; `HidArm2` itself
  tests only the flags of the moment, `Paused` among them, under the lock
  (1153-1159): during a reset that has begun and not ended it returns
  RDCUCL_OK with nothing armed, and a reset that has already ended is not
  seen. Then it
  tries `RdcuClXferSubmit` through `HidArm2` (1140-1185, 1934). Two
  retry times are set: 100 ms on after more than 20 errors, only while it
  processes `NeedService` with no retry pending (1880-1887); and 10 ms on
  after any `HidArm2` result other than RDCUCL_OK, whatever the status
  and whatever `NeedService` says (1934-1940).
  Both are tested against the clock sampled when the Work entry began
  (1865, 1927-1931), so after a `RdcuClPipeReset` or an LED request they
  may already be due. The contract lets the host call Work "at or after
  `*not_before`, or sooner on a wake" (`rdcuclen.h:149-155`), so the host
  need not call it at the exact time; the host must call it, or the pipe
  is not armed again from Work, though a successful completion also
  arms it directly (1083-1109).
- Deferred (`HidClDeferred`, 1965-1988): `RdcuHidRepeatAllowed`, the
  key repeat through `RdcuHidKeys`, the touchpad and touch screen ticks,
  `RdcuClTimerAt` (216, from `HidAskTimer`, 187-217, which is also
  called from the completion, 1105). It takes the instance lock and
  never waits.
- The completion `HidDone` (1067-1129): lock, `RdcuHidKeys`,
  `RdcuHidPointer`, `RdcuHidRepeatBegins`, `RdcuClTimerAt`,
  `RdcuClXferSubmit` of the same transfer again, `RdcuClWakeWork`.
  It waits for nothing.
- ResetBegin, ResetRestore, ResetEnd (1698-1769): section 3.4.

CD command set: it has no entries and calls no service of `rdcuclsv.h`.
Its calls reach the host through two hooks: the packet function
(`RDCU_CD.packet`, `basic/cdrom/rdcucdif.h:46`, `50-66`), called by every
`RdcuCd*` function that sends a command, and the clock
(`RDCU_CD.clock`), read by `RdcuCdReady`, also on a cache hit
(`rdcucdco.c:89-125`). Every access to a drive's state is to be
serialized per drive, including the paths that send no packet; a call
that can send a packet is a work-context call. The context of the call
is the context of the function that called it. In rdc-usb-dos that is the CD link's worker
pass, whose packet function calls `UsbScsiExecute` (rdc-usb-dos
`src/common/rdcucdl.c`, read, not owned here); the contexts of
`UsbScsiExecute` are those of section 3.5.

### 3.4 The three reset entries and the nested exception

Storage:

- ResetBegin (`rdcumsco.c:3977-4001`): sets Resetting and moves
  `ResetGen` under the lock; when a command is in hand (`InCmd`) it
  cancels each open pipe of the three (`RdcuClPipeCancel`, the calls the
  gate lets pass; a null handle makes no call, 447-450) and then sleeps in `RdcuClSleep(10)` turns, at most
  `MSC_RESET_WAIT_MS` = 2000 ms, until the command leaves; then it
  closes each pipe that is open (`RdcuClPipeClose`, with a null-pipe
  guard, 3405-3418). The comment at 3971-3976 says that on a host with
  no thread the command in hand is parked beneath this call and leaves
  after it, touching no pipe: a command that crossed a reset is meant
  to send nothing more. That holds only where the code tests
  `MscResetting` (318-325); I2 lists where it does not.
  Consequence for a no-thread host: when a command is parked beneath,
  ResetBegin makes all 200 sleeps of 10 ms (2000 ms requested, plus the
  time of the three cancels and the closes; fewer if a sleep answers
  CANCELLED), because the parked command cannot run before the reset
  returns. The loop has a count bound and it ends; the drains inside
  it have the lower edge's length.
- ResetRestore (4003-4020): `RdcuClDevInfo`, the identity string read
  (1000 ms control), the interface check, `RdcuClPipeOpen`s through
  `BotCbiSetup`. It answers RDCUCL_E_KEPT, RDCUCL_E_GONE or the failing
  status.
- ResetEnd (4022-4044): on either outcome each standing unit whose
  device reports a removable medium has its generation moved and is
  marked for a rescan (`UnitChanged`, 1603-1610); the media are read
  later, by the disk-only media work (`RdcuMsUnitWork`, 3004-3048): an
  optical unit takes the reset's generation through the request watch
  (2150-2160, 2233-2243) and is not rescanned; a disk is rescanned
  whether or not an interval is set, and a prepared disk skips the
  rescan but can still reach the periodic poll first. The next request of such a unit
  that is not INQUIRY, REQUEST SENSE or REPORT LUNS (these pass the
  watch, `rdcumscw.c:41-50`) and is not answered locally first (a
  prepared unit, `rdcumsco.c:2233-2236`) is answered UNIT ATTENTION
  06h/28h and not sent, while the system has not been told
  (2196-2243). The generation and the rescan mark are written by
  `UnitChanged` with no lock held (4028-4034, 1603-1610), and the media
  work reads `Rescan` with no lock either (3016); the two do not run at
  once only because the host serializes the instance's calls (section
  3.5). On a failed reset ResetEnd then closes the pipes and leaves
  Resetting set; on success it clears `Recover` with no lock held (4039),
  then clears Resetting and calls `RdcuClWakeWork` under the lock
  (4040-4043).

HID:

- ResetBegin (`rdcuhdco.c:1698-1721`): Paused and `ResetGen` under the
  lock, then **a loop with no bound**: `while (busy)`, one
  `RdcuClSleep(1)` per turn and a 100 microsecond `RdcuClStall` when
  the sleep does not answer ELAPSED, until `h->PipeUsers` is 0
  (1711-1718). Once the detach has begun every sleep answers CANCELLED at
  once (`rdcuclsv.h:126-135`), so the loop is then the 100 microsecond
  stall and the test, with no bound and no sleep. After the loop it
  closes the interrupt pipe (`HidCloseIn`, 1719; a drain, a keep noted,
  1686-1693) and lets go the keys and buttons held (`HidReleaseInput`,
  1720). `PipeUsers` has two kinds of holder. `HidArm2` raises it for the
  length of one `RdcuClXferSubmit` call (1161-1176), whoever calls
  `HidArm2`: Work (1934), Attach (1638), a successful ResetEnd (1767) and
  the completion `HidDone` (1108), which may itself run inside a lower
  edge wait of any work entry (`rdcuclle.h:228-232`); the submit never
  waits (`rdcuclle.h:428-437`), but that alone does not show that no reset
  can begin inside it: that needs the adapter's submit never to park the
  stack and never to begin a reset or run a class entry. `HidClWork`
  raises it for the length of `RdcuClPipeReset` (1889-1902), which may
  wait (`rdcuclle.h:498-503`). On a host with no thread, if a reset begins
  while a holder is suspended beneath it on the same stack (the Work
  entry inside `RdcuClPipeReset`, or a `HidArm2` whose submit has parked),
  `PipeUsers` cannot return to 0 before the reset returns, because only
  that suspended holder's own return lowers it, and the loop does not
  end. This is the one entry of the three cores whose exit needs a
  suspended frame beneath it to make progress: incompatible requirement
  I1, section 7. A bound on the loop ends the wait but leaves the parked
  holder borrowing a pipe handle that ResetBegin then closes, and its late
  result stored into the instance (a keep from `RdcuClPipeReset`, or
  `Active` cleared after a refused submit, 1172-1176); section 7 says what
  that needs.
- ResetRestore (1724-1754): SET_PROTOCOL for a boot subclass, SET_IDLE
  (1000 ms each), the PenPartner mode for that tablet, the touchpad or
  digitizer mode (`HidModes`, 1301-1308, 1743), `RdcuClPipeOpen`
  (`HidOpenIn`, 1744). It answers RDCUCL_E_GONE or RDCUCL_E_KEPT before
  any request (1730-1731), and the failing status of SET_PROTOCOL,
  SET_IDLE, the PenPartner mode or the pipe open (1732-1747); the
  touchpad's feature writes and the digitizer's read and write discard
  their results (`PtpSetMode`, 1222-1232; `DigiSetMode`, 1272-1296), so
  a failed mode write does not fail the restore.
- ResetEnd (1756-1769): on failure it closes the pipe and stays
  Paused "until a successful retry or removal"; on success it clears
  Paused, submits again and wakes Work.

A reset asked from inside these entries answers RDCUCL_E_BUSY and no
core here asks one. No other work entry of the instance is entered
inside them. What the cores lock is the reset's own state: storage
writes `Resetting` and `ResetGen` under the lock and reads them, with
`InCmd` and `CmdGen`, under it (3979-3986, 4040-4043; `MscResetting`,
318-325); HID writes `Paused` and `ResetGen` under it and reads them
there (1703-1709, 1764-1766, 1873-1879, 1915-1918). The header asks a
core to guard what a reset running beside a work entry shares with it
(`rdcuclen.h:48-65`); that is not a statement that every access is
locked: storage's `UnitChanged` and the clearing of `Recover` above,
and HID's restore writing `LedSent` and the error counts under the lock
but its mode writes with none, rely on the host's serialization of the
instance (section 3.5) as much as on the lock.

### 3.5 The storage slot layer and the unit core under it

The slot layer is one image-wide table (`Slots[]`, `SlBuf`,
`SlArrivals`, `QueueHead`) with no lock but the queue's
(`rdcumssl.c:90-101`); "one executor for the image enters it"
(`rdcumssl.c:10-12`). Its calls:

| Call | Context and what it requires | Where |
|---|---|---|
| `UsbScsiInit` | Work; once, before the first attach. Reads `RdcuMsSlConfig("RdcUsbStorageMaxDisks", 4)` (8 in a WDM build) and holds the answer to 1..8 in `UsbScsiSlotCount`. The variable is 4 before the call. | `rdcumssl.c:888-905`; `rdcumssn.h:66`, 82-84 |
| `UsbScsiPollMs`, `UsbScsiFixedMode` | Variables read where `SlPoll` is called (195-218; the requests that reach the unit, the media passes, arrival and `SlotScan`), not at set time; `UsbScsiPollMs` gives a minimum gap between eligible polls, and the host is responsible for the service frequency it needs. `UsbScsiPollMs` is set "before the first attach". DOS does not name `UsbScsiFixedMode`; it is 0. | `rdcumssc.h:111-114` |
| `RdcuMsSlAttachBegin` | Work, before the storage Attach: clears the arrival list. | 1220-1223 |
| `RdcuMsSlAttachEnd` | Work, after Attach has returned, also after an Attach that announced units and then failed: counts each arrived unit's partitions (device reads), logs, and calls `OsScsiMediaChange` for each only if `UsbScsiFreeze` was called; then the departures. | 1173-1199, 1225-1229 |
| `RdcuMsSlDetachEnd` | Work, after Detach has returned: logs and calls `OsScsiMediaChange` for each slot let go; no device command. | 1202-1213, 1231-1234 |
| `UsbScsiQueue` | Any context (`rdcumssc.h:157-161`): puts the request on the queue under `RdcuMsSlLock` and calls `RdcuMsSlWake`. A caller on another thread uses it (an `Internal` 4 request for a snapshot is such a request, interpreted by `UsbScsiExecute` on the executor, not a second thread-safe entry), rather than calling `UsbScsiExecute`. Not on DOS's list. | `rdcumssl.c:816-830, 775-795, 864-881`; `rdcumssc.h:157-164` |
| `RdcuMsSlService` | Work: runs the queued requests one at a time through `UsbScsiExecute`, calling each request's Complete if it has one; when the queue is empty at the check after the loop, the media work of every slot in order (the check is a read of `QueueHead` after the dequeue loop has left its lock, and a request inserted between the empty dequeue and that check suppresses the media pass, 864-886). It has no yield point or quota: it runs every request queued, those queued while it runs included, and then every slot; its length is the sum of the commands it runs (section 4.2). | 864-886; 835-862 |
| `UsbScsiExecute` | "Worker context" (`rdcumssc.h:118`). Runs the request to its end before returning and returns TRUE on every path of this commit (697-759, 761-814); it never calls `r->Complete`: only `RdcuMsSlService` does. The FALSE ("completes later") of the header is not produced. | `rdcumssl.c:761-814` |
| `UsbScsiSync`, `UsbScsiRemove` | Worker context, "nothing else running on the device". | 992-1004; 1043-1068 |
| `UsbScsiSlotPresent`, `UsbScsiGetSlot` | Work, lock not held: both call `RdcuMsUnitInfo`, which takes the instance lock and is not for deferred context (`rdcumsun.h:27-28`, `rdcumsco.c:2747-2785`). `UsbScsiGetSlot` does not check `Slot` (927-929): 0 to `SCSI_MAX_SLOTS` - 1 only. `UsbScsiSlotPresent` answers 0 out of range (972-974). From another thread only the snapshot request (`Internal` 4) is allowed (`rdcumssc.h:119-120`). | 927-958; 968-980 |
| `RdcuMsSlLock`, `RdcuMsSlUnlock` | The host's. Taken in `UsbScsiQueue` (821-828) and in the service's dequeue (867-875), "from any context and never held long" (`rdcumssc.h:157-160`); between them the layer touches the queue pointers only. | |
| `RdcuMsSlWake` | The host's. Called by `UsbScsiQueue` after the unlock (829): the executor must then run `RdcuMsSlService` soon. Never called if no one calls `UsbScsiQueue`. | |
| `RdcuMsSlDevice` | The host's. Called with the handle an instance was attached with, from `UsbScsiGetSlot` (943), the no-free-slot line (1109) and the arrival line (1191): the number is `SCSI_SLOT_INFO.DevIndex` and the log's device number. The header states no timing; the code calls it in work context, not under a lock. | |
| `RdcuMsSlConfig` | The host's (`OsGetConfig`, `rdcumssn.h:66`, declared 82-84), called only by `UsbScsiInit` (`rdcumssl.c:888-905`); it takes a name and a default and returns a value, no status; the layer bounds any value to 1..8. `UsbScsiSlotCount` then limits the targets a request may name (770-771), the slots an arrival may take (1085-1106) and the slots the media pass visits (839). | |
| `OsScsiMediaChange(Slot)` | The host's. Called from work, with no lock held, from `RdcuMsSlAttachEnd` (after `UsbScsiFreeze` only), `RdcuMsSlDetachEnd`, `RdcuMsSlService` (when a slot's fixed state changed, 855-858) and `UsbScsiRemove`/`UsbScsiEject` after a newly successful removal (1033, 1064; the already-prepared return at 1056-1059 calls none). The slot layer also calls `UsbNotifyChange`, which expands to `RdcuMsSlChanged` (`rdcumssn.h:65, 78-81`), after arrivals, after each media-service change (even when `Fixed` did not change and `OsScsiMediaChange` was not called) and after a successful eject or remove (`rdcumssl.c:853-859, 1029-1035, 1060-1066, 1183-1189`); the header allows a host with no consumer for it. The slot layer continues with its own state after the call returns, so the hook is to record the change and return, and not to enter the slot layer. A file system still mounted on the slot must re-verify the volume before trusting anything it cached (`rdcumssc.h:139-142`). The media work (`RdcuMsUnitWork`) returns for a unit that is not a disk (`rdcumsco.c:3004`), so a CD's medium is never polled or announced by it; arrival, departure and removal of a CD notify like any slot's. When an Attach that announced units fails, `MscFree` has them leave (`rdcumsco.c:3604-3609`, 3483-3494), so `RdcuMsSlAttachEnd` skips them in its arrival loop and reports them in its departure loop (`rdcumssl.c:1177-1181`, 1202-1213). | |

The unit core's own requirements, which the slot layer passes to its
host:

- One command at a time for the whole instance: all logical units of an
  interface share `Sync`, `Cbw`, `Buf` and the command state
  (`rdcumsco.c:256-262`); a second transfer beginning on a busy sync
  context is answered RDCUCL_E_BUSY (`common/rdcuclsx.c:136-138`), which
  the core would treat as a transport failure and run recovery on.
  So `UsbScsiExecute`, `UsbScsiSync`, `UsbScsiRemove`,
  `RdcuMsSlService`, `RdcuMsSlAttachEnd` and the instance's Work entry
  are serialized per instance by the host.
- No Detach is entered inside a unit-core call; such a call counts as a
  work entry (`rdcumsun.h:24-27`). The host begins the detach first (the
  waits then answer RDCUCL_WAIT_CANCELLED and the call unwinds) and
  enters Detach after the call has returned.
- Notices (`RdcuMsUnitArrived`, `RdcuMsUnitLeft`,
  `RdcuMsMediumChanged`) are made from inside Attach, Detach or
  `RdcuMsUnitWork`, never with a lock held, and ask no command; from
  inside a notice a host calls `RdcuMsUnitInfo`, `RdcuMsSetPoll`,
  `RdcuMsSetAttention` and `RdcuMsKeepSense` only, the ordinary work calls
  being made outside the instance's entries (`rdcumsun.h:24-35`,
  `rdcumssl.c:1074-1168`).
- Media polling: `RdcuMsUnitWork` polls only a unit that is a disk,
  reports a removable medium and has a non-zero interval, and only when
  `now - PollMs >= PollEvery` (`rdcumsco.c:3004-3015`). The interval is
  `UsbScsiPollMs`, lowered to 1000 ms, when it is 0 or above 1000, for a
  slot reported fixed or prepared for removal when `UsbScsiFixedMode` is
  not 0 and, when `PhParts` is set, for a disk unit without a ready
  medium (`rdcumssl.c:195-218`); it is read where `SlPoll` is called: before a request that reaches the
  unit, each media pass of a slot with a unit, in `RdcuMsUnitArrived` and
  at the end of `SlotScan`, which `RdcuMsSlAttachEnd` calls (225-230,
  450-487, 839-848, 1124-1128, 1183-1184); not for requests the slot layer
  answers locally or for an empty slot (697-758); `UsbScsiFixedMode` is
  read there and by `SlotScan`; with `UsbScsiFixedMode` 0 and no
  placeholder, as DOS has them, it is `UsbScsiPollMs`, and 0 means no
  polling. The due time is a minimum gap, not a maximum: the only
  caller that reaches it with the slot layer is `RdcuMsSlService`
  (`MscMediaService`, 835-862), and only when the queue is empty, and it
  reaches a slot after the slots before it. The host must therefore call
  `RdcuMsSlService` often enough that the effective interval is kept
  at the pace it needs, counting the time of the queue's requests and
  of the earlier slots.

### 3.6 The contexts the CD packet path exposes

`RDCU_CD_PACKET` is called inside `RdcuCdCmd` (`rdcucdco.c:47-75`), up
to twice per command: the command, and when it answers 1 (check
condition, no sense given) a REQUEST SENSE of 18 bytes with a stated
timeout of 2000 ms (59). The packet function is given `ms`: the header
lets a transport take longer where ending the command at `ms` would leave
the device in the middle of it, requires the late result to be logged and
counted, requires every stage to be finitely bounded so that the function
always returns, and says the core "keeps no time limit of its own around
the call" (`rdcucdif.h:15-25`). The slot path
does not forward `ms` as a storage deadline: `UsbScsiExecute` takes
none, and the pinned link uses `ms` only to log and count a command that
took longer and delivers its result (`rdcucdl.c:85-116`); its bounds
are the unit core's stage bounds (section 4). `RdcuCdReady` also reads
the host's clock, `RDCU_CD.clock`, and then changes the drive's state
(`rdcucdco.c:89-125`). All calls that share a drive's mutable state and
its `small` buffer (the commands, the cached `RdcuCdReady`, the
conditional `RdcuCdAudioBusy`) are serialized per drive on the slot
executor; the three conversions are pure and have no context rule
(205-214, 327-330). The packet function consumes a 12-byte CDB and uses
the slot executor; the pinned DOS link checks slot presence first
(`rdcucdl.c:79-101`). Only a packet result of 1 makes the core send a
second packet, REQUEST SENSE with `small` as the data buffer and NULL as
the sense argument (`rdcucdco.c:53-62`); the DOS link never returns 1. The
packet function of rdc-usb-dos, pinned at its `60cb08f4`
(`src/common/rdcucdl.c:79-135`; the clock, 137-141; read, not owned
here), builds a `SCSI_REQ`, calls `UsbScsiExecute`, measures the time
taken, logs and counts a command that took longer than `ms` and delivers
its answer as it came, so `ms` is used for accounting and never as a
deadline; it returns 0, 2 or -1, never 1, and its event wait on
a FALSE return of `UsbScsiExecute` (`CD_UAS_MS`) is unreachable on this
commit's slot path. `RdcuCdInit` sends commands
(`RdcuCdReady(cd, 1)`, `rdcucdmc.c:65-75`), so it is a work-context
call that waits; so are `RdcuCdMediaChanged` (78-84) and
`RdcuCdMedia` (`rdcucdco.c:172-176`), which call `RdcuCdReady`. The
`small` buffer the host gives (256 bytes, `rdcucdif.h:62`) is the data
buffer of READ CAPACITY, `RdcuCdReadTocMsf` and `RdcuCdSubQ` and the
sense buffer of every command (`rdcucdco.c:53, 82, 249, 272`);
`RdcuCdReadToc` fills the caller's own buffer instead
(`rdcucdmc.c:186-199`). What that means after a keep is section 5.3.

### 3.7 Options

(a) **Recommended.** The host runs every class entry but Deferred, every
slot-layer call but `UsbScsiQueue`, and every CD call that sends a command
as a work entry on one executor, one at a time
per instance, with the contract's waits served on that entry's own
stack; it runs Deferred (HID only) between turns of those waits and
from its tick and never nested; it honors RDCUCL_WORK_PASS_DONE's
`*not_before`; and it keeps the serialization and ordering rules of
section 3.5. No entry of the storage or CD code requires a separately
scheduled context. The one entry that does is the HID ResetBegin wait
of section 3.4, which is dependency I1. It covers every holder of
`PipeUsers`: a Work entry suspended in `RdcuClPipeReset`, and a
`HidArm2` submit from any of its callers (Work, Attach, a successful
ResetEnd, and the completion's resubmission, which may run inside a
lower edge wait of any work entry). Integration of the HID core stays
closed for a host that can begin a device reset while any of these
holders is suspended beneath it, until rdc-usb-dos shows each of those
states unreachable (for the submits: its `RdcuClXferSubmit` never parks
the stack and never begins a reset or runs a class entry inside the
call), or task 1.6 is merged and the adapter guarantee of section 7
(I1 (2)) holds. The storage ResetBegin wait
is not a dependency: it makes a bounded number of sleeps (200 of 10 ms),
and DOS budgets the elapsed time of those sleeps and of the drains around
them separately (I2).

(b) Give each instance a scheduled context of its own for Work and for
the reset entries. Not recommended: the host has no second stack but a
parked one, and the contract already serves waits on the parked stack.

Decided under the maintainers' standing instruction, review pending
(roadmap question 1458): (a).

## 4. Decision 2: waits and progress

### 4.1 The services the cores use

The storage wait is `RdcuClEventWait` on a notification event, which
stays set until `RdcuClEventReset` (`rdcuclsx.c:19`, 71): work context,
lock not held, answering cancelled before signalled before timed out,
so the wait's decision and the later `Done` check are separate: a
timeout can be chosen before the event is set and `Done` then be seen
set, a detach is chosen even though the event is already signalled, and
neither wake result alone proves that ownership has returned
(`rdcuclsv.h:116-173`; `rdcuclsx.c:30-51`, 84-109). A wait that
returns at once because the detach has begun leaves the helper's loop
with the stall alone to run. The stalls below are requested durations
of one call, not wall-clock maxima. Which waits need completion
delivery (the event wait), which need only elapsed time (the sleeps),
and where a reset must make progress without resuming the parked caller
(4.6 items 2 and 3) are given in 4.6.

- `RdcuClEventWait`: only in the transfer helper
  (`common/rdcuclsx.c:84` and `100`); the storage core reaches it
  through `MscSubmitXfer` (`basic/storage/rdcumsco.c:374-394`). The HID
  core submits its own transfer and never waits for one.
- `RdcuClSleep`: `rdcumsco.c:848` (CBI reset wait), `3319` (unit
  readiness at attach), `3993` (ResetBegin); `rdcuhdco.c:1712` (ResetBegin).
- `RdcuClStall`: `rdcuclsx.c:102` (50 microseconds, `SX_STALL_US`, line
  11) and `rdcuhdco.c:1713` (100 microseconds). These are the longest
  single stall each core makes; both are work context with the lock not
  held, and each sits in a loop with no count or time bound (section
  4.4). The slot layer and the CD command set make no stall, sleep or
  event wait.
- No core calls `RdcuClDmaAlloc` or `RdcuClDmaFree`.

### 4.2 Storage: waits and bounds

The code states a bound for each stage; it states none for a command
with its retries and recovery, for a request, or for a pass of the
service. None of the sums below is an upper bound to admit a call by.

- A transfer stage is `RdcuClXferSubmit` (never waits) and then
  `RdcuClEventWait(ms)` (`rdcuclsx.c:77-84`). The stage bounds: the
  Bulk-Only command block 5000 ms (`rdcumsco.c:698`); each data part of
  at most 32,768 bytes (`MSC_PIPE_MAX`, 80) `StageMs`, 20,000 ms by
  default (`MSC_STAGE_MS`, 83; a request with `TimeoutMs` 0, as the
  slot layer gives, takes it, 2386); the Bulk-Only status stage
  `StageMs`, read again after a stall (618-637); CBI: the command block
  as a class control request 5000 ms (1020-1024), the interrupt status
  `StageMs` (1059), and with no interrupt a REQUEST SENSE command block
  of 5000 ms and an 18 byte read of `StageMs`, tried at most twice
  (954-968). At the bound the transfer is cancelled by
  `RdcuClPipeCancel` and the result is RDCUCL_E_TIMEOUT only for a
  cancelled completion after a timed-out wait (`rdcuclsx.c:96-98`,
  `106-109`); a transfer that completed first keeps its own result. The branches
  after a failed stage differ. Bulk-Only data stage (`BotCommand`,
  704-721): a stall seen while no reset is in progress or crossed
  (`MscResetting`, tested at 709) is cleared; `MscOff` is not tested
  before that clear, so a stall completed after the detach began (the
  wait's CANCELLED has already made `MscSeen` mark the instance Gone,
  291-305) is still cleared. A clear that fails takes `BotStageError`
  (711), which skips recovery for a gone or dead instance or a crossed
  reset and runs it otherwise (589-599); a clear that succeeds goes on to
  the off and reset test (717-718) and only then to the status read. A
  stall seen while a reset is in progress or crossed, and any other
  failure of the data stage, take `BotStageError` (714). Bulk-Only status
  stage (`BotReadCsw`, 623-634): a stall is cleared if `MscResetting` is
  false (626); a failed clear, or an instance off after it, ends the
  reads (629); after a successful clear the status is read once more with
  no fresh reset test before that read, and a second stall is cleared the
  same way with no third read; a failed or invalid status block then
  takes `BotStageError` through `BotCheckCsw` (645-653). A failed command
  block takes `BotStageError` (698-700). In `BotResetRecovery` the reset
  test comes after the class reset request, and the two clear-halts that
  follow have no fresh reset test between them (570-578). CBI
  (`CbiCommand`, 1005-1099): a stalled command block is a failed command,
  not a recovery (1024-1028); a data-stage stall is cleared unless a reset
  is in progress or crossed and ends the command MSC_FAILED with the bytes
  moved (1040-1046); any other data-stage failure takes `CbiError`
  (1048-1049). With the interrupt pipe: an interrupt STALL clears the
  interrupt pipe (1060-1068) and counts as a failed status; a status that
  says the command failed, or a stalled interrupt, clears the data pipe
  only if a data stage took part and no reset is in progress or crossed,
  and ends MSC_FAILED, with no reset recovery (1081-1087); a short or
  otherwise failed interrupt transfer, or a phase error, takes `CbiError`
  (1069-1076), which runs recovery now unless the instance is off or a
  reset crossed (923-934). Without it: the REQUEST SENSE status probe
  (`CbiSenseStatus`, 944-990), not made for INQUIRY and REQUEST SENSE
  themselves (1019, 1089-1091), whose failure takes `CbiError` and whose
  short sense data returns MSC_ERROR directly (968-974); a failed status
  then clears the data pipe on the same conditions (1092-1098). Every CBI
  clear goes through `CbiClear`, and one that fails sets `Recover`; in
  the command's data and status paths the recovery then runs at the
  start of the next command (802-806, 1007-1014); in the REQUEST SENSE
  status probe a failed clear, or a second stall, ends the probe with
  RDCUCL_E_STALL and `CbiError` runs the recovery now unless the
  instance is off or a reset crossed (954-971, 923-934). Every
  clear-halt is a waiting drain.
- What one command adds to its stages (`MscCommandD`, 1354-1486): after
  a failed stage, recovery. Bulk-Only: two `RdcuClPipeCancel` drains, a
  class control request of 2000 ms, two `RdcuClPipeReset` drains
  (`BotResetRecovery`, 546-584); a stall of the data stage or of a
  second status read adds a clear-halt and, for the status stage, a
  second status read (618-637, 709-715). CBI: up to three
  `RdcuClPipeCancel` drains, a control request of 5000 ms, the reset
  wait of the interrupt status (`CBI_RESET_MS`, 5000 ms) or sleeps
  of at most 100 ms to 5000 ms in all, and up to three clear-halts
  (`CbiResetRecovery`, 864-919). A command that ends in CHECK CONDITION
  adds a REQUEST SENSE command (`MscRequestSense`, 1512-1574).
- What one request adds to its commands (`SlotReadWrite`, 1903-2044):
  a READ or WRITE is split into commands of at most the limit: the
  `XferCeiling` when it is not 0, else `MaxXfer`, then capped at 64 KB
  for Bulk-Only and CBI (`MSC_CMD_MAX`, 79; 1907, 1928-1932), rounded
  down to whole blocks,
  at least one block; a request whose length is 0 or not a multiple of
  its block count is one command (1934-1937); so is any other command
  (for a CD, READ CD), its data in parts of 32,768 bytes. The partition
  scans of section 3.5 are quiet requests (`RDCUMS_RQ_QUIET`): they
  bypass `SlotReadWrite`, send one READ(10) each with the transport's
  per-part waits and recovery, and `ReadBlocks` accepts only
  `RDCUMS_S_SUCCESS` with exactly `Count * Bs` bytes even where the
  quiet handler reports a short GOOD as success (`rdcumssl.c:291-315`;
  `rdcumsco.c:2107-2142`, 2398-2402). For
  Bulk-Only and CBI the limit is capped at 64 KB (1930-1932), so the
  retry at 64 KB after a dispatched command's transport error
  (2006-2014) applies only where one block is larger than the cap (the
  rule of at least one block, 1952). There is no bound on the request. For a
  request whose block (`DataLength` divided by the block count) is larger
  than 64 KB the loop sends one block per command, and a dispatched
  command that fails with a transport error sets the limit to 64 KB and
  tries the same block again with nothing advanced (2006-2014), so it
  can repeat while the device keeps failing; the DOS request layouts
  (blocks of 512 to 4096 bytes, CD sectors of 2048) never form such a
  block, and DOS admits no request whose block exceeds 64 KB.
- `UsbScsiSync` is one SYNCHRONIZE CACHE, sent again after a UNIT
  ATTENTION, each followed by a REQUEST SENSE after a check condition
  (`RdcuMsFlush`, 3075-3156; a current DATA PROTECT is forgiven only
  with ASC 27h and ASCQ 00h to 02h on a clean unit, 3132-3137). The
  SYNCHRONIZE CACHE CDB of a request is a different path
  (`UnitExecute`, 2300-2321). `UsbScsiRemove` is that flush, then
  PREVENT ALLOW MEDIUM REMOVAL, then for a removable device START STOP
  UNIT, each fetching sense after a check condition (3199-3250).
- Control transfers (`RdcuClDevControl`, `timeout_ms` the whole transfer,
  `rdcuclle.h:383-391`): GET MAX LUN 1000 ms (`rdcumsco.c:3589`), the
  identity string 1000 ms (3395), the Bulk-Only reset 2000 ms (571), the
  CBI command block 5000 ms (891, 957, 1020-1024).
- Sleeps (each requests a duration; `RdcuClSleep` promises at least
  that, `rdcuclsv.h:137-143`): the CBI reset wait, `RdcuClSleep` of at
  most 100 ms per turn until 5000 ms have passed on the clock since the
  wait began, the interrupt attempt included (`CBI_RESET_MS`, 798,
  818-854), the sleeps that remain after a failed interrupt falling
  through; the unit readiness
  loop at attach, `RdcuClSleep(100)` between TEST UNIT READY commands:
  the 5000 ms is tested after a command and its sense have ended and
  before the sleep, so the loop ends after the first pass that finds
  more than 5000 ms gone, each pass being commands at their stage bounds
  (3296-3324); the ResetBegin wait, at most 200 turns of
  `RdcuClSleep(10)`, 2000 ms requested (3992-3999). In the first two, an
  answer of CANCELLED ends the loop with the instance Gone
  (`MscSeen(..., TRUE)`, 849, 3320).
- Other branches of the same waits: a CBI instance whose `Recover` is
  set runs its recovery before the command (`rdcumsco.c:1007-1014`), and
  may clear the data endpoint after a failed status (1081-1086,
  1093-1098); a failed reset interrupt falls through to the sleeps that
  remain of the 5000 ms, counted from before the interrupt attempt
  (818-854); `MscRequestSense` can answer from the CBI sense kept and send
  no command (1525-1528); flush and removal can return without a command
  (3086-3094, 3212-3214; `rdcumssl.c:1056-1060`).
- Attach adds, per unit: INQUIRY up to three times, each with a REQUEST
  SENSE after a check condition (3276-3284), the readiness loop, the
  write protection probe (MODE SENSE(10) and, if that is refused,
  MODE SENSE(6), repeated once when a change is reported, 3351-3352,
  2910-2939) and READ CAPACITY(10), which after a UNIT ATTENTION is sent
  again and for a last block of FFFFFFFFh is followed by READ CAPACITY(16)
  and its sense (3360, 2831-2895). None of these counts is an upper
  bound of a command sequence.
- `RdcuMsSlAttachEnd` counts partitions per arrived unit that is a present disk with a ready
  medium, a non-zero block size and no gone indication
  (`SlotScan`, 450-487), with `UsbCountPartitions` (`rdcumssl.c:450-488`, `391-434`): READ(10) of one
  block (MBR), then the chain of extended boot records, at most 128
  reads (guard at 416), or for GPT the header and the entry array in
  reads of at most 16 KB (`SL_BUF_SIZE`, 66) for at most 1,024 entries
  of at most 1,024 bytes (350-367), and with `UsbScsiFixedMode` 1 one
  more read of block 0. Each read is a request of the slot's own
  (`ReadBlocks`, 291-315), which counts as a success only for
  `RDCUMS_S_SUCCESS` with exactly `Count * Bs` bytes, with its
  commands, retries and recovery; the extra block 0 read is made for a
  disk that would be reported fixed.
- `RdcuMsSlService` runs every queued request, then for each slot in
  order `RdcuMsUnitWork` (835-862): a TEST UNIT READY (and REQUEST
  SENSE) when its poll is due, up to three rounds of READ CAPACITY and
  MODE SENSE when a medium may be new (`rdcumsco.c:2999-3048`), then
  the partition count above. It visits all `UsbScsiSlotCount` slots in
  one call.
- Cancellation. A storage call in flight ends by its stage results, by
  the lower edge's statuses and by the wait's answer
  RDCUCL_WAIT_CANCELLED, which the host gives once the detach of the
  instance has begun. That answer sets `Detached`; the part is cancelled
  (`PipeCancel`) if it is not done, the helper returns the part's own
  status, a full or short success included, or RDCUCL_E_CANCELLED for a
  part that ended full with bytes still to move (`rdcuclsx.c:84-110`,
  145-161), and `MscSeen` then marks the instance: `Kept` when the
  returned status is RDCUCL_E_KEPT, even with `Detached` set, and `Gone`
  for any other status, a success included (`rdcumsco.c:291-305`). The
  two lead to different outward results: a keep answers the request in
  hand `RDCUMS_S_KEPT`, 0x04 at the slot (1483-1485; `rdcumssl.c:242-246`),
  and a gone instance ends the command NO_DEVICE, 0x0A, unless its
  status block was already valid (below); either way every later request that reaches the unit core's off test
  answers `RDCUMS_S_NO_DEVICE` (`MscOff`, 2370-2373), which the slot
  layer reports as 0x0A (section 6.1). A command whose status block was
  valid can therefore return GOOD with its bytes while the instance is
  gone; a caller handles a success that raced the departure. A request has no
  abort of its own, and a host that leaves a call outstanding (a hold
  that ends, rdc-usb-dos record 0010, section 20.3) does not end it by
  this; section 7 I6 says what that host retains.

### 4.3 CD command set: waits and bounds

Each `RdcuCd*` call that sends a command waits once per command and
gives the packet function `ms`, which the header makes the command's
time with one stated exception: a transport may take longer where ending
the command at `ms` would leave the device in the middle of it, and then
returns the late result as it came, which the host logs and counts
(`rdcucdif.h:15-25`). The slot path does not forward `ms` as a storage
deadline, so each wait is the storage bound of section 4.2; the pinned
DOS link measures each command and logs and counts one that took longer
than `ms` (rdc-usb-dos `60cb08f4`, `src/common/rdcucdl.c:97-115`). The
values of `ms`: TEST UNIT READY
5000 ms, up to four in a row while the answer is a unit attention
(`rdcucdco.c:100-103`), READ CAPACITY 5000 ms (82), REQUEST SENSE 2000 ms
(59), a READ of sectors 20,000 ms (151, `rdcucdmc.c:173`),
READ TOC, READ SUB-CHANNEL, GET CONFIGURATION, MODE SENSE 5000 ms
(`rdcucdco.c:249, 272`; `rdcucdmc.c:198, 293, 358, 426`), START STOP UNIT
10,000 ms (`rdcucdco.c:223`), PREVENT ALLOW MEDIUM REMOVAL 5000 ms
(`rdcucdco.c:232`), PLAY AUDIO 10,000 ms (`rdcucdco.c:302`,
`rdcucdmc.c:515`), PAUSE RESUME and STOP PLAY 5000 ms (`rdcucdco.c:320`,
339), a pass-through 20,000 ms (`rdcucdco.c:186`). `RdcuCdReadBlocks` makes up
to three reads, after one `RdcuCdReady` (159-168); `RdcuCdReady` itself
sends a TEST UNIT READY, unless forced, only when at least 1000 ms
(medium ready) have passed since the last poll, or, for a drive with no
medium and a poll already made, at least 500 ms (93-101): the cached
answer is given while fewer have passed. `RdcuCdAudioBusy`
is not a flag read: it sends READ SUB-CHANNEL when a medium is present,
a play is recorded and it is not paused (280-283). `RdcuCdInit` asks
for READ CAPACITY only after a ready TEST UNIT READY (`rdcucdco.c:121-123`).
`RdcuCdReadSectors` sends nothing for a count of 0, for a cooked count
above 0xFFFF (READ(10)'s 16 bit count, whatever the byte length) or for
a raw count above 0x7FFFFFFF / 2352 (129-135); `RdcuCdRead12` sends
nothing for 0 or a count above 0x7FFFFFFF / 2048 (`rdcucdmc.c:164-170`). The
header requires every stage of the packet function finitely bounded so
that it always returns (`rdcucdif.h:20-23`); on the slot path that holds for an admitted
request, one whose blocks are at most 64 KB, which the named cooked
and raw CD reads are (2048 and 2352 byte sectors, built by the CD core,
`rdcucdco.c:129-153`) but nothing at the packet boundary enforces
(`rdcucdl.c:79-105`), and as far as the storage drains and secondary
waits return, which is the proof of section 4.6 item 2. The conversion helpers `RdcuCdLbaToMsf`,
`RdcuCdMsfToLba` and `RdcuCdMsf` (205-214, 327-330) are pure and
instant.

### 4.4 HID: waits and bounds

- Attach: at most eight control transfers of 1000 ms each on any one
  path: report descriptor, SET_PROTOCOL, SET_IDLE and the mode reports
  (a touchpad three, a digitizer two), or on the PenPartner path
  SET_PROTOCOL, SET_IDLE and up to three tries of two transfers
  (`rdcuhdco.c:1241-1264`, `1272-1309`, `1521-1575`); then
  `RdcuClPipeOpen`; the first submit does not wait.
- Work: the LED output report, one 1000 ms control transfer
  (1212-1215), and `RdcuClPipeReset` after a stall (1896).
- Restore: SET_PROTOCOL, SET_IDLE, the PenPartner or mode reports
  (at most eight control transfers of 1000 ms) and `RdcuClPipeOpen`
  (1724-1754).
- Detach and ResetBegin: `RdcuClPipeClose`, a drain.
- ResetBegin before that: the unbounded loop of section 3.4.
- The named HID calls (`RdcuHidSetLeds`, `RdcuHidSetTypematic`,
  `RdcuHidInfo`) wait for nothing; of the host callbacks the header says
  only the two repeat callbacks never wait, `RdcuHidKeys` and
  `RdcuHidPointer` inherit the nonwaiting rule of the completion or
  deferred context they are called in, and `RdcuHidPadAllowed` is a
  work-context call in Attach with no such rule (section 3.3). The LED output report is sent from Work, and no control
  request goes out if the report built is empty (1313-1325).
- The pass-through class (`RdcuHidPassClass`, `RdcuHidPassRead`,
  `RdcuHidPassRequest`) is not the class table DOS binds.

### 4.5 The lower edge's own waits

The cores call these lower edge operations that may wait
(`rdcuclle.h`): `RdcuClDevControl` (bounded by its `timeout_ms`, which
the cores always give and never as 0), `RdcuClPipeOpen`,
`RdcuClPipeClose`, `RdcuClPipeCancel`, `RdcuClPipeReset` and, from
storage's ResetRestore only when `Alt` is not 0 (never at this commit),
`RdcuClIfSelect`. Each is called in work context with the lock not held.
The drains have no timeout argument: each "returns after each has
completed" (`rdcuclle.h:488-496`), its length the lower edge's. Their
results, which the cores read as follows:

- Close: RDCUCL_OK; RDCUCL_E_KEPT (the handle is invalid after either);
  RDCUCL_E_PARAM for a stale handle; RDCUCL_E_BUSY when a reset's gate
  refuses it, nothing done and the handle still valid (`rdcuclle.h:418-426`).
  Storage notes KEPT and GONE through `MscSeen` and discards the rest
  (`rdcumsco.c:3405-3418`); HID notes KEPT only (`rdcuhdco.c:1686-1693`).
- Cancel and reset of a pipe: RDCUCL_E_KEPT or the status of the drain;
  `RdcuClPipeReset` can finish its drain and then fail the clear-halt
  (`rdcuclle.h:496-503`). Storage reads KEPT and GONE and discards the
  rest (447-455); the helper discards `RdcuClPipeCancel`'s result
  (`rdcuclsx.c:97`); HID reads KEPT (`rdcuhdco.c:1895-1905`).
- No drain carries a byte count. Handle validity and transfer ownership
  are separate: `RdcuClPipeClose` that acts invalidates its handle;
  `RdcuClPipeCancel` and `RdcuClPipeReset` keep it. A transfer's buffer
  is the core's again once its Complete has started, except a kept
  transfer's, never; `RdcuClPipeReset` can finish its drain and then
  fail its clear-halt, so a non-OK status does not say that transfers are
  still pending, and the storage core consumes the non-KEPT, non-GONE
  results of its clear-halts in its recovery and stall paths (`rdcumsco.c:560-578`,
  623-634, 802-806).
- A queued `RdcuMsSubmit` request that Detach answers
  `RDCUMS_S_NO_DEVICE` with count 0 through its own Complete is not a
  transfer completion (`rdcumsco.c:3495-3501`).

### 4.6 Waits that need progress the entry does not make itself

1. **Completion delivery during an event wait.** A wait ends in one of
   three ways: signalled by the completion callback (`SxComplete`,
   30-40), timed out, or cancelled by the detach; the last two end it
   with no callback, and the helper then reads `Done`, which only a
   completion sets (`rdcuclsx.c:84-105`). The core makes no progress of its own while it
   waits; the host must run the completion: deferred, or from a work-context
   wait of the layer below that runs the completions it finds
   (`rdcuclle.h:228-232`); a class callback is never made in hardware
   interrupt context (`rdcuclsv.h:29-31`). The initial wait may also end
   by its timeout or by the detach with no completion having run; the
   completion is what releases the part, not what ends the wait.
2. **The loop after a cancelled wait** (`rdcuclsx.c:84-105`). When a part
   timed out or the wait answered CANCELLED, the helper calls
   `RdcuClPipeCancel` if the transfer is not done and the wait did not
   signal. A cancel that acts returns after the transfer has completed,
   so nothing spins; that covers a completion racing a detach with no
   reset. It then loops `while (!SxDone)` on `RdcuClEventWait(20 ms)`;
   once the detach has begun that wait returns CANCELLED at once, so the
   loop runs `RdcuClStall(50)` and nothing else, with no bound. It
   matters only when the cancel did not act: a device reset's gate
   refused it, or a reset has closed the pipe. The comment at 89-95 names
   the case: the reset's own drain then ends the transfer "on the
   executor the reset runs on". The loop is not a spin in every case:
   while the instance's waits are not cancelled, each 20 ms
   `RdcuClEventWait` is a turn in which the host may run completions it
   finds, so the loop ends as soon as some permitted path delivers the
   owed completion. What such a wait cannot do is run a work entry
   (`rdcuclsv.h:137-143`, 167-173): a reset, or a drain, that is queued
   as work and has not begun is not advanced by it. And once the detach
   has begun the waits answer CANCELLED at once (126-135) and the loop is
   `RdcuClStall(50)` and the `Done` test alone. The obligation owed by
   rdc-usb-dos, for each frame it resumes into this loop with the
   transfer incomplete, is one of: (i) the drain that owes the completion
   has already run and delivered it before the frame resumes, which is
   true when the reset ran on top of the parked frame; or (ii) the waits
   of the instance are not cancelled and a delivery path that a wait may
   run (the completion run in deferred context, or by the layer below
   from inside the wait, `rdcuclle.h:228-232`) will still deliver it. It may not rely on queued work, on a
   reset that is itself stuck before its drain (I1 is one way), or on an
   event that the V86 hold keeps from being delivered. Where the waits
   already answer CANCELLED only (i) is available: the frame is not
   resumed until the completion has been delivered. rdc-usb-dos proves
   this for each frame it resumes, or shows the state unreachable.
   `RdcuClStall` that pumped completions would not advance a reset that
   has not run.
3. **The HID ResetBegin loop** (section 3.4) needs the holder of
   `PipeUsers` suspended beneath it, a Work entry in `RdcuClPipeReset` or
   a `HidArm2` submit, to return; incompatible requirement I1.
4. **The storage ResetBegin wait** needs the command in hand to leave;
   on a parked host it does not, and the wait ends at its 200 turns.
   Cost, not a dependency.
5. **The sleeps** (CBI reset wait, readiness loop) need only time.
   `RdcuClSleep` may run the instance's Deferred, never a work entry
   (`rdcuclsv.h:138-140`).

### 4.7 Options

(a) **Recommended.** The host serves `RdcuClSleep` and `RdcuClEventWait`
on the calling stack, runs the completions it finds, and answers
cancelled before signalled before timed out (`rdcuclsv.h:126-130`). It
treats the stage bounds of section 4.2 as the stage bounds and nothing
more: a command, a request and a service pass have no total bound in
the class code. Dependencies named: 4.6 items 1 and 2 (completion
delivery inside every wait and drain, and the reset-drain proof) and
4.6 item 3. rdc-usb-dos assesses whether the bounded inline pump meets
these; the code has no call that yields between its waits, so a hold
limit is met only by parking at a wait or by leaving the call
outstanding and retiring what it holds, never by the call ending
itself.

(b) Run the completions in a nonwaiting context of their own (the
contract's completion contexts, never in hardware interrupt context,
`rdcuclle.h:228-238`, `rdcuclsv.h:29-31`) and give the reset a separately
runnable work context with its own progress and an explicit drain
ordering. The reset entries wait (ResetBegin's sleeps and drains,
ResetRestore's control transfers and pipe opens) and the contract runs
them in the reset caller's work context (`rdcuclen.h:48-69`;
`rdcuclle.h:513-537`), so they cannot be moved to a nonwaiting engine
without contract and core changes. A timer alone does not finish a drain
that has not run. The first link has no such context in the contract;
not recommended.

Decided under the maintainers' standing instruction, review pending
(roadmap question 1459): (a).

## 5. Decision 3: completion and handback

### 5.1 One completion per accepted transfer

The contract: each accepted `RdcuClXferSubmit` runs its Complete exactly
once, completed, failed, cancelled or kept, outside every lock, in a
context that does not wait; never inside the submit that queued it nor
inside `RdcuClXferCancel`; it may submit again, cancel and wake Work
(`rdcuclle.h:228-238`, `428-437`). The cores rely on exactly once:

- Storage: `SxComplete` sets the event and `Done` in one hold of the
  lock; the waiter reads `Done` under the lock and does not leave a
  part before it has (`rdcuclsx.c:22-52`). A second completion of a
  part, delivered late enough, would signal the wrong part, which uses
  the same transfer and event; `SxComplete` sets the event before `Done`
  in one hold of the lock the waiter takes, and the helper has no defence
  against a duplicate.
- HID: `HidDone` runs once per submit and, for a successful transfer,
  submits the same `RDCUCL_XFER` again from inside its own call
  (`rdcuhdco.c:1108`, through `HidArm2`, 1161-1172): it clears the whole
  descriptor (including `Lower[]`) with the pipe's previous submission
  still inside its Complete, and the new submission may be accepted
  before that Complete returns.

  The header is not uniform about when ownership returns. It permits a
  submit from Complete (`rdcuclle.h:233-235`), ends the layer below's
  ownership when Complete starts and says the core owns the transfer
  "once Complete has returned" (296-301), removes the transfer from the
  pipe's outstanding count when Complete starts (357-362), and, in the
  rules of `RdcuClXferCancel`, reuses the storage only once Complete has
  returned (480-482). The two "returned" phrases leave a gap during
  Complete that HID's resubmission falls into. The reading this record
  takes, for the first link and the three named cores, and the one the
  HID code requires: for each submission, ownership of the descriptor,
  its `Lower[]` and its buffer returns to the core at the entry of that
  submission's Complete. The adapter therefore finishes all of that
  submission's bookkeeping (its slot, the copy of the data into the
  core's buffer for an IN transfer, its outstanding count, any reference to the descriptor or `Lower[]`) before it calls
  Complete, and after Complete returns touches nothing of the
  descriptor, which may by then hold a new accepted submission, and
  accepts that new submission of the same `RDCUCL_XFER` from inside
  Complete. Two rules stand beside it unchanged: the kept exception (a
  transfer completed RDCUCL_E_KEPT never returns, section 5.3), and
  `RdcuClXferCancel`'s own reuse rule, which binds a core that cancels
  one transfer; no named core calls `RdcuClXferCancel`. Writing the
  reading into the header's ownership paragraph is part of task 1.7
  (section 7, I4); until that is agreed, this reading binds the first
  link by this record. A refused storage submit has no Complete and
  needs no `Done` (`rdcuclsx.c:30-51`, 63-84, 145-153).

### 5.2 Per path

Ownership, by operation and by transfer. A transfer and its buffer
belong to the layer below from an accepted `RdcuClXferSubmit` until its
Complete starts, and to the core from then, except a transfer completed
RDCUCL_E_KEPT, which and whose buffer stay the layer below's for the run
(`rdcuclle.h:262-278`, `294-304`). A refused submit leaves the transfer
the core's at once. `RdcuClPipeClose` invalidates its handle when it acts
(RDCUCL_OK or RDCUCL_E_KEPT) and leaves it valid when a reset's gate
refuses it with RDCUCL_E_BUSY; `RdcuClPipeCancel` and `RdcuClPipeReset`
keep the handle, and a pipe with a kept transfer takes no transfer
again until it is closed (`rdcuclle.h:240-278`, `418-426`, `488-503`).
`RdcuClPipeReset` can finish its drain and then fail the clear-halt, so
a failed status does not mean the transfers are still pending.

| Path | Submit and refusal | Completion statuses the caller consumes | Count | Reuse |
|---|---|---|---|---|
| Storage stage (`SxPart`, `rdcuclsx.c:56-111`; `RdcuClSyncTransferEx`, 113-166) | Checked before any submit: RDCUCL_E_PARAM for a bad context, flags or a missing buffer, RDCUCL_E_KEPT or RDCUCL_E_CANCELLED once the context saw a keep or a detach, RDCUCL_E_BUSY if a part is already in flight, all with count 0 (125-139). `RdcuClXferSubmit` refused: any status but RDCUCL_OK; the transfer is the core's, no Complete, the status returned as it is and `moved` the bytes of the parts before it (0 for the first part, 151-153). `MscSeen` marks the instance dead for RDCUCL_E_KEPT or RDCUCL_E_GONE (`rdcumsco.c:291-305`). Other refusals (RDCUCL_E_REFUSED, E_BUSY, E_PARAM) are ordinary failures; a refusal while the device is being reset is recognized by `MscResetting` and ends the command without recovery, any other starts recovery (`BotStageError`, 589-599). | RDCUCL_OK; RDCUCL_E_CANCELLED (ended by the timeout cancel, read as RDCUCL_E_TIMEOUT when the wait had timed out, `rdcuclsx.c:106-109`, or by a drain, read as a failure); RDCUCL_E_STALL (clear halt, retry once for the status stage; a data-stage stall is cleared and the command goes on to its status, `rdcumsco.c:709-715`); RDCUCL_E_GONE; RDCUCL_E_KEPT; RDCUCL_E_SHORT of a short OUT part; any other failure is a transport failure. | `Actual` is added to `moved`, except that the kept part's is not (147-149); earlier parts still count, and the slot layer can lower the outward count further to the earlier whole commands (2032-2039). A part that moved less than asked ends the stage (155-157). A short IN part is allowed (`RDCUCL_XF_SHORT_OK`, `rdcumsco.c:386`). A short OUT part has no such flag: the lower edge completes it RDCUCL_E_SHORT (`rdcuclle.h:136`, 289-291) with its `Actual`, which the helper adds to `moved` and returns with that status, and the Bulk-Only stage then fails into recovery (`rdcuclsx.c:145-165`; `rdcumsco.c:709-715`). A successful data phase whose status block has a usable residue sets the count to the lesser of the bytes moved and the length minus the residue, unless the device's residues are flagged bogus or exceed the length (`BotCheckCsw`, 655-685). CBI differs (section 4.2): a data-stage stall is cleared and becomes a failed command with sense instead of a status read; a failed status, or a stalled interrupt (whose pipe is cleared), clears the data pipe only when a data stage took part, and ends the command failed with no reset recovery now; a short or otherwise failed interrupt transfer or a phase error takes `CbiError`, which runs recovery now unless the instance is off or a reset crossed; a clear that fails sets `Recover`, and the recovery runs at the next command, except in the REQUEST SENSE status probe, where a failed clear or a second stall takes `CbiError` and the recovery runs now (`CbiCommand`, 1037-1099; `CbiError`, 923-934; 802-806, 1007-1014; `CbiSenseStatus`, 954-971). | The transfer and event are reused only after `SxDone` has read `Done` under the lock (99-104, 63-71); the buffer is the request's own address, the core's `Cbw` (the interrupt status at `Cbw + 48`) or its `Buf`, free for reuse once the part ended, except after RDCUCL_E_KEPT. The interrupt pipe has its own context (`SyncInt`, `rdcumsco.c:376`). |
| Timeout or detach cancel (`rdcuclsx.c:96-98`) | `RdcuClPipeCancel`, a drain, whose return the helper discards. | The transfer completes once with its own status if it ended first, else RDCUCL_E_CANCELLED, or RDCUCL_E_KEPT. | As above. | After `Done`, except RDCUCL_E_KEPT: `Done` is set for a kept completion too, and the transfer, buffer and containing memory then stay below for the run (the helper marks the context kept and refuses further use, `rdcuclsx.c:130-135`, 147-149). |
| HID interrupt transfer (`HidDone`, `rdcuhdco.c:1067-1129`) | `HidArm2` (1140-1185): a refused submit clears `Active`; from Work it is tried again after 10 ms from the clock sampled when Work began (1934-1940), from a completion Work is asked to arm it (1180-1182); Attach and a successful ResetEnd also wake Work (1638-1639, 1764-1768). A pipe being drained refuses (RDCUCL_E_REFUSED). | A completion that finds the instance Gone or Paused is dropped before its status or count is read (1074-1082). RDCUCL_OK with `Actual` > 0: the bytes go to `HidFeed` (called at 1103 when `Actual` is not 0, 1102; body 985), which gives the host zero or more events through `RdcuHidKeys` or `RdcuHidPointer`; then the transfer is submitted again if the gate lets it, and that submit may be refused; `Actual` 0: submitted again. RDCUCL_E_GONE: nothing more, no wake (1113-1128). RDCUCL_E_CANCELLED: not an error, Work asked. RDCUCL_E_STALL: the pipe is reset in Work. Any other, RDCUCL_E_KEPT among them: counted as an error, Work asked; the instance learns it is dead from the drain's RDCUCL_E_KEPT, not from the completion. | `Actual` bytes of `h->Buf`, read before the transfer is submitted again (1103-1108). | The transfer and `h->Buf` are reused inside the completion; after RDCUCL_E_KEPT neither is touched again (`h->Kept`, 1689-1691, 1899-1900) and Detach does not free them (1815-1818). |
| Pipe close, cancel and reset (`MscClosePipes`, `HidCloseIn`, `HidClWork`, the failure paths of `MsClResetEnd` and `HidClResetEnd`, a failed Attach) | Drains that act: refuse new submits until they return; every transfer of the pipe completes before they return. A close refused by a reset's gate (RDCUCL_E_BUSY) did nothing, a cancel the gate refuses acts only through the reset's own drain, and a pipe a reset has cancelled keeps refusing submits until it is closed (`rdcuclle.h:253-255`, 418-425, 518-528). | Their own status: RDCUCL_OK, RDCUCL_E_KEPT, RDCUCL_E_BUSY from a reset's gate, RDCUCL_E_PARAM for a stale handle, or the failure of a clear-halt after the drain. Both cores mark the instance dead on RDCUCL_E_KEPT. Storage reads the answer of a clear-halt in places (a BOT status read after a stall is tried again only if the clear succeeded, 618-637; a CBI clear that fails sets `Recover`, 802-806) and discards it in others (447-455). | None. | The pipe is invalid after a close that acted. |
| Detach (`MsClDetach`, `HidClDetach`) | The pipes' closes run every completion before Detach returns (`rdcuclen.h:177-183`); nothing is waited for beyond that. Storage then answers each queued `RdcuMsSubmit` request `RDCUMS_S_NO_DEVICE`, count 0, through its own Complete (`rdcumsco.c:3495-3501`); that is not a transfer completion. | | | |

Stage checks that decide whether a completion advances the transport:
Bulk-Only requires the command block to move exactly 31 bytes
(`rdcumsco.c:698-700`) and the status block at least 13 bytes with the
signature and the tag (639-653); CBI requires at least 2 bytes of
interrupt status and reads its contents, as UFI's ASC and ASCQ or as the
CBI status bits, and with no interrupt requires at least 8 bytes of
sense or uses the cached sense (945-990, 1056-1099); an untimed CBI reset
wait accepts RDCUCL_OK from the interrupt pipe without checking its count
or contents (826-838). A CBI command block that stalls is a failed
command and fetches sense, not a transport failure with recovery
(1024-1031). The status of the enclosing request is that of the
transport command only for a single-command request; for a split READ or
WRITE the result of the failing command is combined with the whole
commands before it (2015-2039), a keep takes precedence over a gone
instance in the command's result (1481-1485), and a status block already
valid when a detach cancels the wait stands, so the command can end GOOD
and the next command of the request end 0x0A.

Control transfers (`RdcuClDevControl`, a status and a byte count in
`*bytes`): storage checks GET MAX LUN for RDCUCL_OK and exactly one
byte with a value under 16 (`rdcumsco.c:3589-3593`), hashes the
returned bytes after the header of the serial string
(3395-3399), and uses the status alone of the Bulk-Only and CBI reset
and command-block requests (571, 891, 1024). HID parses the report
descriptor only on RDCUCL_OK with `got` bytes (`rdcuhdco.c:1521-1527`),
needs RDCUCL_OK and at least two bytes to confirm the PenPartner mode
(1258-1262), needs the exact length for the digitizer's feature read
(1288), and ignores the count of the LED and feature writes (1193-1215).
Attach ignores a failed SET_IDLE and logs a failed SET_PROTOCOL; the
restore fails on either (1559-1565, 1732-1738).

The completion racing the timeout: the waiter reads `Done` after the
wait; a transfer that completed first is not cancelled and its status
stands (`rdcuclsx.c:88-105`); RDCUCL_E_TIMEOUT is made only of a
cancelled completion after a timed-out wait (106-109). Racing the
detach: the wait answers CANCELLED, `Detached` is set, the part is
cancelled if not done, and the stage ends with the transfer's own
status, a full or short success included; a part that ended by itself
full, with bytes still to move, turns the stage's OK into
RDCUCL_E_CANCELLED (158-161); `MscSeen` then marks the instance Kept
if that status is RDCUCL_E_KEPT, and Gone otherwise (`rdcumsco.c:291-305`;
section 4.2, "Cancellation", for the outward results).
The cancel of a timeout or detach is a drain and can answer
RDCUCL_E_KEPT; the helper discards that return and learns of the keep
from the transfer's completion (97, 147-149). Racing a reset: the
command in hand sees `MscResetting` at its next test (`rdcumsco.c:318-325`)
and sends nothing more from there; the tests are not at every point, and
between them the command, its recovery or the next command of a split
request may continue (section 7, I2); HID `HidDone` returns early when Paused
(`rdcuhdco.c:1074-1082`) and the transfer is submitted again by
ResetEnd (1767).

### 5.3 RDCUCL_E_KEPT and late handback

With late handback disabled, a transfer the lower edge cannot end
completes once with RDCUCL_E_KEPT and `Actual` 0, and the drain that
reached it returns RDCUCL_E_KEPT (`rdcuclle.h:262-278`). What each core
then keeps:

- Storage: `m->Kept` is set and never cleared (`rdcumsco.c:221-222`,
  `291-299`); every later request that enters the unit core answers
  `RDCUMS_S_NO_DEVICE` (2370-2373); `MscFree` returns without freeing
  the instance, which holds the kept transfers' contexts (`Sync` and
  `SyncInt`), `Cbw` and `Buf` (3502-3504). The request in flight when
  the transfer was kept answers `RDCUMS_S_KEPT`, which the slot layer
  turns into `SRBST_ERROR`, when the keep is the unit core's own
  result of that command (`rdcumssl.c:242-246`); other paths of the
  same loss answer `SRBST_SELECTION_TIMEOUT` (section 6.5). The slot
  layer answers INQUIRY itself and so can still succeed
  (`rdcumssl.c:710-723`); `UsbScsiSlotPresent` still says 1.
- HID: `h->Kept` set; the instance, which holds `h->Xfer`, and `h->Buf`
  are retained, the touchpad state is freed; the pipe takes no transfer
  again (`rdcuhdco.c:1153`, `1811-1818`).
- CD: nothing of its own; the storage unit's behaviour through the slot
  path.

**The memory a keep concerns, and a contract question.** The buffers
the class code gives the lower edge are ordinary memory of the core or
its caller (`rdcuclle.h:310-313`): the request's own data address, which
`MscMove` hands to the pipes directly (`rdcumsco.c:499-538`); the
instance's `Cbw` (with the CBI status at `Cbw + 48`) and `Buf`; the CD
core's 256 byte `small`, which `RdcuCdReadCapacity`, `RdcuCdReadTocMsf`
and `RdcuCdSubQ` pass as their data buffer (the last two clear it first)
and which every command passes as the sense destination (the fallback
REQUEST SENSE of a result 1 uses it as its data buffer with NULL as the
sense argument) and `RdcuCdCmd` clears before that fallback (`rdcucdco.c:52-62`,
82, 237-275); and the slot layer's one image-wide `SlBuf`, which every
partition read of every slot passes to the unit core and which is reused
slot after slot, also in `RdcuMsSlAttachEnd` and `RdcuMsSlService`, where
no external request exists to mark (`rdcumssl.c:99`, 291-314, 440-475).
The pinned DOS CD link embeds `small` in the object that holds the link
and frees that object when the link is removed, replaced or fails to
register (rdc-usb-dos `60cb08f4`, `src/common/rdcucdl.c:40-48`, 164-170,
194-210, read, not owned here).

The contract keeps a kept transfer, its buffer and the memory they are
part of with the layer below (`rdcuclle.h:262-278`). An adapter that
copies through storage of its own may map or copy (310-313), but nothing
in the contract says that copying returns the core's buffer: the
contract's text keeps it below on RDCUCL_E_KEPT whether or not a copy
was made. The class code reuses `SlBuf`, `small` and the request's
address after a keep; so a bouncing adapter alone does not make the
first link conform to the text. The first link needs one of:

(i) a contract clause, its own task (1.7, section 7 I4), by which a lower
edge that copies every transfer through storage it owns says so, and on
RDCUCL_E_KEPT keeps only independent storage of its own, its copy and its
transfer slot, while the core's `RDCUCL_XFER`, the helper's
`RDCUCL_SYNC` that embeds it (`rdcuclsx.h`, `rdcuclsx.c:30-39, 63-71`),
HID's embedded `h->Xfer` and the data buffer return to the core at the
entry of Complete, the adapter making no later access to that
descriptor, its `Lower[]`, its context, the buffer or the storage that
holds them; or
(ii) every later user of the same memory gated and the memory retained
(`SlBuf`, `small`, the link's object, the request's address), which the
class code does not support and would need class-layer changes, tasks of
their own.

The same holds of the synchronous control path: CBI passes a command
block on the stack, the identity string and GET MAX LUN reads fill local
buffers, HID passes local LED and feature report storage and frees a
temporary feature buffer when the call returns (`rdcumsco.c:864-894`,
993-1024, 3390-3399, 3585-3593; `rdcuhdco.c:1222-1231`, 1241-1263,
1272-1350). `RdcuClDevControl` promises that the whole transfer has ended at its
timeout, with RDCUCL_E_TIMEOUT, and gives no descriptor, retained-transfer
or later handback protocol (`rdcuclle.h:383-394`). Under the contract as
it stands the adapter therefore returns a terminal control result with
endpoint zero quiet. An adapter that needs to leave a control transfer
outstanding needs a contract change of its own (ownership of the SETUP
and the data, suppression of a late IN copy, fencing before further
control or reset traffic), which task 1.7 does not cover: it covers
submitted transfers.

RDCUCL_E_KEPT_PENDING, RDCUCL_E_HANDBACK and RDCUCL_E_HANDBACK_GONE
(`rdcuclle.h:141-143`) are the late handback, which takes both the host
and the adapter to opt in: the first completion reports
RDCUCL_E_KEPT_PENDING and keeps ownership below; a second completion
reports RDCUCL_E_HANDBACK or RDCUCL_E_HANDBACK_GONE with `Actual` 0
after the lower request has ended and the first completion has returned,
returns ownership at its entry, and may run after Detach, the binding
keeping the host valid until then; the drain's return values are
unchanged (280-285, 294-304). The UAS core and the WDM adapter handle
them (`basic/uas/rdcuasxp.c:2769-2790`; `adapt/rdcuclaw.c:2938`, and
`3311`, which gives RDCUCL_E_KEPT_PENDING only when the binding supplied
`KeepRelease`). The storage core, the HID core and the transfer helper
do not: `SxPart` has no first-completion branch for RDCUCL_E_KEPT_PENDING
(`RdcuClSyncTransferEx` compares against RDCUCL_E_KEPT alone, `rdcuclsx.c:145-153`; `SxPart` only turns a cancelled completion after a timed-out wait into RDCUCL_E_TIMEOUT, 106-110),
and although a drain would still return RDCUCL_E_KEPT, a completion
read as an ordinary failure would let the core reuse the buffer while
the controller may still reach it. A host whose adapter keeps late
handback disabled, as the first link does, never gives them these
statuses, and no named interface requires a different policy.

### 5.4 Options

(a) **Recommended.** Late handback stays disabled for the first link.
A kept transfer completes once with RDCUCL_E_KEPT and `Actual` 0 and
its drain returns RDCUCL_E_KEPT; the adapter never produces -17, -18 or
-19; the first link takes 5.3 (i): the adapter copies through storage it
owns, retains it and its transfer slot for the run, and the contract
clause of task 1.7 is agreed and merged before integration (I4; 5.3
(ii) remains the alternative section 7 allows); any request in flight at the keep is read with the
adapter's own record of the keep (section 6.5).

(b) Opt in to late handback in the first link. It would need the transfer
helper, the storage core and the HID core to handle the three statuses
and a second completion after detach, which they do not; each would be
its own task with host tests. Not for the first link.

Decided under the maintainers' standing instruction, review pending
(roadmap question 1460): (a).

## 6. Decision 4: statuses and counts

### 6.1 What the slot layer supplies for a request

`UsbScsiExecute` returns TRUE on every path. It sets the fields of
`SCSI_REQ`: `SrbStatus` (`SRBST_*`, the bit 0x80 `SRBST_AUTOSENSE_VALID`
set with a valid sense), `ScsiStatus`, `SenseLength`, `Sense[18]` and
`Transferred`. It first sets `Transferred` 0, `SenseLength` 0 and
`ScsiStatus` GOOD (`rdcumssl.c:767-769`). The table is the normal-CDB
path, which the DOS reads, writes and CD packets take; the `Internal`
requests follow it. The mapping from the unit core is `SlotToUnit`
(224-256): its `Status` copied, except `RDCUMS_S_NO_DEVICE` to
`SRBST_SELECTION_TIMEOUT` and `RDCUMS_S_KEPT` to `SRBST_ERROR`. The unit
core produces, for a request the slot layer makes (no timed, stamped or
asynchronous flag), `RDCUMS_S_SUCCESS`, `RDCUMS_S_ERROR` with or without
the sense bit, `RDCUMS_S_NO_DEVICE`, `RDCUMS_S_KEPT` and
`RDCUMS_S_INVALID_REQUEST`. It does not produce `RDCUMS_S_BUSY`,
`ABORTED`, `REQUEST_FLUSHED`, `RESOURCE`, `ISOLATED` or `TIMEOUT` for
these requests (the last two only under a timed request,
`rdcumsco.c:1727-1732`). Busy is therefore never a status of its own on
this path: no row gives `SRBST_BUSY`; the SCSI status BUSY (08h) is set
only for a timed request while a private qualification holds admission
(`rdcumsco.c:1391-1394`), which the slot layer never makes; a lower edge
RDCUCL_E_BUSY is a transport failure (0x04, ScsiStatus 00h); and a device
reset is answered by the reset rows of the table, depending on where it
is seen and whether it failed. The slot layer always gives the unit core a
sense area of 18 bytes; `Sense` holds meaningful bytes only when the
autosense bit is set or `SenseLength` says so, and the invalid-request
row below remains reachable by a present slot whose request names a data
direction and a length with a NULL data address.

| Case | SrbStatus | ScsiStatus | Transferred | Sense | Code |
|---|---|---|---|---|---|
| Target >= `UsbScsiSlotCount`, or LUN not 0 | 0x0A | 00h | 0 | none | `rdcumssl.c:770-773` |
| Slot empty: no device in it | 0x84 | 02h | 0 | 18 bytes, NOT READY 3Ah/00h (kept for the slot's next REQUEST SENSE) | 753-756; `ReqCheck`, 119-134 |
| INQUIRY with EVPD set | 0x84 | 02h | 0 | ILLEGAL REQUEST 24h/00h | 712-714; `rdcumsco.c:2201-2203` |
| Device reset in progress when the slot layer looks (`ExecuteOnSlot`, through `RdcuMsUnitInfo`) or when `UnitExecute` begins; synthesized, no command sent | 0x84 | 02h | 0 | NOT READY 04h/02h | 701-707; `rdcumsco.c:2191-2194` |
| A device reset of the instance that failed (ResetEnd with a result other than RDCUCL_OK): `Resetting` stays set until detach, so every later request is answered as above, NOT READY 04h/02h with no command sent, and the media work stops (`rdcumsco.c:4035-4037`, 3004); this state does not end, unlike a reset in progress | 0x84 | 02h | 0 | NOT READY 04h/02h | `rdcumsco.c:3983, 4035-4041`; `rdcumssl.c:701-707` |
| A device reset begun after those tests, seen at the unit core's command admission (`MscCommandD`, `Resetting` read under the lock): the command is not sent and the request has no timing, so no SCSI status is set | 0x04 | 00h | 0; READ or WRITE: whole commands before it | none | `rdcumsco.c:1389-1398`, 1727-1732 |
| The unit was made ready for removal (`UsbScsiRemove`, `UsbScsiEject`) | 0x84 | 02h | 0 | NOT READY 3Ah/00h | `rdcumsco.c:2233-2236` |
| The unit's medium generation has moved since the system was last told (a unit attention 06h/28h, or 06h/29h on a unit whose device reports a removable medium, a poll that found a medium come or go, a reset); the command is not sent, and this answer counts the change as told; INQUIRY, REQUEST SENSE and REPORT LUNS pass | 0x84 | 02h | 0 | UNIT ATTENTION 28h/00h | `rdcumsco.c:2237-2243`, 2150-2161, 1623-1636 |
| GOOD, all data | 0x01 | 00h | bytes moved: the whole `DataLength` for a data command, 0 for none | none | `CompleteFromDevice`, 1662-1668 |
| GOOD, fewer bytes than asked, READ or WRITE (6, 10, 12, 16) | 0x04 | 00h | all bytes moved by the commands, the short one's too | none | `SlotReadWrite`, 2032; 1665-1667 |
| GOOD, fewer bytes than asked, any other command (READ CD, READ TOC, ...) | 0x01 | 00h | bytes moved, fewer than `DataLength` | none | 1665 with `ShortIsError` FALSE (2268, 2323) |
| Device CHECK CONDITION, sense read | 0x84 | 02h | 0; for a READ or WRITE the whole commands that ended before the failed one (2034-2039) | 18 bytes: what the device sent (8 to 18 bytes), padded with zeros, fixed or descriptor format as sent (1525-1538) | 1696-1725 |
| Device CHECK CONDITION, sense not read (the sense command failed): the device gone | 0x0A | 02h | as above | none | 1698-1706 |
| the same, a transfer kept in the sense fetch | 0x04 | 02h | as above | none | 1698-1706 |
| the same, any other failure of the sense fetch | 0x04 | 02h | as above | none | 1698-1706 |
| Transport failure: a stage failed, bad status block, reset recovery ran; a stage timed out; a submit was refused, RDCUCL_E_BUSY of the lower edge included | 0x04 | 00h | 0; READ or WRITE: whole commands before it | none | 1727-1732; `rdcuclsx.c:106-109` |
| A device reset crossed the command and a guard of I2 saw it: the command ends MSC_ERROR (a crossing that no guard sees continues, I2) | 0x04 | 00h | as above | none | `rdcumsco.c:589-597` |
| The device went, or the instance is dead from a keep seen earlier, when the request enters the unit core; or the detach began (a wait answered CANCELLED) during its command and the command's own result is not GOOD or a failed status block (a valid failed status block gives CHECK CONDITION, and a sense fetch that then finds the instance off gives 0x0A with ScsiStatus 02h and no sense) | 0x0A | 00h | READ or WRITE: whole commands before the interrupted one; else 0 | none | `rdcumsco.c:2370-2373`, 291-305, 1727-1732, 2032-2039 |
| The detach began during a command whose status block was already valid: the transport's own result stands and is mapped by the rows above and below (GOOD with its count, a short count from a residue or a short part as 0x04 for a READ or WRITE, CHECK CONDITION, a keep); the next command of a split request, or the next request that reaches the unit core's off check (a keep recorded in that part wins as 0x04; a request answered locally or after the slot was let go is answered as the rows above say, a NOT READY 3Ah among them), answers 0x0A with the whole commands before it | per row | per row | per row | per row | `rdcuclsx.c:84-110`; `rdcumsco.c:639-685, 720-721, 1366-1376, 1481-1485, 1998-2039` |
| A transfer kept in this request's command (the unit core's own result) | 0x04 | 00h | 0, or for a READ or WRITE the whole commands before the failed one | none | `rdcumssl.c:242-246`; `rdcumsco.c:1483-1485`, 2034-2039 |
| Request refused by the unit core: a unit that does not stand, or a data direction with a non-zero length and no data address (a page list alone is not an address); a sense area under 18 bytes does not occur here | 0x06 | 00h | 0 | none | `rdcumsco.c:2363-2367` |

The 3Ah, 04h/02h and 28h answers in the rows above are three different
things: sense the core or the slot layer makes itself (the empty slot, the
prepared unit, the reset in progress and the watch's 28h; these do not
change the unit's `MediaReady` or generation), sense a device reports
(a NOT READY 3Ah that `CompleteFromDevice` takes into `MediaReady` and
the generation, 1714-1724), and sense the pinned CD link makes for a slot
that is not present (`rdcucdl.c:67-86`). INQUIRY and REQUEST SENSE have
paths of their own and do not follow the prepared-unit row; the reset
test comes before the slot's local answers. A count is the bytes the
transport reports after its own adjustment (a valid Bulk-Only residue
lowers it); the count of a local INQUIRY or REQUEST SENSE is the clipped
length, set even when `Data` is NULL, so it counts delivered bytes only
for a non-NULL address (`rdcumssl.c:136-146`, 710-736).

Local answers of the slot layer: INQUIRY, standard data, from the unit's
answer at its arrival or a built-in one, as many bytes (at most 36) as
the allocation length asks and the request's `DataLength` holds,
0x01/00h (`rdcumssl.c:136-147`, 710-723); REQUEST SENSE of an empty slot,
the slot's kept sense or NOT READY 3Ah, 0x01/00h, 18 bytes at most
(724-736), and of a slot with a unit the unit core's: the sense saved
once, else NOT READY 3Ah when prepared or NO SENSE (`rdcumsco.c:2213-2228`);
disk MODE SENSE(6) and (10), `min(DataLength, 4 or 8)` bytes (2046-2060).
Translated and local results of other CDBs (`UnitExecute`, 2248-2324):
MODE SENSE(6) of a device that is not a disk is sent as MODE SENSE(10)
and its answer rebuilt, the rebuilt length taken from the advertised
length and the bytes that came and clipped to `DataLength`, and a GOOD
reply of under eight bytes giving success with count 0
(`ModeSense6As10`, 2063-2100); MODE SELECT(6) of a
disk succeeds locally with `Transferred` the request's `DataLength`
(2291-2295); and some failed commands are changed to GOOD with no sense
and `SenseLength` 0: SYNCHRONIZE CACHE the device does not know, and
ILLEGAL REQUEST to VERIFY, START STOP UNIT or PREVENT ALLOW MEDIUM
REMOVAL, the last two not for a CD drive (2300-2321). A SYNCHRONIZE
CACHE CDB of a request takes this path, not `UsbScsiSync`'s.
`Internal` requests: 1, 2 and 3 map `USB_OK` to 0x01, `USB_ERR_NODEV`
(also a keep) to 0x0A and any other to 0x04, count 0 (`rdcumssl.c:796-804`);
4, the snapshot, answers 0x01 with whole `SCSI_SLOT_INFO` entries or
0x06 when none fits (775-795).

Write protection reaches the caller two ways: a WRITE to a protected
medium is sent, and the device's DATA PROTECT (key 07h, any ASC) is
answered 0x84/02h with the sense and sets the unit's flag
(`rdcumsco.c:1711-1713`); and MODE SENSE(6) and (10) of a disk are
answered by the unit itself with the protect bit set from the unit's
last reading (`ModeSenseDisk`, 2046-2060; read at attach and at each
media rescan by `SlotWriteProtect`), the bit in byte 2 (6) or byte 3
(10). `SCSI_SLOT_INFO.WriteProtect` is the same value (`rdcumssl.c:947`).
An absent medium is NOT READY 3Ah, and what it does to the unit's state
depends on who made it, which a caller reading
`SCSI_SLOT_INFO.MediaReady` afterwards must tell apart: (1) the device's
3Ah taken by `CompleteFromDevice` sets `MediaReady` to 0, and moves the
generation only if the medium was ready or the slot was shown as fixed
(`rdcumsco.c:1714-1724`; the ASC is tested, not the qualifier); (2) the
3Ah the core makes for a unit prepared for removal (2233-2236) and the
3Ah of an empty slot (`rdcumssl.c:753-756`) change neither `MediaReady`
nor a generation, so a prepared unit can answer 3Ah with `MediaReady`
still 1; (3) the disk media poll of a prepared unit that finds the
device's 3Ah records `PollGone` and leaves `MediaReady` as it was, while
for a unit not prepared it clears `MediaReady` and moves the generation
under the same condition as (1) (`SlotPoll`, `rdcumsco.c:2975-2982`).
`Transferred` is reported transport progress: for a failed split READ
or WRITE it is the whole commands before the failed one (2034-2039), and
the failed command may have moved bytes the count does not include; it is
not proof of what a device wrote. A request of zero blocks, zero length
or a length that is not a multiple of its block count goes through
`SlotPassThrough` as one command (1934-1937). `UnitRestoreDirty`
(1791-1807), fed by `UnitPassBits` (1836-1846), decides only whether the
dirty flag stays.

### 6.2 The other storage calls

| Call | Returns | Code |
|---|---|---|
| `UsbScsiSync(Slot)` | `USB_OK` (0): the device took the flush, answered NO SENSE or RECOVERED ERROR, does not know the command, has no medium, refused it as write protected on a clean unit, or the unit was made ready for removal and nothing was written since (that case sends no command, 3089-3091); `USB_ERR_NODEV` (-5): no unit in the slot, or the flush reaches a command and finds the device gone or a transfer kept; an occupied slot whose unit is prepared and clean returns `USB_OK` first, even if Gone or Kept is set (`RdcuMsFlush` returns before `MscCommand` at 3089-3091, where Gone and Kept are tested, 1374-1376); `USB_ERR_IO` (-2): any other failure, including sense that is deferred or too short to read, and every flush after a failed reset of the instance, which `MscCommandD` refuses admission while `Resetting` stays set (1391-1397, 4035-4037; section 6.1); `USB_ERR_PARAM` (-7): `Slot` out of range. No count. | `rdcumssl.c:984-1004`; `rdcumsco.c:3075-3156` |
| `UsbScsiRemove(Slot)` | As `UsbScsiSync`, `USB_ERR_IO` for every removal after a failed reset included, and `USB_OK` also, at once, when the slot is already prepared (1056-1059), whatever was written after; only a newly successful removal calls `OsScsiMediaChange(Slot)`. `USB_ERR_IO` also when a CD drive refuses PREVENT ALLOW or START STOP UNIT with ILLEGAL REQUEST; the exception is any peripheral type but 05h: its ILLEGAL REQUEST there, once the sense was fetched, and NOT READY 3Ah for any type, are taken as success (3235-3238). The flush rules and the removal rules are separate: a successful flush is followed by the unlock and optional eject, each with its own sense test and its own gone and kept mapping (3215-3249); neither call returns a count. Flush accepts current sense with a readable key but no ASC or ASCQ for NO SENSE and RECOVERED ERROR; NOT READY 3Ah in a flush needs the ASC and tests no ASCQ; missing fields disqualify only the exact ASC and ASCQ cases below. Flush treats a device as not knowing the command only for current ILLEGAL REQUEST 20h/00h, or 24h/00h with all other CDB bytes zero, and forgives DATA PROTECT only for current 27h/00h to 02h on a clean unit (`SyncNotKnown`, 774-792; 3111-3138); deferred or truncated sense does not qualify. | 1043-1068; `rdcumsco.c:3199-3250` |
| `UsbScsiSlotPresent(Slot)` | 1: a unit stands in the slot and was not made ready for removal; 0: out of range, no unit, or prepared. It does not say that the unit is gone or kept. | 968-980 |
| `UsbScsiGetSlot(Slot, Info)` | No status. Fills `SCSI_SLOT_INFO` for the slot index it is given, which must be 0 to 7 (section 3.5): `Present` (as `UsbScsiSlotPresent`), `PlaceholderSeen`, `DeviceType`, `Inquiry`, `DevIndex` (0xFF for a slot with no unit), and for an occupied slot with a unit, even when `Present` is 0 because it was prepared, `Lun`, `Protocol`, `MediaReady`, `WriteProtect`, `LastLba`, both halves of the last block's address, `BlockSize`, `MaxXfer`, `Identity`, `Fixed`, `Parts` and `MediaGen`. Three signals are separate: the unit's generation (the unit core keeps it as `MediaGen` and reports it as `MediumGen` in `RDCUMS_UNIT_INFO`, `rdcumsco.c:2769`, `rdcumsun.h:141`; moved at each sign of a new medium and at a reset's end for a removable unit, `rdcumsco.c:1603-1610`, 4027-4034); the slot's own `MediaGen`, which `UsbScsiGetSlot` copies to `SCSI_SLOT_INFO.MediaGen` (`rdcumssl.c:956`), moved at arrival and by `RdcuMsMediumChanged` only (`rdcumssl.c:1124, 1157-1166`), which `UsbScsiRemove` does not move; and the `OsScsiMediaChange` notice. A successful removal can move the unit's generation (`UnitSign` on the sense of PREVENT ALLOW or START STOP UNIT, and on a flush's unit attention, `rdcumsco.c:1626-1635`, 3144-3146, 3232-3248) while the slot's `MediaGen` stays as it was, so an unchanged slot `MediaGen` does not say that the removal saw no change. | 927-958 |
| `RdcuMsSlLock()` | Returns the token that `RdcuMsSlUnlock(Token)` consumes; no status (`rdcumssl.c:821-829`, 867-875); `RdcuMsSlWake()` returns nothing and is called after the unlock (829; `rdcumssc.h:157-165`). `RdcuMsSlDevice(Host)` returns the device index for `DevIndex` and the log (941-943); `RdcuMsSlConfig` returns the configured value; none has a count. | |
| `UsbScsiInit()`, `UsbScsiSlotCount`, `UsbScsiPollMs`, `RdcuMsSlAttachBegin`, `RdcuMsSlAttachEnd`, `RdcuMsSlDetachEnd`, `RdcuMsSlService` | `UsbScsiInit` and the four slot-layer entries return void (`rdcumssl.c:864-905`, 1220-1234); `UsbScsiSlotCount` (1..8 after `UsbScsiInit`, 4 before) and `UsbScsiPollMs` are configuration variables, not results. Their effects are the commands, logs and `OsScsiMediaChange` calls of section 3.5. | 888-905, 864-886, 1220-1234 |
| `OsScsiMediaChange(Slot)` | No value; see section 3.5 for when. | |

### 6.3 CD command set

Two results are kept apart here. The packet function returns 0 (GOOD), 1
(CHECK CONDITION, and the core then sends REQUEST SENSE), 2 (CHECK
CONDITION with the 18 sense bytes put in `small` by the host) or -1 (any
other failure), and gives `*done`, the bytes the command moved, stored in
`cd->got` (`rdcucdif.h:25-31`; `rdcucdco.c:47-75`). `RdcuCdCmd` turns a 2
into the core's 1 and returns 0, 1 or -1 to its callers; the functions
below return that, or their own value. `got` is zeroed and then set by
every command sent; a path that sends no command (a cached ready, an
invalid argument, `RdcuCdAudioBusy` with no play recorded) leaves it as
it was. The header says the core parses no byte past `got`
(`rdcucdif.h:29-31`); the code reads past it in buffers it cleared
first: the sense fields at bytes 12 and 13 once 3 or more sense bytes
came (`rdcucdco.c:59-62`), and the answer's length word, which
`RdcuCdReadToc` reads before `answer_len` tests `got` (`rdcucdmc.c:199`;
`answer_len`, 51-58), as the unnamed `RdcuCdModeSenseCaps` and
`RdcuCdReadSubChannel` of the same file do (359, 427). That is a
mismatch with the header, recorded as I10 in section 7. A REQUEST SENSE sent after a 1 has its own count
and does not replace `got`. The core reads key, ASC and ASCQ at the
fixed-format offsets (2, 12, 13); the storage core's sense fetch
accepts 8 to 18 bytes, pads them and does not convert descriptor format
(`rdcumsco.c:1525-1538`), and the pinned DOS link copies them as they
are, so a device that answers descriptor-format sense gives the CD core
the wrong key and codes; DOS needs evidence that its supported path
supplies fixed format, or a conversion before it returns 2. The packet
function DOS pins maps a slot's answer as follows (rdc-usb-dos
`60cb08f4`, `src/common/rdcucdl.c:79-135`, read, not owned here): a slot
not present or `SRBST_SELECTION_TIMEOUT` or `SRBST_NO_DEVICE`, 2 with 18
bytes of NOT READY 3Ah when `sense` is given, else -1, `done` 0;
`SRBST_SUCCESS` with ScsiStatus GOOD, 0 and `done` the count; CHECK
CONDITION with `SRBST_AUTOSENSE_VALID` and `sense` given, 2 with the 18
bytes and the count; CHECK CONDITION otherwise, -1, `done` 0; anything
else, -1 with the count. The header asks `done` to be the bytes the
command moved, on failure as on success (`rdcucdif.h:29-31`); the pinned
link leaves it 0 on the not-present, 0x0A and CHECK CONDITION without
autosense paths even when the slot's `Transferred` is not 0, which a
split cooked READ gives when an earlier command of it moved its data and
a later one lost the device or its sense (`rdcumsco.c:1994-2039`). That
loss is incompatible requirement I9 (section 7). The slot's own count on
such a failure is the whole commands before the failed one, so it can be
fewer than the bytes moved (2032-2039). The pinned link also checks slot presence again after a result that is
not GOOD, before it maps CHECK CONDITION or returns the count. A GOOD
short cooked READ is already `SRBST_ERROR` at the slot layer
(`rdcumsco.c:1662-1668`, 2032-2039) and comes back -1 with the partial
count in `got` if the slot is still present; a short GOOD raw READ CD,
which the slot layer passes as success, is the CD read helper's to reject
(`rdcucdco.c:136-153`); a partial `SRBST_ERROR` can become -1 with a
count, or a 0x0A with ScsiStatus 02h can become 2 with count 0; a read interrupted into an absent-medium result or
a CHECK CONDITION follows the earlier rows and can leave a different
count. After a 1 the sense is in `cd->key`, `asc`,
`ascq`; a unit attention (key 06h) also sets `changed`, adds one to
`gen`, clears `media`, the pause state and the play range (67-73).

| Function | Returns | `got` after |
|---|---|---|
| `RdcuCdInit` | none; it forces `RdcuCdReady` and ignores its answer; `changed` is set from the `hotplug` argument whatever the readiness | what the readiness commands left: TEST UNIT READY's 0, or READ CAPACITY's count, which a failed or short READ CAPACITY leaves as it came; a host does not infer readiness from it or use 8 as a length |
| `RdcuCdReady(cd, force)` | 0 ready; -2 no medium (NOT READY 3Ah at once, also for a drive that had one), the third consecutive failed poll of a drive that had one, a failed poll of a drive that had none, or an unreadable capacity, so -2 does not by itself establish that the medium is absent; `RdcuCdReadBlocks` can also return -1 after three NOT READY read results when its initial readiness check passed. A ready answer of the last 1000 ms, or a not-ready answer of the last 500 ms with `checked` set, is given again without a command unless `force`. It also answers 0 for a drive that had a medium and failed a poll without saying "medium not present", for the first two consecutive failed polls (109). | TEST UNIT READY's 0, READ CAPACITY's count (checked against 8 only after a GOOD answer), or unchanged for a cached answer |
| `RdcuCdReadBlocks(cd, lba, cnt, buf)` | 0 all `cnt` x 2048 bytes; -2 not ready, or a unit attention took the medium away; -1 any other failure, after up to three tries (159-168); `cnt` 0 or above 0xFFFF sends no read and is -1 after the readiness check | the last read's, which may be partial, or the readiness command's if no read was sent, or the previous count if no command was; a read is 0 only if `got` equals `cnt` x 2048 |
| `RdcuCdReadSectors(cd, lba, n, buf, raw)` | 0, 1 or -1; GOOD with `got` different from n x 2048 (cooked, `n` up to 0xFFFF even when the byte length is below bit 31) or n x 2352 (raw, `n` up to 0x7FFFFFFF / 2352) is -1; it does not check the medium and never returns -2 | the command's; unchanged if `n` is refused (`rdcucdco.c:129-135`; `rdcucdmc.c:164-170`) |
| `RdcuCdRead12(cd, lba, n, buf)` | as `RdcuCdReadSectors`, `n` up to 0x7FFFFFFF / 2048 (`rdcucdmc.c:164-177`) | the command's; unchanged if `n` is refused |
| `RdcuCdReadToc(cd, format, msf, number, buf, len)` | the lesser of the answer's advertised length plus two, `got` and `len`, with `got` and the advertised length each at least 4, or -1 (`len` under 4 or above 0xFFFF, a failed command, a short header): `rdcucdmc.c:51-58, 186-200`; it clears and fills the caller's `buf`; a transport failure wins | the command's |
| `RdcuCdSubQ(cd, format)` | the audio status byte of the header (`small[1]`) or -1 when fewer than 16 (format 1), 24 (2, 3) or 4 (others) bytes arrived or the header's length is short (`rdcucdco.c:261-277`) | the command's |
| `RdcuCdStartStop(cd, how)` | 0, 1 or -1. It sets no state of the drive structure itself: after an eject `media` stays 1 until a later `RdcuCdReady` finds otherwise (a poll is only asked after 1000 ms) or the command's own unit attention clears it (67-73) | the command's |
| `RdcuCdLockDoor(cd, lock)` | 0, or -1 for any failure (a check condition included); `locked` is set only on 0 | the command's |
| `RdcuCdAudioBusy(cd)` | 1 while a recorded play is playing (READ SUB-CHANNEL answers 11h), else 0; a failed command is 0; with no medium, a pause or no play recorded no command is sent | `RdcuCdSubQ`'s, or unchanged |
| `RdcuCdPlay(cd, start, n)` | -1 with nothing sent for `n` 0, a wrap, or `start` + `n` above 1,151,849 (past 255:59:74); else 0, 1 or -1; the play range is recorded only on 0 | the command's, or unchanged |
| `RdcuCdStopPlay(cd)` | 0, 1 or -1; the play state is cleared whatever the answer | the command's |
| `RdcuCdPauseResume(cd, resume)` | 0, 1 or -1; `paused` follows only an accepted command | the command's |
| `RdcuCdLbaToMsf(l)`, `RdcuCdMsfToLba(a)`, `RdcuCdMsf(p)` (`rdcucdco.c:205-214, 327-330`) | pure and instant: minute << 16 \| second << 8 \| frame of `l` + 150, the minute not limited to 8 bits; the sector of a Red Book address minus 150 in unsigned arithmetic, which below 00:02:00 wraps to 0xFFFFFF6A or above; the address in `p[1]` to `p[3]` | unchanged |

### 6.4 HID

| Call | Result |
|---|---|
| `RdcuHidSetLeds(Inst, Indicators)` | No status and no count. Stores the wanted lock state and wakes Work (`rdcuhdco.c:1991-1995`); Work sends the output report as a 1000 ms control transfer if the report is not empty; its failure is dropped and the state counts as sent (1912-1921, `(void)` at 1321-1324) unless a reset began meanwhile. |
| `RdcuHidSetTypematic(Inst, Delay, Rate)` | No status, no count. A delay outside 100 to 2000 ms or a rate outside 2 to 50 a second is ignored for that argument (2000-2008). |
| `RdcuHidInfo(Inst, Out)` | No status, no count. `Kind` keyboard, pointer or touchpad; `Buttons` up to 5, 0 for the boot protocol's or none; `Flags` wheel and absolute (2020-2037). Fixed at attach. |
| `RdcuHidKeys(Host, Events, Count)` (host) | No value. At most 48 events in a call, the rest dropped (`AddKey`, 221-228); `Events` valid only for the call; called from a completion, from Deferred and, for the release of held keys, from Detach and ResetBegin in work context, the lock not held (`rdcuhdin.h:58-62`). Called from a completion or from Deferred it must not wait, the rule of those contexts (`rdcuclle.h:228-238`; `rdcuclen.h:188-191`); the header states no rule against waiting for the work-context calls from Detach and ResetBegin, and that those return promptly is a requirement of the DOS host, not a rule of this code. |
| `RdcuHidPointer(Host, Event)` (host) | No value; one event, valid only for the call; the same contexts. On the `EvFlush` paths the queued events are given by one context at a time and a second that arrives meanwhile leaves its events to the first (471-490); the touchpad's input, tick and release deliver a copied batch with no such rule (`rdcuhdtp.c:491-500`, 711-719, 729-737, 749-763), so the serialization of its delivery is the host's. `RdcuHidPadAllowed` is a host call made in Attach work context and no rule of the header says it does not wait; that it returns promptly is a requirement of the DOS host, not a bound shown by this code. |
| `RdcuHidPadAllowed(Host)` (host) | TRUE or FALSE, work, from Attach, lock not held; FALSE makes the interface be read as another pointer when its descriptor allows (1410-1425), not an Attach failure. |
| `RdcuHidRepeatBegins(Host)` (host) | No value: a key of the instance began its repeat, told after the hold that began it, from a completion (`rdcuhdco.c:275-310`), lock not held, never waiting (`rdcuhdin.h:66-70`). |
| `RdcuHidRepeatAllowed(Host)` (host) | TRUE or FALSE, asked from Deferred before the hold that would give a repeat (1947-1979); FALSE ends an active repeat that is due. Lock not held, never waiting. |

### 6.5 What the target commit cannot represent

The slot status has aliases the first link cannot undo from the status
alone:

- 0x0A: a target or LUN out of range; a device that went; a detach that
  began during the command; an instance dead from an earlier keep; and
  the `Internal` requests' NODEV, which also covers a keep.
- 0x04, ScsiStatus 00h: a stage timeout, a refused submit, a transport
  failure, a device reset that crossed the command and a keep seen as
  the unit core's own result; 0x04 with ScsiStatus 02h and no sense: a
  failed sense fetch other than a gone device.
- 0x84 with NOT READY 3Ah: an empty slot, a unit made ready for removal
  and a device that answers "medium not present".
- 0x84 with NOT READY 04h/02h: a reset in progress and a reset that
  failed, which does not end before detach; `UsbScsiSlotPresent` still
  answers 1 for the second (`rdcumssl.c:968-980`).

What the adapter can see at its own lower edge is each submit it
accepted or refused and its status, each completion and its status
(RDCUCL_E_CANCELLED, RDCUCL_E_KEPT, RDCUCL_E_GONE), each drain it was
asked to make and its result, and the device's departure. It cannot see
why the core made a call: the storage helper turns a timed-out wait plus
a cancelled completion into RDCUCL_E_TIMEOUT inside the core, and the
same `RdcuClPipeCancel` follows a timeout, a detach-cancelled wait and a
recovery, with no reason argument (`rdcuclsx.c:84-109`;
`rdcuclle.h:488-496`). A distinction that only the core knows, timeout
against refusal against cancellation behind 0x04 or 0x0A, is not
represented at this commit, and `SCSI_SLOT_INFO` and
`UsbScsiSlotPresent` carry no gone or kept state: a kept unit still shows
as present, until the slot is let go or prepared; presence is kept
independently of kept or gone state and cannot be used as a flag for
either (`rdcumssl.c:937-956`, 968-980, 1133-1151).

(a) **Recommended.** No change of the slot interface. DOS translates the
collapsed statuses of sections 6.1 to 6.4 as they are, and uses its own
lower-edge record only for what it sees there: a keep, a departure, a
refused or failed submit and its transfer's completion status; it does
not claim to tell a timeout from a refusal from a cancellation behind
0x04. Its CD packet function gives the slot's `Transferred` as `done`
on every mapping once the request was dispatched, read as a lower bound
on a failure (I9). If DOS needs those distinctions, or an exact count on
a failure, the slot interface would have to carry them.
(b) A reason field on the request and a gone or kept flag in
`SCSI_SLOT_INFO`, set where the core knows the reason. It would be its
own task and change structures rdc-usb-windows's NT side also builds;
not recommended for the first link.

Decided under the maintainers' standing instruction, review pending
(roadmap question 1461): (a).

## 7. Where the code does not satisfy the DOS host

**I1. A device reset that begins while a holder of the HID core's
`PipeUsers` is suspended beneath it** (`basic/hid/rdcuhdco.c:1711-1718`,
section 3.4). The holders are a Work entry inside `RdcuClPipeReset`
(1889-1902) and a `HidArm2` inside its `RdcuClXferSubmit` (1161-1176),
whichever called `HidArm2`: Work (1934), Attach (1638), a successful
ResetEnd (1767) or the completion `HidDone` (1108), which can itself run
inside a lower edge wait of any work entry (`rdcuclle.h:228-232`). On a
host with no thread, if a reset begins while one of them is suspended on
the same stack, the ResetBegin loop cannot end: only that holder's own
return lowers `PipeUsers`, it cannot return before the reset does, and
the loop has no bound; once the detach has begun its sleeps answer
CANCELLED at once and it is a stall loop (1712-1714). A submit never
waits (`rdcuclle.h:428-437`), so a submit holder is suspended only if
the adapter's submit parks the stack or begins a reset or runs a class
entry inside the call; the contract's "never waits" does not by itself
rule that out.

Bounding the loop is not enough, because the suspended holder resumes
later with consequences the code does not guard. A Work entry stores
RDCUCL_E_KEPT into the instance with no check of the reset's generation
(1896-1903; the reset's own close already reports a keep it finds,
1689-1691), then may send the LED control request and arm the pipe with
no generation test before the arm (section 3.3; 1907-1940). A `HidArm2`
whose submit returns after the reset filled `h->Xfer` for the old pipe
before the call (1166-1172), and on a refusal clears `Active` and, from a
completion, wakes Work (1172-1182), with no generation test: by then a
successful nested ResetEnd may have armed the same `h->Xfer` and `h->Buf`
on the new pipe and set `Active` (1161-1172, 1764-1768), so the late
refusal clears the `Active` of the new transfer, and a late acceptance on
the old pipe would leave two submissions on one descriptor. And the old
`RdcuClPipeReset`'s clear-halt must not reach the restored endpoint
(`rdcuclle.h:498-503`). The first link therefore takes one of:

(1) rdc-usb-dos shows each of these states unreachable: no device reset
is begun while a class work entry is suspended inside a lower edge drain
of one of the reset's pipes (for HID, Work inside `RdcuClPipeReset`);
and its `RdcuClXferSubmit` never parks the stack, never begins a reset
and runs no class entry inside the call, so that no `HidArm2` submit,
from Work, Attach, ResetEnd or a completion run inside a lower edge
wait, is ever suspended beneath a reset; or
(2) **Task 1.6** and an adapter guarantee together, covering every
holder of `PipeUsers` and every arm path (Work, the completion's
resubmission, `HidArm2` from Attach, and ResetEnd's arm). The HID core:
bounds the loop by a count of turns that advances on every turn,
whether the sleep answered ELAPSED or CANCELLED, each turn counting its
requested length, up to the 2000 ms of requested sleep of
`MSC_RESET_WAIT_MS`, leaving earlier when `PipeUsers` reaches 0; the
figure is requested sleep, not a wall-clock or V86 slice bound, since a
sleep promises at least its request and a CANCELLED one returns at once
(`rdcuclsv.h:126-143`); takes the reset generation before each holder's
call and compares it after: a Work entry that sees it changed discards
the late result of its `RdcuClPipeReset` and exits or revalidates the
restored instance before it sends or arms anything; a `HidArm2` submit
that began before a reset, on its return, compares the generation, and
if it moved the holder clears the `Active` it set itself (no restored
arm can have run, since none is made while it is unsettled), lowers
`PipeUsers` and asks `RdcuClWakeWork`, so that the owed arm of the
restored instance runs from Work; and a ResetEnd that finds a holder
from before the reset unsettled records that its arm is owed and wakes
Work instead of arming. Without the clear, `Active` set by the stale
holder makes every later arm answer RDCUCL_OK with nothing armed
(1153-1161), and the instance stays unarmed until detach. The adapter: a
lower edge call parked on a pipe has no effect on the new pipe after a
nested `RdcuClPipeClose` of that pipe (the stale handle answers
RDCUCL_E_PARAM, a submit on it is refused and never accepted onto the new
pipe, a clear-halt already under way is fenced or settled before the
endpoint is restored, no clear-halt or completion reaches the restored
endpoint, no completion runs twice), and a close that finds a kept
transfer reports RDCUCL_E_KEPT even if the parked call saw it first.

Until (1) or (2) holds, integration of the HID core is closed for any
host that can begin a device reset in one of those states.

**I2. Storage: a reset that crosses a command or its recovery.** First,
a cost: on a parked host ResetBegin makes up to 200 sleeps of 10 ms per
instance with a command in hand (`rdcumsco.c:3992-3999`), 2000 ms
requested at most and fewer if a sleep answers CANCELLED, plus its
cancels and closes; a sleep promises at least its request, not a latest
return (`rdcuclsv.h:137-143`). Second, the guard that a command which
crossed a reset sends nothing more is tested at some places only:
`BotStageError` (589-598), before and after the data stage (704, 717),
after a status read stall (626), and in the CBI paths at 958-964,
1011-1013, 1034, 1041, 1053, 1061-1066. It is not tested after a valid
status block, so a split READ or WRITE can dispatch its next command on
the restored device (`SlotReadWrite`, 1939-2020; `MscCommandD` takes a
new generation, 1389-1435); not between the cancels of recovery and its
class reset request (`BotResetRecovery`, 560-578; the unscoped helpers
459-487), nor between its two clear-halts (575-578); not in the CBI
recovery between its cancels, the ADSC reset request and the status wait
(875-907, 826-838); and not before a status read repeated after a
successful clear-halt (623-634), which can submit on the new IN handle.
`MscMove` tests the guard between the parts of a data stage (512-526), and
CBI recovery tests it after the status wait but not between its
individual clear-halts (887-907). A resumed recovery can send a cancel to a restored pipe and a class reset
request or a clear-halt to the device or the restored endpoint. The
first link needs rdc-usb-dos to exclude a device reset while a storage
command or its recovery is parked, or to show that those continuations
are harmless to the restored pipes, the device and the request's
data. The exclusion covers the whole outer operation, not only the command
that was in hand when the reset began: `MscCommandD` takes the instance's
command count down before its caller reads the result, so a failed status
block received across a reset can be followed by a REQUEST SENSE on the
restored device (1481-1485, 1522-1535, 1696-1706), and a flush, a
removal's unlock and eject, a CBI sense probe or a retry can start a new
command after a crossed reset (3093-3147, 3215-3248). A core change would
capture the reset generation across the outer request or operation and
test it before each further send, the next command of a split request and
each continuation; it would be a task of its own;
it is not asked now.

**I3. The cancelled-wait loop** (`rdcuclsx.c:96-105`) ends only once
the transfer's completion has been delivered, by the drain that owes it
before the frame resumes, or, while the waits are not cancelled, by a
delivery path a wait may run; rdc-usb-dos owes the proof of section 4.6
item 2, with (i) the only form once the waits answer CANCELLED. Nothing is asked of this repository now. The wait's result can precede or race the callback, and the loop stops
when `SxDone` sees `Done` from any legal delivery; where the helper's own
cancel does not act, the reset's drain is the completion that is still
owed. A bound on the helper's loop would not be a fallback: returning on expiry with the
transfer still outstanding would let the caller unwind while the
descriptor and buffer are the layer below's (`rdcuclsx.c:63-71`,
88-110; `rdcuclle.h:262-278`, 294-309). Any change would have to end in
a terminal completion with an explicit ownership outcome, or keep the
call and its storage parked; if the proof cannot be given for the reset
gate's refusals, that change, with the contract text it needs, is a task
of its own.

**I4. The class code reuses buffers a keep makes the lower layer's, and
the contract has no clause for an adapter that copies** (section 5.3):
`SlBuf`, the CD `small` buffer, the request's data address and the
instance's own. The first link needs either (i) the contract clause of
**task 1.7** with the adapter's retention of its own independent
storage (5.3 (i)), or (ii) class changes with the gating and retention of
5.3 (ii), which would include the writes the core and the CD link make
to state in the containing allocations beside a kept buffer (`Done`,
`Kept`, `Busy` of the sync context, `rdcuclsx.h:20-35`; the drive state
beside `small`, `rdcucdco.c:52-73, 89-124`); one of them, once its obligations are met, together with the
terminal control results of 5.3, is sufficient.
Integration stays closed until one is.

**I5. The storage, HID and helper code does not handle
RDCUCL_E_KEPT_PENDING, RDCUCL_E_HANDBACK or RDCUCL_E_HANDBACK_GONE**
(section 5.3): the first link never produces them.

**I6. A request has no overall bound and no abort** (section 4.2): the
class code offers no way to end a request that a hold limit needs ended.
The host leaves the call outstanding and retires what it holds
(rdc-usb-dos record 0010, section 20.3), or begins the detach, which
ends the waits with RDCUCL_WAIT_CANCELLED but not the transfers' drains
and cannot enter Detach until the work entry has unwound
(`rdcuclen.h:19-41`). A host that gives its caller an early reply while
the class call is still parked must keep out of reuse what that call
still uses: `SlotToUnit` holds a request on its stack that refers to the
`SCSI_REQ`'s data and sense and writes the status and count back to the
original request when `RdcuMsExecute` returns (`rdcumssl.c:224-249`), and
the pinned DOS CD link keeps its request and event in the drive's object
(`rdcucdl.c:40-48`, 79-134). Ending the caller's request and unwinding
the class call are two different events. The slot layer's own state is
shared across devices: `SlBuf` is passed through any parked partition
read, and one arrival list is reset by `RdcuMsSlAttachBegin`
(`rdcumssl.c:99`, 291-314, 450-475, 1173-1198, 1220-1229); the host keeps
single ownership of those paths across parking and caller retirement, as
the one guarded pump of rdc-usb-dos record 0010, section 20.3, does.

**I7. Scheduling obligations.** HID Work sets `*not_before` only when it
returns RDCUCL_WORK_PASS_DONE and may leave it untouched on
RDCUCL_WORK_IDLE, which asks for a call on a wake (`rdcuhdco.c:1872-1875`,
1922-1941); on PASS_DONE it is called again at or after `*not_before`, or
sooner on a wake (`rdcuclen.h:149-155`;
`rdcuhdco.c:1927-1940`); the storage media poll needs
`RdcuMsSlService` called, with the queue empty, often enough for the
effective interval of section 3.5 (`rdcumssl.c:195-218`,
`rdcumsco.c:3011-3015`); a due interval is a minimum gap, not a maximum.

**I8. The CD core reads fixed-format sense** (section 6.3). The packet
header already requires 18 bytes of fixed format with result 2
(`rdcucdif.h:25-31`), so descriptor-format sense copied through by the
pinned link breaks that interface rather than adding a requirement of the
CD core; the fallback of result 1, which the link never returns, needs
fixed format too. `RdcuCdCmd`
indexes bytes 2, 12 and 13 (`rdcucdco.c:59-73`), although
`RdcuCdSenseParse` in the same set (`rdcucdmc.c:89-120`) reads both
formats and `RdcuCdCmd` does not call it; the storage core's sense
fetch passes what the device sent and the pinned DOS link copies it
(`rdcumsco.c:1525-1538`; `rdcucdl.c:125-131`). Before the CD ready and
read paths are enabled, DOS shows that its supported path supplies valid
fixed-format fields, or normalizes both formats and handles an
unavailable field before returning packet result 2: the 18 byte
`SenseLength` of the slot does not prove that bytes 12 and 13 were
received, and a byte past the fixed format's additional sense length that
is only padding would be read as an ASC or ASCQ (`rdcucdco.c:59-73`,
104-118; `rdcuscmd.c:269-289`).

**I9. The CD packet's count on a failure** (section 6.3). The packet
header asks `done` to be the bytes the command moved, data in or out,
also on a failure (`rdcucdif.h:29-31`). The pinned DOS link sets `done`
to 0 for a slot not present, for `SRBST_SELECTION_TIMEOUT` or
`SRBST_NO_DEVICE`, and for a CHECK CONDITION without usable autosense,
whatever the slot's `Transferred` (rdc-usb-dos `60cb08f4`,
`src/common/rdcucdl.c:85`, 117-134). A split cooked READ whose earlier
commands moved their data and whose later command lost the device, or
lost its sense fetch, reports those earlier bytes in `Transferred` with
one of those statuses (`rdcumsco.c:1994-2039`; section 6.1), so the link
loses them. The slot's count is itself a lower bound: on a failure it
is the whole commands before the failed one, and omits what the failed
command moved (2032-2039). The CD core reads `got` only after a GOOD
answer (`rdcucdco.c:83`, 152, 250-275; `rdcucdmc.c:174`, 199), so the
loss is DOS's own, for the callers to which it reports a partial read.
The first link takes, as part of decision 4 (a): `done` after
`UsbScsiExecute` has run is the slot's `Transferred` on every mapping,
the not-present, 0x0A and CHECK CONDITION paths included, and is read as
the bytes known moved from the start of the buffer, a lower bound on a
failure; `done` stays 0 for a refusal before dispatch (the link's
presence test before the call). This is a change of rdc-usb-dos's
`src/common/rdcucdl.c`, which it owns; nothing in this repository
changes for it, and an exact count on a failure would need the slot
interface change of 6.5 (b). Its fixture: a split cooked READ that loses
the device, and one that loses its sense fetch, after one command has
succeeded, each checking `got` and the result.

**I10. The CD core reads header bytes past `got`** (section 6.3). The
header says no byte past `got` is parsed (`rdcucdif.h:29-31`);
`RdcuCdReadToc` reads the answer's length word before `answer_len`
compares `got` with the 4 byte header (`rdcucdmc.c:199`, 51-58), and
`RdcuCdCmd` reads sense bytes 12 and 13 once 3 sense bytes came
(`rdcucdco.c:59-62`). The effect is nil for READ TOC: `answer_len`
answers -1 when `got` is under 4 whatever the length word read, and with
`got` of 4 or more the word lies within `got` (`rdcucdmc.c:51-58`, 199);
the bytes past `got` may be zeros of the clearing (191) or bytes the
device sent beyond a Bulk-Only residue (`rdcumsco.c:681-684`), never
bytes of an earlier command. The sense case reads a buffer cleared
before the fallback REQUEST SENSE of a result 1, which the pinned link
never returns (`rdcucdco.c:58`), and is the one I8 covers.
Nothing is asked for the first link. If strict conformance to the header
is wanted, the change is to test `got` before reading the length word,
a CD core change that would be a task of its own; it is not asked now.

## 8. What the class code requires of the DOS host, by reference

| Rule | Symbol | Where |
|---|---|---|
| One work entry at a time per instance, waits served on its stack; Deferred between turns of those waits and from the tick, never nested; a reset may run beside, as the contract states, a detach due during a reset waits for it, and no reset begins once the host is about to enter Detach | `RDCUCL_CLASS` entries; `RdcuClSleep`, `RdcuClEventWait` | `rdcuclen.h:19-29, 48-83`; `rdcuclsv.h:138-140`, `173` |
| One executor for the whole slot layer and per-instance serialization of slot-layer and unit-core calls; no Detach inside one; another thread queues | `UsbScsiExecute`, `UsbScsiSync`, `UsbScsiRemove`, `RdcuMsSlService`, `RdcuMsSlAttachEnd`, `UsbScsiQueue` | `rdcumsun.h:24-27`; `rdcuclsx.c:136-138`; `rdcumssl.c:10-12, 90-101`; `rdcumssc.h:118-121` |
| `RdcuMsSlAttachBegin` before the storage Attach and `RdcuMsSlAttachEnd` after it; `RdcuMsSlDetachEnd` after Detach returns (there is no begin hook for Detach) | | `rdcumssl.c:1215-1234` |
| Slot service called often enough for the effective poll interval | `RdcuMsSlService`, `UsbScsiPollMs` | `rdcumssl.c:195-218, 864-886`; `rdcumsco.c:3011-3015` |
| `UsbScsiGetSlot` with 0 to 7, from the executor | | `rdcumssl.c:927-929`; `rdcumssc.h:119-120` |
| Hooks present; `OsScsiMediaChange` records and returns | `RdcuMsSlLock`, `RdcuMsSlUnlock`, `RdcuMsSlWake`, `RdcuMsSlDevice`, `RdcuMsSlConfig`, `OsScsiMediaChange` | section 3.5 |
| Lower edge accepts a bulk pipe of 32,768 bytes, `Transfers` 1; an interrupt pipe of up to 1,024; control transfers with the given timeouts; the configuration copy and its endpoint descriptors stay valid across a port reset; each interface presented to Attach at alternate 0, and for HID the first interface descriptor of its number in the copy is alternate 0's, so the endpoint HID saves is one of the alternate a reset restores (section 3.2) | `RdcuClPipeOpen`, `RdcuClDevControl`, `RdcuClDevInfo` | `rdcumsco.c:3421-3461, 3464-3478, 3525`; `rdcuhdco.c:1359-1386, 1479-1500, 1551-1557, 1743-1746`; `rdcuclle.h:170-182, 406-416, 524-533` |
| Drains that act complete every transfer before returning. A close or a cancel the reset's gate refuses does nothing itself; the transfer is then completed by the reset's own drain, which must already have delivered the completion before the parked caller is resumed into the helper's wait loop (4.6 item 2), or DOS excludes that interleaving. A pipe that the gate admitted a cancel on keeps refusing submits until it is closed; an ordinary cancel or reset admits them again on return unless the pipe has a keep | `RdcuClPipeClose`, `RdcuClPipeCancel`, `RdcuClPipeReset` | `rdcuclle.h:240-286, 418-425, 518-528`; `rdcuclsx.c:88-103` |
| Exactly one Complete per accepted transfer; for each submission the transfer, its `Lower[]` and its buffer return to the core at the entry of its Complete, the adapter's bookkeeping of that submission finished before the call and nothing of the descriptor touched after it returns, a new submit of the same descriptor from inside Complete accepted (section 5.1); except RDCUCL_E_KEPT, whose transfer and buffer stay below; no late handback | `RdcuClXferSubmit`, `RDCUCL_XFER_DONE` | `rdcuclle.h:228-238, 262-278, 294-304, 357-362`; `rdcuclsx.c:22-52`; `rdcuhdco.c:1108, 1161-1172` |
| After RDCUCL_E_KEPT the adapter retains its transfer slot and the storage it owns; the copy-only keep rule is conditional on the agreement of task 1.7, and until then the ordinary rule keeps the core's descriptor, buffer and containing memory below (`rdcuclle.h:262-278, 294-303`); control transfers end terminally at their timeout (`rdcuclle.h:383-394`) | | section 5.3 |
| HID Work called again at or after `*not_before`, or on a wake | `RDCUCL_WORK_PASS_DONE` | `rdcuclen.h:149-155`; `rdcuhdco.c:1880-1887, 1927-1940` |
| HID calls of the glue in any context but an interrupt, lock held or not | `RdcuHidSetLeds`, `RdcuHidSetTypematic`, `RdcuHidInfo` | `rdcuhdin.h:74-93`; `rdcuhdco.c:1991-2037` |
| HID host callbacks: the repeat callbacks never wait (`rdcuhdin.h:66-72`) and `RdcuHidPadAllowed` is a work-context call of Attach whose prompt return is DOS's policy, not a bound this code shows; none is called with the lock held; they run from a completion, which may be a lower-edge work-context wait that runs completions, from Deferred (key repeat, touchpad and touch screen ticks, which also give pointer events), and, for the release of held input, from Detach and ResetBegin in work context; the key and pointer events are objects on the core's stack, valid only for the call: a host that queues delivery copies the values before it returns (`rdcuhdco.c:243-270, 300-309, 471-486, 1965-1978`; `rdcuhdtp.c:491-499`); `RdcuHidPadAllowed` is asked at Attach; `RdcuHidRepeatAllowed` is asked before the hold that would give a repeat and a host that merges keyboards answers FALSE for all but the last keyboard that began one, and one that does not answers TRUE (`rdcuhdin.h:66-72`) | `RdcuHidKeys`, `RdcuHidPointer`, `RdcuHidPadAllowed`, `RdcuHidRepeatBegins`, `RdcuHidRepeatAllowed` | `rdcuhdin.h:58-72`; `rdcuclle.h:228-238`; `rdcuhdco.c:1406-1425, 1645-1682, 1965-1987` |
| Deferred is run on a due timer (`RdcuClTimerAt`); a Work wake asked while a pass runs brings the next call forward and is not lost | `RdcuClTimerAt`, `RdcuClWakeWork` | `rdcuclsv.h:179-200` |
| CD: calls sharing a drive's state and `small` are serialized on the slot executor; the packet consumes a 12-byte CDB; fixed-format sense; `done` the slot's count on every mapping after dispatch (I9); the conversions are pure | `RDCU_CD`, `RdcuCdCmd` | `rdcucdco.c:47-125, 205-214, 327-330`; `rdcucdif.h:25-31`; sections 3.6, 6.3 |

## 9. Definition of done

Of this record, for function-drivers:

1. It answers the four questions by core and named interface, names
   `29197a02`, says which answers carry from `1c21f9df`, pins each rule
   to a symbol and a line, and lists every incompatible requirement
   (section 7).
2. An independent review of it finds nothing it asks to change; the
   record is then agreed under the blanket decision (`AGENTS.md`, "How
   work is done"). Completing this documentation task (1.5) does not
   require the follow-up implementations to be complete; tasks 1.6 and
   1.7 still need their own applicable agreed designs before behaviour or
   `src/include` changes are written, and 1.7 the update of the
   repositories that build the cores (`AGENTS.md`, "How work is done").

Before the first link enables integration (the work of the tasks and of
rdc-usb-dos):

3. I1 is closed by (1) or (2) of section 7: rdc-usb-dos shows each of
   its states unreachable (a Work entry suspended in `RdcuClPipeReset`,
   and a `HidArm2` submit from any caller suspended beneath a reset), or
   task 1.6 is merged with its host tests and the adapter guarantee is
   recorded.
4. Task 1.7 is agreed and merged, with the adapter retaining its own
   storage, or class changes of 5.3 (ii) are made; and in either case
   the adapter returns terminal results for the control transfers of
   5.3.
5. rdc-usb-dos has recorded, by reference to its record 0010, section
   21.5: that it links this record; the admission bound for the storage
   and CD dispatch paths, that a READ or WRITE whose block (the data
   length divided by the CDB's block count) exceeds 64 KB is never
   dispatched, or an equivalent proof that the split loop of
   `SlotReadWrite` returns (`rdcumsco.c:1928-1953`, 1994-2019), the named
   CD reads (2048 and 2352 byte sectors) being evidence for those calls
   and not for the general packet callback (`rdcucdl.c:79-105`);
   completion delivery inside every class wait and lower-edge drain
   (4.6 item 1) and the scheduling obligations of I7; the proof of
   section 4.6 item 2;
   the retention of I6 on an early reply, with the hold and VM
   destruction fixture verifying it (the live class request, its buffers
   and its enclosing state stay out of reuse until the call unwinds, and
   anything still kept after that is retained, which is separate from the
   transfer drain and `AbsentDone` proof);
   the exclusion or proof of I2 for a reset that crosses a storage
   command, its recovery or the next command of a split request; the
   fixed-format sense of I8; the CD packet count of I9, with its
   fixture; the presentation of each interface at alternate 0 and, for
   HID, alternate 0 listed first (section 3.2); its enhanced-mode status
   and byte-count
   mappings (ready and change, eject, write protection, partial reads
   and writes, and the failed-reset state kept distinct from a reset in
   progress), kept distinct as section 6 lists them (its record 0010,
   lines 2017-2023 at `60cb08f4`); and that its fixtures in `tests/win386`, which
   it owns, cover the parked worker, VM destruction and the bounded V86
   hold, detach and reset, a completion/cancel race and kept storage,
   with altered copies that catch a double completion, a release before
   the ownership proof and the conflation of the statuses of section
   6.1 and 6.5 (a missing medium, a changed medium, a write-protected
   medium, a gone device, a kept transfer and a transport failure).
   rdc-usb-dos also records, under its own record and cited here for
   reference only, not as a condition of this record: the binding ticket
   and `AbsentDone` after its drain and ownership proof, one class
   completion kept distinct from one V86 transport reply (its record
   0010, lines 2008-2023 at `60cb08f4`), and the qualified service
   deadlines and hold exit before live admission (its sections 20.3,
   21.3).
