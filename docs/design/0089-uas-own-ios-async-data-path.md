# 0089. Submit own-IOS UAS disk data from the calldown DPC

## Evidence and scope

The Windows 98 SE StoreJet load emulator runs frz11, frz12, frz21,
frz30 and frz40 reproduce this stall. In each run, read the
`98se/debugcon-hubs-retry.log` as text with embedded NUL bytes and
check `98se/freeze-regs.txt`. The IOS DPC accepted a piece with
`ios submit st=0`, without a matching unit worker dequeue. The
storage and engine executor threads stopped returning from their
timed waits while DPCs and timers continued. The processor was still
executing VMM ring-0 code. Both hosts reported HUNG at where=7.
The frz21 and frz40 traces show unsent watchdog claims at 21003 and
21005 ms, followed by the IOS timeout and Disk Write Error.

The experiments covered the event wait (frz11), delay polling (frz12,
frz21 and frz30), thread priority 16 (frz30), omitting wake event signals
(frz40), and moving the IOS callback to a DPC (frz21). Moving the
callback alone still depends on a worker to launch the next command.
WINUSB 1.4 enters its block transfer directly from the IOS requestor
and delivers the answer through the IOP callback. See the snapshot's
`src/pdr/winpdr.c`, `pdr_request` and `blk_xfer`, SHA-256
`78d4b2d384b188cc40a2170afa253e5a8b8d8859cffa8a478867f2085145eb8d`.
The NUSB binding also avoids this worker dependency.

The maintainers direct this change for UAS own-IOS on Windows 98 and
ME with NTKERN. Keep the existing loader check and use it together
with the VMM platform check. The NT/SRB and WINWDM bindings and the
native storage and optical paths retain their execution routes.
Keep the existing WDM executor timed multi-object wait and standard logging.

## Command ownership

Mark timed disk READ and WRITE IOP pieces from the IOS side. Keep
pass-through, flush, eject, optical, media polling, qualification
and other worker commands on their current routes. Give the unit
core a deferred submission entry for the marked pieces. Carry the
same medium stamp, CDB normalization, sense handling and deadline
as the worker. Complete from engine autosense or issue a deferred
REQUEST SENSE when the status IU did not supply it.

The unit host lock guards ownership. While a piece owns a unit,
the worker leaves its commands queued. Since the worker shares
scratch and transport state across LUNs, serialize its work pass
with async execution over the instance too. A data piece waits for
a busy gate in the side DPC's timer queue, where the same IOP
deadline applies. The gate is released when the engine answer has
been consumed. The side retains HoldingIo until the IOS callback
returns.

The bridge shares the request construction and result mapping of
the blocking transport. A private nonpaged bounce protects side
storage until the engine returns handback. KEPT still retains the
DMA allocation. The IOS reserve, launch claim, deadline, ladder,
port cutoff and fence from 0079 apply. The watchdog can detach an
IOP while the engine still owns its private state. This is the async
counterpart of the blocking bridge's ISOLATED return. Queue ownership
stands until handback, without a waiter to relinquish it at expiry. Completion runs
against that state alone and returns the side block when ownership
permits. Side completions and timer retries use the calldown DPC.
A refusal never falls back to queuing the data piece on the worker.

RdcuUasSubmit permits deferred context and does not wait. Its pump
submits through the same RdcuClXferSubmit and URB adapter path as
the transfer DPC. Lower refusals can run completion work during the
submit call, so the IOS callback is queued separately. Stop closes
engine admission, waits for short submit pins, then drains engine
completions before freeing the unit host. On power-down, the engine
already waits for posted transfers within its suspend bound. Its
ordinary queue hold can leave a never-posted request pending across
suspend, so the async bridge marks its commands for selective withdrawal
under that same hold. Such commands complete with no-start handback.
Admission refuses new marked requests while the engine is held. The
worker and NT request flags retain their existing queue behavior.
Recovery can still need a worker.

## Verification

Exercise the real IOS side with a fake transport that completes three
write pieces and a timed retry from DPC with an idle worker. Check a
refusal, watchdog timeout followed by late handback, removal while
active, and worker serialization. The test must fail if disk pieces
are routed through the worker. Run the UAS engine, front end, IOS
and URB adapter host suites, then the source, INF and import checks.
Build ordinary and LogE9 images and record their hashes. The new
route needs a guest reading before a Windows result can be stated.

## Bounded deferred turns

Each calldown turn admits up to eight raw IOP registrations, eight
ready async actions, eight waiter or ingress dispatches, and eight
watchdog answers. Stopped ingress has a separate eight-answer batch.
Record reclamation also frees at most eight records per calldown.
The timer watchdog also limits registration and terminal answers to
eight each. List scans can still visit live entries to find runnable
work or the nearest deadline. A batch at its limit schedules a later
turn with a nominal 1 ms delay on NTKERN. A separate kick DPC queues
the calldown so an ingress or completion publication after the final
scan can reach a later turn even while the calldown is running. During
the batch pause the continuation timer owns that wake. Blocked waiters
and followers rely on their readiness producer or deadline. Future
async sends use the deadline timer and do not trigger a calldown kick
until due. IOS consumption assumes single-processor dispatch.

The stopped-ingress path commits NO_DEVICE and publishes the IOP to
a separate interlocked reply list. The calldown answers after the
request entry returns. Removal can still claim IOPs published before
stop. Both lists retain their record through the IOP's outstanding
count. A callback that submits another stopped IOP returns before
that follower's callback.

## Worker turns and attach

Async ownership covers the instance because all LUNs share the same
command bookkeeping and scratch storage. When a worker finds an
async owner, release reserves the next turn for the worker for up to
30 ms. The worker can take the gate immediately. If it never takes
the gate, async admission can resume after the reservation expires.
An opted-in worker pass runs at most one queued command, then visits
qualification or polls. When more commands are queued and no earlier
work is due, it schedules the next pass 10 ms later. Hosts without
deferred submit keep their existing work passes.

An admitted worker can still stall inside NTKERN while holding the
shared state. Transferring that ownership before handback would let
a later command corrupt scratch or misattribute a result. Async
admission checks again at 10 ms and stops at the absolute 0079 IOP
cutoff. The watchdog answers an expired IOP once and reports timeout.
It cannot recover the worker or release its ownership. Attach keeps
the same gate closed through every probe and publication. A failed
attach keeps it closed while withdrawing any units already published.

## Unsent completions and remaining readings

Private async bridge allocation failure carries its own no-start
status with handback. The side uses the 100/500/1000 ms retry ladder
within the original retry credit and IOP budget, and reports MEMORY_ERROR
if the shortage persists through the ladder. A hold that withdraws an
unsent marked request with clean handback returns SCSI BUSY. It uses
the same ladder, with TIME_OUT on exhaustion and NO_DEVICE when the
unit is gone. A posted or uncertain command retains its own failure
and fence rules. The private DMA buffer still belongs to the bridge
until handback. NTKERN query-remove and cancel-remove forward down
the stack with deferred admission still open. The engine test also
exercises the explicit dispatch hold and reopens it before retry.

First-piece write gather already ran at DPC before the deferred route.
Later write gathers and read scatter now run there too. Residency
and address context of IOS buffers, scatter descriptors and callback
state still need NTKERN readings. So do callback stack margin and
latency under sustained load. The build-host tests exercise the
batch limits, the final-scan kick boundary, callback reentry on
stop, worker reservation and cutoff, delayed second-LUN probing,
allocation pressure, withdrawal at suspend and dispatch hold, and
the query-remove and cancel-remove pair.

## Retry admission and access publication

The unit gate can refuse a deferred retry with BUSY before it owns the
command. Keep the retry queued as a retry, with its previous result,
and check the original medium stamp and active-time reserve again at
the next turn. Use the proposed attempt number during submit so inline
engine notices can identify it. Restore the previous number and port
cutoff on any submit refusal if the IOP is still attached. A terminal
refusal gets a fresh never-started result with no admission charge,
transfer or sense data. Increment the retry count and rearm the IOS
timer only after acceptance. The IOP watchdog remains active through the gate
delay, including an earlier port cutoff.

Publish a successful deferred access under the host lock used by the
work-context unit information reader, before releasing command ownership
and calling completion. Verify the retry sequence with repeated gate
refusals, with a generation change during the pause, and with a pause
crossing the last admissible start. Verify that a gated retry keeps a
live port cutoff and that the watchdog answers once at that cutoff and
releases the private block. Check that terminal refusal after a charged
attempt restores the attempt and cutoff, debits no further credit, and
answers NO_DEVICE once. Read unit information before lock acquisition
and immediately after the final unlock, before the completion resumes.

The [build-host results](../testing/uas-own-ios-async.md#retry-admission-and-access-publication-on-the-build-host)
record the checks and altered copies.

## 8. Start the IOS deadline at ingress publication

Two disk writes timed out in the Windows 98 SE emulator run
uasbsod-it2. The IOS caller thread was descheduled after the clock
read while the IOP was still private. The IOS clock measured 24,758 ms
and 31,063 ms from acceptance to publication. QPC measured 24.754 s
and 31.058 s from the read to the start of the interlocked insert.
Each IOP had free blocks and no transport owner. The first watchdog
scan after registration found that the first-send cutoff had passed.

A timed live push samples AcceptedMs immediately before inserting the
IOP into the interlocked FIFO. On x86, RDCU_IV_PUBLISH_MODE selects
the protection around that pair. Both driver build scripts expose it
as -PublishMode.

- 0 (test only) samples and inserts at the caller's IRQL. The caller
  can be descheduled between the stamp and the insert, leaving the
  private IOP invisible while its first-send allowance runs down.
  This is the original lost-IOP shape.
- 1 (test only) raises callers below DISPATCH_LEVEL across the sample
  and insert, then restores their previous level. IOS can enter
  with the WDM IRQL recorded as PASSIVE even in a VMM event or
  interrupt-time chain. Lowering to PASSIVE can drain pending DPCs
  on the IOS caller's stack.
- 2 (default) saves EFLAGS with PUSHFD, masks interrupts with CLI and
  restores EFLAGS with POPFD after publication, preserving the caller's
  IF. It closes the stamp-to-insert window without changing IRQL.
  The masked interval contains the resident interrupt clock read,
  its integer conversion and the interlocked FIFO insertion. Logging
  stays outside that interval.

Stopped calldowns still take the stopped reply queue and require no
timing sample. The publisher can drop its call pin after insertion
without reading the IOP, which the consumer may already have returned.

Registration keeps the publication sample. FIFO residence and any
delay before dispatch count against the same absolute deadline, which
continues across reserve waits, pieces and retries. Native BOT and
CBI sample the relative active cap and claim dispatch under the unit
host lock that protects command admission. A stall before that lock
spends the IOP's remaining budget. The first-send, port and watchdog
cutoffs keep their existing arithmetic.

On the build host, pause the caller for 26 s just before publication
and scan the watchdog before and after insertion. Check the full
first-send allowance, expiry of an IOP held in the FIFO, and a stalled
submitted piece at the terminal cutoff across clock wrap. Check that
late handback leaves the callback count at one. Delay native BOT
admission by 26 s and check that the active cap uses the launch clock
and the original deadline. Run the IOS deadline fixture in all three
publication modes and require both early-sample mutants to fail.
Check the x86 imports against both Windows 98 floors and build the
ordinary and LogE9 x86 and amd64 images with the default mode.
The amd64 images do not include IOS ingress.

The [build-host results](../testing/uas-own-ios-async.md#ios-publication-with-interrupts-masked)
record the object listings, host checks and image checks.
The [default-mode build results](../testing/uas-own-ios-async.md#interrupt-masked-ios-publication-by-default)
record the rebuild and comparison.
