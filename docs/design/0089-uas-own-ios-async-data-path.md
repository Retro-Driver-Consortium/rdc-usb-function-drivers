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
## 9. Read IOS ingress before increasing the transfer limit

The LogE9 NTKERN disk path records each registered READ or WRITE IOP
before the side plans its first piece. Keep the raw IOR flags, the
logical list's count and first two lengths, the physical DCB's maximum
transfer, SG count and demands, and the IOP pointer, sequence and LBA
in one line. Record each selected piece against the same sequence.
A one-second sample counts ingress bytes and completed IOPs by number
of pieces. The flag and byte count identify whether IOS already split
the request before it reached the port. Walk only the logical list the
side receives, up to its covered byte count and the 255-entry limit.
Ordinary builds do not add fields to the IOP expansion or collect these
samples. The summary runs in a separate diagnostic timer DPC.

## 10. Raise the own-IOS UAS disk request limit at depth one

The device setting RdcUsbUasMaxRequestKB takes precedence over the
machine setting. Accept 64, 128, 256, 512 or 1024 KiB. Other values select
64 KiB. Only the native NTKERN IOS side can select a larger limit. The
adapter and engine keep the bottom of the bus, device and pipe limits.
The device override can narrow the controller policy on this path.
The transport passes the engine limit into the storage unit core.
Keep MaxPieceKB as a separate, optional command limit. A zero value
uses the selected request size, and nonzero values keep their old range.

Before publishing a large disk DCB, allocate two side blocks in work
context. Limit all large side blocks in the image to 4 MiB including
headers, counting even blocks the layer below keeps for the session.
Fall back to the 64 KiB path for a disk if its full reserve fails.
Round the DCB limit down to its fixed block size and advertise up to
255 logical entries for a large DCB. Validate that limit before walking
the list. A large DCB may publish 4096-byte sectors if the unit reports
that size at arrival. Keep the DCB geometry fixed through medium changes.

Keep the single IOS owner and the existing unit and instance gates.
A large IOP can gather across its logical list up to one piece. Advance
in caller order. The bridge takes its usual independently owned DMA
allocation, sized to the actual command. Allocation failure retains
the no-start resource answer and retry rules. Keep the absolute IOP
deadline, reserved recovery time and shared admission credit. On the
large path cap each ordinary data attempt at 4 seconds plus 1 second
per started 64 KiB, up to the existing active budget. Keep the wake
allowance when readiness is unconfirmed. Log large bridge
copy durations in the diagnostic image.

Check lower caps, fallback and reserve retirement, linear and logical
SG pieces, 512 and 4096-byte blocks, short lists, CDB boundaries, and
allocation pressure on the build host. Native timing, IOS acceptance
and buffer residency require readings on Windows 98 SE and ME.

## 11. Reduce the fixed payload cost of deferred IOS commands

Use a forward bulk copy for the side, the scatter/gather planner and the
bridge, and a bulk fill for the WDM pool and DMA clears. Keep the old
bytewise result for forward overlap and support unaligned endpoints and
short tails without reading or writing past the requested range. The PDR
and SYS must remain free of new imports.

For a deferred bridge WRITE, clear the private allocation's headers
only. The bridge writes the entire payload before the engine can see
it. Keep the full clear for READ. The adapter can carry a URB's
reported byte count through an error and the bridge can copy that
prefix after handback. Handback proves DMA is finished. It gives no
independent proof that the reported prefix was overwritten. Keep the
full clear on the serialized worker route as well. The allocation and
release still belong to the same nonpaged pool, including on timeout
or KEPT.

Exercise forward overlap, unaligned endpoints, tails, a dirty pool
allocation, and short READ completion with a poisoned IOS buffer.
Inspect the generated string instructions and import lists, and time
64 KiB copies and clears on the build host.

## 12. Queue the native IOS calldown directly

On NTKERN an idle publisher queues the calldown. The calldown marks
itself running before scanning, and a general publisher during the turn
sets an owed wake. Clear running before checking that wake. Thus a post
at the end either leaves an owed wake for the relay or can queue the
calldown itself. A failed direct insertion can mean a queued calldown
or a race at exit. Retain the relay on that ambiguous result so the
exiting calldown cannot consume the wake. The handshake
relies on single-processor IOS dispatch and leaves the WINWDM route on
its existing relay.

SEND and DONE share the side lock with the action scan. An active scan
owns these publications until it either observes an empty ready queue
or exhausts its action or dispatch budget. Clear that ownership with
the final scan still under the lock. The publisher then requests a
wake only when the turn cannot observe its new item. A raw ingress
publisher can drop its call pin before the one kick, after publication
and its final access to the record.

A turn that hits a batch limit retains the bounded pause for NTKERN
work and dispatch. Only its timer DPC resumes a paused turn, even if
a direct insertion raced the start of the previous turn. A ready SEND
or DONE below the bounds has no continuation wait. Successful
depth-one traffic completing asynchronously uses at most one DONE and
one following SEND in the same turn. An inline burst can still exhaust
the ready-action budget at depth one.

Keep the adapter's deferred completion boundary. The URB adapter
queues answered slots and defers their retirement past submit and
cancel. Completing inside arbitrary IRP completions does not establish
the same ordering. Consuming answers in an HCD pass would need an
explicit handoff from the HCD after it drops its completion ownership.

Proposed amendment, section 18.3: only in a build with -InlineRetire (off by
default, native own-IOS units on Windows 98 and ME) one answered slot may be
retired in the completion routine under stated conditions.

Exercise one kick for ingress, asynchronous depth-one pieces, inline
DONE and SEND, publication at the final scan, stale direct dispatch
during a batch pause, and stopped-unit callback reentry. Verify that
the budget still bounds synchronous bursts and that no new kernel
entry is needed.

## 13. Open item: one payload copy

The IOP can be answered and its buffers returned to IOS at the 0079
deadline or on removal while the transport still owns its DMA buffer.
The bridge's private allocation and the side's reserve have distinct
owners. The reserve also holds the WRITE snapshot across a replay.
The IOS callback can immediately reuse the IOP, its scatter list and
its payload. DMA continues to require independently owned memory.

For a READ directly from the bridge buffer to IOS, the bridge would
need to transfer an explicit reference with the queued DONE. Today
MuAsyncDone calls the unit and then releases the completed allocation,
while the IOS side scatters in a later calldown. The reference must
span that gap and carry the piece identity, bounded byte count and
clean DMA handback. The calldown must claim the same live IOP and
matching attempt before touching its scatter list. If timeout, stop
or removal took the IOP, retire or quarantine the reference without
reading that IOP. Preserve short-read initialization, error and sense
mapping, and the existing replay rules.

For a WRITE directly into the bridge buffer, gather while the IOS
payload is still owned, before any submission that can complete inline
or any timeout or removal that can release it. Keep that immutable
snapshot through every allowed retry of the same piece. A gate refusal
or an unsent resource failure still needs its original retry and
deadline treatment. Reusing a side reserve as DMA storage would
instead require a lower-layer reference independent of the IOP and
the unit command, held through clean, matching handback. Isolate and
refill a pinned reserve in work context. A true KEPT buffer must stay
out of the pool and continue counting against the applicable reserve.

For either direction, hold all required record references before
submit and release each once. Cover refusal, inline and delayed
completion, timeout before and after publication, stale handback,
KEPT, stop and removal, short READ, WRITE replay after caller memory
reuse, and reserve exhaustion in the ownership tests. The present
interfaces do not transfer these references. The side and bridge
retain their two-copy path.

## 14. Provision deferred bridge buffers in work

Windows 98 SE returned IOS memory error for linear 65536-byte WRITE
IOPs after about 1.6 seconds, matching the bridge's unsent resource
retry ladder. The neighboring 64512-byte requests passed. Raising the
request limit also exposed the failure on the first 1 MiB write. The
allocation includes its headers, so the payload length alone does
not identify the allocation size. LogE9 records the requested
payload and allocation size, result, IOP and attempt where present,
and a per-second size histogram and failure count.

Windows ME buffered writeback can issue large WRITE IOPs through
the same allocation path, so it can explain the Disk Write Error
seen with the ordinary merged build. The modal and CPU samples do
not identify the failed IOR or distinguish memory pressure, delayed
completion and a transport error. That attribution remains open.

Own-IOS UAS disks provision two side data blocks and three bridge
blocks before publishing a DCB. This supplies a bridge block for
each side data block and one spare. The command gate needs only one
live piece at depth one, and the spare leaves capacity while work
replaces an isolated or KEPT block. The bridge blocks use the same
kind of tagged nonpaged pool as the old private allocation. It
provides resident virtual storage with no physical contiguity
guarantee. The HCD still maps the payload for DMA.

Charge the exact allocation bytes of all five blocks to the existing
4 MiB image budget, including the default-size blocks and any retained
blocks. Work tries the configured size for the entire reserve, unwinds
partial provision on failure, and retries at 64 KiB. A 1024 KiB
reserve cannot fit this budget. A unit without a complete minimum
reserve has no published DCB. A successfully provisioned unit never
raises its advertised ceiling during refill.

The side owns the free lists and the bridge borrows through the timed
asynchronous storage route. A SEND or retry awaiting a bridge block
spends the same admission credit as a side reserve wait, under the same
original IOP deadline. Work replenishes deficits. Failed refill leaves
the send pending within that bound. Returning a block after clean
handback makes it available without a pool operation in the calldown.
A WRITE initializes headers and overwrites its payload, and a READ
clears the requested payload. The two payload copies and the WRITE
snapshot across retries remain.

Clean handback can return a live bridge block to its list. A watchdog
isolation retires the borrowed block and can request a replacement
before handback. A retired block with later clean handback is released
in work. KEPT or a completion without handback retains and charges the
block for the session. Keep reserves and IOP storage independent, with
no change to dispatch proof, fences or the single IOS callback.
Worker commands and routes without deferred own-IOS disk submission
retain their existing allocation path.

Exercise a provisioned 64 KiB write with allocation failure injected
after attach, pool exhaustion with failed and successful work refill,
admission expiry across clock wrap, late handback, KEPT accounting,
and raised-limit fallback. Verify ordinary and LogE9 imports and image
builds. Guest evidence remains owed.

## 15. Match xHCI98's path: one payload copy, no caller-buffer DMA

Task 5.9 asks for xHCI98's speed. xHCI98 hands the SRB's own MDL to
its data URB, so its UAS layer copies nothing. Its upper layer on
Windows 98 SE is the NUSB mapper, which builds the SRB from the IOS
request. The source shows no IOS buffer-lifetime guarantee of its own.
xHCI98 protects itself by never completing the SRB before the data
transfer's cancel has returned. A command that times out is aborted,
then escalated to a LUN or device reset, and its SRB IRP completes only
when the data leg is idle and no cancel references remain. xHCI98:
this is a source reading; it records no proof that the mapper copes
with a late answer, and its 200 MB/s was read with 63 KiB pieces one at
a time, the same shape as ours.

The design here does not give the caller's IOS buffer to the engine.
Section 13 stands: the IOS may reuse the caller's buffer at the 0079
deadline, so a late answer is possible, and a UAS engine abort carries
no bound on DMA handback (the lower drain can report KEPT after its
nominal bound). A zero-copy piece would have to leave its IOP
unanswered until handback was proven, and a permanent KEPT would leave
that IOP unanswerable. No fallback rescues an IOP already issued.
Caller-buffer DMA stays out of this release.

What this release removes instead:

- The second payload copy and the second payload block. The side's
  reserve block is the DMA buffer under an explicit DMA lease, kept
  separate from the IOP reference. The caller's buffer is touched only
  by the WRITE gather and the READ scatter at the side.
- The lease ends only at clean handback for the matching attempt.
  Watchdog, stop and removal may answer the IOP while the lease is live.
  The block is then retired and replaced in work, and a late clean
  handback releases it without touching the answered IOP. A KEPT block
  stays charged and quarantined for the session.
- A WRITE snapshot is only read by the engine, so a retry reuses it.
  A shared-reserve READ starts with the reserve as it stands. The
  engine records the data count only on lower success. After clean
  handback, a GOOD answer with that full count needs no clear. A GOOD
  short answer with a proven count clears the tail. A failed or
  uncertain answer with handback clears the whole payload. Do this
  while the bridge still holds its reference, before it publishes the
  answer. A KEPT answer or one without handback has no readable data
  and must leave the reserve alone. Worker and non-shared READs keep
  their original pre-submit clear.
- Per-piece log lines that formatted and queued text on every
  successful IOP (callback age, callback IOR/SRB, submit cap and
  deadline) are written only for an abnormal answer or in a trace build.
- The trace heartbeat timer is cancelled on teardown and cannot
  re-arm.

Verification: host tests that fail on the old code for each item (the
payload identity seen by the engine, no bridge payload block borrowed,
lease release once on refusal, inline completion, timeout, stop, late
handback and KEPT, WRITE replay after caller memory reuse, short READ
without stale bytes, a full GOOD READ overwriting a dirty reserve
without a clear, failed and expired READs clearing after handback,
silent success path, heartbeat stop), then the
guest readings in the testing record.

## 16. Register callback ingress in the current calldown

IOS can publish the next split IOP from the current IOP's callback.
After the callback returns and releases HoldingIo, let the calldown
register raw ingress again when it has room in both the registration
and dispatch budgets. Use the ordinary registration, take and submit
paths. The initial and later registrations share the same eight slots
and do not change the acceptance stamp or deadline.

A raw ingress kick after release of the call pin marks only raw ingress
owed while the native calldown runs. Clear that mark before a calldown
raw scan, with interrupts disabled. A publication after that boundary
can still owe a relay. General kicks, including stopped ingress, keep
their separate owed bit. If a budget is reached, the continuation timer
owns both wakes. Idle publication and failed direct insertion retain
the existing dispatch and relay paths.

A timed answer can drop its outstanding pin under the side lock while
the calldown owns the action and ingress scan. That turn will program
the watchdog and sweep, so the answer needs no cleanup kick. Other
answers keep their existing wake. The callback runs outside the side
lock and the IOP is untouched after it returns.

Exercise callback ingress, no cleanup relay on an empty turn, raw and
DONE publication at exit, stop, deadline expiry and the eight-slot
continuation. Keep callbacks in the existing IOS contexts.

Guest readings of this section's change are in the testing record. On 98 SE it shows no consistent speed gain over the previous commit; on ME unbuffered writes and reads rise about 15 percent. A LogE9 reading shows about 24 to 27 percent fewer calldown turns per completion on both systems.

## 17. Run the calldown turn in the engine completion's DPC

Roadmap task 5.9, second stage. The first stage (testing record
[uas-98me-speed-stage1.md](../testing/uas-98me-speed-stage1.md)) found
that neither the one payload copy nor the continuation timer explains
the gap to xHCI98: per piece the driver still waits for two deferred
calls between the last URB's completion and the next submit, the URB
adapter's DPC and then the calldown DPC (`d` in record 0095). This
section removes the second. It is option B of the first stage's
proposal, taken as a delegated decision while the maintainers were
away, not as their pick.

What changes:

- An async disk DONE published while no scan owns it asks the host's
  new `Inline` entry before it kicks. On native IOS the VxD part accepts
  only at DISPATCH_LEVEL and only when the wake gate of section 12 is
  idle: no turn running, none reserved by a publisher, no budget pause.
  It takes the gate as a DPC entry does, with interrupts disabled, runs
  the same calldown turn and ends it through the same gate exit: the
  continuation timer when a budget is exhausted, the relay when a wake
  was owed during the turn. In any other case the side publishes its
  wake exactly as before.
- At depth one the DONE, the IOS callback and the next piece's SEND of
  a split IOP therefore run in the adapter's DPC; the next IOP that IOS
  publishes still enters through its own publication.
- The adapter's deferred completion boundary of section 12 stays: the
  turn runs in the adapter's DPC after it has retired the slot, never in
  an IRP completion routine. (Proposed amendment, section 18.3: only in a build with -InlineRetire, off by default.) The one payload copy (sections 13 and 15)
  is unchanged. WINWDM keeps its relay; work-context completions (a
  drain) keep the queued calldown.
- The snapshot line `continue arms= expires=` gains `inline=`, the
  number of turns run in a completion (record 0095). `ios turns` still
  counts calldown DPC entries, so `hops-per-piece` falls when the
  completion takes the turn.

Why the 0075 argument (no worker in the hot path; submission and
completion from a bounded deferred turn; the IOS deadline stamped at
publication) still holds:

1. One owner. The gate's running mark is the owner, as for the queued
   calldown. It is taken only from idle, with interrupts disabled, at
   DISPATCH_LEVEL on the one processor IOS dispatch assumes, where no
   other DPC of the driver (calldown, continuation, relay, watchdog)
   can run until the turn returns. Every publication made during the
   turn finds it running: a completion inside the turn's own submit is
   seen by the scan (the side's dispatching flag), and an IOS callback
   publishing the next IOP or a DONE after the final scan leaves an owed
   wake for the relay. A second inline turn cannot start inside the
   first. The DPCs already queued find the gate taken and return.
2. No layer is entered in a state it does not allow. The URB adapter
   frees the slot before it calls the completion so that a core that
   submits again from it finds one; the unit core clears its command
   owner before it answers; the UAS bridge snapshots the answer and
   returns the private block before it calls the unit core; the engine
   takes its lock per step and already calls its pump from submit and
   completion contexts. Nothing on the way back reads the side's block.
3. Bounded. The turn is the calldown's, with its budgets of eight. A
   turn that ends on a budget pauses the gate as the DPC does, and
   `Inline` is refused while paused, so only the continuation timer
   resumes and other dispatch and work get their pause. The gate's
   budget does not bound the adapter's DPC around it: a lower stack can
   complete a successful URB inside IoCallDriver, which puts the slot
   on the done list the DPC is draining, and the turn that sent it ends
   below its budget, so the next slot would start another turn with a
   fresh budget, also across IOPs. The adapter's DPC therefore has its
   own budget: a run retires the slots answered before it began and at
   most 32 answered while it runs, then leaves its busy mark set and
   resumes the list from a one-shot timer armed with a relative due
   time of 1 ms (at the system clock's granularity, so often longer). A
   drain or an unbind waiting for the run cancels that timer; when the
   cancel succeeds it queues the run at once, because the VMM can lose
   its timer during removal, and when the timer has already expired it
   leaves the run to the DPC the expiry queued. An unbind's last run is
   not paused. Each answered slot runs at most one bounded turn,
   and a refused SEND is retried by the 10 ms timer, not inside the
   loop.
4. Deadline. The acceptance stamp is written at publication (section 8)
   and not touched; every SEND in the turn passes the same remaining-time
   checks as in the queued calldown.
5. Teardown. Stop and removal run in work context and wait for the
   adapter's DPC to drain. An ordinary completion keeps the engine's
   per-unit request count through its callback, so through the turn. A
   late handback after a recoverable KEPT has already dropped that
   count; it is covered by the engine's provisional handback reference
   and by the adapter's DPC and kept-slot rundown. A record is freed
   only by a turn's sweep. A completion delivered from a drain in
   work context is below DISPATCH_LEVEL and keeps the queued calldown.
6. Context. The IOS callback still runs at DISPATCH_LEVEL in one of the
   driver's DPCs (section 16: callbacks stay in the existing IOS
   contexts). The stack under it is deeper by the adapter's and the
   engine's completion frames, one turn at most; xHCI98 calls IOS's
   mapper from the same depth. Not measured.

xHCI98: its URB IRP completion routine (`uasXferDone`, the bus's
completion context) finishes the slot and completes the SRB's IRP
(`uasActRun`, `uasFinish`, `uasCompleteRequest`, IoCompleteRequest up
to the mapper), then starts the next queued command from the same
context (`uasPump`); the FDO's I/O count, taken at the transfer's build
and dropped at the routine's last line, covers rundown. This repository
keeps one deferred call more than xHCI98, the adapter's DPC (section 12).

Exercise the completion turn at depth one with no wake, a work-context
completion, a reserved and a paused gate, completions inside the turn's
own submits up to the budget, a DONE after the turn's final scan, the
deadline and removal with a piece in flight. The cases fail with the
side of the previous commit. In the adapter's suite, a lower stack that
completes every URB inside IoCallDriver and a core that submits again
from each completion: a run stops at its budget, the timer runs finish
the chain, and an unbind of a paused list ends without the timer; these
fail with the adapter of the previous commit. Guest readings are in the testing record.

Measured, on the emulated host (testing record uas-98me-speed-stage2): the
turn in the completion's DPC removes one deferred hop per piece, 2.5 to
1.5 on Windows ME and 2.7 to 1.7 on Windows 98 SE. The time of a request
from its submit to its final completion falls by about 10 percent on ME
and about 25 percent on 98 SE; the throughput gain on ME is of the order of the
spread of the emulated disk, and 98 SE has no completed throughput table.

Known limits. The gap between requests (`idle`, `ios-turn`) is set by
IOS handing one IOP at a time and by the load program's own compare and
flush, and this change does not reduce it. No hardware figure of any
phase exists yet. The 98 SE load leg ends in the system's post-load stall
at the step limit on the parent and on the candidate alike, so it is a
limit of the rig and the system, not of this change.

## 18. Per-piece host overhead on Windows 98 SE: clock, ingress turn, completion retire

Status: 18.1 (the tick clock) is the shipped default of the UAS and storage images. 18.2 and 18.3 are PROPOSED, built only as the measurement variants of 18.4: both are off in the default build, because each reverses a recorded position (section 8 and sections 12 and 17), and the maintainers decide after a real-machine reading. After the reading of 18.5 (B and C gave no gain over A), 18.2 and 18.3 stay measurement-only and A stays the default. For the opt-in of 18.3 this section supersedes the deferred-boundary paragraph of section 12 and the "never in an IRP completion routine" bullet and item 6 of section 17.

Roadmap task 5.9. Evidence: counters of the own-IOS path on a real laptop (Windows 98 SE, UAS drive at 5 Gbps, one command in flight, 63 KiB commands): 461 us per piece with the counters off, about 140 MB/s in a 1000 MB sequential run, against about 207 MB/s for xHCI98 on the same port and drive with the same command size and depth. The gap is about 150 us per piece of host path, not queueing or size. Three costs are taken out; none changes what is sent to the device. Larger IOPs or several commands in flight are not part of this section.

### 18.1 A millisecond tick clock for the per-piece path (RDCU_CLOCK_TICKS)

IvNow, the engine's RdcuClClockMs and the timer arithmetic of the WDM host read KeQueryInterruptTime several times per command; on Windows 98 that clock can be backed by the 8254 timer chip (a port read of the order of 20 us each; not measured here). With RDCU_CLOCK_TICKS (set by the UAS and storage image builds, `-NoTickClock` turns it off) both read the tick count times KeQueryTimeIncrement, as a 16.16 factor with no 64-bit division (`src/adapt/rdcuclck.h`). IvNow calls RdcuClClockMs so the acceptance stamp and the engine's deadlines stay one clock. Other drivers that link the WDM host keep the interrupt-time clock.

- Resolution: the clock moves in steps of KeQueryTimeIncrement, which is read at run time; the value on Windows 98 SE is not recorded here (10 ms in the WINWDM host, possibly 55 ms natively). Every deadline the per-piece path checks is in seconds (the IOS deadline, the active cap, the admission credit, the qualification window) and tolerates an error of one step either way. Short intervals (the 10 ms asynchronous busy test, the storage worker's rest and turn windows of 10 and 30 ms, the 1 ms watchdog and engine nudges) can become eligible up to one step late or early; they pace fairness and retries, not correctness. A timer woken before the clock has moved re-arms for the positive remainder and cannot spin.
- On x86 the clock reads only the low word of KeTickCount through the import slot because the kernel's high words can be unreliable on Windows 98. A software high word carries the count across each low-word wrap. A decrease greater than half the low-word range counts as a wrap. Smaller decreases and a decrease of exactly half the range keep the previous sample. Read the clock with fewer than 2^31 ticks between samples, about 248 days at 10 ms or 388 days at 15.625 ms. After a missed wrap the clock holds at the last sample until the low word passes it again. This can take up to half a wrap, about 248 days at 10 ms. Deadlines do not expire and short pacing windows do not become eligible during the hold. Timers re-arm without spinning. Saving and restoring the interrupt flags around the sample and update protects a single processor and preserves a caller's clear IF. On multiprocessor x86 NT the mask is local. A compare-exchange on the observed low word gives the carry to one reader. On contention the reader retries once with a fresh sample. After a second lost exchange the helper returns the published pair. The helper returns the low word it chose along with the high word. The low-word exchange and high-word increment are separate, so a reader at the wrap instant can still return a clock value off by 2^32 ticks, about 31 days in the 32-bit millisecond clock at 15.625 ms. The amd64 images read the full count.
- Both KeTickCount and KeQueryTimeIncrement are exported by Windows 98 first edition, Second Edition and ME.

### 18.2 The calldown turn from the request routine (RDCU_IV_DIRECT)

Today RdcuMsIsRequest pushes the IOP and publishes a wake, and the calldown turn runs when the queued DPC is dispatched (the `in` phase of record 0095, tens of microseconds on Windows 98). New: the request routine first asks the side's Direct entry. For a live timed IOP only (not the stopped path, not an untimed side) and only native IOS, Direct runs the same turn as an Inline completion, through the same gate.

Refusals (the wake is then published exactly as before): the side lock is owned or about to be (IvLockOwned counts from before KeAcquireSpinLock to after KeReleaseSpinLock; IOS ingress can arrive on top of a holder in a work thread, the watchdog or an answer, and the turn takes the lock); the caller's interrupt flag is clear (native IOS can publish with it clear; a whole turn must not run masked); the gate is running, reserved or paused; the IRQL is above DISPATCH_LEVEL; an answer is being delivered outside a turn (IsAnswering: the watchdog or timeout answers, whose callback could publish the next IOP while the answered IOP is still held); in mode 1, the IRQL is below DISPATCH_LEVEL. The checks and the gate take are one interrupts-masked interval; in mode 2 the IRQL is raised inside it, right after the take (raising does not dispatch DPCs), so the IOS caller cannot be switched out owning the turn.

Modes: 0 off (the default of every image); 1 only a caller already at DISPATCH_LEVEL (`-DirectRequest`, measurement variant C); 2 also a caller below DISPATCH_LEVEL, raised for the turn and lowered after (`-DirectRaise`, variant D, test only). The default stays 0 because, in mode 1, the only callers Direct can accept are contexts that are not ours, which is exactly where the turn's other locks (the engine's, the unit host's, the adapter's device lock, the bus driver's) are not guarded by an ordering of ours; it becomes a candidate default only after a real-machine reading shows a non-zero `direct=` count and the accepting contexts have been identified. The raise inside the interrupts-masked interval of mode 2 is unproven on Windows 98. Mode 2 is the raise-then-lower that section 8 rejected for publication (lowering can drain pending DPCs on the IOS caller's stack, and IOS can enter with the IRQL recorded as PASSIVE in an event or interrupt chain); it is a test build until a Windows 98 SE reading shows a gain and no fault, and the maintainers decide. Mode 1 helps only where IOS already calls at DISPATCH_LEVEL; the snapshot's `direct=` counter says how often that is. The Inline entry of section 17 shares the same take and now also refuses with interrupts off or the side lock owned; both conditions were not tested there before. The storage (Bulk-Only) image builds with 0.

Why it stays bounded: one owner (the gate). A request made inside any turn, including an IOS callback that publishes the next IOP, finds the gate running and only owes a wake; no turn nests, so the stack holds at most one turn plus, in mode 2, one DPC drain after the lowering. The turn is the calldown's, with its budgets of eight and its pause timer. No worker, no new timer or lock. The acceptance stamp is written by IvPush before the attempt and not touched. Not measured: stack use on the Windows 98 ring-0 stack. The chain on the stack is the IOS request, the turn, the engine submit, the adapter send and one IoCallDriver into the bus driver; one IOS callback chain of an earlier completion does run inside the turn (the callback is delivered from it, and its own request is refused by the gate); the frames below the request are the IOS caller's, from a context that is not known. So no figure follows from the code. The performance build records the bytes our chain uses (18.3, last paragraph); the headroom itself cannot be read on Windows 98, which exports no stack-limit call. Neither mode is made a default without that reading.

### 18.3 Retiring the answered slot in the completion routine (RDCU_AW_INLINE_RETIRE)

The proposed build opt-in `-InlineRetire` defaults off and is for
single-processor NTKERN own-IOS UAS units. The adapter keeps the deferred
boundary of sections 12 and 17 in default builds. With the opt-in,
AwSlotDone can deliver the core completion and the section 17 turn and
IOS callback in the lower stack's completion context. The entry must be
at DISPATCH_LEVEL with interrupts enabled, an idle adapter, and no
teardown or hold. Queue answers while a pipe is marked draining, while
a drain on any function of this driver can be inside the lower stack's abort, or
while a reset entry runs. The slot must be busy and out of its own submit or
cancel. A different slot's submit or cancel can be on the stack.

The lower stack must deliver the answer from a native kernel DPC or
synchronously from the caller's submit or cancel, with its locks and
completion-list ownership released before IoCompleteRequest. This is an
assumption about every lower stack of Windows 98 SE and ME, not a
reading: nothing here proves it for any of them. This
permits a submit from the completion and keeps the callback off an
interrupted lock holder's stack. An ISR or VMM event over an emulated
DISPATCH_LEVEL does not provide this ordering. The xHCI98
uasXferDone-to-uasPump path is a precedent for submitting in a bus
completion. Qualification of the completion paths on the intended
stacks remains a condition of shipping this option. The drain count excludes
aborts sent by other drivers on the same controller, which rely on this
completion-ordering assumption and its qualification.

DpcBusy gives each function one inline owner, including for rundown.
A driver-wide interlocked count also guards the completion callback,
so answers on any binding during that callback go on the done list.
The host test delivers answers at dispatch level during a drain on
another binding on the same lower stack and during reset entry. It
checks that the drain count and inline guard are released and that
both completion paths keep ownership of the IRP. The IOS side's gate allows one
calldown turn at a time. After 32 inline retires since the adapter's last DPC run, a further
answer goes to the adapter DPC. The DPC renews the inline credit, keeps
ownership while paused and still allows 32 late slots per run before
its 1 ms pause. The DPC also takes any answers queued during an inline
callback.

The stack probes are compiled into every x86 image of the UAS driver and run only while the counters are on (RdcUsbUasPerf); AwDpcRun and AwSend changed in the default build for them. They measure bytes from the top of each chain to the
adapter send just before IoCallDriver. The snapshot reports the maximum
and sample count for inline retirement, the adapter DPC, a Direct
request and an Inline IOS turn. The measurement covers the driver's
part of the chain and cannot determine the remaining kernel stack.
Windows 98 SE and ME stack figures and throughput readings are pending,
as is the maintainers' shipping decision.

### 18.4 How to measure

A real machine only; a host or an emulator reading says nothing about the 8254. Same machine, port, drive and benchmark as the earlier readings (sequential 1000 MB, three passes, counters off). Build variants of the UAS image: A the default build (tick clock alone); B A plus the inline retire (`-InlineRetire`); C B plus the direct request, mode 1 (`-InlineRetire -DirectRequest`); D B plus the direct request, mode 2 (`-InlineRetire -DirectRaise`, test only). Take MB/s from counters-off runs. Counters-on runs give per-piece phases: the `inline=` and `direct=` counts, hops per piece (expected to fall from about 1.84 + 1 towards 0 + 0), the `d`, `in`, `p` and `ios-turn` phases of record 0095, and, on B to D, the stack maxima of our chains (the stack line of the snapshot). Variants C and D are run only on a test machine whose disk contents can be lost: a hang or corruption in C or D is a reading, not a regression of A or B. Success is the sequential rate moving from about 140 towards 175 to 200 MB/s with no freeze, error box or Disk Write Error and the counters-off and counters-on runs finishing normally.

Host tests: [uas-98se-host-path.md](../testing/uas-98se-host-path.md).

### 18.5 Reading of variants A, B and C

A real-machine reading of variants A, B and C of 18.4 (one machine, one port, one drive, sequential 1000 MB, three passes, counters off; a single reading) gave 130 to 140 MB/s for each of the three. B (inline retire) and C (inline retire with the direct request) therefore gain nothing measurable over A, the tick clock alone, which stays the default. B, C and D stay opt-in measurement builds, off in every shipped image, and are not proposed for shipping. On the same machine and drive xHCI98 gives about 207 MB/s; it replaces both the UAS driver and the bus driver, so that figure does not locate the gap. The gap is not in the two costs B and C remove; the bus driver's URB path is the next candidate (rdc-usb-windows record 0263), measured by the bus driver's stage counters (rdc-usb-windows record 0264) and the class-side stamps of record 0095.

### 18.6 The watchdog timer is armed once, not on every turn

A real-machine reading with the counters on (one machine, one port, one drive) put the turn preamble at two turns per command and found nearly all of it in the watchdog scan, and within it the timer set: the scan reprogrammed the one-shot timer on every call, twice per calldown turn. The engine now keeps the due time of the timer it last armed (side lock). A scan sets the timer only when none is armed or when the nearest deadline falls before the armed due time; a scan that finds the armed timer early enough leaves it. When the timer fires, its DPC clears the due time and the scan arms the timer again for the nearest outstanding deadline, so while commands are outstanding the timer is set about once per timeout period instead of twice per command; a timer that fires for a command already answered only rescans. A scan that finds nothing outstanding cancels an armed timer and clears the due time. Deadlines are still the per-IOP deadlines of 0079, and a timeout is answered at its deadline, subject to timer and clock-step latency, as before; the answer limits of eight, the port cutoff and fence, the stopped-ingress path, removal and the rule that the timer starts only after acceptance are unchanged. The preamble counters stay; a scan that leaves the timer alone records no timer span, so the timer-set phase of the preamble reads near zero. The host test checks one timer set across many commands, an earlier deadline, re-arming after expiry, the idle cancel, a wrapped due time, and the timeout, removal and stopped answers under the lazy timer, with mutants for each.

xHCI98's UAS driver keeps one relative timer per function that its own DPC re-arms under its lock, with a remaining-seconds value (TimeLeft) per slot counted down on each 1 s tick, and no arm per command or per turn; stop cancels the timer and the DPC consults a stop flag, so a queued DPC cannot re-arm it. The IOS watchdog follows the same shape with two differences: the interval is the nearest outstanding deadline, not a fixed tick, so the resolution of this record is kept and an idle engine takes no wake; and a scan, not only the DPC, may arm the timer, but only when none is armed or it would fire after the new deadline. Nothing is armed from the turn preamble once a timer covers the deadline. A scan also re-arms a timer whose due time is overdue by more than a second, so a lost expiry heals at the next turn. The full saving appears with overlapping commands; with at most one command outstanding the scan goes idle after each completion and each command still costs one timer set and one cancel. Record 0104 corrects this: with one command in flight the code sets the timer twice and cancels it once per command, and section 2 of that record removes all three.
