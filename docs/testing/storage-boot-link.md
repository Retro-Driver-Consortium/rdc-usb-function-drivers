# Storage boot handoff interface and preflight

Design record 0049, section 14 (release 2 tasks 5.6 and 5.6-R, questions 1336 to 1340, 1346 and 1349).

The pure route suite runs the shared SYS and PDR logic against a fake
link. It reads Reserve, bind, refused commit, rollback and unconfirmed
close, volume correlation with distinct physical and logical DCB
identities, split read and write requests at 64-bit sector addresses,
strict flush and refusal. The resident scatter planner supplies direct
addresses and keeps adjacent pieces separate when they come from
different scatter pairs, even when the transfer limit would fit both. The fake VxD receives
Reverse after the WDM flush and CriticalExit once after a fresh
resident flush. The suite checks the exact late-drained line. The
receipt checks read both the current version 1 claims and the zero
claims for unavailable capabilities. They reject a downgrade of either
field in one descriptor, altered binaries and INF bytes, an incorrect
pin, and missing, malformed or inconsistent evidence.

Question 1349 adds host checks for the unchanged version 1 link and its
optional resident Ops. The link accepts 7Fh and FFh, ignores unknown
higher bits and still rejects any missing required bit. The checks read
the 36-byte original Ops prefix, the 44-byte extended table and the
offsets of both appended entries. Altered copies include an incorrect
capability bit, incorrect declared sizes and swapped entries. A fake VxD returns REFUSED to model a 36-byte publication. The check
exercises FD rollback on that result. The Windows VxD owns the table
size decision.
The receipt checks also refuse a descriptor whose declared size is wrong.

The x86 WDM boot leg dispatches PnP, PDO control and S5 through the
actual front end using a fake kernel, PDO, executor, VxD and PDR.
The x86 tests check both fields of the SYS descriptor. An altered SYS
that publishes zero for either field fails the corresponding check.
The boot leg checks absent and malformed PDO replies, unrelated starts during
reservation, reservation before UAS, matched bind, and detach and
null select before restoration. It reads refusal and rollback when the
matched DCB's PDR has no extension. The service checks a 64 KiB read
with an unspecified or smaller command limit, refusal above 64 KiB,
write copy-in, bounce-buffer ownership, and tagged KEPT for data and
flush. The PDO relay leg checks both empty success and INVALID_PARAMETER.
The S5
cases include an IOP crossing from PDR forwarding into the IOS
outstanding count between samples, timeout, kept buffers, flush and
Reverse refusals, failed Reverse, activation concurrent with S5, and
surprise removal before the queued worker runs and after Reverse.
Failed handoffs preserve successful lower S5. With the WDM owner intact,
the service remains open, D3 and normal STOP and REMOVE are excluded,
and QUERY_STOP and QUERY_REMOVE are refused. The matched IOS record
keeps its exclusion until surprise removal. Ownership loss releases
the exclusion and fails queued I/O locally.

The WDM boot check requires the adapter to close its gate after flush
and before Reverse, with the pipes still open. Acceptance and unknown
ownership keep the gate closed. REFUSED reopens the same WDM path.
The URB adapter check runs the actual adapter against a fake lower
stack. It attempts bulk and control requests with the gate closed and
counts calls to the lower stack. It also checks that a pending transfer
blocks the handoff, that reopening admits a transfer on the same pipe,
and that teardown of the closed adapter sends no lower request.

The IOS boot leg runs the actual side's accounting with a fake executor.
The CONFIG_DCB event reaches a fake calldown installer that pins the
matched record. The WDM boot leg separately reads the real pin setter.
The IOS leg reads ingress, refused submission, successful completion,
timeout with a transport buffer still held, and tagged KEPT both with
an attached IOP and after it becomes an orphan. A zero-data CD REQUEST
SENSE on a synthetic pinned record exercises early IOS acknowledgement.
The queued copy keeps its transport count until completion, and refusal
balances the count before returning the IOP.
Direct scatter checks cover sector-count pairs, an offset inside a
pair, the request and transfer limits, null addresses and short lists.
The bridge rejects a null address before calling the resident service
and reports a short list after sending the valid prefix.
An ordinary completion retains its original DPC count. Source checks
read the SYS calldown's request for rollback and the PDR's ordinary
AER forwarding after publication until critical shutdown.

| Host checks | Checks per applicable leg | Altered copies caught |
|---|---:|---:|
| Storage boot state, each x86 compiler | 168 | 31 per compiler |
| Boot receipt | 3 matched reads | 14 |
| INT 13h pure part | 8455 | 76 |
| Drive match | 10658 | 51 |
| Boot served-unit part | 280 | 41 |
| Boot probe | 160 | 110 |
| Storage SRB | 68 | 30 |
| Storage WDM, boot x86, ordinary x86 and amd64 | 9977, 4188 and 1248 | 126 |
| IOS side, boot x86 and ordinary legs | 523 and 483 | 155 |
| NT side | 191187, plus 281 in the read-only leg | 223 |
| Storage UAS/flush and two INF names | 269, 93, 11, 11, 136 | 50 |

The x86 storage SYS and PDR and the amd64 SYS built. The x86 SYS
imports fit the explicit list and both Windows 98 floors. The PDR
is an LE image exporting only its DDB and importing no module. The
amd64 image fits its import list. The receipt reads both x86
descriptors and records Bridge 1 and Handoff 1, the FD source revision
and the SHA-256 digests of the x86 SYS, PDR and staged INFs.

The actual IOS DCB marking, volume callback and 12/16-byte negotiation
in rdcumsiv.c and rdcumsio.c are build-only. The PDR's Get_DDB and
arena checks, IOP expansion and queue (IoBootRequest, IoPump,
IoHold, IoIdle and IoPublish), the IV_IOP-to-RDCUMS_IP_IOR field
translation in IoDeliver, the IOS entry and return thunks, and the
critical-shutdown AEP are build-only. The pure request planner and
resident drain called by those routines have the host coverage above.
Real NTKERN S5 and removal scheduling and the in-box hub's PDO
control answers on 98 SE and ME remain unread. Run U7, matched IOS
adoption, late writes, both drains and firmware hand-back on both
systems with the record 0075 producer, then compare final write-back
contents on the host. Task 5.6-R tracks these readings.
