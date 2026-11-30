# Storage boot handoff interface and preflight

Design record 0049, section 14 (release 2 tasks 5.6 and 5.6-R, questions 1336 to 1340 and 1346).

The pure route suite runs the shared SYS and PDR logic against a fake
link. It reads Reserve, bind, refused commit, rollback and unconfirmed
close, volume correlation with distinct physical and logical DCB
identities, scatter planning, split read and write requests at 64-bit
sector addresses, strict flush and refusal. The fake VxD receives
Reverse after the WDM flush and CriticalExit once after a fresh
resident flush. The suite checks the exact late-drained line. The
receipt checks accept both known capability values and reject altered
binaries and INF bytes, an incorrect pin, and missing, malformed
or inconsistent evidence.

The x86 WDM boot leg dispatches PnP, PDO control and S5 through the
actual front end using a fake kernel, PDO, executor, VxD and PDR.
It checks absent and malformed PDO replies, unrelated starts during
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

The IOS boot leg runs the actual side's accounting with a fake executor.
The CONFIG_DCB event reaches a fake calldown installer that pins the
matched record. The WDM boot leg separately reads the real pin setter.
The IOS leg reads ingress, refused submission, successful completion,
timeout with a transport buffer still held, and tagged KEPT both with
an attached IOP and after it becomes an orphan. A zero-data CD REQUEST
SENSE on a synthetic pinned record exercises early IOS acknowledgement.
The queued copy keeps its transport count until completion, and refusal
balances the count before returning the IOP.
An ordinary completion retains its original DPC count. Source checks
read the SYS calldown's request for rollback and the PDR's ordinary
AER forwarding after publication until critical shutdown.

| Host checks | Checks per applicable leg | Altered copies caught |
|---|---:|---:|
| Storage boot state, each x86 compiler | 140 | 22 per compiler |
| Boot receipt | 3 matched reads | 13 |
| INT 13h pure part | 8455 | 76 |
| Drive match | 10658 | 51 |
| Boot served-unit part | 280 | 41 |
| Boot probe | 160 | 110 |
| Storage SRB | 68 | 30 |
| Storage WDM, boot x86, ordinary x86 and amd64 | 9939, 4186 and 1248 | 121 |
| IOS side, boot x86 and ordinary legs | 457 and 417 | 145 |
| NT side | 191187, plus 281 in the read-only leg | 223 |
| Storage UAS/flush and two INF names | 269, 93, 11, 11, 136 | 50 |

The x86 storage SYS and PDR and the amd64 SYS built. The x86 SYS
imports fit the explicit list and both Windows 98 floors. The PDR
is an LE image exporting only its DDB and importing no module. The
amd64 image fits its import list. Both x86 descriptors and the
digest-bound receipt publish Bridge 0 and Handoff 0.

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
contents on the host. Neither guest was run for this change.
