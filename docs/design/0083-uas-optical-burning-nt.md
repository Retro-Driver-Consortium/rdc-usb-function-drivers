# 0083 - UAS optical burning on Windows NT

**Status: Agreed** under the maintainers' blanket decision,
an independent review agreeing, for the sections and lines outside
the sibling-slot amendment.
**Sibling-slot amendment: Proposed, independent review pending.**
It covers section 4 and the linked changes in sections 1-3, 5-8
and 10. Question 1427 records the maintainers' sibling-slot decision.

The support decision is (maintainers: "Support it properly").
Tasks 4.12 and 4.12-R track
implementation and readings. FD 77914edf includes record 0079's
scoped timing and the PdExecute/PdDone mapper branches from
record 0082.
Source line numbers for this repository are at 56a5e745 unless
another revision is identified. xHCI98 references are to
044021d0178de83f8c6b0818bc3aa1ecc10cc2f5.

## 1. Scope and the current NT paths

Support CD/DVD writers on Windows 2000, XP, Vista and 7 when
rdcuas.sys binds the UAS function. Keep the normal Microsoft UASPStor
binding on Windows 8 through 10 (rdc-usb-windows 5abf627ad,
docs/using/install.md:78; FD docs/using/release-notes.md:48).
Publish the existing optical child and use the inbox class stack.
A separate recorder PDO, filter or recording API would duplicate the
system's class interface. No new hardware IDs or installation choices
are needed.

- The FDO publishes the probed LUNs on NT. INQUIRY PDT 05h produces
  the bare compatible ID GenCdRom in addition to the qualified IDs.
  Microsoft's CD-ROM INF matches GenCdRom and installs cdrom.sys.
  Class I/O uses execute SRBs. The PDO copies the SRB's TimeOutValue into
  the SRB plan and the bridge carries it to TimeoutS. Zero becomes
  30 s, and values above signed LONG_MAX saturate in the engine.
  (FD src/basic/uas/rdcuasfd.c:635-675, rdcuaspd.c:362-405,1103-1127,
  rdcuaswp.c:118-145, rdcuasfm.c:11-34, rdcuasxp.c:1134-1154.)
- IMAPI2 is available on Vista and 7. Microsoft documents a raw
  recorder method taking a caller CDB and a timeout in seconds.
  It does not publish the burn engine's internal CDB sequence or
  timeout table. The SPTI route uses the class-device handle and the
  class driver forwards IOCTL_SCSI_PASS_THROUGH or its DIRECT form
  to our PDO. Qualify the actual IMAPI2 ingress in the guest as well
  as an explicit raw/SPTI call. Use ImgBurn's Microsoft SPTI setting
  when comparing that family of callers. Windows 2000 has no inbox
  IMAPI burning. Use a third-party SPTI burner there. An ASPI layer
  is a third-party option if it reaches the supported class path,
  and is not a new RDC interface.
- XP Explorer stages files for the IMAPI v1 CD recording service.
  Microsoft describes the IDiscMaster/IDiscRecorder selection and
  the internal stash-to-burn-engine call, with RecordDisc returning
  after the CD-R/CD-RW burn. The XP drive stack has the imapi.sys
  CD-burning filter below cdrom.sys. This is a distinct path from an
  application opening the class device for raw SPTI. The Microsoft
  CD-ROM sample expressly ties its writer/OPC allowance to IMAPI v1.
  The public v1 interfaces specify staged data, recording, erase
  and progress, but do not specify the filter's lower IRP, each CDB,
  its IMMED bit or timeout. Record the actual XP SP3 lower traffic
  at the PDO and identify which interface each operation used. No
  design choice depends on v1 using a particular lower IRP.
- The program path validates layout, lengths, direction and buffers
  in UasPtPlan, including the direct buffer's mapping on the PDO.
  At present UasPtTimeout sets zero to 30 s and clamps all nonzero
  values at 120 s. This is where a buffered or direct CLOSE/BLANK
  loses the caller's longer wait. SMART has the same helper but its
  own path. ATA, SMART and non-optical SCSI keep their rules.
  (FD src/basic/uas/rdcuaswp.h:128-142, rdcuaswp.c:386-392,463-570,
  rdcuaspd.c:694-720,749-827,896-913,1075-1089.)
- The PDO answers StorageAdapterProperty with the selected
  MaxTransfer (64 KiB fallback), MaximumPhysicalPages of bytes /
  PAGE_SIZE + 1 and AlignmentMask zero (FD 77914edf,
  src/basic/uas/rdcuaspd.c:1100-1125). PdData maps native SRB data addresses from the IRP's
  MDL and Direct SPTI maps the caller's locked pages
  (rdcuaspd.c:322-359,784-827). Maximum command size and class
  transfer splitting still apply. No
  IOCTL_SCSI_GET_CAPABILITIES handler exists here. It falls to the
  unknown-control invalid-request answer. The Microsoft sample
  derives limits from StorageAdapterProperty. Keep both responses
  and test the older inbox class drivers and burner probes before
  adding a legacy IOCTL on evidence of need. (FD
  src/basic/uas/rdcuaspd.c:1024-1092; Microsoft sample
  init.c:897-972 and ioctl.c:821-827.)
- cdrecord probes the port with IOCTL_SCSI_GET_INQUIRY_DATA on
  \\.\SCSIn: and the drive letter with IOCTL_SCSI_GET_ADDRESS
  (cdrtools libscg/scsi-wnt.c:222-240,551-588). The PDO's reply
  identifies its ScsiPortN and LUN (FD src/basic/uas/rdcuaspd.c:
  1052-1071). Section 7 reads both discovery routes.
- Other cutoffs are transport or power paths. Active time starts
  at dispatch and ages in elapsed seconds on a one-second tick.
  Ordinary expiry enters recovery. Final-IU-with-data-owed can
  take a two-second grace at expiry. FastReset can bypass abort on
  a second timeout or reset a stuck final data cancel after five
  seconds. Transfer faults, the stream recovery barrier, explicit
  resets, disconnect and power are independent of that timeout.
  Sections 3-5 specify their treatment. (FD src/basic/uas/rdcuasxp.c:
  1134-1154,1234-1253,1499-1564,1882-1950,2051-2115,2339-2462,
  3187-3268; src/basic/uas/rdcuasfd.c:157-189,1094-1098,1133-1158.)

The Microsoft sample cited here is microsoft/Windows-driver-samples,
aaeca58c5e7b67740a603a3150db225670b42bb6, storage/class/cdrom/src.
Its cdrom.inf:42,128 identifies the binding. Its pnppower.c:243-249,
cdrom.c:667-673, init.c:367-371 and cdrom.h:666-674,1557-1572
show a zeroed SYNCHRONIZE CACHE(10) CDB (IMMED clear), a 10 s
default, a 260 s writer minimum, and a fourfold flush timeout
capped at 260 s unless a greater device base is already in use.
Its ioctl.c:3854-3859,3907-3921 shows forwarding the existing SPTI
request. At the same commit, storage/class/classpnp/src/autorun.c:
1863-1946 shows that the class stack can probe GESN for media
polling. That polling remains owned above the PDO. These are
source examples. The guest test records the inbox builds' actual
behavior.
[Sample source](https://github.com/microsoft/Windows-driver-samples/tree/aaeca58c5e7b67740a603a3150db225670b42bb6/storage/class/cdrom/src)

Microsoft Learn references are IMAPIv1 Support, About the Image
Mastering API (architecture and MSBurnEngineObj), RecordDisc
(Remarks), the IMAPI portal (XP native v1), IDiscRecorder2Ex
SendCommandNoData (Parameters), and the SPTI DIRECT DDI (Remarks
and request routing). The XP filter placement is shown in
Walter Oney, Programming the Microsoft Windows Driver Model,
second edition (Microsoft Press), the DVD-ROM driver-stack figure.
ImgBurn documents Microsoft SPTI in The ImgBurn Settings, I/O.
[IMAPIv1 architecture](https://learn.microsoft.com/en-us/windows/win32/imapi/about-the-image-mastering-api)
[RecordDisc](https://learn.microsoft.com/en-us/windows/win32/api/imapi/nf-imapi-idiscmaster-recorddisc)
[IMAPI portal](https://learn.microsoft.com/en-ie/windows/win32/imapi/portal)
[IMAPI2 recorder](https://learn.microsoft.com/en-us/windows/win32/api/imapi2/nf-imapi2-idiscrecorder2ex-sendcommandnodata)
[SPTI](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntddscsi/ni-ntddscsi-ioctl_scsi_pass_through_direct)
[Legacy capabilities and PnP descriptor](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntddscsi/ni-ntddscsi-ioctl_scsi_get_capabilities)
[ImgBurn settings](https://forum.imgburn.com/topic/6232-the-imgburn-settings/?comment=65055&do=findComment)

xHCI98: handled by its PDO IDs, descriptors, SRB and program paths
(src/uas/uas_pdo.c:10-15,725-746,830-842,1031-1073,1199-1206).
Same gap for long SPTI, legacy capabilities and unbounded nonzero
SRB timeout apart from saturation (src/uas/uas_pdo.c:814-848,
src/uas/uas_iu.c:1022-1028,1205, src/uas/uas_xport.c:862-868).
Section 7 reads both Windows interfaces and the effective size.

## 2. MMC timeout ceilings

Apply the table to NT non-TIMED execute SRBs and both legacy SCSI
pass-through forms on a successfully probed PDT 05h LUN. Set the
effective seconds to min(caller seconds, ceiling) for nonzero input.
Clamp any value above its ceiling, including a native SRB's
registry-derived TimeOutValue, without rejecting the request or
changing the caller's header, CDB or parameter data. Zero stays
30 s on both paths.
Start the interval on transport dispatch as today. This is a
per-attempt device command timeout. It excludes queue wait and
recovery and cannot extend an independent caller deadline.

| Operation | Ceiling (s) | Operation and escalation class |
|---|---:|---|
| SYNCHRONIZE CACHE(10), 35h, IMMED clear | 360 | Flush, long |
| CLOSE TRACK/SESSION, 5Bh, IMMED clear, all close functions | 600 | Close, long |
| BLANK, A1h, IMMED clear, all blanking types | 10800 | Blank, long |
| FORMAT UNIT, 04h, IMMED clear or indeterminate, full/background 26h or other type | 14400 | Format, long |
| SEND OPC INFORMATION, 54h with DoOpc set | 360 | Calibration, long |
| RESERVE TRACK 53h, SEND CUE SHEET 5Dh, SEND OPC INFORMATION with DoOpc clear | 360 | Setup, ordinary |
| WRITE(10)/(12), 2Ah/AAh | 360 | Write, ordinary |
| READ(10)/(12), 28h/A8h, and READ TOC 43h | 360 | Read, ordinary |
| Recognized long command with IMMED set | 360 | Immediate acknowledgement, ordinary command timer |
| Other CDBs, including unknown or short CDBs | 360 | Ordinary |

The 360 s ordinary allowance preserves cdrom.sys's 260 s writer
value for setup, reads and writes as well as its OPC/flush budget.
It also preserves cdrecord's 240 s READ TOC and disc, track and
disc-structure requests. The 600 and 10800 s ceilings preserve
the 480 s close and 9600 s blank source values with margin. The
10800 s ceiling covers partial BLANK as well because cdrecord
requests 9600 s for all types and a partial operation can still
take substantial time on slow media. The type is decoded for
evidence. FORMAT UNIT needs a separate ceiling for a full-media
operation. Use four hours for the qualified CD/DVD profiles
because a synchronous full format can take hours and the reference
DVD formatter uses IMMED and polls. The ceiling is release policy,
with no claim of a maximum MMC device duration. Use the same
conservative format ceiling for short/unrecognized format lists if
the FORMAT UNIT CDB itself has a valid length. The device decides
whether it accepts the list. Synchronous ERASE(10) and REPAIR
TRACK keep the ordinary NT ceiling in this release. Their own-IOS
admission remains per 0079.

cdrtools (Distrotech/cdrtools, 8adb0d06e070464f13d017b1de7187bf23dacd87),
cdrecord/scsi_cdr.c:757-774,931,996,1025,1126,1157,1228-1253,
1360-1383 supplies the 120 s flush, 240 s read and disc-structure,
480 s close and 9600 s blank examples. cdrecord/drv_mmc.c:
2064-2072,2208-2215,2324 selects IMMED from the caller's option.
libscg/scsi-wnt.c:689-708,1375 takes the timeout into the direct
SPTI request. dvd+rw-tools Debian source 7.1-10, dvd+rw-format.cpp,
the format-unit submission and wait_for_unit functions, shows
the format header and caller-owned polling.
[cdrtools MMC commands](https://github.com/Distrotech/cdrtools/blob/8adb0d06e070464f13d017b1de7187bf23dacd87/cdrecord/scsi_cdr.c)
[cdrtools Windows transport](https://github.com/Distrotech/cdrtools/blob/8adb0d06e070464f13d017b1de7187bf23dacd87/libscg/scsi-wnt.c)
[dvd+rw-tools source](https://sources.debian.org/src/dvd%2Brw-tools/7.1-10/dvd%2Brw-format.cpp)

Use src/basic/cdrom/rdcuomc.c with declarations in rdcuomc.h.
Both names fit 8.3, are absent from the checked RDC and xHCI98
trees, and fit the rdc-usb-windows name check (5abf627ad,
docs/names-to-avoid.md:112-114,191-203). One pure classification
function takes PDT, immutable CDB bytes and length, caller seconds,
and optional validated FORMAT data-out header/descriptor bytes
with length. It returns effective seconds, operation and escalation
classes, and the decoded type/IMMED state when applicable. Return
an unchanged-policy result for other PDTs so the caller retains
its existing SRB or pass-through default and clamp. Opcode A1h
is overloaded. In the validated NT optical SCSI/SRB context it
means MMC BLANK with a 12-byte CDB and no data. Keep the SAT
interpretation and refusal replay on the existing non-optical
and ATA/SMART ingress. Do not use the SAT field validation,
ATA-disable setting, ATA direction inference or INVALID OPCODE
replay for a recognized optical BLANK. Check before calling the
SAT-specific portions of UasPtPlan and on the engine admission
and CHECK CONDITION paths. Genuine device rejection of BLANK
must be returned for that request without poisoning another
BLANK. Return the operation identity from the pure classifier
so those call sites do not keep an independent opcode table.
(FD src/basic/uas/rdcuaswp.c:506-538, src/basic/uas/rdcuasiu.c:
470-478, rdcuasdc.c:225-265, rdcuasxp.c:1306-1317,3781-3798,
3834-3849.) xHCI98 has the same opcode collision in its SAT
checks (src/uas/uas_iu.c:467-477,1166-1175,1654-1695).
Only a validated CDB layout grants an opcode-specific ceiling.
Decode the IMMED bit from CDB byte 1 bit 1 for SYNCHRONIZE CACHE(10),
bit 0 for CLOSE and bit 4 for BLANK. For FORMAT UNIT use byte 1
bit 1 of the validated format list header and the upper six bits
of byte 4 of the usual eight-byte format descriptor for type.
Do not guess offsets for another descriptor layout. Decode BLANK
type from CDB byte 1 bits 2:0. SEND OPC INFORMATION uses DoOpc,
not an IMMED field. These fields follow T10 MMC-4 1545-D rev 5a
sections 6.2.2, 6.3.2, 6.5.2-6.5.3, 6.35, 6.38, 6.41,
6.47.2.2 and 6.50-6.51. MMC-5/6 are catalogued by T10.
[MMC-4 draft](https://www.13thmonkey.org/documentation/SCSI/mmc4r05a.pdf)
[T10 MMC drafts](https://t10.t10.org/drafts.htm)

For classification only, copy the validated FORMAT UNIT parameter
list header and available descriptor bytes that the classifier reads
into a small fixed-size local structure. Use the existing validated
mapping, with no pool allocation. Pass the original buffer to the
engine. The copy covers only classification bytes. WRITE payloads
use the original mapping. The classifier takes accessible input
bytes in any context and performs no allocation, I/O or clock read.
A DIRECT SPTI caller can change the live FORMAT parameter bytes
between the snapshot and the send. This is accepted because a
mismatch can only move the request between bounded timeout
ceilings, with a maximum of 14400 s.
One classification table and one set of table tests keep the
operation and timeout rules together.

Use an explicit NT optical request flag or equivalent private
metadata. PROGRAM alone is insufficient. Apply the native override
in the PDT 05h branch of PdExecute after RdcuUasFmRequest has set
TimeoutS and after mapping any FORMAT data (rdcuaspd.c:362-405,
rdcuasfm.c:11-34). The field map needs no edit. On SPTI use the
validated plan's raw caller seconds before the legacy clamp, retaining
the legacy result for other callers. A uniform 120 s clamp discards
valid caller budgets. Unbounded SRBs or a universal multi-hour limit
obscure ordinary failures. Forcing IMMED changes the status and
ownership protocol. Section 4.3 proposes a private synchronous
emulation for qualified single-command cases. Section 7 checks all three ingress paths and
ceiling boundaries.

xHCI98: same gap. Its shared pass-through planner clamps before
dispatch and the slot uses the SRB seconds without MMC
classification (src/uas/uas_iu.h:380-382, src/uas/uas_iu.c:1022-1028,
1205, src/uas/uas_xport.c:862-868).

## 3. Long optical operations and recovery

A healthy non-IMMED operation waiting for final status uses its
selected elapsed-time ceiling. The PDT 05h recovery gate lives
inside uasRecoveryNext/uasRecover, in the branch for non-TIMED NT
work, before the existing calls. Keep the TIMED scope, phase cutoffs
and proof rules of record 0079, sections 9.4-9.6. The following
sites and the reset and retirement references below are at FD
77914edf (src/basic/uas/rdcuasif.h:150,189 and
src/basic/uas/rdcuasxp.c).

| Reset entry | Scope of optical gate |
|---|---|
| uasRecoveryNext and uasRecover, rdcuasxp.c:2996-3060,3070-3188 | Gated in uasRecover before the calls for timeout, automatic cancel, FastReset, final data faults, failed slots and quarantine. The worker's round limit cannot authorize a reset. Apply the same gate before the entry call to uasCycleOwed (rdcuasxp.c:3084-3092). |
| uasAbortTask and uasResetLun, rdcuasxp.c:2549-2664 | Gated in uasRecover. Call each as a single TMF step and decide escalation between calls. |
| uasResetDevice and its uasCycleOwed calls, rdcuasxp.c:2159-2181,2346-2469 | Gated in uasRecover before any automatic shared reset it requests. An authorized shared reset includes its existing recovery cycle if it fails. |
| uasRecoveryRequest, rdcuasxp.c:2710-2737,3150-3156 | Gate automatic NT optical cancel in uasRecover before the call, using the single-step abort for it and for sibling cancels whose escalation would affect a protected writer. An explicit reset SRB is out of scope because the reset is the caller's choice. |
| uasStreamRecover, rdcuasxp.c:2905-2988,3157-3159,3359-3385 | Out of scope, in both the worker and the inline attach path. Recovery after a transport/stream error is device-wide by nature and may reset the device. |
| uasCloseLun, rdcuasxp.c:2783-2836,4782-4809 | Out of scope. Child close is the unit going away and its existing ladder can reset the device. |
| uasResetRestore and uasResume, rdcuasxp.c:4286-4346,5645-5702 | Out of scope. Restore and resume react to a reset or settle an already dead nexus. A peer or lower-layer reset may already have occurred. |

The release limits include the stream recovery, child close,
explicit reset and peer/lower reset paths above. Removal still
waits for the lower layer to return a kept transfer (section 5).
The gate retains the TMF and reset primitives. Section 4.4 changes
how the engine allocates a management tag and determines availability.

For the single-TMF calls in the non-TIMED branch, use the existing
uasBoundLeft check as an escalation stop. With the recovery turn
held and ScopedRecovery clear, temporarily install an exhausted
Bound for uasAbortTask or uasResetLun and restore the previous
Bound on return. The non-scoped uasTmf still uses its normal 3 s
wait, and a successful uasAbortTask retains FastReset arming.
Failures return to uasRecover before the next rung. Start each
step only while the outer rundown permits it. Revalidate the slot
generation and final state before sending an abort. Keep TIMED
scope and its own bounds on the existing path. (rdcuasxp.c:
2025-2063,2533-2664,3084-3149.)

Maintain a per-LUN count of dispatched long MMC requests keyed by
slot generation, from before the first IU is issued through
confirmed end and transport handback. Same-LUN recovery also
checks for a different protected command. Cancel, completion,
abort, expiry, reset, LUN close, teardown and interruption by
mandatory SET_POWER retire only matching generations.
Record expiry/defer/unresponsive/reset and the LUN and tag, using
existing diagnostics where possible. The pure recovery helper
decides the next action from trigger, escalation class, active
protected victims, final-status/handback evidence, TMF outcome
and transport responsiveness. Put this pure UAS decision in
src/basic/uas/rdcuasrp.c with declarations in rdcuasrp.h. It may
run in any context with accessible inputs and uses no OS headers,
transport calls or clocks. Both names fit 8.3 and are absent
from the checked FD, rdc-usb-windows and xHCI98 trees.
The rdc-usb-windows collision check covers their rdcu prefix
(5abf627ad, docs/names-to-avoid.md:114,144,203).
The engine collects observations under its lock and revalidates
identities before each send.

1. When an outstanding task expires or is cancelled, send ABORT
   TASK first if a TMF tag is available. Use the existing up-to-3 s
   TMF wait. On success, end the victim with timeout or abort and
   drain its transfers.
   On final IU already received, use the existing data cancel
   and two-second final grace, then apply the same protection
   decision to the transport fault. A final IU means there is
   no live SCSI task for an abort. FastReset's direct escalation,
   five-second stuck-cancel shortcut and the worker's round limit
   cannot authorize a protected reset. Genuine early transport
   failure may still be recovered under the same gate.
2. When abort fails and the victim is the only protected command,
   allow one LUN reset and, if that fails, one shared reset and
   existing restore/qualification. No ambiguous write, blank,
   format, flush or close is replayed by RDC. A completed abort
   can still leave the medium damaged, so report the actual
   terminal status. When another protected operation would be
   disturbed, ordinary sibling expiry/cancel goes ABORT-only
   while protection stands. For automatic recovery, a shared reset,
   or a LUN reset with another protected command
   on that LUN, requires the unresponsive exception or release
   of protection.
3. Unresponsive means an actually issued TMF's command transfer
   completed successfully but its Response IU failed to arrive
   in 3 s with no intervening valid response/final status on the
   nexus, or a confirmed failure of the shared status/command
   path prevents all command and TMF progress. Read the send and
   receive observations from existing slot/transfer callbacks
   and capture the recovery attempt's generation outside the
   TMF body. A negative Response IU, a quarantined tag alone,
   an unavailable tag, a missing READY, or busy/progress sense
   alone proves no shared failure. Recheck just before reset.
   Only the non-TIMED NT escalation branch of uasRecover can set
   the deferred-reset flag. On deferral, fence the affected LUN or
   failed shared pipes. Under the engine lock, keep one flag and its
   reason per instance, tied to the protected slot generations and
   IMMED marker generations that prevented that reset. While the
   deferral stands, uasRecoveryNext skips RESET for failed slots
   and quarantine and proceeds to RHead, StreamOwed and TIMEOUT.
   uasRecover also leaves the deferred escalation pending at the
   entry cycle check. Queued aborts and cancels and the protected
   command's own expiry remain serviceable. With no runnable work,
   use the existing NONE path to clear Recovering and RecoveryQueued
   under the lock. With the flag clear, uasRecoveryNext uses its
   existing selection order.

   Re-arm for reconsideration whenever any recorded protected
   generation retires by any path in the retirement list above.
   This includes retirement caused by stream recovery, an explicit
   reset SRB, a peer or lower reset, resume/restore, LUN close,
   teardown and mandatory SET_POWER interruption. Re-arm whenever
   a recorded IMMED marker clears for any reason, including a
   readiness poll or its bound. Also re-arm on the unresponsive
   condition or whenever a new Failed slot or quarantine involves
   a protected command. Consider that fault with the protected
   command as the victim, including a fault on its own slot or
   tag while a sibling reset is deferred.

   Record these events under the same lock as the NONE decision
   and queue a pass if needed. Drop the obligation without a
   reset if no Failed slot, quarantine or owed cycle remains.
   At a protected command's own expiry or cancel, service its
   ABORT TASK first if the command is still live. If no TMF tag
   is free, count the unsent ABORT TASK as a failed abort under
   rule 2. When that command is the only protected command and
   the only victim, allow exactly one device reset because a
   LUN reset also needs a TMF tag. The FD cancel wait ends at
   its rundown cutoff and the handback rules of section 5 still
   apply. Recheck the gate before sending a reset and record the
   current blockers if protection still applies. These escalation
   rules require an actual command victim. A private IMMED
   operation with no live task retires under section 4.3.

   Clear the flag, reason and recorded generations under the lock
   whenever any reset runs, in scope or out. For own and peer
   device resets, use uasResetEnd (rdcuasxp.c:4348-4385). For
   recovery-issued LUN resets and stream recovery, use uasRecover
   after uasRecoveryRequest, uasStreamRecover or its own gated calls
   return (rdcuasxp.c:3143-3167). For every other ending, the
   retirement in uasFinish re-arms the deferral (above).
   That retirement point (rdcuasxp.c:1148-1168) covers the
   uasCloseLun ladder, inline stream recovery and resume
   (rdcuasxp.c:4782-4809,3359-3385,5645-5702). Reconsider any remaining
   recovery work on its current evidence. On teardown of a gone
   nexus, retire the obligation without a new TMF or reset.

The change is confined to the non-TIMED NT escalation branch in
uasRecoveryNext and uasRecover plus those existing hook points.
Section 4.4 adds role-aware allocation and availability checks at
the TMF entry and its recovery call sites. The TMF wire protocol,
completion and escalation primitives retain their existing behavior.

IMMED returning GOOD acknowledges the command, with normal
completion to the caller at that point. Set a bounded per-LUN
background-operation marker on that GOOD for the recognized
long IMMED forms, using the corresponding synchronous ceiling
from acknowledgement as its maximum lifetime. While the marker
stands, read caller responses as evidence only. 02/04/07 and
02/04/08 keep protection and never extend the bound. For format,
also recognize 02/04/04. A successful readiness poll or an
unambiguous completion indication for that operation clears the
marker, as does reset, removal or its bound. GESN with no event,
successful REQUEST SENSE with busy sense, and disc information
that does not establish finalization are insufficient. Correlate
polls to the LUN and generation. Unsupported or ambiguous status
leaves the finite marker in place. Caller-issued IMMED uses only caller polling. The separate
synchronous emulation proposal in section 4.3 owns its private polls.

TUR, READ DISC INFORMATION, GESN and REQUEST SENSE keep the
device's status, data, autosense and progress bytes, including
UNIT ATTENTION. No imposed retry, recovery or medium-change
notification follows an answered busy poll. Ordinary failed
transport still follows transport recovery. Today uasStatusIu
records status and copies sense and uasFinish assembles SRB
status, with the PDO writing sense/result back to the caller.
Sense-based retry/probes in attach/reset/resume and medium-change
tracking for snapshots are separate from command replies.
(FD src/basic/uas/rdcuasxp.c:997-1043,1297-1328,2975-3075,
4407-4425,4823-4846; rdcuaspd.c:241-271,648-691; rdcuaswp.c:
581-660.) See MMC-4 sections 4.1.6.2, 6.5.4.2, 6.34 and 6.48
and the T10
ASC/ASCQ table entries 04h/04h, 04h/07h and 04h/08h.
[T10 ASC/ASCQ assignments](https://www.t10.org/lists/asc-num.htm)

Keeping the unconditional reset ladder would interrupt a healthy
sibling. Permanently disabling reset would strand an unresponsive
device. Section 7 checks expiry, final-IU race, defer and release,
lost management response and exact poll replies. xHCI98: handled
by the generic ladder, final-IU grace/FastReset and ordinary sense
forwarding (src/uas/uas_xport.c:737-776,1469-1514,1955-2024,
2459-2577). Same gap for optical-specific veto and preservation
across independent sibling recovery.

## 4. Sibling LUNs and transport limits

Reserve a command slot so sibling LUNs can continue I/O during a
long synchronous MMC operation in release 0.1.2.0 (maintainers,
question 1427). The previous High Speed queue limit is superseded.
FD 77914edf, src/basic/uas/rdcuasxp.c:1339-1468,4125-4153 shows the old gate:
two tags including management and one active command across all LUNs.
At that depth a BLANK with a 10800 s ceiling or a FORMAT with a
14400 s ceiling can hold every sibling behind it.

### 4.1. High Speed without streams

Use three tag roles during protection: ordinary command, sibling
command and TMF. Keep depth one and the two-tag round-robin on
tags 1 and 2 outside protection. Admit a synchronous protected
command with a reserve only when both legacy tags and tag 3 are
free, drained and unquarantined. Once the protected request is
next for ordinary admission, pause competing starts until those
roles are available under the existing holds and recovery rules.
Apply the one-command policy in section 4.3 where the path is known
to be restricted. At an eligible dispatch, extend the usable tag
table to tag 3 in the already initialized slot storage, preserving
the map and legacy cursor. Pin the other legacy tag for TMF and
make tag 3 sibling-only. Shrink the table back to two once protection
retires and tag 3, its transfers and any quarantine have cleared.

Enable the reserve on an NT instance with a distinct published
sibling LUN and a dispatched synchronous long MMC request from
section 2. Set protection before issuing its first IU. A queued
writer or a caller-issued IMMED marker alone enables no extra
command. Lend the reserve to the oldest eligible request on a
different LUN, including a non-recovery internal command. Pass a
blocked predecessor on another LUN while retaining acceptance
order within each LUN and respecting holds, ordering fences and
the recovery barrier. Internal commands get no bypass of those
checks when using the reserve. Exclude RecoveryCommands and all
work on the protected LUN, including its probes. Serialize a
second long optical operation from another LUN. On retirement,
cancel or reset, stop new loans and settle an existing loan and
its transfer ownership before returning to ordinary scheduling.

Use the internal wait's existing cutoff if it is earlier than a
reserve retry deadline. On abandonment, remove an unsent internal
request under the queue lock. If dispatch won, retain its private
storage through handback. FD 77914edf,
src/basic/uas/rdcuasxp.c:1396-1403,3328-3336,3405-3455,4970-4989
shows the existing admission, internal ownership and command wait.
RdcuUasFlush removes queued external requests and RdcuUasOpenLun
opens admission and clears ATA refusals. Neither sends an internal
command or a probe (rdcuasxp.c:4641-4698). The reserve applies to
actual internal commands, including an eligible sibling cache
synchronization (rdcuasxp.c:5531-5553), subject to the existing
power-phase holds.

Keep one shared status read posted while any command or TMF still
expects an IU. Parse and route each IU to its live tag and slot role.
Validate direction and phase on READY and accept final Sense or
Response only for the matching role, with a command Response
handled as protocol refusal evidence. An unexpected tag, duplicate
READY or late IU cannot move ownership to another slot or post
data twice. The wire has no generation number. Check stored slot
generations on local callbacks and use the existing quarantine and
drain rules before reusing an unanswered tag. A final IU retains
that command's own data and handback semantics. A tag loan must not
advance the legacy round-robin cursor for tags 1 and 2.

Data-in and data-out have separate owners. In streamless mode record
each valid READ READY or WRITE READY against its tag/generation and
post only that tag's data. If a second READY of the same direction
arrives while the pipe is owned, retain it in arrival order until
safe handback releases that direction. The opposite direction can
proceed independently. Drop a pending READY on terminal failure,
abort or reset of its generation. A GOOD with data still owed uses
the existing final-data gate, including the grace where applicable.
A cancelled but retained transfer keeps its direction fenced. Keep
reading status while a data direction is occupied. A command IU uses
one of the two existing command-pipe transfer entries and management
can take the other. Launch the reserved command IU after the preceding
command IU's transfer has returned, without waiting for that command's
data or status. Kick the pump on command-IU handback so that this
dependency cannot defer the sibling until the long operation ends.
(FD 77914edf, src/basic/uas/rdcuasxp.c:529-576,604-667,1516-1612,
1681-1703,3947-3978,4125-4153, src/basic/uas/rdcuasiu.c:24-71
and src/adapt/rdcuclau.c:367-370.) The shared-status pass can
finish at most two command slots. A TMF finishes on its own path
(see rdcuasxp.c:541-576,769-782,2113-2132). Keep streamed
multi-slot processing in its existing per-slot batches
(rdcuasxp.c:1694-1703,1909-1925). The reserve stays within the
existing finish capacity of UAS_ACT (rdcuasxp.c:414-420,569-574).

The UAS base standard (ISO/IEC 14776-251, sections 6.3.4-6.3.8
and figure 13) specifies READY for data and gives a multiple-command
sequence. USB-IF UASP 1.0 sections 5.3.2-5.3.5 give the High Speed
shared-pipe sequences. This permits tagged concurrency without
streams. Linux sets its non-stream tag pool depth to 32 and exposes
30 command entries after its two-entry deduction, with per-tag READY
dispatch. See torvalds/linux 19cc08c1a6a650f8e54c0461ff198be6448f425d,
drivers/usb/storage/uas.c:324-365,669-683,903-910,964-991,1051-1054.
RDC needs just one additional eligible command across LUNs.
[UAS base standard](https://cdn.standards.iteh.ai/samples/19138/ab1de887ea5b43629d4770a7fb611d51/ISO-IEC-14776-251-2014.pdf)
[USB-IF UASP 1.0](https://www.usb.org/document-library/usb-attached-scsi-protocol-uasp-v10-and-adopters-agreement)
[Linux source](https://github.com/torvalds/linux/blob/19cc08c1a6a650f8e54c0461ff198be6448f425d/drivers/usb/storage/uas.c)

### 4.2. SuperSpeed with streams

The baseline remains Granted minus one. With three or more granted
tags, make two distinct free, usable tags available for sibling and
TMF before admitting the protected command. If necessary, stop
ordinary admission as existing tasks drain to make room. Pin those
roles until outstanding ownership is settled. During protection cap
ordinary occupancy at Granted minus two, including the protected
command, and give the reserved tag first to the oldest eligible
sibling. This prevents saturation by the protected LUN and prevents
its queued work from continually taking the newly freed slot.
The normal stream-to-tag mapping and per-stream data/status posting
apply. Outside protection keep the legacy depth and tag order.

An exact grant of two leaves one command and one TMF. Request the
largest valid grant as today and use the extra command slot if at
least three are available. With two, use the one-command policy
below. Keep the streams open and retain the TMF reservation. Stream
zero or an ungranted tag cannot supply a third slot. The current
SuperSpeed path requires streams and a grant below two still fails
attach (FD 77914edf, src/basic/uas/rdcuasxp.c:3890-3934,4106-4123).

### 4.3. Targets that accept only one command (question 1429)

Use private IMMED with interleaved polling by default on a known
one-command path when the operation qualifies. A two-stream grant
establishes the restriction before submission. On an unknown
interface try the reserve during actual protected work. Use no
destructive probe or inference of queue capacity from INQUIRY.

In 0.1.2.0 the shipping qualification table is empty. Every device
that can accept only one command at a time follows question 1430(a)
during a long synchronous optical command. The command continues and
I/O to other logical units queues without an added timeout until a
usable slot returns or a cancel, removal, power change or the caller's
own cutoff ends the wait. The driver uses private IMMED polling for a
device and command only after a recorded reading supports a matching
entry and that entry is added to the table.

An independent cutoff is a cancel, removal, power change or the
caller's own timeout cutoff, separate from the driver's command
and queue timers (section 5). The remaining budget is the time
left on the original command's dispatch-based timeout. A usable
slot is a free command slot eligible for that sibling under the
LUN ordering, hold, fence and recovery rules in section 4.1,
with a tag available for safe reuse.

A sibling that returns a tag-matched Sense IU with BUSY (08h) or
TASK SET FULL (28h) can retry only with positive proof of rejection
before execution and clean handback. Require a direct refusal of
that attempt and no READY, data or other execution evidence. Preserve its position in LUN
order, immutable bytes, buffer ownership and original acceptance
time. Keep it eligible for the reserve and retry after 100 ms,
doubling to a maximum of 1 s. Allow other LUNs a turn during the
backoff. Stop retrying on success, an unrepeatable result, a
verified restriction or 10 s from original acceptance, whichever
comes first. Apply any earlier independent caller cutoff. This
10 s budget applies to proven transient refusal while the reserve
remains available. It never sends a sibling to the occupied normal
slot. The pump checks the cutoff before dispatch, even at equality.
Deferred expiry ends a proven unsent request with RDCUUAS_SRB_TIMEOUT
and its existing NT mapping, without a TMF or reset. Start active
time only at actual dispatch.

An isolated or repeated BUSY or TASK SET FULL alone does not
establish a shared target limit. Require independent per-identity
evidence of repeatable rejection with the writer live, clean
serialized success on the same sibling LUN and a control that
distinguishes this from a busy sibling. A restriction verified
that way stops loans during this operation and informs later
dispatches on the attachment. Clear the verified restriction and
any disabled IMMED conversion on reset, detach, a change of
interface, transport or LUN identity, or a media change. On reset
also clear observations and pending retries. Establish a new
restriction with fresh evidence before applying it again.
Store no learned registry state. Use no device-specific Response IU
as a capacity signal. UAS Response codes are listed at FD 77914edf,
src/basic/uas/rdcuasiu.h:63-69. A command Response becomes
ResponseOnly (src/basic/uas/rdcuasxp.c:1581-1590). Check tag
freshness, IU format and direction for OVERLAPPED TAG or INVALID IU.

Silence proves neither capacity nor rejection. Apply the normal
active timeout and scoped abort rules to a dispatched sibling.
After two reserve attempts within the same protected generation
expire with no READY or status, each with a successful answered
ABORT TASK and clean handback, suspend loans for that generation.
Trace the count and suspension, keep no persistent restriction
and clear it on retirement. An unanswered abort and quarantine
go through section 3, with no new loan from the quarantined tag.
Apply the queue rules below when the reserve cannot be lent. After
safe handback retry only with positive no-start proof or the
existing eligible read replay proof. Return the actual terminal
error for an ambiguous write or flush. A running synchronous
operation stays on its original tag through retirement.

The pure compiled-in qualification table in src/basic/cdrom/rdcuomc.c
matches the optical LUN's standard INQUIRY vendor, product and
revision bytes, current MMC profile, opcode and operation form.
The entry covers the relevant CDB fields and FORMAT descriptor
and type. Use refreshed profile evidence from GET CONFIGURATION
after media change, reset or identity change. A missing field,
unknown profile or unmatched form leaves the original CDB and
parameters intact. An entry names the required probes and
terminal predicates, and cites its reading in
docs/testing/uas-front-end.md at a named commit and lines. The
reading must show acknowledgement followed by slot handback,
sibling service before completion, equivalent synchronous
terminal state and correlated terminal errors. The first
candidate is the section 7 scsi-mmcw identity and profile/forms,
with exact bytes taken from that reading. Add its rows only
after the evidence is recorded. Use provisional exact-match
rows in the host fake and qualification guest build to obtain
the evidence. Shipping qualification comes from the recorded
reading and compiled entry.

On a match, set IMMED in a private copy of BLANK, CLOSE
TRACK/SESSION or SYNCHRONIZE CACHE(10) where legal. For a
validated, qualified FORMAT UNIT use a private copy of the
complete bounded parameter list. Qualify against the copied
bytes and set only its header IMMED bit. Keep the original bit
available for a proven pre-execution fallback, since a DIRECT
SPTI caller can still modify the mapped bytes.
Qualify a foreground FORMAT form against foreground completion.
A background FORMAT form needs its own evidence for the
original completion boundary. Use no conversion for SEND OPC,
indeterminate FORMAT or an illegal IMMED field. Retain the
caller's bytes and synchronous completion contract. Keep the
per-LUN protection generation from dispatch through safe
acknowledgement handback, polling and terminal handback. GOOD
acknowledges the converted command. Release its transport slot
at safe handback, and carry protection in private state
independent of the retired tag. Hold external work on the
optical LUN in order to preserve sense and media state. Bound
acknowledgement and polling by the original dispatch-based
operation deadline and any earlier independent cutoff. Keep the
cancel, removal and power rundown clocks.

On expiry or cancel after acknowledgement, only abort a live
private poll, on its own tag and generation. If no task is live,
retire the caller through the marker path in section 5 with
neither TMF nor reset. A live poll is ABORT-only for this trigger,
with normal safe handback and independent transport-fault
handling. The sole-victim reset rule cannot treat the retired
optical tag or the marker as a live task.

At one-second intervals offer one due private TUR or REQUEST
SENSE on the optical LUN, with one second of active time or
the remaining budget if shorter. A private poll still active at
its 1 s limit is ABORT-only. Send ABORT TASK for that poll's tag
and generation and allow no reset of the writer for this expiry.
After safe handback, poll again within the remaining budget and
any earlier independent cutoff. Give a queued sibling a dispatch
turn between polls, including between steps of a multi-command
probe. Give a due poll a turn after a sibling finishes so
continuous disk traffic cannot starve completion.
Only issue a new poll when the previous attempt has returned. Preserve per-LUN order.
Use the entry's ordered terminal probes. For BLANK require TUR
GOOD and READ DISC INFORMATION with the expected blank state for
that type. For CLOSE check READ TRACK INFORMATION or READ DISC
INFORMATION for the requested track/session close function.
For foreground FORMAT follow progress sense with TUR and READ
FORMAT CAPACITIES for the requested format. Use GET EVENT STATUS
NOTIFICATION where the entry identifies a conclusive operation
event. For SYNCHRONIZE CACHE require a qualified flush-specific
completion indication that proves persistence for the original
range. TUR GOOD and absence of deferred sense alone are
insufficient for flush. A form without a proved predicate has
no entry. Use the real progress
or terminal evidence. Capture deferred fixed or descriptor sense
(71h or 73h) from autosense or REQUEST SENSE, correlate it to the
sole owned operation and return it to the original caller as
CHECK CONDITION with the existing SRB/SPTI sense mapping. Do not
turn readiness, missing sense, a cleared error or a timeout into
a synthetic GOOD. A profile whose probes cannot distinguish prior
deferred errors, unrelated unit attention or the original
completion boundary is ineligible. If such ambiguity arises
during a qualified run, end with the observed failure or at the
cutoff and retain the protection marker if the operation may
still be running. Never replay after an acknowledgement, a
lost response or evidence of execution. A clean pre-execution
rejection is the positively proven IMMED rejection in section 5:
an explicit rejection of the IMMED field with proof that execution
never began. For FORMAT it can follow parameter data-out. Drain
the attempt and disable conversion for that profile and operation
until a clearing event above. By the maintainers' decision on
question 1430, submit the original unchanged command only within
the remaining budget. Before resubmitting FORMAT, revalidate the
original mapped parameter bytes against the validated original
list, including its layout and original IMMED bit. A changed or
invalid list does not qualify for the fallback.

MMC-4 1545-D rev 5a sections 6.2.2.2 and 6.3.2.2 distinguish
start from completion for BLANK and CLOSE. Sections 6.5.3.2 and
6.5.4.2 specify FORMAT acknowledgement and progress, and section
6.5.4.3 distinguishes foreground completion from continuing
background formatting. SYNCHRONIZE CACHE acknowledgement
means CDB validation (6.47.2.2), so general TUR readiness cannot
prove persistence. Section 4.1.6.2 defines busy responses and the commands a busy
LUN accepts. Sections 4.1.6.4, 6.34 and 6.48 cover deferred
errors and polling. Section 6.36 is SCAN in this revision, and
section 4.3 describes DDCD. Neither supplies the flush or deferred
error rules. MMC requires deferred error reporting for supported
early-GOOD operations, but does not give a generic per-command
completion or attribution token. Internal emulation can retain
synchronous caller ownership and completion on qualified paths.
The standard alone supplies insufficient proof for blanket
conversion. Qualification is specific to the original operation
and its completion boundary.
[MMC-4 rev 5a](https://www.13thmonkey.org/documentation/SCSI/mmc4r05a.pdf)

For ordinary optical I/O and caller-issued IMMED, use the original
command and normal scheduling on unqualified identities in
0.1.2.0. The same applies to synchronous long operations when a
working sibling reserve is available. The residual case is a
synchronous long operation that can use neither a sibling slot
nor equivalent private IMMED completion. This includes an exact
two-stream grant or a verified target restriction with no matching
entry, an operation with no legal or provable IMMED form (such as
SEND OPC or flush with no persistence indication), or clean
rejection of an IMMED conversion. It also arises during a
synchronous operation already sent if the reserve stops working.
The lone command slot can then stay held through the caller's
selected timeout or until the operation ends.

By the maintainers' decision on question 1430, keep the original
synchronous command and queue siblings until a usable slot returns
or an independent cutoff ends the wait. A sibling can wait through
the remaining budget, including up to the 10800 s BLANK or 14400 s
FORMAT ceiling. Add no queue timeout while capacity is unavailable,
including after silent-loan suspension or while the reserve is
temporarily unavailable or quarantined. Report and trace the
cause, wait and any independent cutoff.

A manufactured timeout on a Windows paging disk can cause an
inpage error or bugcheck. Carry a private paging flag from the
native execute SRB's IRP Flags (IRP_PAGING_IO, visible at PdExecute
in FD 77914edf, src/basic/uas/rdcuaspd.c:453-480,486-521).
Exempt that I/O from the driver's 10 s transient-refusal cap.
Keep bounded backoff, the existing independent cutoff if supplied,
and normal dispatched timeout, cancel and rundown. A boot-volume
request without the paging flag follows the general rules. With
a held slot, paging can still stall until dispatch is possible.

### 4.4. Timing, recovery and compatibility

Step B builds on the merged timing and mapper paths in FD
77914edf. See docs/design/0079-ios-storage-recovery.md:699-832,
940-1009 and src/basic/uas/rdcuasxp.c:1266-1333,1387-1468,
1765-1796,2025-2063. Preserve TIMED tag-wait debit, probe
admission and expiry, TryDispatch, absolute active expiry and
the scoped TMF wait clipped from 3 s. Keep the IOS 10 s
port-wait cutoff and its remaining-budget checks. Keep queue
expiry separate from NT active time. Include the reserve and
retained requests in expiry, fence, qualification, drain and
wake-credit checks.

Use the same role eligibility in uasPump, uasTmf and recovery
availability checks. The private selector in rdcuasxp.c keeps
the legacy allocator outside protection. FD 77914edf,
src/basic/uas/rdcuasxp.c:2064-2072,2113-2145,2996-3011 shows
the existing common allocation and quarantine/reset paths. A free tag outside its required role does
not establish capacity. A quarantined sibling tag never becomes a
TMF tag and a quarantined TMF tag never becomes command capacity.
Only a free, drained, role-eligible stream may replace an unavailable
streamed role, with both reserved roles still accounted for. If
either role has no eligible tag, trace the missing role and its
tag/generation, defer automatic escalation per section 3, and
apply the unavailable-capacity queue rule in section 4.3. The absolute TMF
reservation protects management from command occupancy. A live
TMF or an unanswered quarantined TMF can still make that role
unavailable. Never reuse that tag prematurely or take the sibling
tag for recovery. If a live synchronous protected command is
the only protected operation and only victim, retain section 3's
one device reset at
its own expiry or cancel when no TMF tag can be used. A quarantine
alone does not establish an unresponsive nexus. Release quarantine
on the existing qualified recovery and handback proof. Trace any
shared repair/explicit reset and report its result without replay.
A shared pipe failure can still suspend dispatch or interrupt the
writer as in section 3.

Ordinary High Speed disks and multi-LUN readers retain depth one
and legacy tags on the wire. Ordinary SuperSpeed disks retain
Granted minus one. NT disks outside a protected writer's interface
and optical interfaces without dispatched protection keep legacy
scheduling. On the protected interface the reserve and private IMMED policy
apply as specified in section 4.3. Keep record 0079 own-IOS (TIMED)
admission, timers and accounting and record 0082 mapper's fixed-disk
publication and timing. Neither enables this NT optical reserve.
Keep stats->QueueDepth at the base command depth
(FD 77914edf, src/basic/uas/rdcuasxp.c:4880). Trace effective active commands,
the configured grant, role and reserve use/unavailability, refusal
evidence, retries and queue wait/expiry, separately from the base
depth. Leave CommandQueueing in the storage device descriptor
and StorageAdapterProperty tied to Streamed, with the existing
length, page and alignment fields (FD 77914edf,
src/basic/uas/rdcuaspd.c:1049-1074,1100-1125). The reserve is private and does not advertise a new
adapter capability.

xHCI98: same gap. It stops all LUNs at depth one on streamless
hardware. With streams it reserves management capacity by using
Granted minus one, with no sibling reservation. An unanswered
streamless abort can quarantine the only spare (xHCI98
044021d0178de83f8c6b0818bc3aa1ecc10cc2f5,
src/uas/uas_xport.c:63-69,974-994,2719-2726).

## 5. Cancel, removal and power

IRP cancellation of optical SPTI uses the existing RdcuUasAbort
entry and ABORT TASK through section 3. The current PDO marks
SPTI pending but registers no IRP cancel routine there.
PdAbort already handles the separate SRB abort form (FD
src/basic/uas/rdcuaspd.c:410-453,694-719,779-827;
rdcuasxp.c:3868-3925). Install cancel ownership before admission,
cover pre-submit, queued, active, already-complete and removing
races, and hand off cancel work without waiting under the WDM
cancel spin lock. Pin the target command/generation until the
abort control retires. The victim IRP completes once, when the
engine returns it. Map confirmed cancellation to STATUS_CANCELLED.
If the real completion already won, return its actual result.
After IMMED GOOD the IRP has already completed, and cancel
cannot cancel the drive's background operation by cancelling that
IRP. For section 4.3's private emulation, cancellation stops
driver polling and completes the caller only after ownership
returns. After IMMED acknowledgement with no live task, keep the
bounded background marker and report that media work may continue.
Retire the synchronous caller without a TMF or reset in this case.
The only possible second submission is the caller's original
operation after a positively proven IMMED rejection before execution.

Give cancellation, forced power and remove a teardown clock
independent of TimeoutS. In the normal serviced case target at
most 3 s for an active cancel's ABORT TASK, 5 s aggregate for
transfer drain and 2 s for tick/completion scheduling. A cutoff
ends the bounded FD wait and fences further dispatch on the
affected path. The IRP, mappings and sense storage remain owned
until engine handback permits completion. The existing KEPT path
can retain an IRP for the run (rdcuaspd.c:237-272,648-672). Cancel
or expiry cannot itself prove safe handback. Keep the original
mappings through handback and retain the private FORMAT list for
converted transfers under section 4.3. Qualification can continue
after handback if it takes longer. Measure the FD cutoff, engine
handback and stack PnP completion separately (0079, section 9.5).

The section 5 cancel proof comes from the Windows XP SP3 and
Windows 2000 SP4 guest legs and the host tests of PdPassCancel.
On the tested Windows 7 cdrom.sys/classpnp path, the class stack
re-issues legacy SPTI synchronously and waits for the lower
request. The application IRP and the IRP held by the PDO are
distinct. User-mode cancellation did not reach the live CLOSE.
The [guest record](../testing/uas-front-end.md#windows-7-optical-class-path-cancellation-reading)
has the call ticks, model outcome and wire evidence. A Windows 7
guest proof of PdPassCancel would require a kernel-mode fixture
that submits an SPTI IRP directly to the RDC PDO and cancels that
same IRP while its CLOSE tag is live. The fixture is not built.

On surprise removal close admission and mark the nexus gone
before joining the thread and draining. End requests NO_DEVICE
after safe engine handback. Do not send a TMF, flush or
port reset to the gone device. On orderly query-remove, decline
while a protected writer operation is live. Actual REMOVE
without a successful query closes admission, cancels outstanding
work and uses the same bounded rundown, with at most a single
abort wait while the device is still reachable. Removal uses its
own rundown cutoff and still requires safe handback. Existing
FdUnbind joins the worker, withdraws power and stops the host.
PDO removal can close a LUN separately and the core close can run
its existing reset ladder. Close optical admission before those
waits. Child-only close on a still-live nexus has the limit in
section 3. (FD src/basic/uas/rdcuasfd.c:475-512,924-959,1094-1098,
1133-1163; rdcuaspd.c:1169-1181,1247-1275; rdcuasxp.c:
3187-3274,4046-4162.)

Do not declare or request idle/selective suspend while protected
work or a background marker is live. Keep the parent awake
between polls. Reject downward device and S3/S4 system
QUERY_POWER when protected work would be lost, following the
legacy PoStartNextPowerIrp rule. Serialize successful downward
query with admission and release its hold on reaffirmed D0/S0 or
failed query. The system can still issue SET_POWER without a
successful query. Honor mandatory SET_POWER promptly, fence
new dispatch, use the FD rundown cutoff, report interrupted
work and skip a second optical flush while a burn is still
outstanding. Resume through existing readiness and identity
handling. The power wait uses the teardown clock.
Today FdPower queues downward SET_POWER, FdThread takes it ahead
of command work, and FdSleep asks for the engine's suspend, then
forwards the IRP even if unable to seal. The engine has a 30 s
suspend phase for drain, recovery and possible flush/identity
checks. If drain does not finish, the engine withholds its
quiet declaration. The phase is independent of caller timeouts
(FD src/basic/uas/rdcuasfd.c:157-189,334-395,1230-1292 and
rdcuasxp.c:140-142,4325-4346,4748-4885). The Microsoft sample's
pnppower.c:243-249 shows the class flush, and cdrtools'
scsi_cdr.c:757-778,1228-1257 shows waits on media operations
from the burner. Those waits do not authorize deferring
mandatory system power. See Microsoft Learn's system/device
QUERY_POWER and SET_POWER handling sections.
[System query](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/handling-irp-mn-query-power-for-system-power-states)
[Device query](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/handling-irp-mn-query-power-for-device-power-states)
[Device set](https://learn.microsoft.com/en-us/windows-hardware/drivers/kernel/handling-irp-mn-set-power-for-device-power-states)

Section 7 measures cancel, removal and power with a writer that
never sends its final IU. xHCI98: handled by SRB abort/close and
generic power drain (src/uas/uas_xport.c:2078-2141,2914-2982,
3068-3127,3773-3893; src/uas/uas_fdo.c:894-919,945-969).
Same gap for explicit PDO SPTI IRP cancel and burn-aware
idle/query or asynchronous protection (src/uas/uas_pdo.c:
1031-1074,1199-1206; src/uas/uas_fdo.c:945-999).

## 6. Windows 98 SE and ME

There is no UAS CD/DVD burning on Windows 9x (maintainers).
Keep question 1401 and record 0079, sections 9.1 and 9.6, as
recorded at FD 77914edf (docs/roadmap.md:1688,
docs/design/0079-ios-storage-recovery.md:344-429,786-833).
The own-IOS route has its ordinary 20 s active/40 s accepted-IOP
budget and longer START STOP and flush budgets. It refuses the
synchronous optical maintenance set before submit. Its
RDCUUAS\IosCdRom child binds NoDriver (FD src/basic/uas/rdcuasio.inf:
43-60). Mapper mode publishes qualified fixed-disk LUNs only,
with its own lower/upper timing and ownership rules (wt/uasmap
44dafdc9, docs/design/0082-uas-mapper-mode-9x.md:6-30,48-64;
src/basic/uas/rdcuasfm.c:100-113). Check own-IOS admission and
mapper publication in section 7. The xHCI98 mapper publishes
discovered LUNs (src/uas/xhciuas.inf:60-76, src/uas/uas_fdo.c:
743-774).

## 7. Host checks and guest readings

Implement tests before claiming a reading. Use the existing
fake UAS and clock (tests/host/rdcuasfk.c and rdcuastx.c) and
the WDM/IOCTL harness (tests/host/rdcuaswt.c). Observe command
and TMF IUs, resets, elapsed time, completion count and buffer
ownership. Capture the requested and selected timeout, and check
that the on-wire CDB and data are identical to the caller's on the original-command
paths. For the proposed private IMMED path verify the only modified
wire field is the command-specific IMMED bit and the caller's
original bytes remain intact. Run
against the baseline where applicable and against the following
fail-before cases, regression controls or single-change mutants.

| Check | Fail-before or regression control |
|---|---|
| Test every policy row, both ingress default paths, exact boundaries and ceiling+1, UINT32_MAX, zero, immediate bits per opcode, BLANK type, FORMAT validated/short/missing descriptor, MMC BLANK versus SAT A1h, including tuning and sense replay, unknown/short opcode, non-05h and TIMED exclusion | Preserve the old 120 s pass-through clamp, bypass native-SRB clamp, share one IMMED mask, misread FORMAT from CDB, select a ceiling for zero, or leak the optical policy to disks or the TIMED path. Each has a distinguishable assertion. |
| Buffered and DIRECT SPTI CLOSE with 480 s requested and GOOD at 300 s, plus native SRB writer flush beyond 120 s and clamp-at-ceiling | Original SPTI times out at 120 s. The original native SRB passes the healthy flush and fails the new ceiling assertion with an oversized timeout. Verify both flags of FastReset, with normal IUs and no recovery before expiry. |
| Native SRB WRITE(10) and READ TOC with 260 s requested, plus buffered and DIRECT SPTI READ TOC and READ DISC INFORMATION with 240 s requested | Assert the full caller budgets and delayed GOOD after 120 s. The 0.1.2.0 native cases already pass and are regression controls. The legacy SPTI cases clamp at 120 s. |
| Ordinary PDT 05h requests at 360 and 361 s on native SRB, buffered and DIRECT paths, including a native registry-derived TimeOutValue of 361 s | Assert 360 s in both cases, with no rejection or changes to caller data. The baseline passes native 360 s, keeps native 361 s and caps SPTI at 120 s. |
| On SuperSpeed with streams, an ordinary sibling disk command expires during a healthy synchronous CLOSE. Vary a negative ABORT response, a missing response after successful send, no tag, final IU with stuck data, and both FastReset settings | On answered refusal today's ladder sends LUN RESET and may reset the port. With a usable management tag and an answered refusal, assert one ABORT and zero LUN or shared resets before the healthy CLOSE returns. Check the no-tag and unanswered cases against section 3. With genuine shared failure permit one recovery and trace the reset reason. Mutate the FastReset and final-data gates individually. Verify a successful abort still arms FastReset. |
| On SuperSpeed with streams, a sibling slot fails during a protected CLOSE. Then cancel the CLOSE | Assert the reset is deferred and the worker exits through NONE. Verify the CLOSE cancel sends ABORT TASK within the cancel bound and the deferred reset runs exactly once after the CLOSE abort and handback release protection. A selector that keeps returning RESET while deferred starves the cancel. |
| With three High Speed tags, quarantine the reserved TMF tag during a protected CLOSE with responsive shared pipes. Repeat at natural expiry and cancel, then with a quarantined sibling tag instead. Repeat on streams with and without an eligible replacement. | An unanswered TMF keeps its tag. Assert the worker initially exits through NONE and defers reset. At sole-victim CLOSE expiry/cancel with no management tag, assert one device reset with neither ABORT TASK nor LUN RESET sent. With only the sibling tag quarantined, prove a distinct TMF can still abort; trace loss of sibling capacity and the unavailable-capacity queue rule. Mutants borrow the sibling tag for management, reuse a quarantined tag, shrink capacity silently, or leave the sole-victim reset deferred until removal. Check transfer handback and the cancel rundown cutoff. |
| On SuperSpeed with streams, defer a reset during a protected CLOSE, then end that CLOSE with a stream-recovery device reset or an explicit reset SRB. After recovery, fail a new sibling slot | Verify the reset clears the deferral and the later Failed slot gets its automatic reset. A deferred-reset flag that survives the intervening reset fails this control. |
| Stream recovery, live child close and explicit LUN/device reset during optical protection | Release-limit controls. Read the existing stream/close ladders and explicit reset handling. An issued reset can interrupt protected work. Record the trigger and confirm no optical command replay. |
| IMMED GOOD reply followed by 02/04/07 and 02/04/08, then actual completion and UNIT ATTENTION | Baseline should already pass the byte-for-byte poll assertions in the no-fault control. Inject a sibling reset candidate while the marker should stand to distinguish the baseline. Mutate retry, sense conversion or medium-change synthesis to check transparency. |
| Cancel queued and active SPTI, then surprise/remove and forced power with an indefinitely held long request. Race GOOD, cancel and lower KEPT. Test query refusal, idle and normal post-burn sleep | Baseline lacks SPTI IRP cancel ownership and optical query veto. Baseline removal may already be prompt with normal handback. Force delayed handback and KEPT. Verify the IRP and mappings remain live until engine handback, with exactly one completion and no stale buffer or generation reuse. Measure the FD cutoff separately. |
| High Speed streamless with normal QD1, then SuperSpeed with at least three granted tags. Hold a synchronous BLANK near 3 h and a FORMAT near 4 h with the fake clock. Send sibling reads, writes and flushes through each operation. On streams also saturate ordinary slots with protected-LUN work. | Baseline High Speed blocks siblings. Mutants disable the reserve or let the protected LUN take it on streams. Require successive sibling completions before the optical final IU, intact bytes, own timeouts starting at actual dispatch, and distinct command, sibling and TMF tags. |
| Interleave streamless reads, writes, status and TMF on two command tags, including FORMAT with data-out, two same-direction READYs before handback, opposite-direction READYs, false/duplicate READY, late status and cancelled/KEPT data. | Mutants post before READY, post two transfers in one direction, use the wrong tag, run pending data out of order, or stop reading shared status while data is held. Require one data owner per direction, clean buffer identity and final/IU generation checks. Stall ordinary Command IU handback to verify the TMF command pipe entry remains usable. |
| Reserve eligibility and compatibility. Hold or fence a sibling, make a required High Speed tag unavailable at admission, and retire protection with an occupied reserve. Compare ordinary High Speed disks, non-optical multi-LUN readers, ordinary streamed disks, NT without protection, own-IOS and mapper. | Mutants loan a tag to the protected LUN, ahead of an existing hold, on a queued long command or with only a caller-issued IMMED marker. Assert identical ordinary High Speed allocation order and diagnostics, base QD, adapter properties, TIMED queue debit/expiry and mapper exposure. On an untimed ordinary disk include BUSY/TASK SET FULL with no learned restriction. |
| Two optical LUNs and a disk at High Speed and SuperSpeed. Start a synchronous CLOSE or BLANK on LUN 0, then queue a synchronous BLANK and a following request on LUN 1. Send disk I/O on LUN 2 during each writer. Repeat with a non-recovery internal command on the disk LUN, a protected-LUN probe and a recovery command. | Require disk progress through the reserve during each writer, including the sibling internal command if admitted. Check that the first writer retains protection until handback, the queued BLANK sends no IU while that protection is live, and the following LUN 1 request dispatches in order after BLANK. Mutants put the queued BLANK or protected-LUN probe in the reserve, skip the disk internal command, or cross a hold. Expire an internal wait and prove that an abandoned unsent command never runs. Race expiry with dispatch and verify ownership through handback. |
| Transient sibling BUSY for 2 s, then GOOD, and sustained clean TASK SET FULL on a second run. Repeat at the cutoff and with a paging SRB flagged IRP_PAGING_IO. | Mutants retry once then move to the normal slot, reset the acceptance clock, reorder same-LUN work, or dispatch at expiry. The 2 s case completes on the reserve before optical completion. Sustained refusal expires at the stated queue cutoff without TMF/reset for nonpaging, while paging remains eligible and can succeed past 10 s. Keep the active timer and independent cutoff checks. |
| Silent sibling, with two expiries, successful answered aborts and clean handbacks during one synchronous writer generation. Repeat with a missing abort response and a reset or detach. | Require exactly two answered ABORT TASKs for the silent attempts, suspension of new loans, no repeated traffic to the management tag and no artificial 10 s timeout for siblings now queued without capacity. Mutants keep lending, reset on silence, resume a quarantined tag or carry suspension into a new generation. |
| Exact SuperSpeed two-stream grant with an exact-match qualification entry. Run each qualified opcode/form, including BLANK and FORMAT, with synchronous callers, sibling read/write/flush loops, private polls and deferred 71h and 73h errors. Test cancel and expiry between polls and with a live poll. | Baseline serializes all I/O. Mutants skip the qualified conversion, borrow the TMF stream, issue on stream zero, complete at acknowledgement, starve siblings, drop deferred error or reset at marker expiry. Require wire-only IMMED changes, one command at a time, sibling progress before final caller completion and true terminal status. No live task means zero TMF and reset. Only the live poll can be aborted. |
| Unqualified single-command identity at the same grant, wrong revision/profile/form, stale profile, and a flush without persistence evidence. | Mutants ignore a key field, change the caller's bytes or use TUR GOOD to declare persistence. Require the original CDB and data for ordinary I/O and caller-issued IMMED. By the maintainers' decision on question 1430, send the unchanged synchronous CDB, queue the sibling past 10 s without forced expiry, then dispatch it on release. Cover an earlier independent cutoff, cancel and paging. |
| Single-command refusal matrix on High Speed and streams. Exercise clean BUSY/28h, proof of a shared target limit, INVALID IU, OVERLAPPED TAG, ambiguous write/flush and explicit IMMED field rejection before execution. | Mutants learn from BUSY alone, replay ambiguous work or an accepted burn, switch a running synchronous operation to IMMED or reuse a pending tag. Require fresh restriction evidence after reset, bounded polls and no stale retry after detach. By the maintainers' decision on question 1430, a clean pre-execution rejection permits the original unchanged CDB/data only within the remaining budget. |
| Loss of the sibling reserve after dispatch of synchronous BLANK or FORMAT. Include a cleanly refused sibling awaiting retry when the reserve becomes unavailable. | By the maintainers' decision on question 1430, keep the original command running on its tag and queue siblings past 10 s until a usable slot returns or an independent cutoff intervenes. Catch a mutant that forces a 10 s expiry while capacity is unavailable. |
| Properties, legacy capabilities, misaligned buffers, 9x own-IOS refusal and fixed-disk-only mapper | Preserve current cases as controls. Mutate the alignment/reply fields and NT-only admission and expect divergence in their respective assertions. |

Use local WHPX through the guest queue, with RDC xHCI and a
disposable image. QEMU scsi-cd realizes a read-only optical
device. Its emulated command set omits BLANK, CLOSE TRACK/SESSION
and RESERVE TRACK.
QEMU fae886567b48c672977acde6b775dd7e2d2121c1,
hw/scsi/scsi-disk.c:1368,2359-2374,2645-2674,3420-3430 shows
the write path and DVDROM realization. Use the distinct scsi-mmcw model from uasburn-mmcw,
QEMU 63b641b88c098305f4eba59dd7ba2bada2b71602.
Attach a writer at LUN 0 and scsi-hd at LUN 1 under the same
usb-uas function (hw/scsi/scsi-mmcw.c:11-29). Use CD-R/CD-RW
and DVD+RW profiles and set the operation delays to 150-300 s.
The writer retains synchronous BLANK/FORMAT while IMMED responds
at start, and exposes progress and deferred fixed-format sense
(hw/scsi/scsi-mmcw.c:1192-1240,1679-1693,1899-1933,2073-2082).
Check the actual opcode support against each guest trace, with
persistent readback, track/session state and poll behavior.

At High Speed usb-uas accepts distinct outstanding command tags
including on different LUNs. It checks for tag reuse, queues
requests, and has one READY owner per data direction
(hw/usb/dev-uas.c:337-340,534-559,566-599,712-765,898-931).
The model needs no queue-depth change for concurrent BLANK and
sibling I/O or for sibling reads during FORMAT. For sibling writes
during a synchronous FORMAT, release the streamless data-out owner
after its entire data phase is consumed and the USB packet has
returned. The current model releases that owner at SCSI request
free, which FORMAT postpones until final status. Change the model
to advance to the next READY after data handback, without waiting
for the optical Sense IU (hw/usb/dev-uas.c:496-531,534-559,573-586,
615-625,921-931). Verify that ownership is retained across partial
packets and is retired safely on cancel. This model change belongs
on the QEMU branch. A one-command rejection/no-response model
variant is optional for guests and required in the host fake
for the restriction and silence controls. Force an exact grant of two with
the guest controller or host stream cap for that leg. The writer
model itself need not change its stream descriptor.

Keep long active wall-clock delays in the guest for the clamp and
sibling proof. Record QEMU commit, profile, delay, guest,
controller/speed, driver build/hash, class binding and
application provenance with results in docs/testing/uas-front-end.md.
Do not use the CX31993. Real hardware is optional.
[QEMU SCSI disk source](https://github.com/qemu/qemu/blob/fae886567b48c672977acde6b775dd7e2d2121c1/hw/scsi/scsi-disk.c)

On every guest leg capture the opcode trace, including every
unsupported opcode, and record it with the results. Resolve
unsupported commands on the exercised path before counting the
leg as a passing writer reading. Probe StorageAdapterProperty and
IOCTL_SCSI_GET_CAPABILITIES, IOCTL_SCSI_GET_INQUIRY_DATA on the
port and IOCTL_SCSI_GET_ADDRESS on the drive letter. Record the
replies and whether the writer is reachable by bus address and
by drive letter.

| Guest leg | Reading and 0.1.2.0 control |
|---|---|
| XP SP3 and 7, cdrom.sys mount/read | Confirm GenCdRom, actual PDO/class binding, capabilities and verify seeded data. Baseline mount/read should pass. Follow that control with a 300 s optical CLOSE over class-device SPTI to demonstrate the 120 s difference on the same stack. |
| XP SP3 Explorer IMAPI v1 | Stage a data CD-R/CD-RW, burn, close, remount, compare bytes, and erase RW. Trace imapi.sys, lower interface, opcode, requested timeout, IMMED, sense and results. Baseline may fail only if this flow submits a synchronous SPTI command with >120 s requested. If it does not, record that and use a paired explicit SPTI CLOSE on the same XP stack for the clamp proof. |
| Windows 7 IMAPI2 | Burn data CD and DVD+RW, verify after remount, exercise erase/format and poll to completion. Run IDiscRecorder2Ex raw with a synchronous 300 s CLOSE and 480 s requested. Baseline raw call should fail at 120 s if forwarded as legacy SPTI. Record what the ordinary IMAPI2 burn actually uses. |
| Third-party burner, XP SP3 and 7 | Use a lawful free cdrecord-class build capable of selecting SPTI and synchronous operations. Burn, flush, close track/session, blank, format and read back a subsequent burn. Baseline delayed CLOSE and BLANK (or FORMAT through raw SPTI) must hit the 120 s clamp. Repeat with IMMED and genuine progress. Use both buffered and direct controls, record author/source commit and file hashes and retain license notices with any scratch copy. cdrtools COPYING:19-20,54-55 and CDDL.Schily.txt document the reference source. No third-party program or artifact enters the FD tree or package. |
| Cancel mid-CLOSE, XP SP3 and Windows 2000 SP4 | Cancel an outstanding legacy SPTI request via the guest I/O path. Require bounded ERROR_OPERATION_ABORTED handback, an ABORT TASK naming the live CLOSE tag and a model abort. These guest legs and the host tests provide the section 5 cancel proof. |
| Cancel attempt mid-CLOSE, Windows 7 | Read the optical class path. Attempt cancellation during the synchronous legacy SPTI CLOSE and log both calls' entry and return ticks. Require successful IOCTL completion with SCSI GOOD, full normal GOOD completion on the wire and in the model, and no live CLOSE abort for the class-path reading. If cancellation is delivered, require the same bounded handback, tagged ABORT TASK and model abort. A direct-PDO kernel fixture for Windows 7 cancel proof is not built. |
| Unplug mid-burn, XP SP3 and 7 | Unplug a separate device instance during the same operation. Measure the FD rundown, report actual media outcome, replug and verify new media. Also read orderly removal and downward query/forced power. Compare baseline with the long delay active and with the paired clamp control. A prompt baseline unplug under normal handback is a passing control, not a claimed timeout regression. |
| High Speed (streamless base QD1), then SuperSpeed with streams | Hold synchronous BLANK and FORMAT separately with IMMED clear. On LUN 1 read, write and flush a mounted test disk throughout each operation, compare bytes and require completions before the writer's final IU without a queue-induced timeout or reset. Start FORMAT's sibling writes after parameter handback. Capture tags, READYs, bus speed, granted streams and elapsed time. Repeat on SuperSpeed with exactly two streams. Read INQUIRY identity, current profile and exact operation form. In the qualification leg, trace private IMMED, acknowledgement handback, siblings completing between polls, terminal media evidence and an injected deferred failure. Pair with an unchanged synchronous control. Record the evidence for each table entry and exercise the unmatched-identity control. |
| Windows 2000 SP4 and Vista | Check the target builds directly with the same mount/read and long SPTI controls. Windows 2000 uses third-party SPTI. Vista repeats IMAPI2 burn/verify. A reading on XP or 7 alone does not qualify these systems. |

For the shipped High Speed BLANK control, set the model delay to
100 s and retain the 480 s direct SPTI request, so the model can
finish within the shipped 120 s ceiling. Require the same
streamless EHCI attachment as the candidate. A held result
requires GOOD on the wire and in the model at the configured
duration, empty media and the first LUN 1 completion after
BLANK on both the guest and capture clocks. Use the rig's shared
guest clock tolerance. A disturbed result requires a loop error
or timeout during BLANK and a tagged ABORT TASK or device reset
during the matched writer command, with a model abort or a
BLANK that did not return GOOD. Normal sibling completions
during BLANK fail this control. Exercise both results and
normal sibling progress with synthetic guest, model and capture
records. The candidate still uses 400 s. The two shipped CLOSE
controls still exercise the 120 s ceiling.

The paired SPTI control is needed when a baseline caller uses
IMMED or native SRBs and therefore never hits the clamp. Do not
turn a passing control into a purported fail-before. Record
positive results with byte comparisons and independent model state
for close/blank/format and distinguish progress from completion.
Keep the guest work under 4.12-R as emulator readings. A
read-only model would miss the writer paths. xHCI98: same gap
for writer-specific proof. Its timeout evidence is on SMART and
failed handback, with xHCI98 docs/issues/26 lines 183-214,246-253
and docs/contributing/design/13-superspeed-hcd.md sections
16.15 and 16.17, not MMC burn evidence.

## 8. Integration, files, choices and draft wording

Keep the step split. Step A covers the pure MMC classification
and timeout selection and their host cases. Step B integrates
them with the NT front end and transport, including the slot
reserve, private IMMED completion, recovery and their host
checks. Step B builds on the timing and mapper paths in 77914edf.
Keep guest readings with 4.12-R.

Step A implementation on the 77914edf timing base applies the
timeout policy to legacy SPTI and native NT requests at the
PDO. A successfully probed PDT 05h gates the override. The PDO
planner recognizes validated no-data MMC BLANK before its SAT
checks. The engine still has the SAT admission and INVALID
OPCODE replay paths for A1h. The optical BLANK leg therefore
needs step B before a guest can qualify it with ATA disabled
or with a prior rejection recorded.

The FD tracks accepted long synchronous commands until engine
handback. It vetoes downward queries during that interval and
uses a separate ten-second wait on forced power and actual
orderly remove. The cutoff ends the FD optical wait. Engine
handback and stack removal remain separate. Surprise removal
marks the nexus gone before the worker join. Section 3's
escalation and abort bounds, exact dispatch-generation and
background-marker lifetime tracking, private IMMED, reserve
scheduling and paging treatment were assigned to step B.

In 0.1.2.0 the shipping qualification table is empty. Every device
that can accept only one command at a time follows question 1430(a)
during a long synchronous optical command. The command continues and
I/O to other logical units queues without an added timeout until a
usable slot returns or a cancel, removal, power change or the caller's
own cutoff ends the wait. The driver uses private IMMED polling for a
device and command only after a recorded reading supports a matching
entry and that entry is added to the table.

| File | Implementation boundary |
|---|---|
| src/basic/cdrom/rdcuomc.c and rdcuomc.h | Pure MMC classification, timeout selection and the exact-match, compiled-in private IMMED qualification table and probe predicates from section 4.3. Each shipping row cites the recorded qualification evidence. Keep the existing CDB builders. |
| src/basic/uas/rdcuasrp.c and rdcuasrp.h | Pure UAS recovery-escalation decision with a host test. |
| src/basic/uas/rdcuaswp.c and rdcuaswp.h | Retain raw caller seconds in the validated SCSI plan alongside the existing legacy result and bypass SAT-only parsing for validated MMC BLANK. ATA, SMART, result mapping and wire layouts keep their behavior. |
| src/basic/uas/rdcuaspd.c and rdcuasfe.h | Feed validated NT optical CDB/FORMAT bytes to the policy, copy the native IRP paging flag into private metadata, handle SPTI IRP cancel, and report the actual result. Keep binding, properties, sense semantics and size limits. |
| src/basic/uas/rdcuasxp.c and rdcuasif.h | Keep role-masked selection in RDC-written engine code. Carry private or zero-defaulted metadata for protection, polling and paging. Route MMC BLANK past SAT-only refusal handling, consult the non-TIMED NT escalation policy and complete at safe handback. Update uasPump, uasDeferred, uasPostStatus/uasStatusIu/uasPostData, uasXferDone and uasTmf with role, generation, ownership and queue checks. Keep scoped timing, TMF wire protocol and reset primitives. Check all shared-core callers. |
| src/basic/uas/rdcuasiu.c and rdcuasiu.h | Keep the arrived code and declarations verbatim, including tag encoding and stream-to-tag mapping. |
| scripts/arrival-uas/uas-ranges.json and scripts/arrival-uas/uas-engine-map.json | Keep the IU range map intact. Update the engine correspondence map for uasPump, uasTmf and the related RDC dispatch, READY, handback and recovery changes. At FD 77914edf see uas-ranges.json:43-52 and src/basic/uas/rdcuasiu.c:6-9,24-71. |
| src/basic/uas/rdcuasfd.c | Gate idle/power and close admission on removal before waits. Keep ordinary NT disk and 9x paths. |
| src/basic/uas/rdcuasfm.c, rdcuasio.inf, src/adapt, src/include | Keep the field map (including the native SRB TimeoutS assignment and, after the mapper merge, mapper publication), 9x INF, adapter and contract. The NT optical override belongs in PdExecute. |
| scripts/build-uasfe.ps1, scripts/test-uasfe.ps1 and scripts/test-uas.ps1 | Link the pure modules into the WDM and host builds. Keep import gates for both Windows 98 editions. Check the four core toolchains. |
| tests/host/rdcuaswt.c, rdcuastx.c, rdcuasfk.c and pure classifier and recovery decision cases | Future tests in section 7. QEMU writer lives in its own repository. |
| docs/testing/uas-front-end.md | Future results and artifacts by checksum, with baseline and emulator details. |
| docs/using/uas.md:11,41-43 and docs/using/release-notes.md:66 | Draft wording below for the maintainers. |

Questions 1420-1426 and 1428 in docs/roadmap.md record the
options decided under the maintainers' standing instruction,
an independent review agreeing. Question 1427 supersedes the queue
choice in 1424 (maintainers). Question 1429 recommends the
private IMMED path and awaits independent review. By the
maintainers' decision on question 1430, keep synchronous work
running and queue siblings without an added timeout when neither
concurrency path is usable. The maintainers' own decisions also
cover support and the Windows 9x boundary.

Draft pending readings and maintainer approval, UAS user guide
wording. "When the
RDC UAS driver serves a CD or DVD writer on Windows 2000, XP,
Vista or 7, the Windows CD-ROM class driver serves the drive.
Use an SPTI recording program on Windows 2000, the Windows XP
CD burning wizard for CDs on XP, or IMAPI2 on Vista and 7.
UAS CD/DVD burning is unavailable on Windows 9x.

In 0.1.2.0 the shipping qualification table is empty. Every device
that can accept only one command at a time follows question 1430(a)
during a long synchronous optical command. The command continues and
I/O to other logical units queues without an added timeout until a
usable slot returns or a cancel, removal, power change or the caller's
own cutoff ends the wait. The driver uses private IMMED polling for a
device and command only after a recorded reading supports a matching
entry and that entry is added to the table."

Draft pending readings and maintainer approval, release note
wording. "Adds CD and
DVD recording through the Windows CD-ROM class driver on
Windows 2000, XP, Vista and 7 when the RDC UAS driver is bound.
Long optical operations use bounded caller timeouts. Windows 8
through 10 keep the Windows UAS driver."

xHCI98: not applicable to the FD integration and wording.
Its PDO and engine boundaries are the comparison above
(src/uas/uas_pdo.c:1031-1074, src/uas/uas_xport.c:2459-2577).

## 9. How xHCI98 handled this

xHCI98 exposes optical PDOs with GenCdRom and uses the ordinary
class stack. Its native SRB countdown uses the caller's timeout
with a default for zero and saturation at the signed maximum.
Legacy SCSI pass-through uses UasPtTimeout, which caps a supplied
timeout at 120 s. The elapsed-command timeout, abort, LUN reset and
port reset provide the transport baseline, with a FastReset opt-in
and final-IU grace for retained data. There is no MMC-specific
timeout classifier or per-LUN reset veto (src/uas/uas_pdo.c:10-15,
1031-1074; src/uas/uas_iu.c:1022-1028,1205; src/uas/uas_iu.h:381;
src/uas/uas_xport.c:862-868,1469-1514,1955-2024,2459-2577).

Its pump stops dispatch across all LUNs at active depth one in
streamless mode. Streamed depth is Granted minus one, with capacity
reserved for task management. There is no dedicated sibling command
slot. An unanswered streamless abort can leave no tag for a LUN
reset (xHCI98 044021d0178de83f8c6b0818bc3aa1ecc10cc2f5,
src/uas/uas_xport.c:63-69,974-994,2719-2726).

The FD implementation at 8b48672e applies its MMC policy at the
NT optical PDO to the native SRB timeout or the validated raw SPTI
budget (src/basic/uas/rdcuaspd.c, PdExecute, PdPassThrough and
PdOpticalTimeout). The transport permits a sibling command during
protected synchronous work where capacity allows, retains task
management capacity and scopes recovery with the optical gate
(src/basic/uas/rdcuasxp.c, uasOpticalPolicy, uasPump and
uasOpticalRecover). The compiled-in qualification table has no
matching rows (src/basic/cdrom/rdcuomc.c, OmQualified), so a
single-command path without usable reserve capacity keeps the
synchronous operation and queues siblings per question 1430.

Issue 26's SMART-triggered strand shows that an answered abort
does not establish data handback or endpoint progress. Its
stream repair, final-IU path and give-up bound address those
transport failures (docs/issues/26-uas-smart-passthrough-stranded-pause.md:
41-46,79-88,119-146,183-214,246-253; design 13 sections 16.15,
16.17). Issue 24 shows why an endpoint fault should be kept
local where possible (docs/issues/24-fl1100-uas-invalid-stream-id-controller-reset.md:
21-76). Issue 02 distinguishes a controller reset watchdog
from sweeping PORTSC (docs/issues/02-bare-metal-wedge-and-portsc-watchdog.md:
207-239). Those controller provisions are below this record's
scope. The three reports provide transport evidence. Section 7
specifies separate optical writer readings.

## 10. Source identities

The table records SHA-256 values of the cited repository files at
the commits identified above. WDK paths are relative to
storage/class in Microsoft Windows-driver-samples.

| Repository | File | SHA-256 |
|---|---|---|
| WDK | cdrom/src/cdrom.inf | 7dc66946539b91f1663cd9c63be10d6ab7256f3ceb41025bbea5615fb6fbbc10 |
| WDK | cdrom/src/pnppower.c | adab3563de2e7a6df8fe0892a0315532aedbef9858e7de5c7d14758d00309a1d |
| WDK | cdrom/src/cdrom.c | 0f110aed3b1cce8b59293f82660b4286c10b81c3d2601c6ecff67396c2c30ad2 |
| WDK | cdrom/src/cdrom.h | 22a69b8e3ff3534c5290b9386cf97061152631bc81f801d70c5341323a0771d9 |
| WDK | cdrom/src/init.c | d796c65b3e322e83f386853f711baf0ea6a3df25d6f7861ce96208107e1d46f3 |
| WDK | cdrom/src/ioctl.c | ec6915f71572baf7aa604d7b0d434fc7f074a66a4268a39117f0773cbd564b50 |
| WDK | classpnp/src/autorun.c | 24d7a8757e60ccaf8f8c659aa26b3c38924897beeb7324a001b25dfd3d59069b |
| cdrtools | cdrecord/scsi_cdr.c | 7ff78db71d4c09c8509101ce6b6abf47d40d474760c1f13030d140aa2e0b029f |
| cdrtools | cdrecord/drv_mmc.c | 943932a43b629e883a8b82f5aab019b3bda60660911ba7df06924b2447d85feb |
| cdrtools | libscg/scsi-wnt.c | 110f12b6088e018cc9078073a2cac8f31383512bce2d2733e1ef90cb7505e73d |
| cdrtools | COPYING | ec62153b48c83048bbe7ee93cab32422ec4deb3c6f6b851fcbee3e5ba1c31df8 |
| cdrtools | CDDL.Schily.txt | 0770cbf84caf67c6e776ef1dcf89dc0cda47f8ede144f170a2850df9008739c7 |
| QEMU | hw/scsi/scsi-disk.c | ede74560e8774e0a8c9b7804a9c1acabba9d35ea40e254bc975d1991b8123873 |
| QEMU | hw/usb/dev-uas.c | 0fbb9abe10fe43cf0a9a2b2909d968328e19677c60197408c9d8dc8dddef5de3 |
| QEMU | hw/scsi/scsi-mmcw.c | d44fb0e5b53d79fc455add81e6a07178aa351ca6deb4c8fbc394b2b01cac9f26 |
| Linux | drivers/usb/storage/uas.c | 501da0284f9d2edba5b70fabe0ff8b5d12dd71c6b2242a83c6efa7f8d4ef4161 |

Specification copies read for section 4: MMC-4 rev 5a
mmc4r05a.pdf (SHA-256
2657e7abf836e920241a6f6339ff8133d8b1227cd30ea6fc17814cef420c8940),
UASP Rev 1.0.pdf (SHA-256
fd3f4c3a94fe7b2e65f245bd89c92f265555168fb35201018397141dcef9293e)
and the ISO/IEC 14776-251 preview (SHA-256
04b6c4b9f31e65c88f909f986bed6cc2a024976da763bc43a6075c0dec6edd8a).
[USB-IF rev 1.0 PDF copy](https://ssd.borecraft.com/photos/UASP%20Rev%201.0.pdf)
