# 0103 - Mark storage dirty when a write is issued

This corrects the WRITE-class tracking in record 0004, section 13, and
the write-protection exception used by record 0097. A BOT command can
move bytes on USB and still return a failed CSW with full residue. Its
data may still be in the device's cache when SYNCHRONIZE CACHE later
reports DATA PROTECT.

Set the unit's Dirty flag before sending each WRITE-class command,
including split, pass-through, quiet and asynchronous commands. Save
its previous value. For synchronous commands, CmdBits records whether
MscCommandD handed the command to the transport (MSC_CB_DISPATCHED) and
whether data may have moved (MSC_CB_MOVED). BOT records the data-phase
count before CSW residue can reduce it. The xport records a nonzero
transfer count or proof of PROGRESS or UNCERTAIN, even when a cancelled
data leg reports zero bytes. The caller saves the bits before fetching
sense. The asynchronous path also preserves the write's original count
or movement evidence through fallback REQUEST SENSE.

Restore the previous Dirty value if the command was never handed to the
transport, for example when admission refuses it, its deadline expires
before dispatch, or the TryDispatch callback declines it. After handoff,
restore Dirty only for a command failure with no bytes reported or other
evidence of movement and current DATA PROTECT sense 27h/00h through
27h/02h. Missing, truncated or deferred sense cannot establish that
refusal. Other outcomes, including a short write and a transport error,
leave the unit dirty. A later refusal cannot clear an earlier write.

A flush can skip SYNCHRONIZE CACHE on an ejected unit only while it is
clean. A quiet write can reach an ejected unit, and a dirty ejected unit
must flush like any other. Sense without a decoded key leaves a failed
SYNCHRONIZE CACHE failed. The existing success rules for explicit NO
SENSE, RECOVERED ERROR and unsupported commands still apply. A failed
flush preserves Dirty. A host's pass-through SYNCHRONIZE CACHE still does
not clear Dirty.

Exercise full-residue BOT failures with and without data-phase bytes,
short writes, and refusals before dispatch in the host tests. Check that
a write-protected flush fails after a write that may have changed the
medium and succeeds after a good flush clears the flag. Also exercise
truncated flush sense, a quiet write after eject, and asynchronous error
completions with zero transferred bytes and movement evidence, with both
inline and separately fetched sense.

An untimed UAS request exports the engine's progress and uncertainty
flags to the unit core as a timed one does, so a cancelled data leg that
reports no bytes still leaves the unit dirty. A repeated prepare or
removal of an ejected unit that holds a write flushes it first.

A failed BOT status whose residue is below the requested length counts
as movement even when no byte crossed the bus.

An asynchronous write is handed to the transport only when the transport
accepts it. The transport has refused it before sending anything when it
answers no buffer (RDCUMS_S_RESOURCE), an expiry, or a busy with no command
issued, each with proof that the command never started and was handed back,
and with no transferred count, progress or uncertainty. Such a write
restores the previous Dirty value as a synchronous command that was never
handed over does. Any other asynchronous outcome follows the rules above.
The previous Dirty value and the data-movement evidence kept across the
fallback REQUEST SENSE belong to the request, not to the unit, so a request
that is refused or queued behind another cannot overwrite them. A refused
asynchronous write never clears an earlier one, and a retry of a refused
write starts from the value the first attempt found.

Restoring Dirty after a refusal reads the sense only when this command's own
sense was read and marked valid. The transport's count after a failed
command is kept as evidence of movement, although the request itself reports
no bytes. An untimed UAS request leaves the progress and uncertainty flags
it ORs in on a cleared baseline and sets nothing else.

The same refusal rule holds for a synchronous timed command. When the UAS
bridge answers no buffer, an expiry or a busy with no command issued, with
proof that the command never started and was handed back and with no
transferred count, progress or uncertainty, the command counts as not
handed to the transport and the previous Dirty value is restored. The
native Bulk-Only and CBI transports count a proof of progress or of
uncertainty as possible movement, even when the transport reports no
bytes, so a write the transport could not show to have ended without data
stays dirty after a later write-protected answer.

A refusal is current DATA PROTECT sense only when the sense is complete.
Descriptor format needs at least 8 bytes, so that the additional length
byte is present. Fixed format needs the ASC and ASCQ inside the
additional sense length: at least 14 bytes with byte 7 of at least 6. A
truncated reply establishes nothing, here and in the UAS engine's
pre-execution decision.

Untimed Bulk-Only and CBI commands get the same movement evidence as
timed ones. A Bulk-Only write that failed counts as possible movement
unless its CSW is valid, shows status 1 with a residue equal to the
requested length, the data stage moved no bytes, and the device is not
marked IgnoreResidue; a distrusted residue, a residue below the length,
bytes moved or a task that did not end all count. A CBI write that failed
after its command block was accepted counts, unless the command block
itself stalled. A native command whose own CBW or ADSC was never submitted,
for instance because its time ran out between admission and that first
submission, counts as not handed to the transport; a class reset or a
cleared halt sent during recovery afterwards does not make it sent.

A synchronous UAS allocation failure answers no buffer with the proof of a
command that never started, for any prefix, and the proof is read whether
or not the request was timed.

A write that may have moved data stays dirty whatever the medium's
protection state. An earlier MODE SENSE reading of write protection is not
taken as proof about a later write, because a medium can change its
protection between a check and a write (maintainers: "Drop WP exception,
trust CSW"). A write-protected medium in a reader whose transfer counts
or residue are unreliable can therefore leave the unit dirty, and its
flush, which the medium refuses, fails until the drive is unplugged; that
is the safe direction and is recorded as issue 0005.

Stated assumption (maintainers: "Drop WP exception, trust CSW"): on a
Bulk-Only device not marked IgnoreResidue the core trusts a valid CSW's own
status and residue. A failed CSW whose residue equals the requested length,
after a data stage that moved no bytes, is taken as a command the device
refused before it accepted data. The core cannot check this against the
device's cache; a device whose CSW misreports it can still lose a write
silently.

A dirty unit becomes clean only by a SYNCHRONIZE CACHE that succeeds,
including after an uncertain write; until then every flush that the medium
refuses leaves it dirty.

The complete-sense rule (header through the additional length byte) is
for restoring Dirty after a failed write and for the UAS engine's
pre-execution decision. SYNCHRONIZE CACHE reads its sense with SyncSense,
which decodes a short descriptor reply as before; a reply with no key
fails the flush.

A write-class command with no OUT data stage never restores Dirty after it was sent
and failed, on Bulk-Only, CBI and UAS alike: with no data stage the
transport has nothing to show that the medium was not changed, and a
device's sense cannot establish it. No data stage is decided from the
command itself (FORMAT UNIT with FMTDATA clear, WRITE SAME(16) with NDOB, a
WRITE SAME with UNMAP or ANCHOR set, ERASE(10), SANITIZE other than its
OVERWRITE service action, which carries a parameter list, and WRITE LONG(10)
or (16) with WR_UNCOR set) and from the
buffer the caller gave (a direction other than OUT, or a length of zero);
either makes it a command with no data stage, whatever the caller passes. A
CDB shorter than the field a rule reads has a zero byte there, as the wire
copy is zero-padded. The write-class commands are the following, and the list is not a claim
about every command that can change a medium: WRITE(6, 10, 12, 16), WRITE
AND VERIFY(10, 12, 16), WRITE SAME(10, 16), UNMAP, FORMAT UNIT, REASSIGN
BLOCKS, WRITE LONG(10, 16), ERASE(10), SANITIZE, COMPARE AND WRITE, and an ATA
PASS-THROUGH(12, 16) whose protocol sends data to the device (PIO data-out,
DMA, UDMA data-out or NCQ data-out, with T_DIR to the device). Each marks
the unit dirty on admission. This core carries CDBs of at most 16 bytes, so
the 32-byte variable-length forms (WRITE SAME(32), WRITE(32)) are not passed
through.

The sent flag of a native command is set only once the lower edge has
accepted the command's own CBW or ADSC, as the synchronous transfer
helpers report it in a flag of their own, not from the status they return:
the same resource, parameter or busy status can come back from a refused
submission and from a transfer that was accepted and then completed. A
submission the lower edge refuses before anything reaches the bus leaves
the command unsent. A host whose control call cannot report acceptance
counts the command block as sent. An unsent native
timed command publishes the proof of a command that never started
(NEVER_STARTED, no DISPATCHED, and HANDBACK only when the recovery that
followed returned ownership of the pipes), so the I/O Supervisor side does
not treat it as one of unknown disposition while a failed recovery still
fences the unit.

A command the UAS engine answers locally without sending it (an ATA
PASS-THROUGH refused by the no-ATA-pass-through setting, a cached ATA
refusal) carries the proof of a command that never started and the engine-local
flag, and its CHECK CONDITION counts as never sent only with that flag. A
request removed from the UAS queue before it got a slot, with that proof and
no bytes, answers ABORTED or REQUEST FLUSHED and counts as never sent.

A refusal by the UAS engine before admission, such as a parameter error
for a payload above the command limit, answers INVALID REQUEST with the
proof of a command that never started, and counts as never sent. A UAS
command IU that the lower edge refuses synchronously at submission carries
the same proof once its slot has handed its transfers back.

A UAS command the drive answers with BUSY or TASK SET FULL before it asks
for the data carries the proof of a command that never started and counts
as never sent, whether the bridge answers it as BUSY or as an error with
SCSI status BUSY. This holds for a drive without streams, where the data
leg is posted only after WRITE READY, and for commands with no data. On a
drive that uses streams the data leg is posted with the command IU, a status
that cancels it makes the cancelled leg uncertain, and a write that carries
data therefore stays marked.

The mark belongs to the storage unit. On Windows 98 SE and ME `rdcuas.sys`
serves disks through the unit, and the rules above apply to it. On Windows
2000 and later the ordinary UAS physical device object sends the writes of
Windows' own disk drivers straight to the UAS engine, answers a flush
function itself and does not keep the mark.
