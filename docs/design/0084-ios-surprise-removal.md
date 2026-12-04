# Record 0084 - Hold IOS teardown during a surprise removal

Proposed. Questions 1431 to 1440 are decided under the maintainers'
standing instruction, pending an independent review. Task 5.9.

## 1. What was seen and read

A stick served by rdcumsc.sys and rdcumsio.pdr on Windows 98 SE was
pulled during a large copy. Windows displayed "Disk Write Error",
then exception 0E at IOS(01)+146E from VFAT(01)+9F4B, an exception
in VMM, or a black screen with an hourglass. Recovery did not follow.
The problem predates 0.1.2.0 and was seen on 0.1.1.0. A Windows ME
control also hung. ME normally binds a mass storage stick to its own
USBSTOR (docs/using/storage.md). Card readers and UAS disks can reach
this repository's IOS side on ME.

The Windows 98 SE IOS image (SHA-256 prefix bb133fb8edc9464f) ties
the DDB to a devnode below the USB device. CONFIG_REMOVE unconditionally
calls DEALLOC_DDB (04+0EBA), which marks the physical DCB removal-pending.
DESTROY_DCB (04+0F8D) broadcasts PEND_UNCONFIG before waiting for
submitted IOPs (01+189E). It then calls forced NotifyVolumeRemoval at
04+10A0 and frees the VRP at 04+10B0 through 04+10E3. A pending
physical DCB already makes IOS_SendCommand return 17h before calldown.

VFAT (fc8b16e9eb3af760) waits at 01+16AE for dirty buffers and
outstanding IOPs during unload. It keeps the volume linked and keeps
its VRP pointer at volume offset 14h. The lazy-write timer (01+9F4B)
can use that pointer after an open handle dirties data again.
VFAT builds ISP_CREATE_IOP at 01+B9A1 with size and delta read
from the VRP. IOS faults on the resulting IOP header store at
01+146E. A stale size may also explain the VMM fault. Exactly which
handle operation re-dirties a particular volume was not read.
ME has the same paths (IOS 05+0E79, 05+0F89 and 05+0F99, VFAT
01+CBCC and 01+CCE9, IOS faulting store 01+186E).

VFAT 01+9C5C tests the buffer owner mask for its text-mode message.
No port status can suppress that message. Statuses 14h, 15h, 1Ah
and 1Bh set the FAT hard-error flag, which can cause another write.
Voltrack (5be4506487a10210, 04+0A2A) holds 18h, 19h and 20h for
its insert-disk prompt, another possible stall. The current port
ignores PEND_UNCONFIG and may retry for 100, 500 and 1,000 ms or
re-arm a piece's IOS timeout up to 90 s before IsLeft closes it.

xHCI98's run 43 section 43.69 and run 44 q35 follow-up recorded
mid-copy pulls on Windows 98 SE with NUSB 3.3's USBSTOR. The IOS
exception there was at 01+156B with voltrack 01+0267 in the report.
That project attributed it to Windows 98 IOS and left the gap open.

## 2. Drain and hold

Take the notice only for this port's matching physical DCB, using
the UNCONFIG match, and skip a boot record kept by RdcuMsWdBootKeep.
Mark it draining while the side's lock is held. Claim the waiting,
given and registered ingress IOPs, including a retry pause, and
take the record's interlocked ingress queue. Keep FIFO within
each unit at ingress and give units turns at DPC ingress. IsTake,
submission and retry admission check the mark. Answer 17h
(IORS_NO_DEVICE) through IsAnswer. New ingress checks the mark.
A timeout AEP can claim a held IOP immediately without re-arming.
Callbacks run outside the side lock.

The drain uses the terminal claim from record 0079, sections 9.2
and 9.8. Completion, the watchdog, the timeout AEP and IsLeft
share the same locked claim. Only the claimant can answer IOS.
For a given IOP the claim closes the launch gate, unlinks the IOP
and detaches any outstanding private block before unlocking. A
late completion returns only the block. An expiry already claimed
before the mark keeps its timeout answer. The watchdog keeps its
deadline for other units. A removal claim starts neither retries
nor timeout recovery. An IOP already dequeued for dispatch or claimed
by completion has one running owner, which checks the new state
before further submission or retry. A private submission admitted
before the mark can still reach the core. The unit interface has
no per-request cancellation. Normal core and adapter teardown
return those private blocks, including KEPT handling.

The AEP's call count keeps the record alive while it waits. The
draining flag stays set through UNCONFIG, UNINITIALIZE and child
removal. Only a successful fresh INITIALIZE can reopen a unit that
still stands. IsLeft closes the unit and the existing sweep still
requires the child, DCB, unit, callback and block references to end.

Read the associated letter set as DESTROY_DCB does, following
DCB_next_logical_dcb and checking DCB_cAssoc and DCB_drive_lttr_equiv.
Include an associated letter on the physical DCB itself. These
fields are in the packed DCB_COMMON of the Windows 98 DDK
src/block/inc/DCB.H, at 10h, 46h and 14h. Both Windows 95 and
Windows 98 IFSMGR.INC list QueryVolumeRemoval at zero-based index
4Fh. IFS.H gives IFSMgr device id 40h. Use INT 20h service
0040004Fh with the zero-based drive as a DWORD on top of stack,
caller cleanup, EAX result. IOS's own orderly query path calls it
this way (98 SE IOS 01+24F3). The non-forced entry (98 SE IFSMgr
91f8fb987c468b41, 04+48F6, ME 04+47D6) returns nonzero with open
files and neither prompts nor closes them. Zero means the volume
was unloaded or the slot was already empty. The later forced
notification finds the empty slot. The direct call avoids another
PnP query broadcast.

Poll only drives still busy, about once a second. Return at once
if there are no associated drives or every query succeeds. Log once
after 60 s and keep holding until every drive passes. The AEP and
the query or wait hold no side lock. Use the side's existing
non-alertable kernel timed wait on an unsignalled event, with a
relative one-second timeout and no busy loop. The IOS event context
has previously been read at PASSIVE_LEVEL in the system VM (the
critical shutdown event is separate). IOS takes no lock across
this broadcast and can deliver timer AEPs or receive calldowns
while it is outstanding. The static reading cannot establish the
CONFIG_REMOVE thread or whether CONFIGMG or NTKERN hold a lock that
Windows, the copy program or VFAT's completion events need. The
guest must establish that the kernel wait yields the needed work.

The diagnostic port trace gives unit, DCB and drive mask at start,
each changed query result, the 60 s note and release, with counts
for the drain and for subsequent 17h answers during the hold. The
60 s note goes through the common log, which also writes to E9 in
the diagnostic build. Only a passing query releases the hold.

## 3. Transport loss and the reading owed

USBD_STATUS_DEVICE_GONE or a deleted device maps through the URB
adapter to RDCUCL_E_GONE. The unit core translates it to
RDCUMS_S_NO_DEVICE, with RDCUMS_S_KEPT for a transfer still owned
below. UAS passes the engine's no-device answer through its unit
adapter and maps a gone submit or missing engine to no device. RdcuMsIpStatus maps both to 17h without retry. A refused
submission from an offline unit also returns 17h. An ambiguous
device-not-responding failure stays on the present-device path
until loss is known. Once draining or closed, the final IOS answer
is 17h even where the present-device answer would have been a
hard error or a voltrack prompt. The storage and UAS images share
the side. NT answers and present-device retries keep their rules.

Windows can still display its own Disk Write Error messages. The
copy fails, and the drive letter stays until the copy program closes
its files. Plug and Play removals and arrivals are expected to queue
behind the held removal. Shutdown should close programs first.
Task 5.9-R reads these effects on Windows 98 SE and ME against
0.1.1.0, including repeat pulls, a replug and hashed copy, Explorer
and other drives usable, a second arrival delayed and delivered,
shutdown with the copy program open and release on program close.
Read the traces for the hold and the absence of 18h, 19h and 20h
after loss. VFAT's old volume remains on its list and its remount
path can read the old VRP (98 SE VFAT 01+768D). The replug reading
must cover this risk.

R3 would keep a DCB alive using a persistent root-enumerated
devnode, with continued inquiry answers and removal only after
the orderly query succeeds. It needs cross-repository installer
and topology work. If the guest proof shows the hold stalls more
than PnP, the maintainers decide R3.

R3 was not pursued (maintainers): the Windows ME pull-during-copy hang (issue 0076 in rdc-usb-windows) points to Windows ME's own removal path, with the hold draining and releasing correctly.
