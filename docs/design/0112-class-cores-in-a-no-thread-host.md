# 0112 - The storage, CD and HID class code in a host with no thread

Status: proposed under the blanket agreement, review pending. Tasks 1.5
(this record) and 1.6 (the HID reset wait, section 7).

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
`file:line` below is at that commit and relative to `src/`. Nothing is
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
need to make a decision, you may take the recommended option and
consult [an independent review] with it."; the words in brackets stand
for the reviewing step the instruction names, which this repository
does not name): the recommended option is taken, pending an independent
review, and is not a pick of the maintainers. Where the code does not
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
| `basic/storage/rdcumssl.c`, `rdcumssc.h` | NT 3.x and 4.0 placeholder state (`PhSeen`, `PhAttention`, `PhDeferred`); `SCSI_SLOT_INFO.Pad` is `PlaceholderSeen`, same size; a poll clause that needs `PhParts` (`SlPoll`, 208-210). The attention for a medium a file system may still hold mounted is raised by `SlReadyMedium` after the unit core's call returns (511-526, 1183, 853); at the old pin `RdcuMsUnitArrived` raised it. | The placeholder state is reached only through `UsbScsiPlaceholder` (`rdcumssl.c:530-546`); the attention is raised only after `UsbScsiFreeze` (521-524). DOS names neither. |
| `basic/storage/rdcumsco.c`, `rdcumsun.h` | Timed and scoped requests, qualification, asynchronous disk pieces, the host-supplied transport engine, write-dirty tracking (record 0103). | The slot layer sets none of the timed, stamped or asynchronous request flags (`rdcumssl.c:224-256`). Changed functions with an effect on the slot path: `CompleteFromDevice` (timed statuses only), `SlotReadWrite` (dirty tracking; the 64 KB retry now needs the command dispatched), `UnitQuiet`, `RdcuMsFlush` (an ejected unit with a write after the eject is flushed; DATA PROTECT 27h/00h-02h on a clean unit is success), `RdcuMsRemove` (the same ejected-dirty rule), `BotCommand` and `CbiCommand` (native submission evidence, which the slot layer does not use; the order of `BotResetRecovery`'s steps is unchanged), `UnitRun`. The split limit takes `XferCeiling` when it is not 0 (`SlotReadWrite`, 1907); only `RdcuMsUnitLimitXfer` sets it (`rdcumsco.c:2787-2796`) and DOS does not name it. |
| `basic/hid` | `rdcuhdco.c`, `rdcuhdin.h`, `rdcuhdtp.c`: comment lines only. | None. |
| `basic/cdrom` | `rdcucdco.c`, `rdcucdif.h`: comment lines only; `rdcucdmc.c`, `.h` unchanged; `rdcuomc.c`, `.h` added (not named). | None. |

Which answers carry to `1c21f9df`:

- HID and CD: every answer carries; the code is the same, and the
  interfaces they use below them (`RdcuClDevControl`, the pipe and
  transfer operations, the drain rule) have the same text. What does
  not carry is the contract text around them: the three late handback
  statuses are absent at `1c21f9df` and present on the release line
  since 0.1.2.0 (`f3bf9808`) and at `29197a02` (section 5.3).
- Storage, carried because the function text is identical in both
  commits: `UnitExecute`, `MscAttachLun`, `RdcuMsUnitWork`, `SlotPoll`
  (the unit core's), `MscFree`, `MsClResetBegin`, `MsClResetRestore`,
  `MsClResetEnd`, the class table and match row, and every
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
  everything involving timed requests. Line numbers differ in every
  file.

## 3. Decision 1: the class entries and their contexts

### 3.1 The rules the contract states

- Every entry but Deferred is a work entry: called outside every lock,
  on one thread at a time for an instance; it may wait through
  `RdcuClSleep` and `RdcuClEventWait`, which a host with no thread
  serves on the calling entry's own stack (`include/rdcuclen.h:19-29`).
  The deferred entry of the instance may run inside such a wait, never
  a work entry (`include/rdcuclsv.h:138-140`).
- Deferred is never inside another Deferred of the instance and never
  once the host has begun to detach it; a run asked inside Attach is
  made only after Attach has returned RDCUCL_OK (`rdcuclen.h:30-47`;
  `rdcuclsv.h:187-195`).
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
  ResetEnd (`rdcuclen.h:72-83`). A call the gate refuses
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
| Storage `RdcuMsClass` | One row, Fields = class, class 08h, any subclass and protocol (`rdcumsco.c:4128-4130`, `4143`). | RDCUCL_E_PARAM: `RdcuClDevInfo` failed or no alternate 0 descriptor of the interface (3525-3527); protocol other than 50h, 01h or 00h, which refuses UAS 62h (3529-3534); no bulk IN or no bulk OUT endpoint (3450-3452). RDCUCL_E_NOMEM (3537, 3557). Any pipe open status; the pipes already opened are closed (3561-3565, `MscFree` 3483-3488). RDCUCL_E_GONE or RDCUCL_E_FAILED when the detach begun or a kept transfer made the probe fail (3604-3610). A unit that answers no INQUIRY or is not a present device is simply not announced (3278-3294). |
| HID `RdcuHidClass` | One row, class 03h, any subclass and protocol (`basic/hid/rdcuhdco.c:2204-2206`, `2209-2213`). | RDCUCL_E_PARAM: `RdcuClDevInfo` failed, no interface descriptor or no interrupt IN endpoint (1479-1500), no kind taken (1540-1543). RDCUCL_E_NOMEM (1531, 1547, 1623; the last closes the pipe, 1618-1622). The PenPartner mode status (1566-1573). The pipe open status (1612-1617). A failed first submit does not fail Attach (1638-1641); Work arms the pipe again. |
| CD command set | None: it is not a class table. DOS binds a CD to the storage unit whose INQUIRY type is 05h; the unit's type reaches DOS in `SCSI_SLOT_INFO.DeviceType` (`rdcumssl.c:939`). | Not applicable. |

Storage makes one instance per interface and one unit per logical unit
(GET MAX LUN only for protocol 50h, `rdcumsco.c:3586-3593`); each unit
is announced to the host by `RdcuMsUnitArrived`, from inside Attach
(3382), with no lock held.

### 3.3 What each entry calls

Storage (`RdcuMsClass`):

- Attach (`MsClAttach`, 3512-3613), work: `RdcuClDevInfo`,
  `RdcuClMemAlloc`, `RdcuClEventInit` (through `RdcuClSyncInit`, 3549),
  `RdcuClPipeOpen` for bulk IN, bulk OUT and, for CBI with interrupt,
  the interrupt pipe, each with `Transfers` 1, `MaxPackets` 0,
  `Interval` 0 and `MaxLength` 0x8000 (bulk) or 0x400 (interrupt)
  (3421-3461, constants 80-81); `RdcuClConfigGet`
  (`RdcUsbStorageMaxTransferKB`, 3569); `RdcuClDevControl` for GET MAX
  LUN (1000 ms, 3589) and the serial string descriptor (1000 ms, 3395);
  per unit the synchronous commands of `MscAttachLun` (3257-3383) and
  `RdcuClSleep` of 100 ms in its readiness loop (3319). The lower edge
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

- Attach (`HidClAttach`, 1460-1642), work: `RdcuClDevInfo`,
  `RdcuClDevQuery(RDCUCL_Q_MAX_CONTROL)` (1490; no answer, or above
  0xFFFF, is taken as 0xFFFF, and a report descriptor longer than that
  is not read, so the interface may fall back to the boot protocol's
  kinds, 1512-1538), `RdcuClDevControl` for
  GET_DESCRIPTOR of the report descriptor (1521), SET_PROTOCOL (1560),
  SET_IDLE (1565), the PenPartner mode (1241-1264) and the digitizer or
  touchpad mode reports (1272-1309), each 1000 ms; `RdcuClConfigGet`
  twice (1446, 1580); `RdcuClPipeOpen` of the interrupt IN endpoint
  with `Transfers` 1, `MaxLength` the buffer size (8 to 1024) and
  `Interval` the setting's or 0 (1359-1368; the buffer is the endpoint's
  packet size up to 1,024 bytes, raised for a long report to a whole
  number of packets up to 1,024, at least 8, 1597-1610, and the
  transfer submitted has that length, 1165-1168); the first
  `RdcuClXferSubmit` (1638); `RdcuClWakeWork`.
  `RdcuHidPadAllowed` is called from Attach (1410), work, lock not
  held.
- The calls the DOS glue makes: `RdcuHidSetLeds`, `RdcuHidSetTypematic`
  and `RdcuHidInfo` are called in any context, work or deferred and never
  a hardware interrupt, the instance's lock held or not
  (`rdcuhdin.h:74-93`; `rdcuclsv.h:29-31`). `RdcuHidSetLeds` stores the
  wanted state without the lock and calls `RdcuClWakeWork`
  (`rdcuhdco.c:1991-1995`); `RdcuHidSetTypematic` writes two fields
  without the lock (2000-2008); `RdcuHidInfo` reads fields fixed at
  attach (2020-2037). None waits.
- Detach (`HidClDetach`, 1803-1819), work: Gone and Paused under the
  lock, `RdcuClPipeClose` (a drain; every completion runs before it
  returns), then the keys and buttons held are let go through
  `RdcuHidKeys` and `RdcuHidPointer`, so those two host calls are also
  made in work context, lock not held (1645-1682; ResetBegin does it
  too, 1719-1720), then the memory is
  freed unless a transfer was kept.
- Work (`HidClWork`, 1859-1942), work: `RdcuClPipeReset` after a stall
  (1896), the LED output report as a control transfer of 1000 ms
  (1912-1913, 1313-1326, 1212-1215), `RdcuClXferSubmit` (through
  `HidArm2`, 1140-1185). It returns RDCUCL_WORK_PASS_DONE with
  `*not_before` set 10 ms on after a refused submit and 100 ms on
  after more than 20 errors in a row, set only when `NeedService` is
  set and no retry is pending (1880-1887, 1927-1940). The contract
  lets the host call Work "at or after `*not_before`, or sooner on a
  wake" (`rdcuclen.h:149-155`), so Work rechecks the time
  (1927-1931) and the host need not call it at the exact time; it must
  call it, or the pipe is not armed again from Work.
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

CD command set: it has no entries. Every `RdcuCd*` function that sends
a command calls the host's packet function (`RDCU_CD.packet`,
`basic/cdrom/rdcucdif.h:46`, `50-66`) and nothing else; it calls no
service of `rdcuclsv.h`. The context of the call is the context of the
function that called it. In rdc-usb-dos that is the CD link's worker
pass, whose packet function calls `UsbScsiExecute` (rdc-usb-dos
`src/common/rdcucdl.c`, read, not owned here); the contexts of
`UsbScsiExecute` are those of section 3.5.

### 3.4 The three reset entries and the nested exception

Storage:

- ResetBegin (`rdcumsco.c:3977-4001`): sets Resetting and moves
  `ResetGen` under the lock; when a command is in hand (`InCmd`) it
  cancels the three pipes (`RdcuClPipeCancel`, the calls the gate lets
  pass) and then sleeps in `RdcuClSleep(10)` turns, at most
  `MSC_RESET_WAIT_MS` = 2000 ms, until the command leaves; then it
  closes the pipes (`RdcuClPipeClose`). The comment at 3971-3976 says
  that on a host with no thread the command in hand is parked beneath
  this call and leaves after it, touching no pipe: a command that
  crossed a reset sends nothing more (`MscResetting`, 318-325).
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
- ResetEnd (4022-4044): on either outcome the generation of every unit
  whose device reports a removable medium moves and its media are read
  again (`UnitChanged`, 1603-1610); the next request of such a unit that
  is neither INQUIRY nor REQUEST SENSE and that finds the unit not
  ready for removal is answered UNIT ATTENTION 06h/28h and not sent
  (`UnitExecute`, 2196-2243), once the system has not been told. On a
  failed reset it then closes the pipes; on success it clears Resetting
  and calls `RdcuClWakeWork` under the lock.

HID:

- ResetBegin (`rdcuhdco.c:1698-1721`): Paused and `ResetGen` under the
  lock, then **a loop with no bound**: `while (busy)`, one
  `RdcuClSleep(1)` per turn and a 100 microsecond `RdcuClStall` when
  the sleep does not answer ELAPSED, until `h->PipeUsers` is 0
  (1711-1718). `PipeUsers` is raised by `HidArm2` for the length of
  one `RdcuClXferSubmit` call (1162-1174), which never waits, and by
  `HidClWork` for the length of `RdcuClPipeReset` (1889-1902), which
  may wait (`rdcuclle.h:495`). On a host with no thread, if a reset
  begins while the Work entry is suspended inside that
  `RdcuClPipeReset` on the same stack, `PipeUsers` cannot return to 0
  before the reset returns, and the loop does not end. This is the one
  entry of the three cores whose exit needs another work entry to make
  progress: incompatible requirement I1, section 7. A bound on the loop
  ends the wait but leaves the parked `RdcuClPipeReset` borrowing a pipe
  handle that ResetBegin then closes; section 7 says what that needs of
  the adapter.
- ResetRestore (1724-1754): SET_PROTOCOL, SET_IDLE (1000 ms each),
  the PenPartner and digitizer or touchpad modes, `RdcuClPipeOpen`.
  Answers RDCUCL_E_GONE, RDCUCL_E_KEPT or the failing status.
- ResetEnd (1756-1769): on failure it closes the pipe and stays
  Paused "until a successful retry or removal"; on success it clears
  Paused, submits again and wakes Work.

A reset asked from inside these entries answers RDCUCL_E_BUSY and no
core here asks one. No other work entry of the instance is entered
inside them: both cores take their lock for what the reset entries
share with Work (`MscResetting`, `rdcumsco.c:318-325`; `h->Paused`,
`rdcuhdco.c:1703-1705`).

### 3.5 The storage slot layer and the unit core under it

The slot layer is one image-wide table (`Slots[]`, `SlBuf`,
`SlArrivals`, `QueueHead`) with no lock but the queue's
(`rdcumssl.c:90-101`); "one executor for the image enters it"
(`rdcumssl.c:10-12`). Its calls:

| Call | Context and what it requires | Where |
|---|---|---|
| `UsbScsiInit` | Work; once, before the first attach. Reads `RdcuMsSlConfig("RdcUsbStorageMaxDisks", 4)` (8 in a WDM build) and holds the answer to 1..8 in `UsbScsiSlotCount`. The variable is 4 before the call. | `rdcumssl.c:888-905`; `rdcumssn.h:249-251` |
| `UsbScsiPollMs`, `UsbScsiFixedMode` | Variables read at every request and media pass (`SlPoll`, 195-218), not at set time. `UsbScsiPollMs` is set "before the first attach". DOS does not name `UsbScsiFixedMode`; it is 0. | `rdcumssc.h:111-114` |
| `RdcuMsSlAttachBegin` | Work, before the storage Attach: clears the arrival list. | 1220-1223 |
| `RdcuMsSlAttachEnd` | Work, after Attach has returned, also after an Attach that announced units and then failed: counts each arrived unit's partitions (device reads), logs, and calls `OsScsiMediaChange` for each only if `UsbScsiFreeze` was called; then the departures. | 1173-1199, 1225-1229 |
| `RdcuMsSlDetachEnd` | Work, after Detach has returned: logs and calls `OsScsiMediaChange` for each slot let go; no device command. | 1202-1213, 1231-1234 |
| `UsbScsiQueue` | Any context (`rdcumssc.h:157-161`): puts the request on the queue under `RdcuMsSlLock` and calls `RdcuMsSlWake`. A caller on another thread uses it, or an `Internal` 4 request for a snapshot, rather than `UsbScsiExecute`. Not on DOS's list. | 816-830, 775-795 |
| `RdcuMsSlService` | Work: runs the queued requests one at a time through `UsbScsiExecute`, calling each request's Complete; when the queue is empty, the media work of every slot in order. It has no yield point or quota: it runs every request queued, those queued while it runs included, and then every slot; its length is the sum of the commands it runs (section 4.2). | 864-886; 835-862 |
| `UsbScsiExecute` | "Worker context" (`rdcumssc.h:118`). Runs the request to its end before returning and returns TRUE on every path of this commit (697-759, 761-814); it never calls `r->Complete`: only `RdcuMsSlService` does. The FALSE ("completes later") of the header is not produced. | `rdcumssl.c:761-814` |
| `UsbScsiSync`, `UsbScsiRemove` | Worker context, "nothing else running on the device". | 992-1004; 1043-1068 |
| `UsbScsiSlotPresent`, `UsbScsiGetSlot` | Work, lock not held: both call `RdcuMsUnitInfo`, which takes the instance lock and is not for deferred context (`rdcumsun.h:27-28`, `rdcumsco.c:2747-2785`). `UsbScsiGetSlot` does not check `Slot` (927-929): 0 to `SCSI_MAX_SLOTS` - 1 only. `UsbScsiSlotPresent` answers 0 out of range (972-974). From another thread only the snapshot request (`Internal` 4) is allowed (`rdcumssc.h:119-120`). | 927-958; 968-980 |
| `RdcuMsSlLock`, `RdcuMsSlUnlock` | The host's. Taken in `UsbScsiQueue` (821-828) and in the service's dequeue (867-875), "from any context and never held long" (`rdcumssc.h:157-160`); between them the layer touches the queue pointers only. | |
| `RdcuMsSlWake` | The host's. Called by `UsbScsiQueue` after the unlock (829): the executor must then run `RdcuMsSlService` soon. Never called if no one calls `UsbScsiQueue`. | |
| `RdcuMsSlDevice` | The host's. Called with the handle an instance was attached with, from `UsbScsiGetSlot` (943), the arrival line (1109, 1191); it must answer at once for any such handle; the answer is `SCSI_SLOT_INFO.DevIndex`. | |
| `RdcuMsSlConfig` | The host's (`OsGetConfig`, `rdcumssn.h:66`), called only by `UsbScsiInit`, work context (`rdcumssn.h:249-251`); the layer bounds any value to 1..8. | |
| `OsScsiMediaChange(Slot)` | The host's. Called from work, with no lock held, from `RdcuMsSlAttachEnd` (after `UsbScsiFreeze` only), `RdcuMsSlDetachEnd`, `RdcuMsSlService` (when a slot's fixed state changed, 855-858) and `UsbScsiRemove`/`UsbScsiEject` (1033, 1064). The slot layer continues with its own state after the call returns, so the hook is to record the change and return, and not to enter the slot layer. A file system still mounted on the slot must re-verify the volume before trusting anything it cached (`rdcumssc.h:139-142`). The media work (`RdcuMsUnitWork`) returns for a unit that is not a disk (`rdcumsco.c:3004`), so a CD's medium is never polled or announced by it; arrival, departure and removal of a CD notify like any slot's. When an Attach that announced units fails, `MscFree` has them leave (`rdcumsco.c:3604-3609`, 3483-3494), so `RdcuMsSlAttachEnd` skips them in its arrival loop and reports them in its departure loop (`rdcumssl.c:1177-1181`, 1202-1213). | |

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
  `RdcuMsUnitWork`, never with a lock held, and ask no command
  (`rdcumsun.h:29-35`, `rdcumssl.c:1074-1168`).
- Media polling: `RdcuMsUnitWork` polls only a unit that is a disk,
  reports a removable medium and has a non-zero interval, and only when
  `now - PollMs >= PollEvery` (`rdcumsco.c:3004-3015`). The interval is
  `UsbScsiPollMs`, lowered to 1000 ms for a fixed-reported or ejected
  slot when `UsbScsiFixedMode` is not 0 and for an empty placeholder
  slot (`rdcumssl.c:195-218`); with `UsbScsiFixedMode` 0 and no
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
timeout of 2000 ms (59). The packet function is given `ms` as a hint:
the header says a transport may take longer and the core "keeps no time
limit of its own around the call" (`rdcucdif.h:15-25`). The slot path
ignores `ms`: `UsbScsiExecute` takes no deadline; its bounds are the
unit core's stage bounds (section 4). `RdcuCdReady` also reads the
host's clock, `RDCU_CD.clock`, in any context (`rdcucdco.c:93`). The
packet function of rdc-usb-dos, pinned at its `60cb08f4`
(`src/common/rdcucdl.c:79-140`; the clock, 206; read, not owned here),
builds a `SCSI_REQ`, calls `UsbScsiExecute`, measures the time taken,
logs and counts a command that took longer than `ms` and delivers its
answer as it came; it returns 0, 2 or -1, never 1, and its event wait on
a FALSE return of `UsbScsiExecute` (`CD_UAS_MS`) is unreachable on this
commit's slot path. `RdcuCdInit` sends commands
(`RdcuCdReady(cd, 1)`, `rdcucdmc.c:65-75`), so it is a work-context
call that waits; so are `RdcuCdMediaChanged` (78-84) and
`RdcuCdMedia` (`rdcucdco.c:172-176`), which call `RdcuCdReady`. The
`small` buffer the host gives (256 bytes, `rdcucdif.h:62`) is the data
buffer of READ CAPACITY, READ TOC and READ SUB-CHANNEL and the sense
buffer of the same call (`rdcucdco.c:53, 82, 249, 272`); it must be
memory the lower edge may keep, as section 5.3 says.

### 3.7 Options

(a) **Recommended.** The host runs every class entry but Deferred, every
slot-layer call and every CD call as a work entry on one executor, one at a time
per instance, with the contract's waits served on that entry's own
stack; it runs Deferred (HID only) between turns of those waits and
from its tick and never nested; it honors RDCUCL_WORK_PASS_DONE's
`*not_before`; and it keeps the serialization and ordering rules of
section 3.5. No entry of the storage or CD code requires a separately
scheduled context. The one entry that does is the HID ResetBegin wait
of section 3.4, which is dependency I1: integration of the HID core
stays closed for a host that can begin a device reset while a HID Work
entry is suspended in `RdcuClPipeReset`, until rdc-usb-dos shows that
state unreachable or task 1.6 is merged and the adapter guarantee of
section 7 (I1) holds. The storage ResetBegin wait
is not a dependency: it ends at 2000 ms.

(b) Give each instance a scheduled context of its own for Work and for
the reset entries. Not recommended: the host has no second stack but a
parked one, and the contract already serves waits on the parked stack.

Decided under the maintainers' standing instruction, review pending:
(a).

## 4. Decision 2: waits and progress

### 4.1 The services the cores use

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
  `106-109`); a transfer that completed first keeps its own result.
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
  a READ or WRITE is split into commands of at most the limit (64 KB
  for Bulk-Only and CBI, `MSC_CMD_MAX`, 79 and 1930-1932, or
  `XferCeiling` or `MaxXfer` if smaller) rounded down to whole blocks,
  at least one block; a request whose length is 0 or not a multiple of
  its block count is one command (1934-1937); so is any other command
  (for a CD, READ CD), its data in parts of 32,768 bytes. A failed
  command over 64 KB is tried again at 64 KB (2006-2014). There is no
  bound on the request.
- `UsbScsiSync` is one SYNCHRONIZE CACHE, sent again after a UNIT
  ATTENTION, each followed by a REQUEST SENSE after a check condition
  (`RdcuMsFlush`, 3075-3156). `UsbScsiRemove` is that flush, then
  PREVENT ALLOW MEDIUM REMOVAL, then for a removable device START STOP
  UNIT (3199-3250).
- Control transfers (`RdcuClDevControl`, `timeout_ms` the whole transfer,
  `rdcuclle.h:383-391`): GET MAX LUN 1000 ms (`rdcumsco.c:3589`), the
  identity string 1000 ms (3395), the Bulk-Only reset 2000 ms (571), the
  CBI command block 5000 ms (891, 957, 1020-1024).
- Sleeps: the CBI reset wait, `RdcuClSleep` of at most 100 ms per turn
  and 5000 ms in all (`CBI_RESET_MS`, 798, 818-854); the unit readiness
  loop at attach, `RdcuClSleep(100)` between TEST UNIT READY commands:
  the 5000 ms is tested after a command and its sense have ended and
  before the sleep, so the loop ends after the first pass that finds
  more than 5000 ms gone, each pass being commands at their stage bounds
  (3296-3324); the ResetBegin wait, at most 200 turns of
  `RdcuClSleep(10)`, 2000 ms requested (3992-3999). In the first two, an
  answer of CANCELLED ends the loop with the instance Gone
  (`MscSeen(..., TRUE)`, 849, 3320).
- Attach adds, per unit: INQUIRY up to three times, each with a REQUEST
  SENSE after a check condition (3276-3284), the readiness loop, one or
  two MODE SENSE reads for write protection (3351-3352) and READ
  CAPACITY(10), which after a UNIT ATTENTION is sent again and for a
  last block of FFFFFFFFh is followed by READ CAPACITY(16) and its sense
  (3360, 2831-2895).
- `RdcuMsSlAttachEnd` counts partitions per arrived disk unit with
  `UsbCountPartitions` (`rdcumssl.c:450-488`, `391-434`): READ(10) of one
  block (MBR), then the chain of extended boot records, at most 128
  reads (guard at 416), or for GPT the header and the entry array in
  reads of at most 16 KB (`SL_BUF_SIZE`, 66) for at most 1,024 entries
  of at most 1,024 bytes (350-367), and with `UsbScsiFixedMode` 1 one
  more read of block 0. Each read is a request of the slot's own
  (`ReadBlocks`, 291-315) with its commands, retries and recovery.
- `RdcuMsSlService` runs every queued request, then for each slot in
  order `RdcuMsUnitWork` (835-862): a TEST UNIT READY (and REQUEST
  SENSE) when its poll is due, up to three rounds of READ CAPACITY and
  MODE SENSE when a medium may be new (`rdcumsco.c:2999-3048`), then
  the partition count above. It visits all `UsbScsiSlotCount` slots in
  one call.
- Cancellation. The only input to a storage call in flight is the wait's
  answer RDCUCL_WAIT_CANCELLED, which the host gives once the detach of
  the instance has begun. The part is then cancelled (`PipeCancel`), the
  instance marked Gone (`MscSeen`, 291-305; `rdcuclsx.c:85-87`), the
  call returns RDCUCL_E_CANCELLED or the status a part that ended by
  itself had, and every later call answers `RDCUMS_S_NO_DEVICE` at once
  (`rdcumsco.c:2370-2373`). A request has no abort of its own, and a
  host that leaves a call outstanding (a hold that ends, rdc-usb-dos
  record 0010, section 20.3) does not end it by this.

### 4.3 CD command set: waits and bounds

Each `RdcuCd*` call that sends a command waits once per command and
states `ms` as a hint to the packet function (`rdcucdif.h:15-25`); the
slot path ignores it, so each wait is the storage bound of section 4.2.
The hints, which a host that enforces them would apply: TEST UNIT READY
5000 ms, up to four in a row while the answer is a unit attention
(`rdcucdco.c:100-103`), READ CAPACITY 5000 ms (82), REQUEST SENSE 2000 ms
(59), a READ of sectors 20,000 ms (151, `rdcucdmc.c:173`),
READ TOC, READ SUB-CHANNEL, GET CONFIGURATION, MODE SENSE 5000 ms
(`rdcucdco.c:249, 272`; `rdcucdmc.c:198, 293, 358, 426`), START STOP UNIT
10,000 ms (223), PREVENT ALLOW MEDIUM REMOVAL 5000 ms (232), PLAY AUDIO
10,000 ms (302, `rdcucdmc.c:515`), PAUSE RESUME and STOP PLAY 5000 ms
(320, 339), a pass-through 20,000 ms (186). `RdcuCdReadBlocks` makes up
to three reads, after one `RdcuCdReady` (159-168); `RdcuCdReady` itself
asks for a TEST UNIT READY only when the answer is older than 1000 ms
(ready) or 500 ms (not ready), unless forced (94-97). `RdcuCdAudioBusy`
is not a flag read: it sends READ SUB-CHANNEL when a medium is present,
a play is recorded and it is not paused (280-283). `RdcuCdInit` asks
for READ CAPACITY only after a ready TEST UNIT READY (`rdcucdco.c:121-123`).
`RdcuCdReadSectors` and `RdcuCdRead12` send nothing for a count of 0 or
one whose length reaches bit 31 (129-135, `rdcucdmc.c:164-170`). The conversion helpers `RdcuCdLbaToMsf`,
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
  `RdcuHidInfo`) and the host callbacks of the core wait for nothing
  (section 3.3). The LED output report is sent from Work, and no control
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
- No drain carries a byte count; the handle and the transfers' buffers
  are valid again after RDCUCL_OK and, for a kept transfer, never.
- A queued `RdcuMsSubmit` request that Detach answers
  `RDCUMS_S_NO_DEVICE` with count 0 through its own Complete is not a
  transfer completion (`rdcumsco.c:3495-3501`).

### 4.6 Waits that need progress the entry does not make itself

1. **Completion delivery during an event wait.** Every
   `RdcuClEventWait` of `rdcuclsx.c` is ended by a completion callback
   (`SxComplete`, 30-40). The core makes no progress of its own while it
   waits; the host must run the completion, from the wait itself or from
   an interrupt or timer context. The contract allows both: a completion
   runs "deferred, or a host's stall and poll (a work-context wait of
   the layer below that runs the completions it finds)"
   (`rdcuclle.h:228-232`).
2. **The loop after a cancelled wait** (`rdcuclsx.c:84-105`). When a part
   timed out or the wait answered CANCELLED, the helper calls
   `RdcuClPipeCancel` if the transfer is not done and the wait did not
   signal. It then loops `while (!SxDone)` on `RdcuClEventWait(20 ms)`;
   once the detach has begun that wait returns CANCELLED at once, so the
   loop runs `RdcuClStall(50)` and nothing else, with no bound. It ends
   only when the completion has run. The comment at 89-95 names the case
   it is for: a `RdcuClPipeCancel` that does not act because a device
   reset's gate refuses it, the reset's own drain then ending the
   transfer "on the executor the reset runs on". On a host with no
   thread that executor is the parked stack's carrier: the reset runs on
   top of the parked entry and its drain completes the transfer before
   the parked entry resumes, so the loop sees `Done` at once. The
   dependency is therefore a proof, owed by rdc-usb-dos: that a reset
   which gated this pipe can reach its drain and complete the transfer
   before the parked frame resumes, or that the state is unreachable. A
   reset that is itself stuck before its drain (I1 is one way) leaves the
   loop spinning, and `RdcuClStall` that pumped completions would not
   advance it.
3. **The HID ResetBegin loop** (section 3.4) needs the Work entry that
   holds `PipeUsers` to run; incompatible requirement I1.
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

(b) Require every completion to be delivered from a timer or interrupt
context independent of any wait. It would let completions arrive while
a work entry is parked, but it does not end the loop of 4.6 item 2 when
the reset that should drain the pipe cannot run; not recommended as a
substitute for the proof.

Decided under the maintainers' standing instruction, review pending:
(a).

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
  part would set `Done` of the next part, which uses the same
  transfer and event; the helper has no defence against it.
- HID: `HidDone` runs once per submit and may submit the same
  transfer again from inside its own call (`rdcuhdco.c:1108`, `1161-1172`):
  it clears the whole `RDCUCL_XFER` (including `Lower[]`) and submits.
  So the host's adapter must have finished with the transfer and its
  `Lower[]` before it calls Complete, and must accept a new submit of
  the same `RDCUCL_XFER` from inside Complete. This is the effective
  ownership rule: the transfer and its buffer return to the core when
  Complete starts (`rdcuclle.h:296-304`, `360-362`), not when it
  returns.

### 5.2 Per path

| Path | Submit and refusal | Completion statuses the caller consumes | Count | Reuse |
|---|---|---|---|---|
| Storage stage (`SxPart`, `rdcuclsx.c:56-111`; `RdcuClSyncTransferEx`, 113-166) | `RdcuClXferSubmit` refused: any status but RDCUCL_OK; the transfer is the core's, no Complete, the status returned as it is and `moved` the bytes of the parts before it (0 for the first part, 151-153, 120-165). `MscSeen` marks the instance dead for RDCUCL_E_KEPT or RDCUCL_E_GONE (`rdcumsco.c:291-305`). Other refusals (RDCUCL_E_REFUSED, E_BUSY, E_PARAM) are ordinary failures; a refusal while the device is being reset is recognized by `MscResetting` and ends the command without recovery, any other starts recovery (`BotStageError`, 589-599). | RDCUCL_OK; RDCUCL_E_CANCELLED (ended by the timeout cancel, read as RDCUCL_E_TIMEOUT when the wait had timed out, `rdcuclsx.c:106-109`, or by a drain, read as a failure); RDCUCL_E_STALL (clear halt, retry once for the status stage); RDCUCL_E_GONE; RDCUCL_E_KEPT; any other failure is a transport failure. | `Actual` is added to `moved`; a part that moved less than asked ends the stage (155-157). A short IN part is allowed (`RDCUCL_XF_SHORT_OK`, `rdcumsco.c:386`). A short OUT part has no such flag: the lower edge completes it RDCUCL_E_SHORT (`rdcuclle.h:136`, 289-291) with its `Actual`, which the helper adds to `moved` and returns with that status, and the Bulk-Only stage then fails into recovery (`rdcuclsx.c:145-165`; `rdcumsco.c:709-715`). A successful data phase whose status block has a residue reduces the SCSI count instead (`BotCheckCsw`, 655-685). | The transfer and event are reused only after `SxDone` has read `Done` under the lock (99-104, 63-71); the buffer is the request's own address, the core's `Cbw` or its `Buf`, free for reuse once the part ended, except after RDCUCL_E_KEPT. |
| Timeout or detach cancel (`rdcuclsx.c:96-98`) | `RdcuClPipeCancel`, a drain. | The transfer completes once with its own status if it ended first, else RDCUCL_E_CANCELLED. | As above. | After `Done`. |
| HID interrupt transfer (`HidDone`, `rdcuhdco.c:1067-1129`) | `HidArm2` (1140-1185): a refused submit clears `Active`; from Work it is tried again 10 ms later (1934-1940), from a completion Work is asked to arm it (1180-1182). A pipe being drained refuses (RDCUCL_E_REFUSED). | RDCUCL_OK with `Actual` > 0: the bytes go to `HidFeed` (985), which gives the host zero or more events through `RdcuHidKeys` or `RdcuHidPointer`; then the transfer is submitted again if the gate lets it, and that submit may be refused; `Actual` 0: submitted again. RDCUCL_E_GONE: nothing more, no wake (1115-1128). RDCUCL_E_CANCELLED: not an error, Work asked. RDCUCL_E_STALL: the pipe is reset in Work. Any other, RDCUCL_E_KEPT among them: counted as an error, Work asked; the instance learns it is dead from the drain's RDCUCL_E_KEPT, not from the completion. | `Actual` bytes of `h->Buf`, read before the transfer is submitted again (1103-1108). | The transfer and `h->Buf` are reused inside the completion; after RDCUCL_E_KEPT neither is touched again (`h->Kept`, 1689-1691, 1899-1900) and Detach does not free them (1815-1818). |
| Pipe close, cancel and reset (`MscClosePipes`, `HidCloseIn`, `HidClWork`) | Drains: refuse new submits until they return; every transfer of the pipe completes before they return. | Their own status: RDCUCL_OK or RDCUCL_E_KEPT; both cores mark the instance dead on RDCUCL_E_KEPT. | None. | The pipe is invalid after a close. |
| Detach (`MsClDetach`, `HidClDetach`) | The pipes' closes run every completion before Detach returns (`rdcuclen.h:177-183`); nothing is waited for beyond that. | | | |

The completion racing the timeout: the waiter reads `Done` after the
wait; a transfer that completed first is not cancelled and its status
stands (`rdcuclsx.c:88-105`); RDCUCL_E_TIMEOUT is made only of a
cancelled completion after a timed-out wait (106-109). Racing the
detach: the wait answers CANCELLED, `Detached` is set, the part is
cancelled if not done, and the stage ends with the transfer's own
status, a full or short success included; a part that ended by itself
full, with bytes still to move, turns the stage's OK into
RDCUCL_E_CANCELLED (158-161); `MscSeen` then marks the instance Gone.
The cancel of a timeout or detach is a drain and can answer
RDCUCL_E_KEPT; the helper discards that return and learns of the keep
from the transfer's completion (97, 147-149). Racing a reset: the command in hand sees `MscResetting`
and sends nothing more (`rdcumsco.c:318-325`); HID `HidDone` returns
early when Paused (`rdcuhdco.c:1074-1082`) and the transfer is
submitted again by ResetEnd (1767).

### 5.3 RDCUCL_E_KEPT and late handback

With late handback disabled, a transfer the lower edge cannot end
completes once with RDCUCL_E_KEPT and `Actual` 0, and the drain that
reached it returns RDCUCL_E_KEPT (`rdcuclle.h:262-278`). What each core
then keeps:

- Storage: `m->Kept` is set and never cleared (`rdcumsco.c:221-222`,
  `291-299`); every later request that enters the unit core answers
  `RDCUMS_S_NO_DEVICE` (2370-2373); `MscFree` returns without freeing
  the instance, which holds the kept transfer (`Sync.X`), `Cbw` and
  `Buf` (3502-3504). The request in flight when the transfer was kept
  answers `RDCUMS_S_KEPT`, which the slot layer turns into
  `SRBST_ERROR` (`rdcumssl.c:242-246`); its count and SCSI status are
  those of its failure branch (section 6.1), not necessarily 0. The
  slot layer answers INQUIRY itself and so can still succeed
  (`rdcumssl.c:710-723`); `UsbScsiSlotPresent` still says 1.
- HID: `h->Kept` set; `h->Buf` and `h->Xfer` are retained; the pipe takes
  no transfer again (`rdcuhdco.c:1153`, `1815-1818`).
- CD: nothing of its own; the storage unit's behaviour through the slot
  path.

**The memory a keep concerns.** The contract forbids the core to free,
reuse or change a kept transfer's buffer (`rdcuclle.h:262-278`). The
buffers the class code gives the lower edge are ordinary memory of the
core or its caller (`rdcuclle.h:310-313`): the request's own data
address, which `MscMove` hands to the pipes directly (`rdcumsco.c:499-538`);
the CD core's 256 byte `small`, which is the data buffer of READ
CAPACITY, READ TOC and READ SUB-CHANNEL and the sense destination, and
which the CD core zero-fills before each such command and rewrites on
every command after the keep (`rdcucdco.c:52-62`, 77-84, 237-275); the
slot layer's one image-wide `SlBuf`, which every partition read of
every slot passes to the unit core and which is reused slot after slot,
also in `RdcuMsSlAttachEnd` and `RdcuMsSlService`, where no external
request exists to mark (`rdcumssl.c:99`, 291-314, 440-475); and the
instance's own `Cbw` and `Buf`. The pinned DOS CD link embeds `small`
in the object that holds the link and frees that object when the link
is removed or replaced (rdc-usb-dos `60cb08f4`, `src/common/rdcucdl.c`,
read, not owned here). Retaining a buffer after a keep is therefore
not a rule the class code can follow by itself. The first link needs
one of these, which rdc-usb-dos chooses and proves:

(i) its adapter never gives the controller the core's address: every
transfer is copied through storage the adapter owns (the allowance of
`rdcuclle.h:310-313`; rdc-usb-dos record 0010 section 21.2 plans bounce
storage), the adapter retains that storage for the run after
RDCUCL_E_KEPT and never copies into the core's buffer after it; then the
core's later reuse of its own buffers is harmless; or
(ii) it passes the core's address and gates every later user of the same
memory, `SlBuf`, `small` and the link's object included, and retains it,
which the class code does not support (it would need class-layer
changes, tasks of their own).

RDCUCL_E_KEPT_PENDING, RDCUCL_E_HANDBACK and RDCUCL_E_HANDBACK_GONE
(`rdcuclle.h:141-143`) are handled by the UAS core and the WDM adapter
only (`basic/uas/rdcuasxp.c:2769-2790`; `adapt/rdcuclaw.c:2938`, and
`3311`, which gives RDCUCL_E_KEPT_PENDING only when the binding
supplied `KeepRelease`). The storage core, the HID core and the
transfer helper do not: a RDCUCL_E_KEPT_PENDING completion would be
read by `SxPart` as an ordinary failure (`rdcuclsx.c:107-111`,
`147-149` compare against RDCUCL_E_KEPT alone) and the buffer would be
reused while the controller may still reach it. A host whose adapter
keeps late handback disabled, as the first link does, never gives them
these statuses, and no named interface requires a different policy.

### 5.4 Options

(a) **Recommended.** Late handback stays disabled for the first link.
A kept transfer completes once with RDCUCL_E_KEPT and `Actual` 0 and
its drain returns RDCUCL_E_KEPT; the adapter never produces -17, -18 or
-19; the adapter copies through storage it owns and retains it, with its
transfer slot, for the run (option (i) above; incompatible requirement
I4); any request in flight at the keep answers `SRBST_ERROR` and the
host reads that with the adapter's own record of the keep (section
6.5). Nothing else is required of the first link beyond what the
contract says today.

(b) Opt in to late handback in the first link. It would need the transfer
helper, the storage core and the HID core to handle the three statuses
and a second completion after detach, which they do not; each would be
its own task with host tests. Not for the first link.

Decided under the maintainers' standing instruction, review pending:
(a).

## 6. Decision 4: statuses and counts

### 6.1 What the slot layer supplies for a request

The slot layer returns no function value other than TRUE from
`UsbScsiExecute`. It sets the fields of `SCSI_REQ`: `SrbStatus`
(`SRBST_*`, the bit 0x80 `SRBST_AUTOSENSE_VALID` set with a valid
sense), `ScsiStatus`, `SenseLength`, `Sense[18]` and `Transferred`.
`UsbScsiExecute` first sets `Transferred` 0, `SenseLength` 0 and
`ScsiStatus` GOOD (`rdcumssl.c:767-769`). The mapping from the unit
core is `SlotToUnit` (224-256): its `Status` copied, except
`RDCUMS_S_NO_DEVICE` to `SRBST_SELECTION_TIMEOUT` and `RDCUMS_S_KEPT`
to `SRBST_ERROR`. The table covers a request that reaches the unit core
or fails in the slot layer; the slot layer's local successes follow it.
The unit core produces, for a request the slot layer
makes (no timed, stamped or asynchronous flag), `RDCUMS_S_SUCCESS`,
`RDCUMS_S_ERROR` with or without the sense bit, `RDCUMS_S_NO_DEVICE`,
`RDCUMS_S_KEPT` and `RDCUMS_S_INVALID_REQUEST`. It does not produce
`RDCUMS_S_BUSY`, `ABORTED`, `REQUEST_FLUSHED`, `RESOURCE`, `ISOLATED`
or `TIMEOUT` for these requests (the last two only under a timed
request, `rdcumsco.c:1727-1732`).

| Case | SrbStatus | ScsiStatus | Transferred | Sense | Code |
|---|---|---|---|---|---|
| Target >= `UsbScsiSlotCount`, or LUN not 0 | 0x0A | 00h | 0 | none | `rdcumssl.c:770-773` |
| Slot empty: no device in it | 0x84 | 02h | 0 | 18 bytes, NOT READY 3Ah/00h (kept for the slot's next REQUEST SENSE) | 753-756; `ReqCheck`, 119-134 |
| Device reset in progress | 0x84 | 02h | 0 | NOT READY 04h/02h | 704-707; `rdcumsco.c:2191-2194` |
| The unit was made ready for removal (`UsbScsiRemove`, `UsbScsiEject`) | 0x84 | 02h | 0 | NOT READY 3Ah/00h | `rdcumsco.c:2233-2236` |
| The unit's medium generation has moved since the system was last told (a unit attention, a poll that found a medium come or go, a reset); the command is not sent, and this answer counts the change as told; INQUIRY and REQUEST SENSE pass | 0x84 | 02h | 0 | UNIT ATTENTION 28h/00h | 2237-2243, `UnitWatch` 2150-2161 |
| GOOD, all data | 0x01 | 00h | bytes moved: the whole `DataLength` for a data command, 0 for none | none | `CompleteFromDevice`, 1662-1668 |
| GOOD, fewer bytes than asked, READ or WRITE (6, 10, 12, 16) | 0x04 | 00h | all bytes moved by the commands, the short one's too | none | `SlotReadWrite`, 2032; 1665-1667 |
| GOOD, fewer bytes than asked, any other command (READ CD, READ TOC, ...) | 0x01 | 00h | bytes moved, fewer than `DataLength` | none | 1665 with `ShortIsError` FALSE (2268, 2323) |
| Device CHECK CONDITION, sense read | 0x84 | 02h | 0; for a READ or WRITE the whole commands that ended before the failed one (2034-2039) | 18 bytes | 1696-1725 |
| Device CHECK CONDITION, sense not read (the sense command failed) | 0x04, or 0x0A if gone, or 0x04 if kept | 02h | 0 | none | 1698-1706 |
| Transport failure: a stage failed, bad status block, reset recovery ran | 0x04 | 00h | 0; READ or WRITE: whole commands before it | none | 1727-1732 |
| A device reset crossed the command | 0x04 | 00h | as above | none | `rdcumsco.c:589-597` |
| Instance gone, device gone, or a transfer kept earlier | 0x0A | 00h | 0 | none | `rdcumsco.c:2370-2373` |
| A transfer kept in this request's command | 0x04 | 00h; 02h when the keep was in the sense fetch of a check condition | 0, or for a READ or WRITE the whole commands before the failed one | none | `rdcumssl.c:242-246`; `rdcumsco.c:1698-1706`, 1727-1732, 2034-2039 |
| Request refused: no unit, sense room under 18 or none, data with no address | 0x06 | 00h | 0 | none | `rdcumsco.c:2363-2367` |

Local successes of the slot layer: INQUIRY, standard data only, from the
unit's answer at its arrival or a built-in one, as many of its 36 bytes
as the allocation length asks, 0x01/00h (`rdcumssl.c:710-723`,
136-147); REQUEST SENSE of an empty slot, the slot's kept sense or NOT
READY 3Ah, 0x01/00h (724-736); disk MODE SENSE(6) and (10) (below).
INQUIRY, REQUEST SENSE and REPORT LUNS pass the medium watch; every
other request is asked of it (`rdcumscw.h:41-50`, `rdcumsco.c:2196-2243`).
Write protection reaches the caller two ways: a WRITE to a protected
medium is answered by the device with DATA PROTECT (key 07h, ASC 27h),
which the core answers as 0x84/02h with the sense and keeps in the unit
(`rdcumsco.c:1711-1713`); and MODE SENSE(6) and (10) of a disk are
answered by the unit itself with the protect bit set from the unit's
last reading (`ModeSenseDisk`, 2046-2060; read at attach and at each
media rescan by `SlotWriteProtect`), status 0x01 with 4 or 8 bytes,
the bit in byte 2 (6) or byte 3 (10). `SCSI_SLOT_INFO.WriteProtect` is
the same value (`rdcumssl.c:947`). An absent medium is NOT READY
3Ah/00h as above, from the device or from the core; the unit's
`MediaReady` moves to 0, and its generation moves only if the medium was
ready or the slot was shown as fixed (`rdcumsco.c:1714-1721`; the ASC is
tested, not the qualifier). `Transferred` for a failed write is a lower
bound: the failed command may have moved bytes the count does not
include (`UnitPassBits`, 1836-1846).

### 6.2 The other storage calls

| Call | Returns | Code |
|---|---|---|
| `UsbScsiSync(Slot)` | `USB_OK` (0): the device took the flush, answered NO SENSE or RECOVERED ERROR, does not know the command, has no medium, refused it as write protected on a clean unit, or the unit was made ready for removal and nothing was written since (that case sends no command, 3089-3091); `USB_ERR_NODEV` (-5): no unit in the slot, the device gone or a transfer kept; `USB_ERR_IO` (-2): any other failure; `USB_ERR_PARAM` (-7): `Slot` out of range. No count. | `rdcumssl.c:984-1004`; `rdcumsco.c:3075-3156` |
| `UsbScsiRemove(Slot)` | As `UsbScsiSync`, and `USB_OK` also, at once, when the slot is already prepared (1056-1059), whatever was written after; on `USB_OK` it calls `OsScsiMediaChange(Slot)`. `USB_ERR_IO` also when a CD drive refuses PREVENT ALLOW or START STOP UNIT with ILLEGAL REQUEST; a disk's ILLEGAL REQUEST there, and NOT READY 3Ah for any type, are taken as success (3235-3238). | 1043-1068; `rdcumsco.c:3199-3250` |
| `UsbScsiSlotPresent(Slot)` | 1: a unit stands in the slot and was not made ready for removal; 0: out of range, no unit, or prepared. It does not say that the unit is gone or kept. | 968-980 |
| `UsbScsiGetSlot(Slot, Info)` | No status. Fills `SCSI_SLOT_INFO`: `Present` is the same as `UsbScsiSlotPresent`; `MediaReady`, `WriteProtect`, `LastLba`, `BlockSize`, `MaxXfer`, `Parts`, `Fixed`, `MediaGen` as last read; `DevIndex` 0xFF for an empty slot. | 927-958 |
| `UsbScsiInit()`, `RdcuMsSlAttachBegin`, `RdcuMsSlAttachEnd`, `RdcuMsSlDetachEnd`, `RdcuMsSlService` | No status and no count; `UsbScsiSlotCount` is 1..8 after `UsbScsiInit`. Their effects are the commands, logs and `OsScsiMediaChange` calls of section 3.5. | 888-905, 864-886, 1220-1234 |
| `OsScsiMediaChange(Slot)` | No value; see section 3.5 for when. | |

### 6.3 CD command set

The packet function returns 0 (GOOD), 1 (CHECK CONDITION, the core then
sends REQUEST SENSE), 2 (CHECK CONDITION with the 18 sense bytes put in
`small` by the host) and -1 (any other failure), and gives `*done`, the
bytes the command moved, stored in `cd->got` (`rdcucdif.h:25-31`;
`rdcucdco.c:47-75`). The header says the core parses no byte past
`got`; two reads reach past it in a pre-cleared buffer, the sense fields
at bytes 12 and 13 once 3 or more sense bytes came (59-62) and the
length word of READ TOC (`rdcucdmc.c:199`). A REQUEST SENSE sent after a 1
has its own count and does not replace `got`. The packet function DOS
pins maps a slot's answer as follows (rdc-usb-dos `60cb08f4`,
`src/common/rdcucdl.c:79-135`, read, not owned here): a slot not present
or `SRBST_SELECTION_TIMEOUT` or `SRBST_NO_DEVICE`, 2 with 18 bytes of
NOT READY 3Ah when `sense` is given, else -1, `done` 0;
`SRBST_SUCCESS` with ScsiStatus GOOD, 0 and `done` the count;
CHECK CONDITION with `SRBST_AUTOSENSE_VALID` and `sense` given, 2 with
the 18 bytes and the count; CHECK CONDITION otherwise, -1, `done` 0;
anything else, -1 with the count. So a short cooked READ comes back -1
with the partial count in `got`, and a readiness failure can leave `got`
from the readiness command. After a 1 or a 2 the sense is in `cd->key`, `asc`, `ascq`; a unit attention (key 06h)
also sets `changed`, adds one to `gen`, clears `media`, the pause state
and the play range (67-73).

| Function | Returns | Count |
|---|---|---|
| `RdcuCdInit` | none; sends TEST UNIT READY and READ CAPACITY now | `blocks` from READ CAPACITY |
| `RdcuCdReady(cd, force)` | 0 ready; -2 no medium or capacity unreadable (the answers of the last 1000 ms, ready, or 500 ms, not ready, are given again without a command unless `force`, or `checked` is 0). It also answers 0 for a drive that had a medium and failed a poll without saying "medium not present", up to two polls in a row (109). | none |
| `RdcuCdReadBlocks(cd, lba, cnt, buf)` | 0 all `cnt` x 2048 bytes; -2 not ready, or a unit attention took the medium away; -1 any other failure, after up to three tries (159-168) | `got` must equal `cnt` x 2048 or the read is -1; `cnt` 0 or above 0xFFFF sends no read and is -1 (after the readiness check) |
| `RdcuCdReadSectors(cd, lba, n, buf, raw)` | 0, 1 or -1 as the packet function; GOOD with `got` different from n x 2048 (or 2352, raw) is -1; it does not check the medium and never returns -2 | `got` |
| `RdcuCdReadToc(cd, format, msf, number, buf, len)` | the byte count of the answer within its own length and `len`, 4 or more, or -1 (`len` under 4 or above 0xFFFF, a failed command, a short header) | `answer_len`, `rdcucdmc.c:51-58, 186-200` |
| `RdcuCdSubQ(cd, format)` | the audio status byte of the header (`small[1]`) or -1 when fewer than 16 (format 1) or 24 (2, 3) bytes arrived or the header's length is short | `got` |
| `RdcuCdStartStop(cd, how)` | 0, 1 or -1 as the packet function. It sets no state of the drive structure itself: after an eject `media` stays 1 until `RdcuCdReady` next asks (up to 1000 ms), unless the command's own unit attention clears it (`RdcuCdCmd`, 67-73) | none |
| `RdcuCdLockDoor(cd, lock)` | 0, or -1 for any failure; `locked` is set only on 0 | none |
| `RdcuCdAudioBusy(cd)` | 1 while a recorded play is playing (READ SUB-CHANNEL answers 11h), else 0; a failed command is 0 | none |
| `RdcuCdPlay(cd, start, n)` | -1 with nothing sent for `n` 0, a wrap, or `start` + `n` above 1,151,849 (past 255:59:74); else 0, 1 or -1; the play range is recorded only on 0 | none |
| `RdcuCdStopPlay(cd)` | 0, 1 or -1; the play state is cleared whatever the answer | none |
| `RdcuCdPauseResume(cd, resume)` | 0, 1 or -1; `paused` follows only an accepted command | none |
| `RdcuCdLbaToMsf(l)`, `RdcuCdMsfToLba(a)`, `RdcuCdMsf(p)` | pure: minute << 16 \| second << 8 \| frame of `l` + 150, the minute not limited to 8 bits; the sector of a Red Book address minus 150 in unsigned arithmetic, which below 00:02:00 wraps to 0xFFFFFF6A or above; the address in `p[1]` to `p[3]` | none |

### 6.4 HID

| Call | Result |
|---|---|
| `RdcuHidSetLeds(Inst, Indicators)` | No status and no count. Stores the wanted lock state and wakes Work (`rdcuhdco.c:1991-1995`); Work sends the output report as a 1000 ms control transfer; its failure is dropped and the state counts as sent (1912-1921, `(void)` at 1321-1324) unless a reset began meanwhile. |
| `RdcuHidSetTypematic(Inst, Delay, Rate)` | No status. A delay outside 100 to 2000 ms or a rate outside 2 to 50 a second is ignored for that argument (2000-2008). |
| `RdcuHidInfo(Inst, Out)` | No status. `Kind` keyboard, pointer or touchpad; `Buttons` up to 5, 0 for the boot protocol's or none; `Flags` wheel and absolute (2020-2040). Fixed at attach. |
| `RdcuHidKeys(Host, Events, Count)` (host) | No value. At most 48 events in a call, the rest dropped (`AddKey`, 221-225); `Events` valid only for the call; called from a completion, from Deferred and, for the release of held keys, from Detach and ResetBegin in work context, the lock not held; it must not wait (`rdcuhdin.h:58-62`). |
| `RdcuHidPointer(Host, Event)` (host) | No value; one event; the same contexts. One context at a time gives the queued events; a second that arrives meanwhile leaves its events to the first (`EvFlush`, 471-490). |
| `RdcuHidPadAllowed(Host)` (host) | TRUE or FALSE, work, from Attach, lock not held. |
| `RdcuHidRepeatBegins(Host)`, `RdcuHidRepeatAllowed(Host)` (host) | No value; TRUE or FALSE. From a completion or Deferred, lock not held, never waiting (`rdcuhdin.h:66-72`). |

### 6.5 What the target commit cannot represent

One distinction: the slot layer reports a kept transfer as an ordinary
error (`rdcumssl.c:242-246`), and `SCSI_SLOT_INFO` and
`UsbScsiSlotPresent` carry no gone or kept state, so a host cannot learn
from this interface that a request's buffer is still the layer below's,
nor that the unit has become dead. The adapter sees RDCUCL_E_KEPT first,
at its own lower edge, and knows the storage of that transfer.

(a) **Recommended.** No contract revision. The DOS adapter records a kept
transfer at its lower edge and keeps the storage it owns for that
transfer, as section 5.3 (i) requires; the slot layer's answer for the
request in flight, 0x04, is read with that record, and `UsbScsiSlotPresent`
and `UsbScsiGetSlot` are read knowing that a kept unit still shows as
present. The distinct statuses the code gives for the other cases
(sections 6.1 to 6.4) are enough for DOS to translate.
(b) A query on the slot interface (a `UsbScsiSlotKept` or a flag in
`SCSI_SLOT_INFO`). It would be its own task and change a structure
rdc-usb-windows's NT side also builds; not recommended for the first
link.

Decided under the maintainers' standing instruction, review pending:
(a).

## 7. Where the code does not satisfy the DOS host

**I1. The HID ResetBegin wait has no bound** (`basic/hid/rdcuhdco.c:1711-1718`;
section 3.4). On a host with no thread it cannot end if a reset begins
while a HID Work entry is parked inside `RdcuClPipeReset` on the same
stack. A bound alone does not make that state safe: after it ResetBegin
closes the pipe, and the parked `RdcuClPipeReset` still holds that
handle (`PipeUsers` exists to keep the pipe from being closed under a
borrowing Work entry, 1137-1139, 1709-1710). Two things are needed.
(1) The adapter guarantee, owed by rdc-usb-dos: a lower edge call
parked on a pipe resumes safely after a nested `RdcuClPipeClose` of that
pipe: the stale handle answers RDCUCL_E_PARAM or the call ends with a
status, no completion runs twice, and the late status does not change the
instance (HID's Work takes `RdcuClPipeReset`'s answer only to note
RDCUCL_E_KEPT, 1896-1904). (2) **Task 1.6**: bound the loop by the
2000 ms of requested sleep that storage's ResetBegin uses
(`MSC_RESET_WAIT_MS`), so that a reset whose Work cannot run does not
spin, with host tests on the fake host: a Work entry parked in
`RdcuClPipeReset` while ResetBegin runs and then resumed after the
close, checking its handle, its late status and the count of
completions; an altered copy with the unbounded loop failing the
first, and the ordinary reset tests unchanged. Until both hold,
integration of the HID core is closed for any host that can begin a
device reset while a HID Work entry is parked; rdc-usb-dos may instead
show that state unreachable, and then neither is a dependency of the
first link.

**I2. Not a defect, a cost to budget.** On a parked host the storage
ResetBegin makes its 200 sleeps of 10 ms per instance with a command in
hand (`rdcumsco.c:3992-3999`), plus the time of its drains.

**I3. The cancelled-wait loop** (`rdcuclsx.c:96-105`) ends only if the
drain delivered the transfer's completion; rdc-usb-dos owes the proof of
section 4.6 item 2. Nothing is asked of this repository now. If the proof
cannot be given for the reset gate's refusals, the change is a clause in
`rdcuclsv.h` and a bound in the helper, a task of its own.

**I4. The class code reuses buffers a keep makes the lower layer's**
(section 5.3): `SlBuf`, the CD `small` buffer, the request's data
address and the instance's own. The first link needs the adapter to copy
through storage it owns and to retain it after a keep (5.3 (i)), or class
changes (5.3 (ii)). Integration stays closed until rdc-usb-dos states
which.

**I5. The storage, HID and helper code does not handle
RDCUCL_E_KEPT_PENDING, RDCUCL_E_HANDBACK or RDCUCL_E_HANDBACK_GONE**
(section 5.3): the first link never produces them.

**I6. A request has no overall bound and no abort** (section 4.2): the
class code offers no way to end a request that a hold limit needs ended.
The host leaves the call outstanding and retires what it holds
(rdc-usb-dos record 0010, section 20.3) or begins the detach, which ends
the waits with RDCUCL_WAIT_CANCELLED but not the transfers' drains.

**I7. Scheduling obligations.** HID Work is called again at or after
`*not_before`, or sooner on a wake (`rdcuclen.h:149-155`;
`rdcuhdco.c:1927-1940`); the storage media poll needs
`RdcuMsSlService` called, with the queue empty, often enough for the
effective interval of section 3.5 (`rdcumssl.c:195-218`,
`rdcumsco.c:3011-3015`).

## 8. What the class code requires of the DOS host, by reference

| Rule | Symbol | Where |
|---|---|---|
| One work entry at a time per instance, waits served on its stack; Deferred between turns of those waits and from the tick, never nested | `RDCUCL_CLASS` entries; `RdcuClSleep`, `RdcuClEventWait` | `rdcuclen.h:19-29`; `rdcuclsv.h:138-140`, `173` |
| One executor for the whole slot layer and per-instance serialization of slot-layer and unit-core calls; no Detach inside one; another thread queues | `UsbScsiExecute`, `UsbScsiSync`, `UsbScsiRemove`, `RdcuMsSlService`, `RdcuMsSlAttachEnd`, `UsbScsiQueue` | `rdcumsun.h:24-27`; `rdcuclsx.c:136-138`; `rdcumssl.c:10-12, 90-101`; `rdcumssc.h:118-121` |
| Attach bracketed by `RdcuMsSlAttachBegin` and `RdcuMsSlAttachEnd`, Detach by `RdcuMsSlDetachEnd` | | `rdcumssl.c:1215-1234` |
| Slot service called often enough for the effective poll interval | `RdcuMsSlService`, `UsbScsiPollMs` | `rdcumssl.c:195-218, 864-886`; `rdcumsco.c:3011-3015` |
| `UsbScsiGetSlot` with 0 to 7, from the executor | | `rdcumssl.c:927-929`; `rdcumssc.h:119-120` |
| Hooks present and prompt; `OsScsiMediaChange` records and returns | `RdcuMsSlLock`, `RdcuMsSlUnlock`, `RdcuMsSlWake`, `RdcuMsSlDevice`, `RdcuMsSlConfig`, `OsScsiMediaChange` | section 3.5 |
| Lower edge accepts a bulk pipe of 32,768 bytes, `Transfers` 1; an interrupt pipe of up to 1,024; control transfers with the given timeouts | `RdcuClPipeOpen`, `RdcuClDevControl` | `rdcumsco.c:3421-3461`; `rdcuhdco.c:1359-1368` |
| Drains complete every transfer before returning | `RdcuClPipeClose`, `RdcuClPipeCancel`, `RdcuClPipeReset` | `rdcuclle.h:240-286` |
| Exactly one Complete per accepted transfer; the transfer returns to the core when Complete starts; no late handback | `RdcuClXferSubmit`, `RDCUCL_XFER_DONE` | `rdcuclle.h:228-238, 294-304`; `rdcuclsx.c:22-52`; `rdcuhdco.c:1161-1172` |
| Copy through adapter-owned storage retained after RDCUCL_E_KEPT | | section 5.3 (i) |
| HID Work called again at or after `*not_before`, or on a wake | `RDCUCL_WORK_PASS_DONE` | `rdcuclen.h:149-155`; `rdcuhdco.c:1880-1887, 1927-1940` |
| HID calls of the glue in any context but an interrupt, lock held or not | `RdcuHidSetLeds`, `RdcuHidSetTypematic`, `RdcuHidInfo` | `rdcuhdin.h:74-93`; `rdcuhdco.c:1991-2037` |
| HID host callbacks never wait, lock not held; Keys and Pointer also in work context | `RdcuHidKeys`, `RdcuHidPointer`, `RdcuHidRepeatBegins`, `RdcuHidRepeatAllowed` | `rdcuhdin.h:58-72`; `rdcuhdco.c:1645-1682` |

## 9. Definition of done

Of this record, for function-drivers:

1. It answers the four questions by core and named interface, names
   `29197a02`, says which answers carry from `1c21f9df`, pins each rule
   to a symbol and a line, and lists every incompatible requirement
   (section 7).
2. An independent review of it finds nothing it asks to change.
3. Task 1.6 is merged with its host tests, unless rdc-usb-dos has shown
   the state of I1 unreachable for the first link.

Of rdc-usb-dos, before it enables integration, by reference to its
record 0010, section 21.5: it links this record from that section;
it states which option of section 5.3 its adapter takes and the guarantee
of I1 or the proof that the state is unreachable, and the proof of
section 4.6 item 2; and its fixtures in `tests/win386`, which it owns,
cover the parked worker, VM destruction and the bounded V86 hold, detach
and reset, a completion/cancel race and kept storage, with altered
copies that catch a double completion, a release before the ownership
proof and the conflation of distinct media or transfer statuses (the
statuses of section 6.1: a missing medium, a changed medium, a
write-protected medium, a gone device, a kept transfer and a transport
failure). Those fixtures are rdc-usb-dos's acceptance; they are not a
condition of this record being agreed.
