# 0079 - IOS storage retries, timeouts and transfer blocks

Proposed. Questions 1390 to 1400 are taken under the maintainers' standing
instruction. Question 1401 was answered by the maintainers. The shared lower-edge deadline in question 1400 remains open
for a separate record. Independent review pending.

## 1. Field evidence and scope

The maintainers decided to keep RDC's IOS side and PDR on Windows 98 and
ME and fix transient retries, early IOS timeouts, DPC allocation and the
visibility of failures on both transports (maintainers). The uasbsod
field report (docs/issues/storage-ios-write-error.md:3-8) describes a
CDM 2.2 write error
and a subsequent benchmark read error on a Transcend StoreJet 174C:5106,
Windows 98 SE and RDC 0.1.1.0. The disk worked again. The supplied bus
reading had queue depth one and no command error, transport timeout or
reset for that disk. STOR1W reported the same Windows write error on Bulk-Only
(rdc-usb-windows docs/issues/0061-w98se-ehci-first-write-after-mount.md:5-11). These observations leave the cause of
each error open.

The storage and UAS builds both link the shared IOS side
(scripts/build-msfe.ps1:18-25, scripts/build-uasfe.ps1:14-23).
The findings below name lines at the starting tip of 0.1.2.0
(0bb88f6e). The NT side, command engines, PDR interface, medium watch
and bus contract keep their existing responsibilities.

WINUSB 1.4-pre, src/pdr/winpdr.c, SHA-256
78d4b2d384b188cc40a2170afa253e5a8b8d8859cffa8a478867f2085145eb8d,
uses the caller's buffer for linear disk I/O (567-583), has a separate
CD scatter path (624-653), and calls back inline (720-726). Its PDR
does not supply this retry or timeout policy. This reading supplied
comparison only. Question 706 (docs/roadmap.md:1128) retains RDC's copy
for all data the lower layer can reach.

## 2. Retry (1390-1393)

Retry non-SRB IOR READ, WRITE and FLUSH (including FLUSH_DISCARD,
which already uses SYNCHRONIZE CACHE at src/basic/storage/rdcumsis.c:614-618).
Retry a short GOOD result and RDCUMS_S_ERROR without usable sense.
UAS preserves SCSI status at src/basic/uas/rdcuasmu.c:81-93, but the
unit core collapses non-CHECK failures including BUSY and TASK SET FULL
to the unsensed error at src/basic/storage/rdcumsco.c:938-946,
1153-1164 and 1220-1227. Bulk-Only transport errors and short successful
transfers likewise reach the IOS side as errors without sense.
An explicit SCSI BUSY (08h) or TASK SET FULL (28h) without usable
sense follows the same retry rule. The VxD enables retries only on
the NTKERN IOS route used on Windows 98 and ME
(src/basic/storage/rdcumsiv.c:1580 at d288ad23). The Windows 95
WINWDM.386 route retains its previous completion policy so the
transient retry policy changes only on the routes covered by the
maintainers' decision. Non-SRB CD reads also use these retries on
the NTKERN route because they go through the same IOR piece handling
(src/basic/storage/rdcumsis.c:873-881,1020-1077 at d288ad23).

With sense, retry UNIT ATTENTION except ASC 28h, NOT READY 04h/01h,
and ABORTED COMMAND. Allow one MEDIUM ERROR retry within the shared
three-retry limit. Other sense, including NO MEDIA, DATA PROTECT and
ILLEGAL REQUEST, is final, as are NO DEVICE, KEPT and invalid requests.
Keep the medium change answer (src/basic/storage/rdcumsip.c:325-351).
Use the same CDB, medium stamp, cursor and private write bytes. Wait in
work context for 100, 500 and 1000 ms. Return IORS_SUCCESS_WITH_RETRY
for a wholly recovered IOR (98 DDK incs/INC_WIN98_IOR.H:642).
The CD SRB path keeps its pass-through completion rules.

## 3. Timer (1394)

Today the side answers an IOP on its first observed timeout while the
unit core can still own it (src/basic/storage/rdcumsis.c:987-1037).
The stage bound is 20 seconds (src/basic/storage/rdcumsco.c:83,1676).
The 98 DDK names the 15-second event at incs/INC_WIN98_AEP.H:234-248.
The kit sample re-arms its IOP at
all/BLCK_DDK/SRC_BLOCK_VSD_HELPVSD_HELPREQ.ASM:914-915. The port
sample describes ownership of the event at
all/BLCK_DDK/SRC_BLOCK_PORT_PORTAER.ASM:628-655. These are sample and
interface evidence. The kit does not supply the IOS timer implementation
needed to verify that the event scanner consumes that field.

Use the existing packed x86 IOP layout (src/basic/storage/rdcumsil.h:68-78).
The declaration order at all/BLCK_DDK/SRC_BLOCK_INC_IOP.H:32-40 and
the assembler layout at all/BLCK_DDK/SRC_BLOCK_INC_IOP.INC:19-24 put
the two words after three DWORDs, at 0Ch and 0Eh from the IOP pointer.
The nearby 20h comment does not match that declaration order. Access
the words in the VxD environment. Use the AEP_SUCCESS path for an owned
IOP even if writing the words does not change IOS scheduling.

Re-arm when giving a piece and on an owned event within 90 seconds
of the piece's first submission, including its retry pauses. This
allows four 20-second attempts plus pauses and margin. It is an IOS
ownership bound observed at AEP, since multi-stage recovery can take
longer. The next piece gets a new bound. Past the bound use IORS_TIME_OUT
and leave the block with the core until completion. Removal uses
IORS_NO_DEVICE. An event for another layer remains unclaimed. The
timer re-arm and 90-second bound for both pieces and block waits apply
on WINWDM.386 (Windows 95) as well, because both routes use the same IOS
IOP layout and ownership code.

Known gap: after a piece is taken off Given and before the next piece
is listed, an AEP_IOP_TIMEOUT for the same IOP can return AEP_FAILURE
without a callback (src/basic/storage/rdcumsis.c:984-988,1058-1077 and
498-506 at d288ad23). The completion still owns the IOP while it copies
data and plans the next piece. Keeping it cancellable on Given across
this interval would let timeout or removal return its memory to IOS
while the completion is using it.

## 4. Block reserve (1395-1397)

IsSubmit and IsSrb allocate in the DPC today
(src/basic/storage/rdcumsis.c:321-385,465-482;
src/basic/storage/rdcumsiv.c:723). Reserve two private nonpaged
header-plus-64-KiB blocks in unit arrival work on NTKERN and
WINWDM.386 alike. Both routes use the shared IOS calldown, where a
work-context reserve avoids DPC allocation. Use one block for a
CD SRB's scatter transfer as well as its request. Wait in per-unit FIFO
order for a free block. The side also claims IOS timeout events for
those waiters up to 90 seconds from entry to the FIFO. When a block
returns, wake the DPC to resume the waiter. A CD unit also reserves
one header-only block for its zero-data REQUEST SENSE acknowledgement.
Queue the private sense-clear command in order and call IOS back
immediately. This path bypasses the data reserve and FIFO even with
both data blocks busy or one kept pending replacement. It cannot wait
for the unit worker because IOS can be waiting for its callback
(src/basic/storage/rdcumsis.c:487-493 at 0bb88f6e). A second
acknowledgement while the header is busy can share the clear: a queued
clear runs after both reads already ahead of it, and REQUEST SENSE
with zero allocation length clears the unit's cached sense
(src/basic/storage/rdcumsco.c:1526-1541,1708-1740). Answer the second
IOP with IORS_SUCCESS without another command. If the header is absent
after an arrival allocation failure or a kept completion, still give
the zero-data acknowledgement immediately and request a work refill
for future clears. These IOPs acknowledge recovery and carry no sense
bytes. A late clear queued by the refill could consume newer sense.
Log a failed header allocation at arrival, as for the data reserve.
A refused submission is answered immediately and returns its header.
No DPC allocates a transfer block. A closed record drains its waiters
and drops its free reserve.

After an incomplete reserve at arrival or a kept completion, replenish
in work. An IOP waiting in the data FIFO may be answered IORS_MEMORY_ERROR only after
allocation fails in work and there is no remaining block to return.
The 4 KiB scatter allocation fallback goes away. Record lifetime must
cover each owned or orphaned block until the core answers. A kept
block leaves the reserve and no later submission uses it. Queue work via
ExQueueWorkItem, already imported by storage for boot work and exported
by both 98 editions (scripts/imports/rdcumsc.imports:16,
win98-first.exports:354 and win98-second.exports:369). The UAS x86
list needs the same entry. Clock and wait use existing WDM imports
(src/adapt/rdcuclwh.c:219, src/basic/storage/rdcumsiv.c:725-731).

## 5. Diagnostics (1398-1399)

Keep per-unit counts for IOPs, retries, recovered IOPs, each failed IOR
status, timer re-arms, final IOS timeouts, FIFO waits and kept blocks.
Log retries, failed answers and AEP re-arms with unit and outcome,
throttled by event. Keep the first four occurrences and then each
power of two. SRB errors that IOS receives inside an otherwise
successful IOR have their own count. Normal submission re-arms count
even when healthy I/O produces no log. The ordinary host log drains to DbgPrint
(src/basic/storage/rdcumsiv.c:983-986, src/adapt/rdcuclwh.c:490-530),
and LogE9 retains its existing capture route. The UAS bus report
(src/basic/uas/rdcuasbr.c:21-31,91-104) has transport and SCSI reasons,
with no reason dedicated to IOS. The Tree source for RDC 0.1.1.0
(rdc-usb-windows src/tree/rdcu_tr_snap.c:5940-5951,6045-6047) labels
the existing events as UAS outcomes. A generic local refusal cannot
describe a re-arm or a retry of an already submitted IOS request.
Open question for rdc-usb-windows: should Tree carry a separate IOS
diagnostic record?

## 6. Checks

See the [build-host reading](../testing/ios-storage-recovery.md).

Read the host fake before and after the fix. Exercise the reserve,
reuse, waiting, kept replacement, timeout ownership and late
completion, retry classes and exhaustion, identical writes and
recovered status, permanent answers and counters. Read CD sense
acknowledgements with both data blocks busy and with a kept data
block pending replacement. Check two failed reads followed by
overlapping acknowledgements, a kept header awaiting refill, and a
failed header allocation at arrival. Check exact-once answers on
departure with block waiters and during a retry pause. Read FIFO
re-arms at 89,999 ms and head, middle and tail expiry at 90,000 ms.
Use altered copies to check the header, retry and re-arm decisions.
Run the storage
and UAS suites and repository checks. Build storage and UAS in the
ordinary and LogE9 configurations, checking imports and hashes.
The [Windows 98 SE emulator readings](../testing/ios-storage-recovery.md#windows-98-se-emulator-readings)
record the allocation failure, the UAS and Bulk-Only comparisons, and
the proof still owed. The maintainers approved merging before that
proof and adopted a 40 s per-IOP deadline for a later change (maintainers).

The before reading used test commit 94178b25 with the original driver
code. MSVC 6.0 C and WDK 7.1 amd64 each reported 493 checks and five
failures. MSVC 6.0 optimized and boot C, and Open Watcom each reported
533 checks and five failures. The same five checks failed on every leg:

- reserve: allocation failure at calldown does not answer the IOP
- reserve: a steady-state read uses no allocation
- recovery: a fresh held IOP is acknowledged without calling back
- recovery: a transient write is retried
- recovery: retried success is delivered to IOS

## 7. Roadmap choices

1390. **Scope.** (a) Repair the shared IOS side and keep the project's PDR; (b) replace the IOS side or make a UAS-only repair. **Recommended: (a)** because both routes build the same IOS code.

1391. **Retry policy.** (a) Retry transient disk IOR pieces up to three times in work with 100, 500 and 1000 ms pauses; (b) leave retry to IOS. **Recommended: (a)** because the IOS side owns the disk piece and its current cursor.

1392. **Permanent failures.** (a) Keep their present answer and allow one medium-error retry; (b) retry every failure. **Recommended: (a)** because media changes and protection require the original IOS answer.

1393. **Recovered status.** (a) Answer IORS_SUCCESS_WITH_RETRY after a successful retried IOR; (b) answer ordinary success. **Recommended: (a)** because IOS already defines the recovered status.

1394. **IOP timer.** (a) Re-arm at submission and claim a held IOP until its piece is 90 seconds old; (b) answer on the first AEP or re-arm without a bound. **Recommended: (a)** because a 20-second stage can run beyond the first AEP.

1395. **Block reserve.** (a) Allocate two 64 KiB blocks per unit in work and wait in a FIFO; (b) allocate each transfer in the DPC. **Recommended: (a)** because the unit worker runs one command at a time and a second block allows staging.

1396. **Reserve recovery.** (a) Replenish kept or missing blocks in work and use the same block for CD scatter data; (b) retry the DPC allocation at 4 KiB. **Recommended: (a)** because only a work-context allocation failure can exhaust the reserve.

1397. **Ownership.** (a) Keep the lower layer's private copy until it answers and retire a kept block for the session; (b) lend the IOP buffer to the lower layer. **Recommended: (a)** because question 706 protects IOS memory after an early answer.

1398. **IOS diagnostics.** (a) Count outcomes per unit and rate-limit ordinary log lines by event; (b) keep the probe-only detail. **Recommended: (a)** because the shipped log path can show failures even before a command reaches the bus.

1399. **Tree diagnostics.** (a) Leave the bus record as it is and ask about a separate IOS record; (b) reuse a transport failure reason for IOS events. **Recommended: (a)** because a transport event would give the wrong cause.

**p4-B2. Timed write replay.** Option A (maintainers): require positive
proof the write never started. Fail and fence a write whose execution
is ambiguous.

## 8. How xHCI98 handled this

Read only, xHCI98 3.6.0.0 at commit
044021d0178de83f8c6b0818bc3aa1ecc10cc2f5. Each SHA-256 below is that of
the file's Git blob at that commit. The maintainers report that the same
drive and benchmark worked under xHCI98 3.6.0.0 on the same machine;
that observation was not read again here.

**Where IOS meets the disk.** xHCI98 has no IOS port driver, PDR or VSD
for USB storage. On Windows 98 SE a Bulk-Only disk is served by
usbstor.sys and a UAS disk by a LUN PDO of xhciuas.sys; for both,
NUSB's usbntmap.inf binds the unit to DevLoader *IOS with the USB
mapping port driver USBMPHLP.PDR and USBNTMAP.SYS, and on ME the
system's own copies of those files are used
(docs/contributing/roadmap-hcd.md:63,93, SHA-256
f112a191d8a78df281271ecb7e56f99f9f63033e79883fd70683534a632b90bc;
docs/using/release-notes.md:533-539, SHA-256
bc6f0056c5669ab779e2941380be6b2b77375741906ba607d6946a9d7f85ab12;
src/uas/uas.h:8-21, SHA-256
c51157d7044e9ad60fd95a2d9fde30d880f92a1b9291d578e7904170b182dd7a).
xHCI98 did not read those files and they are not read here. Its own
Bulk-Only code is the bus's resume check only (src/hcd_bot.c:1-16,
SHA-256
1183803ff790e1fed0b518ff0667df321ab9b068ffedec3de31e1adc88b5db6f).
So on both transports the IOS-side handling of (a) to (d) below is that
of the mapping files, not xHCI98's; what xHCI98 owns starts at the SRB.

**xhciuas.sys, the UAS SRB taker.** Files: src/uas/uas_xport.c
(17ef32c60d1ad031013f0347acac00d98d2cffe298bc9e3d2f3fdeabe592461d),
src/uas/uas_iu.c
(09f77f348b3c92f1ad0b9dc440c887073a6ce85cbf81120258732d1b6c42eff1),
src/uas/uas_mem.c
(9d319ca960b150953b41e23a76b31117186e71e8a6e2ded1e0a77f84cc2a7746),
src/uas/uas_pdo.c
(d932c979c0e1de7a22b2e38c653dcf7a5611cfc6e4a6b0eb7c9e4f576d7da1b3).

- (a) Timeouts: no IOS timer is seen. Each SRB's TimeOutValue, 30
  seconds when zero, counts down on a one-second timer
  (uas_xport.c:860-868,1428-1435,1489); expiry escalates through ABORT
  TASK, LOGICAL UNIT RESET and a port reset (uas_xport.c:53-73).
- (b) Buffers: no copy. Each data SRB gets a partial MDL over the
  caller's locked pages, allocated at dispatch level as the command
  takes its slot (uas_mem.c:61-85; uas_xport.c:886-889); if that
  allocation fails the SRB is answered SRB_STATUS_BUSY, not an error.
  Slots, transfer IRPs and the recovery command are allocated once at
  engine start (uas_xport.c:2597-2660).
- (c) Retries: none of a class request. BUSY, and BUS_RESET after a
  device reset, are left to the layer above to re-issue
  (uas_xport.c:58-62; uas_iu.c:401-420). Only its own TEST UNIT READY
  after a port reset reads past UNIT ATTENTION
  (uas_xport.c:2351-2420).
- (d) Status: SCSI BUSY and TASK SET FULL become SRB_STATUS_BUSY and
  STATUS_DEVICE_BUSY; CHECK CONDITION, UNIT ATTENTION included, becomes
  SRB_STATUS_ERROR with autosense; the queue is never frozen
  (uas_iu.c:401-420; uas_xport.c:442-495,740-752; uas_pdo.c:18-24).

**Stor98 and S98VSD.VXD.** These serve NVMe behind a USB4 or
Thunderbolt tunnel, not USB storage. Stor98 is a SCSI miniport under
SCSIPORT.PDR; S98VSD.VXD is a VSD above SCSIPORT.PDR. Files:
src/vsd/vsd.c
(225723ca909919a6bf130cfb3d40d45e315b576f7a1019177cacf8b1b9787373),
src/stor98/src/engine.c
(98da13b70431bffc94b1101eff9a405f6af7c6fa1c1e98ae99abcddb53c31f90),
src/stor98/src/engine.h
(672ccc2dbc5de4d4501b66ca99a9d3b3cadd68718058cd8d8eebb8c9cc921467),
src/stor98/src/lifecycle.c
(9db79eab5b4628ec80993bdcdfbf1a06204f13ede1d0985435dbf24b4d1f8ca1).

- (a) Neither acts on the IOP timer: the VSD's AER acts on
  AEP_CONFIG_DCB only (vsd.c:144-151), and Stor98 on Windows 98 uses
  fixed bounds because TimeOutValue there is 0 or garbage
  (lifecycle.c:2079-2087; 4 seconds, engine.h:302).
- (b) No allocation per request. The VSD keeps its physical list in
  the IOP's calldown expansion area, sized when it inserts itself
  (vsd.c:12-15,123,284-285). Stor98 maps the caller's buffer and
  bounces only through pages carved at start; a request waits in
  admission until PRP and bounce pages are free (engine.c:46-55).
- (c) and (d) Stor98 answers BUSY for a request it cannot yet start, at most 20
  times per SRB, then CHECK CONDITION NOT READY 04h/01h; the re-issue is
  the port's (engine.c:276-330; engine.h:146).

**What this record took and did not take.**

- Reserving in a passive context so that no DPC allocates a data block:
  taken (section 4), as xhciuas allocates its slots and IRPs at start
  and Stor98 and the VSD allocate nothing per request.
- Lending the caller's buffer instead of a copy: not taken. Question
  706 keeps RDC's copy, which must outlive an early answer to IOS
  (section 1, question 1397); for the same reason the copy cannot live
  in the IOP's expansion area, whose memory returns to IOS with the IOP.
- Answering a shortage or a transient failure BUSY and leaving the
  re-issue to the layer above: not taken. RDC's IOS side answers IOS
  itself and has no SRB layer above it to re-issue; on xHCI98's routes
  that layer is USBMPHLP.PDR or SCSIPORT.PDR, whose behaviour was not
  read. The side waits in its FIFO and retries itself instead (sections
  2 and 4).
- The status classes: BUSY and TASK SET FULL are treated as transient
  as in xhciuas, and UNIT ATTENTION other than ASC 28h is retried as in
  xhciuas's own check after a port reset (section 2).
- The IOP timer: xHCI98 has no handling of its own to take, since its
  IOS-facing layer is not its own. Section 3 rests on the kit evidence
  only.

This reading shows that the IOS-facing layer differs between the two
stacks; it does not show which part of that layer explains the
different field outcome.

## 9. NTKERN own-IOS timing and retry for 0.1.2.0

The 40 s decision in section 6 is the acceptance-to-callback limit for
an ordinary accepted IOP. The maintainers adopted the values, recovery
ladder and retry policy below (maintainers). The proposal is recorded in
the separate timing brief, `TIMING.md`, "0.1.2.0 timing and retry policy",
outside this repository. This section records the implementation. It supersedes the per-piece
policy in sections 2 to 4 on the timed NTKERN route.

### 9.1. Class and budget from IOP acceptance

Stamp acceptance before queuing. The DPC calldown step chooses one
class for the IOP and calculates its deadline from that stamp. Use
the same deadline across all pieces, waits, pauses and recovery.

| Command class | Active maximum | IOP limit |
|---|---:|---:|
| Ordinary | 20 s | 40 s |
| START STOP UNIT or first command with readiness unconfirmed after known standby or resume | 55 s | 75 s |
| SYNCHRONIZE CACHE (10 or 16) | 60 s | 80 s |
| Supported FORMAT UNIT with IMMED, acknowledgement only | 20 s | 40 s |

Classify translated IORs and CD SRBs together. SYNCHRONIZE CACHE takes
precedence on overlap. A CD SRB timeout can tighten the chosen budget.
The ceilings do not stack. On this route FORMAT UNIT comes only as a
CD SRB. Treat IMMED as acknowledgement of explicit maintenance. The
caller establishes completion with separate TEST UNIT READY or REQUEST
SENSE IOPs, each with its own ordinary deadline. RDC neither polls for
the caller nor reports IMMED acknowledgement as format completion.
Refuse synchronous FORMAT UNIT before submission in 0.1.2.0. This route
cannot carry a longer maintenance deadline end to end. FORMAT UNIT
gets no automatic retry. Apply the synchronous optical maintenance
refusal in section 9.6 before acquiring a transfer block for submission.

In the DPC calldown step, a nonwaiting unit timing query uses an optional
transport hook and a pinned UAS front-end instance to read readiness
under the engine lock. Make the query outside the side lock, with a
private reference, and revalidate live identity on reacquiring it.
Publish the wake generation at explicit standby or resume with
unconfirmed readiness before pumping. Reserve it in the DPC calldown step
for the first eligible external IOP in unit order and consume it at
dispatch. Hold followers behind that reservation until dispatch or
release. Release it if the IOP ends before launch so the next eligible
IOP can use it. Attach and polling cannot consume it. Revalidate
generation and medium across lock drops and check lock ordering
against detach.

Time spent ineligible behind an ordered predecessor on the same LUN,
an ordering fence or the serial unit worker counts against the IOP
deadline alone. For reads as well as writes, a FIFO wait for a block
while every reserve block of the record is held by live earlier IOPs
or their unit worker is predecessor wait. For eligible IOPs the shared
2 s allowance covers only a reserve shortfall (including blocks being
replaced after KEPT, isolation or allocation failure), UAS tag
contention through actual dispatch, and retry pauses. Charge each
interval once across the side, unit and engine.
For eligible waits use the earlier of the admission credit cutoff and
the IOP deadline. An immediate send needs no new admission debit.
For a send waiting on contention, expiry wins over a grant observed
at or after the cutoff.

Ordinary accounting is 2 s admission/backoff, 20 s active, 3 s ABORT
TASK, 3 s LOGICAL UNIT RESET, 10 s port reset/drain/restore wait and
2 s for the tick, handback and completion. The longer classes add
only active time. At every send, including a continuation or a send
after a pause, clip the active allowance to the time left after
reserving the unused recovery phases and completion margin. Require
at least one existing engine tick (1 s) of active time before issuing
a timed command. A replay of the same piece also fits within that
piece's unused active allowance, so a full ordinary active timeout
cannot buy a second full attempt.

For a first send of an ordinary IOP, reserve 18 s for recovery and
completion and require 1 s of active time. This leaves about 21 s from
acceptance to dispatch (40 - 18 - 1), even with a healthy predecessor.
This first-send guard applies to all timed own-IOS transports.
Once there is less time than the minimum first-send budget, answer a
wholly unsent IOP with IORS_TIME_OUT and a proven never-started result.
Schedule the watchdog for the first millisecond with less than 1 s
of active allowance. Serialize the never-started claim with first
dispatch on the private token and recheck the limit at the send
gate. An unsent queue entry can retain a private reference while it
is removed, but has no outstanding device command or DMA. Its
timeout requires no recovery, fence or isolation. A tighter caller
cap can advance the limit.

Once the single ladder is spent and qualified recovery permits issue,
a later piece or eligible replay can use released phase time within
its active allowance and the original IOP deadline, with the
completion margin still reserved. If it stalls, there is no second
ladder in the IOP budget. End the upper request at its active cutoff
if disposition remains unknown, isolate any outstanding private
ownership, and fence admission while detached recovery proceeds.
Surface a terminal result as soon as it is known.

### 9.2. Watchdog and callback ownership

In `rdcumsiv.c`, select the policy explicitly at initialization for
the NTKERN IOS route on Windows 98 and ME. `IvNow` and the WDM host's
`RdcuClClockMs` both use `KeQueryInterruptTime` divided by 10,000 and
truncated to 32 bits. Use an explicit enable bit and wrap-safe
millisecond subtraction with intervals below half the counter range.
Equality expires a deadline, including when the counter wraps to zero.

Keep question 669 and record 0034, section 2.4. The IOS request
routine stamps acceptance and uses the existing interlocked ingress
list and DPC kick, with the existing counts before the closed test.
The ingress clock query is callable at any IRQL. The request routine
does no timing classification, live-list registration, side-lock
acquisition or timer programming. After publishing to the ingress
list it uses no IOP memory. A closed IOP that takes the existing
immediate refusal path is never published.

Both the calldown and watchdog DPCs can drain the interlocked ingress
list into the side-owned live list under the side lock. Each pop
transfers ownership once. Both DPCs run the same nonwaiting calldown
classification step for the IOPs they register, in order, before
recomputing the next timer event. Compute expiry from the acceptance
stamp and check it immediately after classification. The watchdog
DPC scans and answers expiries and kicks the calldown DPC for surviving
work. Only the calldown DPC runs the submission body and hands off IOPs
to refill or transport work. If removal or another claim wins during
the classification lock drop, only the private reference survives.
Neither DPC waits for the unit worker or lower I/O to classify and
expire ingress. AEP and removal look up owned
requests under the same lock. If an AEP finds the IOP still awaiting
classification, it claims the event and kicks the calldown DPC for
the budget check. It reloads the IOS timer only if the IOP is still
within the shortest possible applicable deadline.

Keep one separate one-shot KTIMER/KDPC per IOS image. Initialize it
with `KeInitializeTimerEx` and `KeInitializeDpc`. Only DPC or work
context programs it. Serialize scheduling under the side lock and
arm to the earliest live event with `KeSetTimer`, using relative
100 ns units. Events include the IOP deadline, first-send limit,
eligible admission/backoff cutoff, port-phase wait cutoff and an active
cutoff with the ladder spent. Publish changes to the latter events
before entering a potentially blocking lower call and kick a DPC
to reschedule. A stale or early DPC rescans ownership and clock
state. Cancel with `KeCancelTimer` when no timed work remains.
Cancellation can leave a DPC queued. The holding device pins timer
storage and code through its last possible invocation. The timer
DPC scans and answers independently of refill work and the UAS
worker. The imports already exist and are exported on Windows 98
first edition and Second Edition. Qualify callback context in
guests, with the ME reading also qualifying imports for ME.

Track ingress, reserve wait, retry pause, worker ownership, submission
and continuation until terminal unlink. The IOP expansion is IOS
memory. Find a live IOP through the side-owned lists or a private
block's live link under the side lock before inspecting its claim
state. Keep private identities and references in side-owned state
and private blocks. Only the terminal claimant may carry the captured
callback arguments across unlock. No path uses a cached IOP pointer
after callback. Hold the side lock across IOP parsing
and bounded caller buffer copies, including the scatter walk and
at most 64 KiB per piece. This closes the known fill/copy gap in
section 3. Across unlocked calls and waits carry only private
references. Lower layers can reach only private blocks, including
during DMA (question 706).

Use one locked terminal claim for normal completion, watchdog or AEP
expiry, and removal. The claim unlinks live and waiting entries,
captures callback state and detaches any outstanding private block.
When expiry leaves ownership unresolved, install the side fence and
mark the private token expired before unlocking. Unit admission and
engine dispatch check the token and fence before further sends.
Recovery and disposal of private state can continue after the claim.
An ordinary completion or AEP that observes an expired deadline uses
the expiry path. Removal that wins the claim gives the removal
result. The winner calls back after dropping the lock, exactly once,
via `IvDone`. Report `IORS_TIME_OUT` on expiry (CD SRB status 04h,
`SRB_STATUS_ERROR`, via `IsAnswer`) and `IORS_NO_DEVICE` on removal,
with existing CD removal and sense translation. Reload `Timer` from
`TimerOrig` at submission and on owned, unexpired AEPs. Claim an AEP
that expires the owned IOP. Leave an unowned AEP unclaimed.

Keep references until all private owners return. Check generation
and private identity before attaching any result to a live IOP.
Late completion retires private state without reaching returned IOS
memory. Retire true KEPT memory from reuse. The expiry guarantee
depends on clock and DPC service. The lower calls in section 9.4 can
outlive the IOP with private state isolated and admission fenced.

### 9.3. Proof, retry and write ordering

Add policy and result fields beside the existing timeouts in
`RDCUMS_REQ`, `RDCUMS_XCMD` and `RDCUUAS_REQ`. Pass the enabled
policy, acceptance and expiry, exact active milliseconds, and timing
and disposition results by value. A refcounted private token holds the
shared admission debit and single ladder claim across pieces, retries
and lower owners. The unit clears execution policy before returning to
untimed work. `RDCUUAS_REQ.TimeoutS` remains an active-command cap in
seconds, including the legacy 30 s zero fallback. Set that cap for the
class when constructing a scoped request. Apply the exact millisecond
allowance and any tighter caller cap at dispatch. `RdcuUasAbort` keeps
its existing semantics.

Report started or proven never started, task ended, transfer handback
and replay-safe disposition independently, with unknown as the default.
Handback requires completion or cancellation of all transfers and DMA
for the same generation, with no late callback into reused state.
Pass SCSI status, usable sense and dispatch evidence through
`rdcuasmu.c` and the unit core. A positively unsubmitted attempt can
prove no start. A trusted refusal status or sense can also do so when
it identifies rejection before execution and no READY or data/progress
evidence contradicts that. An answered ABORT TASK can prove task end
while write disposition and transfer ownership are still uncertain.
A successful earlier subcommand followed by a failure cannot prove
whole-request no-start or safe replay. Check the budget at each timed
BOT/CBI stage, retain native recovery, and report unknown when those
transports cannot prove disposition.

On this route narrow questions 1391 and 1392 as follows. The timed
retry policy applies to eligible non-SRB READ, WRITE and FLUSH IORs,
including FLUSH_DISCARD. Permanent sense keeps its current mapping.

| Result | Timed disposition |
|---|---|
| Trusted BUSY or TASK SET FULL | Pause retry with positive no-start proof and clean handback |
| UNIT ATTENTION except ASC 28h, or NOT READY 04h/01h | Pause retry with trusted pre-execution rejection and clean handback, including UNIT ATTENTION on the first write after mount |
| UNIT ATTENTION ASC 28h | Final, preserving the media-change answer |
| ABORTED COMMAND, write | One replay with positive no-start proof and clean handback. Fail and fence an ambiguous write. |
| ABORTED COMMAND, other eligible IOR | One replay only with task end, handback and replay-safe proof, otherwise final |
| MEDIUM ERROR | One read replay only with task end, handback and replay-safe proof, otherwise final |
| Short GOOD or unsensed command error | One eligible read replay with task end, handback and replay-safe proof, otherwise final. Final for writes and flushes. Fence an ambiguous write. |
| Positively proven transient admission refusal | Pause retry with clean handback |
| Other sense, timeout, reset or KEPT | Final |

Consume each 100, 500 and 1000 ms pause at most once across the IOP
for transient positive no-start with clean handback. All pauses share
the 2 s admission/backoff allowance. Allow at most one replay across
all pieces. The IOS side preserves the LUN, CDB/LBA, piece cursor and
immutable private write bytes and checks sufficient time. For an
eligible read, the unit core can mark a replay safe once it has
same-generation task end and handback,
the medium stamp still matches, and no bytes from the failed attempt
were published. For an unsensed Bulk-Only or CBI error, successful
native reset recovery can supply task-end proof when it accounts for
the failed task. Require transfer handback independently. If a
required native drain fails or cannot start, isolate the IOP without
task-end or handback proof. A CBI data-stage stall cannot prove a
write left the medium unchanged, even when no bytes were reported.
Retain evidence of progress or uncertainty across subcommands.
Automatic sense data does not count as progress of the failed command.
A native data-out transport failure can leave write execution unknown
even when reset ends the task. A timed CBI reset with an unsuccessful
completion leaves reset recovery pending before another command.
When a timed UAS data-out request's status or data post is refused,
do not submit its remaining posts. Existing recovery takes back
transfers the lower edge already accepted.

For a write, replay requires positive proof that execution never began
(`RDCUST_NEVER_STARTED` from a proven no-start or a confirmed no-data,
pre-execution refusal) and clean handback. A validated final IU or an
answered TMF can establish task end. Task end, handback and zero
reported progress leave write execution unknown. Fail the IOP and
install the admission fence when the write disposition is ambiguous,
including after ABORTED COMMAND without positive no-start proof.
A current media-change or write-protection refusal with clean task
end, handback and no data progress is final without a fence.
Disable implicit lower fallback resubmission of a timed ambiguous
write. Preserve `IORS_SUCCESS_WITH_RETRY` for a wholly recovered IOR
(question 1393).
CD SRBs get no automatic replay and retain ordered sense clear,
including the separate zero-data acknowledgement header. Apply
the write fence rule to block writes sent as CD SRBs. Other data-out
SRBs retain their completion rules.

Keep writes and flushes in LUN acceptance order through pieces,
pauses, replays, recovery and terminal publication. When an
ambiguously committed write or outstanding ownership forces
isolation, fence all new data I/O on the affected unit, including
reads. Propagate the fence to the device when shared pipes or
device-wide ownership are uncertain. Answer requests refused by that
fence with `IORS_TIME_OUT` while the unit is present (CD SRB status
04h via `IsAnswer`), preserving `IORS_NO_DEVICE` for removal.

In the unit-to-UAS bridge, limit waits to the earliest published
cutoff and recheck the limit after each wait. Arbitrate completion
and expiry under the bridge lock. An expired command that has already
completed supplies ownership proof without publishing data. On
expiry with ownership outstanding, report a distinct transient
isolated status (`RDCUMS_S_ISOLATED`). Install the fence before
publishing that result. The unit core handles it without entering
the permanent `RDCUMS_S_KEPT` path. The private block and references
stay pinned. This preserves a way to resume a present unit after
recovery and still protects memory during the unbounded lower calls.

On UAS, `MuDone` for an abandoned request reports a handback event
through a new private transport-event callback in `rdcumsun.h`.
Handback is deferred through unit work. The port cutoff is a
separate synchronous event because the unit worker may be waiting
for the bridge when the watchdog needs the cutoff. It
uses the pinned token from submission and the isolation generation
latched at abandonment, and reports handback only with matching
engine transfer proof. The callback records the event without waiting
in completion context and wakes unit work. The unit worker validates
generation and ownership under unit serialization and notifies the
IOS side using the private block identity. The side retires the
detached block through `IsReturn` in work context after the transport
and worker release it. If handback beats the worker's isolation
result, latch it and retire only after the worker yields the block.
Treat pinned data blocks as missing for the two-block reserve and
request refill in work (question 1396). Count a pinned zero-data
acknowledgement header as missing from the separate AckBlock reserve
and refill that reserve in work. A returned block rejoins its reserve
only if there is room. A true KEPT block is permanently retired.

On Bulk-Only and CBI, an expired IOP can leave the unit worker in a
lower call. Its late return through the side's completion and block
retirement path supplies handback once all transfers are back and
no lower owner kept memory. For transport qualification the unit
worker requires successful native reset recovery for the isolation
generation. Reuse a proved recovery for that generation, or run
`BotResetRecovery` or `CbiResetRecovery` after the outstanding work
returns. Check the reset, any required CBI completion and pipe restore
results before reporting success. A worker return or a reset routine's
return alone proves neither usable pipes nor the end of an unaccounted
task. A failed transport reset leaves its qualification generation fenced
until teardown. The bridge gives up waiting for the UAS qualification
control after 10 s. The engine owns the pending control until its
completion. The retry schedule below applies to readiness probes.

For UAS the engine reports task accounting and usable pipes through
the bridge's transport-event callback to unit work. For all three
transports the serialized unit worker owns the readiness and medium
probes. After transport recovery accounts for the prior affected
tasks and proves the pipes usable, allow only those internal probes
through the fence using a private recovery-generation token. For UAS
carry that exemption through the bridge and engine admission. Probe
each affected LUN with TEST UNIT READY and the unit's medium identity
checks, including READ CAPACITY for block media and existing
media-change evidence. Capacity equality alone cannot establish
identity on removable media. Check the saved medium identity and
generation before opening admission. The unit worker records the
probe result under unit serialization and revalidates it with
handback, restored transport and ordering across all affected LUNs.
Release the unit and transport gates under their serialization, then
notify the IOS side to clear only that same generation's fence.
Handback and qualification evidence can arrive in either order.

Start detached qualification when transport recovery first proves
tasks accounted for and pipes usable. Make attempts due then and at
1, 5, 15, 30 and 60 s from that point on transient not-ready results,
including operation in progress. Wake the unit work entry for the first
round and schedule retries through its existing NotBefore result.
Allow up to 5 s per round of probes within a 65 s window. Run one
round at a time and skip retry times that passed during a prior
round. When work wakes for a scheduled retry, run one due round if
time remains in the window. Check the
generation, removal and time limits before every probe. Current UNIT
ATTENTION with ASC 29h is consumed on fixed media and the affected
probe is repeated once within the same round. Further reset attention
uses the remaining scheduled rounds. The readiness and medium identity
checks still have to succeed. A blocked
lower call can outlive a round, but no further probes issue until it
returns, and a round that exceeded its cutoff cannot qualify. The
schedule spends no IOP budget and fenced IOPs, including external
probes, cannot restart it. On exhaustion, permanent probe failure,
unverified medium identity or unrecovered transport, keep the fence
until teardown. A late completion alone cannot release the fence.
An expired IOP receives no further replay or callback.

### 9.4. UAS queue, attempt expiry and recovery

In `rdcuasxp.c` and its private state, initialize evidence at
submission. Reject expired admission and remove expired queued work
from the pump and timer paths even when no tag is free. At dispatch,
debit eligible tag wait and set an absolute per-attempt expiry from
the clipped active allowance. Keep the one-second tick and compare
absolute expiry on each run. Detection can be nearly one tick late
with regular service. Charge the tick, handback and callback to the
2 s completion margin. Recheck the scoped limit before sends. Track
final IU, READY and observed progress against the slot generation.
Report handback in `uasFinish` only after the idle/cancel-reference
gate with no KEPT transfer. Clip `UasFinalTimeoutDue` grace to the
time left before recovery must start.

Carry the original scope through `uasRecoveryNext` and `uasRecover`,
including when the triggering slot finishes. Claim each affected
IOP's ladder once. For shared recovery use the earliest applicable
scoped victim deadline and phase cutoff. Untimed victims cannot
extend that limit. Once the scoped IOPs are answered, legacy
recovery continues detached with the affected admission fenced
until qualified recovery or teardown. Clip each TMF to 3 s and to
the time left after reserving subsequent applicable phases and
completion. Submission, Response IU wait and cleanup share the
step's limit. Revalidate the victim generation and final IU around
ABORT TASK. Skip a TMF whose tag is unavailable or whose target task
has ended, as appropriate. Quarantine unanswered tags as today.
A final IU with missing data can go straight to the port phase when
its remaining grace expires. An answered TMF with outstanding
ownership still requires drain or fencing.

Publish an absolute IOS wait cutoff for port reset, drain and restore
before entering that phase. Allow up to 10 s from phase entry,
clipped to the scoped deadline less the completion margin. In
`uasRecover`, publish the cutoff for each affected live scoped token
through the UAS bridge, the unit core's private transport-event
callback and a side watchdog event. The nonwaiting path carries
only private identities and generations, drops the engine and
bridge locks before calling upward, and latches the cutoff under the
side lock before any blocking reset call. Kick the watchdog DPC to
reschedule. Ignore stale or terminal tokens and keep the earliest
applicable cutoff. At the cutoff the watchdog answers the affected
IOP with timeout if recovery has not met the gate for continued
I/O, and isolates and fences outstanding work. A qualified result
can end the wait early. The
roughly 5 s aggregate drain target is open for the later lower-edge
record in section 9.5.

The existing `uasCancelPipes` calls `RdcuClPipeCancel` per pipe, and
`uasResetDevice` calls `RdcuClDevReset`. Neither call is bounded by
the scoped phase. The adapter's internal 5 s drain and `AwReqRun`
default 5 s wait per synchronous URB plus 1 s after cancel do not
provide an aggregate deadline. Reset and restore can block in those
calls, including configuration selection, alternate selection and
streams open (`AwSelectConfig`, `RdcuClIfSelect`/`AwSelectAlt` and
`RdcuClStreamsOpen`). Check the phase limit between lower calls,
including in `uasResetRestore` callbacks. For scoped readiness in
`uasRecoveryPhase`, use
`uasDeadlineCommand` for readiness probes and clip waits, retries and
sleeps to the remainder. Start no further scoped work at zero.
Detached completion of a blocked call, cycle or re-enumeration can
proceed separately from the IOP, subject to the fence and private
ownership rules. After isolation the unit worker owns detached
qualification as described in section 9.3.

### 9.5. Lower-edge reset deadline (1400)

Question 1400 takes the recommended option for this change under
the maintainers' standing instruction, pending independent review.
The 10 s port reset/drain/restore limit is an I/O Supervisor wait
limit. The shared lower-edge reset deadline needs a separate
numbered record before any contract change. That record must
coordinate the optional `RdcuClDevResetUntil` capability with all
lower-edge consumers,
including rdc-usb-dos.

The later record should consider one absolute transaction deadline
and an aggregate drain cutoff in the common clock domain, covering
drains and closes, synchronous URBs and post-cancel waits, reset,
configuration, alternate selection, streams and peer restore. Keep
the current entry for legacy callers. Specify unsupported capability,
safe reset-end notification and teardown, and fence failure while
retaining still-owned memory. A stuck lower submission remains a host
progress dependency. Timeout never establishes DMA handback. Reset
and drain can establish task end and handback. Replay of a write still
requires positive no-start proof under section 9.3.

### 9.6. Boundary and compatibility

The own-IOS policy covers NTKERN storage and UAS, with the UAS
ladder confined to UAS. WINWDM.386 retains its ingress ABI and
section 3's 90 s AEP bound. Keep its shared expansion offsets and
allocation contract. Measure IOP expansion size and any growth
on both builds before accepting the implementation. Untimed NT,
boot, attach, polling, driver-initiated flush and DOS requests
follow their existing timing paths. Core structure growth in
`RDCUMS_REQ`, `RDCUMS_XCMD` and `RDCUUAS_REQ` also reaches the
other repositories that build those cores. Check their builders
and zero-initialized requests for compatibility.

On NTKERN own-IOS, CD SRBs move from the 90 s per-piece AEP bound
to an absolute 40 s ordinary ceiling, or 75/80 s for the longer
classes. The old AEP bound answers IOS while the device command can
continue under its caller-supplied SRB timeout. A long ordinary
optical command submitted under the new policy would enter
device-side abort or reset recovery at its active cutoff, at most
20 s after dispatch. Aborting blanking or finalization mid-operation
can leave the disc unusable.

Question 1401 takes option (a) (maintainers). On the Windows 98/ME
own-IOS route in 0.1.2.0, refuse BLANK, CLOSE TRACK/SESSION, ERASE
(10) and REPAIR TRACK with IMMED clear, as for synchronous FORMAT
UNIT. Use each command's own IMMED field (MMC-4, T10/1545-D, sections
6.2.2.2, 6.3.2.2, 6.4.2.3 and 6.32.2.2 for the four CDBs). The
fields are CDB byte 1 bit 4, bit 0, bit 1 and bit 0 respectively
(tables 218, 223, 227 and 467). FORMAT UNIT uses bit 1 of byte 1
in the format list header (section 6.5.3.2, table 233). Check
after validating the command and before submission. Answer with
`IORS_INVALID_COMMAND` and SRB status 06h
(`SRB_STATUS_INVALID_REQUEST`) through `IsAnswer`, so the caller sees
that the synchronous request was refused before execution. Do not
start recovery for this refusal. Where the device supports IMMED,
the ordinary ceiling covers acknowledgement and the caller observes
operation completion in separate IOPs. A caller's CD timeout can
tighten the ceiling. Windows NT and Windows 2000 or later retain the
caller's SRB timing and the PDO pass-through 120 s clamp.
A measured 30 s active/50 s total ordinary device profile remains
future work.

This work owns `rdcuasxp.c` and `rdcuasxp.h` if a private header is added.
Add the deadline and proof fields beside `TimeoutS` in `rdcuasif.h`.
Coordinate structure and generation telemetry with the Microsoft-mapper
work, which owns the mapper SRB budget, `rdcuaspd.c`, `rdcuasfm.c` and
the INF. Notify the owner of the main work before editing `rdcuasfd.c`.

### 9.7. Test plan and release evidence owed

Use a compatible harness on the original path at 777a81fe. Show the
old AEP-only behavior by observing no callback at 40 s without AEP
and a callback past 40 s with a later AEP, and show the old 20 s
active cap failing the 55/60 s cases. For cases requiring the new
timer hooks, use altered copies of the implementation as in section
6, disabling the relevant watchdog or policy change. Record before
and after counts, failures and variants for each host build.

- `rdcumsit.c` (`test-msis.ps1`) covers fake watchdog with no AEP and
  stalled refill/transport workers, expiry at -1/0 ms, wrap, ingress,
  reserve and retry waits, and split IOPs with no deadline refresh.
  Exercise recycled IOPs and completion/removal/AEP/DPC races. Assert
  in the fake environment that the IOS request routine takes no side
  lock and arms no timer. Let the watchdog register, classify and
  expire ingress, and assert that it kicks calldown for surviving IOPs
  without submitting them itself. Run a healthy 15 s predecessor with
  at least three mixed read/write followers, including two waiting in
  the two-block reserve FIFO. Have all test followers dispatch by
  21 s and complete without debiting admission for predecessor wait.
  Extend the queue across the first-send limit with a slow healthy
  predecessor. Check
  that a wholly unsent ordinary follower whose wait passes about 21 s
  receives IORS_TIME_OUT once, with no submission, recovery, fence
  or isolation. Exercise a grant at the last instant with 1 s active
  left and a grant one millisecond later. A dispatched stalled
  follower retains its original acceptance-based IOP deadline.
- `rdcumsit.c` also covers every retry class in section 9.3, shared
  100/500/1000 ms pauses, zero or one safe replay, unchanged bytes,
  write/flush order and refusal of fenced reads. For short GOOD and
  unsensed error, check one read replay with all proofs, final read
  failure with any proof missing, and final write failure without
  replay. For ABORTED COMMAND with zero observed progress, verify a
  write without no-start proof fails, fences admission and refuses
  followers. With positive no-start proof and clean handback, verify
  one write replay and exercise both recovery and replay exhaustion.
  Include a Bulk-Only unsensed read error with a successful reset
  and clean handback. Exercise CD zero-data acknowledgement
  with busy reserves, ordered sense clear and CD SRB deadline and
  status. For each long optical command in section 9.6, check
  synchronous refusal with both statuses, zero lower submissions,
  zero recovery and one callback. Check supported IMMED variants
  submit and answer only the acknowledgement. Check expansion
  size, WINWDM and NTKERN boot pins, separate timer DPC arming, stale
  firing and disarm.
- `rdcumsxt.c` and `rdcuasmt.c` (`test-msxp.ps1`) cover exact
  20,000/55,000/60,000 ms active limits, wake reservation/generation,
  FORMAT no retry, CD timeout cap, subcommand and sense aggregation,
  queue debit, millisecond round trip, wrap without extension, and
  bridge park/abandon with late or KEPT completion. Prove that
  isolation does not latch Kept. Verify `MuDone` reports late
  handback through unit work to private side-block retirement, even
  if it beats publication of the isolated result. Check reserve
  refill while pinned and single retirement without an IOS callback.
  Reject stale handback and keep a true KEPT block retired.
  For UAS, Bulk-Only and CBI, prove neither handback nor qualification
  alone opens admission. Check native Bulk-Only and CBI reset results
  and late worker return, including failed reset and KEPT outcomes.
  Assert only the unit worker's probes cross the fence. Return NOT
  READY on the first attempt and qualify on a scheduled retry, then
  accept new I/O. Exercise persistent NOT READY through the last
  retry, a stuck probe, removal, and changed or unverified medium.
  Verify generation checks, the retry bounds and continued fence on
  failure. Check policy clears on the next untimed caller.
- `rdcuastx.c` and `rdcuasfk.c` (`test-uas.ps1`) cover late ticks,
  tag-starved queue expiry, absent Response IU, unavailable or
  quarantined TMF tags, 3/3 s step clipping, the 10 s IOS wait cutoff
  with a lower call still held, and phase checks between lower
  calls. Trace the cutoff through bridge and unit events to the
  watchdog, with no AEP, and reject stale-generation events.
  Exercise final IU with missing data completion, partial progress
  versus clean BUSY/TASK SET FULL, stale generations and
  handback only after cancel or completion. Use two scoped victims
  and an untimed victim in one device recovery to check the earliest
  cutoff and detached continuation. Exercise a successful TMF with
  a controller-held write and one terminal IOP despite late
  handback. Check a later piece with the ladder spent.
- The later lower-edge record owns the `rdcuclwx.c`
  (`test-urbad.ps1`) transaction tests for multi-pipe drain, late
  reset, config/alternate/stream/probe stalls against one shared cap,
  charged cancel grace, KEPT retention and legacy reset compatibility.

Read Windows 98 SE and ME on xHCI with own-IOS UAS, including stalled
admission, missing Response IU, final IU with missing or late data
completion, and a controller-held write with late handback. Check
callback context in both guests and use the ME reading to qualify
timer imports there. Read Windows 98 first edition for timer
exports and callback context outside the release gate (question
1345). Read Bulk-Only and CD regressions on the NTKERN IOS side,
including the CD acknowledgement with busy reserves. Check
WINWDM.386 PDR, boot and shared layout regressions. Build both
driver images and check WDM 1.0 imports.

For the release reading, correlate lines by a private request ID.
Record admission and class/deadline, queue age, active tag/generation,
LUN and CDB, elapsed time and phase at each TMF/reset, transfer
disposition and handback, and the terminal IOP callback status and
elapsed time (with CD SRB status when present). A stalled admission
must be distinguishable from a dispatched command with no response,
and late private completion must be visible separately from the
single IOS callback. Preserve evidence of where progress stopped
in the reported long write. Measure the deadline per accepted IOP.
Application-visible latency can also include multiple IOPs,
filesystem write-behind and error dialogs.

### 9.8. Timing hooks for queue and slot changes

- `rdcumsis.c:IsTryDispatch` claims the first launch against the IOP
  deadline. `rdcuasmu.c:RdcuUasMuCommand` carries that deadline and the timing
  callbacks to the engine with `RDCUUAS_RF_TIMED`. At
  `rdcuasxp.c:RdcuUasSubmit`, proof starts clear and timed requests get
  a queue stamp after admission. `rdcuasxp.c:uasScopedActive` clips the
  active allowance to the seconds cap and the time left after reserve.
  `RDCUST_RESERVE` reads `Timing.LadderSpent` to select either the
  recovery reserve or the completion margin.
  `rdcuasxp.c:uasQueueExpired` and
  `rdcuasxp.c:uasRequestQueueExpired` enforce the admission allowance
  and the minimum active budget, or the absolute deadline for a probe.
  Untimed requests, including ordinary NT SRBs, keep the seconds-based
  `TimeoutS` path and existing abort behavior.
- `rdcuasxp.c:uasPump` checks expiry and the recovery, hold and probe
  gates before reserving a tag and calling `Timing.TryDispatch` with the
  engine lock held. A refused claim leaves the entry linked and the tag
  reserved for the next eligible entry. The pump returns the tag if
  none can start. At dispatch it stamps `ActiveUntil`, queue and active
  durations, dispatch time and the incremented slot generation in
  proof for timed requests. For probes it uses the probe deadline as
  `ActiveUntil`. `rdcuasxp.c:uasDeferred` unlinks expired
  entries under the lock, completes them outside it and pumps again.
  It reads `ActiveUntil` for timed slots and probes and ages ordinary
  slots in seconds. Preserve these checks and the deferred re-pump
  across all queues, including a slot reserve for sibling LUNs.
- `rdcuasxp.c:uasSlotReset` clears attempt expiry, proof inputs and
  ladder and cutoff state. `rdcuasxp.c:uasIncludeScope` claims
  `Timing.ClaimLadder` once per slot and carries the grant through
  escalation. `rdcumsis.c:IsClaimLadder` grants one ladder per IOP
  across attempts and pieces.
  `rdcuasxp.c:uasRecover` and `rdcuasxp.c:uasResetDevice` collect the
  scoped recovery budget from granted timed victims.
  `rdcuasxp.c:uasPortLeft` checks the remaining port budget before
  another lower operation. The IOS port wait is capped at 10 s.
  `rdcuasxp.c:uasTmf` clips the ABORT TASK and LOGICAL UNIT RESET waits
  and checks the abort victim's slot generation. `rdcuasxp.c:uasPump`
  publishes an active cutoff at launch when only the completion reserve
  remains. `rdcuasxp.c:uasDeferred` checks whether that notice already
  went out when aging the slot. `rdcuasxp.c:uasPublishCutoffs` publishes
  a spent-ladder cutoff from `uasRecover` and the bounded IOS port-wait
  cutoff from `uasResetDevice`. The publisher holds the private context
  across unlocking, sends the event with its IOP ID and attempt, then
  drops the reference. `rdcumsis.c:IsPortCutoff` checks the live attempt.
- `rdcuasxp.c:uasStatusIu` and `rdcuasxp.c:uasXferDone` record final
  status, refusal, progress and uncertain data as applicable.
  `rdcuasxp.c:uasAbortTask` and `rdcuasxp.c:uasResetLun` can establish
  task end. `rdcuasxp.c:uasCheckDone` hands off the idle slot and
  `rdcuasxp.c:uasFinish` derives dispatched, task-end, progress,
  uncertainty, never-started and handback proof. KEPT retains lower
  ownership. `rdcuasxp.c:uasFailRequest` marks counted timed requests
  failed off the queue as never started with handback.
  `rdcuasxp.c:RdcuUasSubmit` writes the same proof for immediate timing
  and gate refusals. `rdcuasxp.c:uasFailNote` reads the deadline,
  slot expiry, attempt generation and proof for the failure ring.
  The request completion passes proof through `rdcuasmu.c:MuDone`,
  including private late handback to `rdcumsis.c:IsHandback`.
  Preserve exactly one IOS callback via the terminal claim, keep late
  handback private and keep waits out of DPC.
- A removal drain, including one added at `AEP_PEND_UNCONFIG_DCB`, can
  answer a live IOP only by unlinking it under the side lock through
  the same terminal claim as `rdcumsis.c:IsLeft` and the watchdog's
  `rdcumsis.c:IsWatchList`. Apply the claim to `Given`, `WaitHead` and
  ingress entries alike. Only the claimant calls back, once through
  `IsAnswer` after unlocking. The drain must never call back directly
  or answer an IOP already unlinked by another claimant.
- `rdcumsis.c:IsFence` gives all fenced LUNs on an instance one
  generation. `rdcuasxp.c:RdcuUasQualification` installs that generation
  as the private device gate. `rdcuasxp.c:uasQualifyRecovery` records
  reset and quiescence proof against the restore generation advanced
  by `rdcuasxp.c:uasResetRestore`. Both submit and pump use
  `rdcuasxp.c:uasProbeAdmitted` to require the same fence and restore
  generations for permitted probes. Release in
  `rdcuasxp.c:RdcuUasQualification` also requires matching proof and
  `rdcuasxp.c:uasQuiescentLocked`. `rdcumsis.c:IsQualified` releases only the
  matching instance and fence generation. Include every reserved slot
  and queue in those gates, recovery scans and quiescence checks.
  Separately, `rdcuasxp.c:uasMarkWake` issues a nonzero per-LUN wake
  generation after successful explicit standby or resume.
  `rdcuasxp.c:RdcuUasWakeGeneration` reads it and `rdcuasxp.c:uasPump`
  consumes it only on a matching dispatch. A skipped entry or stale
  generation must leave the current wake credit to its eligible owner.
