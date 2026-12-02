# 0078 - Keep a removable UAS drive with a medium on a strong identity

The maintainers decided D2. This record specifies its implementation
and readings in advance of the code.

Tasks 4.9 and 4.9-R are in the [release 2 roadmap](../roadmap-release-2.md#phase-4---uas).
The Bulk-Only companion is rdc-usb-core record 0094. The Windows power rig is
rdc-usb-windows record 0127. The Windows product changes are in record 0128.

## Decided

(maintainers: "D2 UAS keep for a REMOVABLE drive WITH a medium: STRONG IDENTITY -
keep when the serial (VPD 0x80/0x83, or the USB serial where the device lacks
them), the capacity and an LBA 0 hash all match between the sleep and the wake;
a UNIT ATTENTION with ASC 28h (medium changed) fails it.") Recorded in the [roadmap, Decided](../roadmap.md#decided).

This amends [record 0033, section 2.1](0033-power-in-the-contract.md#21-what-suspend-answers-question-647)
where the UAS declaration follows xHCI98's rule. Record 0012, sections 8 and 14,
places the sleep and wake checks in the UAS engine. The engine serves
`rdcuas.sys` and the UAS transport in `rdcumsc.sys` (records 0037, 0046 and
0057). Record 0006 places the identity decision with the engine. UAS and
Bulk-Only use the same strong identity requirements for a removable LUN with
a medium. The bus continues to own Bulk-Only retention under record 0094.

## 1. Evidence and source comparison

The X230 sleep report, H2 and H4, records one Windows 7 S3 wake on xHCI98
3.6.0.0. The controller re-initialized, the UAS stick had no quiet declaration,
and the bus logged `NOT_QUIET` and removed the old device. The same drive letter
returned on a new device. The removable rule likely explains the missing
declaration, and loss of access to the mounted volume likely explains the
browser failure. The report did not measure the stick's RMB bit or capture the
browser's failure status. The rule comes from xHCI98 design record 20, B6/B7,
as identified in H2.

The RDC code has the same gate. `UasIdMatch` in
`src/basic/uas/rdcuasdc.c` (154-179) rejects a removable LUN with a medium even
when compared with itself. In `src/basic/uas/rdcuasxp.c`, `uasSuspendTurn`
(4585-4686, with the self-match at 4646-4651) uses that self-match to qualify `KEEP`. The WDM host sends
`DECLARE` only for `QUIET | KEEP` (`RdcuClWhPowerDeclare` in
`src/adapt/rdcuclwh.c`). rdc-usb-core's `src/xhci/xhci_enum.c`
(`XhciEnumResumeKeep`, the UAS branch around line 703) requires a unique USB
serial and refuses an otherwise eligible UAS device without the declaration
as `NOT_QUIET`. `uasMediumCheck` and `uasResume` run the per-LUN checks
after the bus reports that it kept the device across re-initialization.

WINUSB 1.4-pre, `src/nt/src/usbmsc.c`, SHA-256
`495758339f9777e0825abf49a2bb7420f41ad75b9246448b61517cc3c38ed799`.
`ReadIdentity` (2533-2547) builds an identity from VID, PID, bcdDevice and the
USB serial string bytes when readable. `MscRestoreDevice` (2837-2858) checks
that identity for Bulk-Only and UAS, fixed and removable alike, then verifies
the interface and restores the transport. Its identity check has no SCSI
medium or capacity check. A different card in the same reader could pass.

Only the restore idea and behavior were compared. The precedent is
that RMB alone need not prevent retention and the USB serial can identify the
device. RDC takes neither the USB-only acceptance rule nor WINUSB's identity
hash, queue or restore machinery. A device serial identifies the reader as
well as a reader with a different card, so D2 also requires medium evidence.
No WINUSB code was copied. The SHA-256 is over the original file bytes and
can be reproduced with `Get-FileHash -Algorithm SHA256`.

## 2. What the UAS core checks

- **At sleep.** In `uasSuspendTurn`, hold new work and drain the instance as
  today. For each open LUN on the first suspend of the hold, issue
  SYNCHRONIZE CACHE (10) and then take the baseline in `uasReadId`, with the
  LUN quiesced. This puts the LBA 0 read after the cache flush attempt and
  before the quiet seal. Count GOOD and CHECK CONDITION as flushed and
  refused respectively, as today. Inspect flush sense for UNIT ATTENTION
  28h so the flush cannot consume a medium change unnoticed. A transport
  failure, cancellation or timeout on the flush still ends the phase.
  A stacked sleep still flushes and preserves the original baseline. It
  offers no new KEEP, and an observed 28h during a stacked flush makes that
  LUN's baseline ineligible for a later KEPT check.
- **At wake.** For `RDCUCL_RESUME_KEPT`, `uasMediumCheck` reads the same
  evidence for each open LUN before releasing any held I/O. Compare the
  snapshots with `UasIdMatch`. Every open LUN must pass within the phase
  deadline. Only then refresh
  the per-LUN records and release the hold. `RDCUCL_RESUME_SAME` releases
  the hold without another identity read.
- **Serial.** Read INQUIRY EVPD page 00h and skip pages it does not
  advertise. Choose VPD 80h if advertised and non-blank (zero length, all
  spaces or all NUL means absent), else VPD 83h if advertised and nonempty,
  else the USB iSerialNumber string. Record the source, length and complete
  payload. The same source and bytes must be present at wake. If no source
  is available, refuse retention. Read the USB string via `RdcuClDevInfo`
  and `RdcuClDevControl` (USB 2.0 sections 9.4.3, 9.6.1 and 9.6.7). Use the
  first advertised language, or 0409h if the language request is explicitly
  refused as unsupported. Read the language table and serial at most once
  per phase. Bound each request by the phase deadline. If
  `RDCUCL_Q_MAX_CONTROL` is below a descriptor's bLength, fail without
  comparing a prefix. A failed, malformed or truncated advertised VPD page
  makes the identity unreadable, as does a missing or unreadable USB serial
  when needed. An unsupported page 00h establishes absence of VPD.
  For page 80h use the length in byte 3 and ignore reserved byte 2.
  Page 83h uses both length bytes and permits zero-length designators
  within a complete payload (SPC-4 section 7.8).
  The display serial is unsuitable because it is truncated and sanitized.
  The bus separately requires a readable, unique USB serial.
- **Capacity and LBA 0.** The last LBA and block length must match. Use READ
  CAPACITY (10), with READ CAPACITY (16) for its overflow result, and the
  existing normalized capacity field. Read one complete logical block at
  LBA 0 with READ (10). Use CRC-32 (IEEE 802.3, reflected, init and xorout
  FFFFFFFFh) over the block bytes followed by the block length as four
  big-endian bytes. A block length outside 1 through 4096, a short read
  or a failed read makes the medium ineligible.
  Store the CRC and its validity with the capacity and serial evidence
  in the per-LUN `UAS_LUN_ID` (`u->Id` at sleep, the temporary comparison
  record at wake). Keep the block only in the internal read's scratch
  buffer. Extend the internal command path with a command-owned data buffer
  for a read that exceeds its 255-byte inline buffer. The ordinary command
  and recovery pools keep their current sizes. The pending command owns
  the data buffer through late completion after cancellation or timeout.
- **Medium presence.** RMB must match at both points. NOT READY / 3Ah
  at both points permits retention only if the serial identity matches.
  Presence at one point only, or indeterminate medium status, fails.
- **UNIT ATTENTION.** Keep the existing bounded retry behavior for 29h
  (power on or reset) and other UNIT ATTENTION. ASC 28h is sticky and fails
  the check even if a retry returns matching data. Check both snapshots.
- **Fixed LUNs.** Apply the same identity rule, including the LBA 0 check
  for every present medium, to RMB=0. This and the common identity rule
  are decided under the maintainers' standing instruction (question 1380).

## 3. Power and failure handling

Identity collection and hashing run in work context, with no class lock held,
inside the engine's existing serialized power turn. The LBA read uses the
same internal command path and deadline as the other identity commands.
Budget all added reads within `UAS_POWER_PHASE_MS` (30 s per suspend or core
wake check); the existing command limits and cancellation rules still apply.
Require a valid baseline and the final quiescence proof before answering
`QUIET | KEEP`. A missing baseline can still yield `QUIET` alone when the
engine proves the seal, so no WDM declaration is made.

The WDM `WH_RESUME_BOUND` remains a separate 30 s bus polling bound, before
the core's own wake check. A failed wake check takes the existing Dead path.
The engine returns `RDCUCL_E_GONE`, held requests complete with `NO_DEVICE`,
and the engine asks for the port cycle. The shared WDM host reports the failed
check. The class contract, bus exchange, retention settings and upper sides
continue to use their existing interfaces.

Under lane decision R3, UAS omits START UNIT and the becoming-ready wait
during capture. An unreadable stopped medium makes the baseline ineligible.
At wake, keep the existing READ CAPACITY (10) readiness loop: on NOT READY
with ASC 04h, issue START STOP UNIT once (START set, LOEJ clear), then
retry every 500 ms while the phase deadline permits. Cancellation ends the
check and closes admission. Bulk-Only's controller capture ordering,
distinct why code and suspend-time timeout handling belong to record 0094.

Lane decision R4, decided under the maintainers' standing instruction,
covers Bulk-Only's endpoint recovery and USB serial fallback after a STALL
on page 80h in record 0094. UAS uses its existing internal command
cancellation and transport recovery. A transport failure reading advertised
VPD does not establish absence.

Selective suspend does not help across standby. The bus refuses a
selectively suspended or wake-armed device with WHY_SUSPENDED. An eligible
UAS instance may keep its volume when each open LUN passes the wake check.

## 4. Readings required with the implementation

Enter each change to arrived decisions and records with its xHCI98 source
lines and reason in `scripts/arrival-uas/uas-ranges.json`. Update
`uas-engine-map.json` and run `uas_arrival.py`. Record 0006 marks the
departure from xHCI98 record 20, B6/B7, at the `UasIdMatch` entry.

**Host.** Extend `tests/host/rdcuastx.c` (`TestSuspend`, `TestResumeFail`)
and its fake UAS target (`rdcuasfk.c` and `rdcuasfk.h`) with independently
controlled RMB, VPD, capacity, LBA 0 bytes and sense. Exercise streamless
and streamed power paths. Make the positive test assert flush before the
baseline LBA read, `QUIET | KEEP` for an unchanged removable LUN with a
medium, and `KEPT` releasing a held request with the original data. This
must fail on the old engine. Every negative wake case must first assert
`QUIET | KEEP` for its valid sleep baseline, so the old blanket refusal
cannot pass it. Change the serial, capacity (including block length) and
LBA 0 bytes separately, then inject 28h with otherwise identical replies.
Each case must end the instance, complete the held request once with
`NO_DEVICE` and request a cycle. Fail a VPD read with no USB serial at sleep
and require no KEEP. Also test that wake fails after a valid VPD baseline
if the page read fails and no USB serial is available.

Cover 80h and 83h selection, reserved byte 2 on page 80h, a zero-length
page 83h designator, successful USB fallback, a truncated USB descriptor,
no identity source,
advertised VPD failure with a USB serial available, 29h retry, 28h at
sleep (including on the flush), both empty, insertion and removal, fixed
LBA mismatch, a 4096-byte block, oversized and short blocks, timeout, and
one failing LUN on a device with other matching LUNs. Exercise a stopped
LUN at capture without START UNIT, a fixed LUN becoming ready at wake
after START UNIT and the poll interval, and otherwise matching wake
evidence returned at the deadline. Keep the stacked and
`SAME` controls and check that an identity failure never releases held
requests for the old medium. Update the pure vectors in `rdcuastd.c` and a CRC vector shared with record 0094, and
require altered copies that omit the added checks to fail. Run
`scripts/test-uas.ps1` with MSVC 6.0 and Open Watcom 2. Keep the WDM host
exchange covered by `rdcuclwx.c` (`TestPowerResume`, `scripts/test-urbad.ps1`).
Run the front-end power ordering cases in `rdcuaswt.c`
(`scripts/test-uasfe.ps1`) and the storage front-end cases of record 0057
(`scripts/test-msfe.ps1`).

**Guest.** Use rdc-usb-windows `tests/guests/power` through the guest queue.
Run the Windows 7 S3 emulator grid with forced xHCI re-initialization
(`RdcUsbXhciResumeReinit=2`): QEMU `usb-uas` with the rig's
`--uas on|off` removable setting (RMB=1 and RMB=0), Bulk-Only retention
0 and 2 for the companion stick, and selective suspend 0 and 1. Each leg
records the reset, declaration and bus keep reason, wake verification,
old device removal events, uncached held-file readback and the running
program's mapped-file reads from the UAS drive. Read the removable leg on
the old image as a control for `NOT_QUIET` and old-volume I/O failure.
On the new image, an eligible unchanged UAS device should report VERIFIED,
retain the old volume and continue both probes. Record a selective-suspend
refusal separately when the device was selectively suspended or wake-armed.
Use record 0094's Bulk-Only expectations when that companion is staged.

Repeat the positive and fallback controls on XP SP3 when supported. The
rig currently lacks an XP `--uas` leg and a UAS option without a SCSI
serial. These leave the XP UAS leg and guest USB serial fallback unread. On Windows 98 Second
Edition check the IOS path with UAS startup, disk visibility and file
copy/readback, across the rig's power transition where supported. Record
any unavailable power transition as a gap. Record emulator observations in
`docs/testing/uas-front-end.md`.
