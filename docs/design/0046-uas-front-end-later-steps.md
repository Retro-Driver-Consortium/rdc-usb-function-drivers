# 0046 - The UAS WDM front end's later steps: the engine's queue hold, a drive's own settings, the serial, pass-through and SMART, and the units on Windows 98 and ME

Roadmap task 0.11 later moved the UAS folder to `src/class/uas`; the `src/basic/uas` paths below name that folder in the earlier layout. See `docs/testing/layout-move.md` for the path-only move and its readings.

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The independent review asked for by that decision checked the design and agrees. The record was written before its code; sections 2 to 6 made, built and read on the build host. Guest readings under task 4.7-R cover section 4's bus policy answer, the device limit and all five registry notes. Section 7 is made by record 0047.** Nine questions, roadmap 1018 to 1026, each decided under the maintainers' standing instruction by its recommended option, recorded as delegated and not as the maintainers' pick; an independent review read the record and its fixes are written in (the kept lifetime of a pass-through, the INF's forms for 98 and NT, the serial kept by each unit's device, the needs of section 7's step). Sections 2 to 6 are made with this record (section 1 lists the files); section 7 (task 4.6) is designed here and made in record 0047.

**Roadmap:** task 4.3, the later steps record 0037, section 10, lists; task 4.5, its front end's half (record 0030, section 2.9); task 4.6, its design (record 0030, section 2.10; question 562).

## Decided

- **Record 0030** (questions 594 to 599): the image `rdcuas.sys` with the UAS core, the front end and, on 98 and ME, the storage upper side of record 0027 (595, 596); the pure W rows by the range map, token for token (598); a drive's settings from the device's own key, the notes written back there, Windows's own `MaximumTransferLength` read and not written (599).
- **Record 0037** (questions 696 to 705, 926 to 929, 965 to 968): the first step, made; its section 10 lists what this record does: pass-through and SMART with their W rows and the unit devices named for their access check, the B rows, a drive's settings, the power entries, the serial, the engine's queue hold in place of the front end's, record 0027's side on 98 and ME.
- **The UAS engine's interface** (`src/basic/uas/rdcuasif.h`, record 0012, section 8): `RdcuUasHoldLun` and `RdcuUasReleaseLun` (deferred or work context, never waiting) with `RDCUUAS_RF_PAST_HOLD`, and the class table's two settings read once inside `Attach` by `RdcuClConfigGet` (the engine's fourth and fifth sub-steps, questions 651 to 655 and 749 to 755); an ATA PASS-THROUGH for a drive set so, or one the drive has refused on its unit since the unit was opened, answered by the engine with no device contact.
- **The WDM host** (`src/adapt/rdcuclwh.h`): `RdcuClWhCreate` takes the values the front end read for each of the class table's settings, in order; `RdcuClWhCall` runs a function of the front end's on the executor, between two work entries, with no other work entry of the instance beside it (question 775).
- **Question 562** (decided, confirmed by the maintainers): on 98 and ME the same side as storage's, over the request the UAS core is to give in the unit core's form, compiled into the UAS image as well.
- **The WDM front ends are at WDM 1.0** and import only what both editions of Windows 98 export (`AGENTS.md`); every value a driver reads is written by its installation file and documented in `docs/using/` (`AGENTS.md`).
- **The maintainers' standing instruction** (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name), under which questions 1018 to 1026 are decided.

### What was read

- **This repository** at `38ea927` (`wt/batch17`, class batch 17): records 0030 (whole), 0034 (sections 2.3, 2.12), 0037 (whole); `src/basic/uas/rdcuasif.h` (whole), `rdcuasfd.c`, `rdcuaspd.c`, `rdcuasfe.h`, `rdcuasfm.c`, `rdcuas.inf` (whole); `rdcuasxp.c` 3170-3190 (the settings read) and 4585-4600 (the settings table); `src/adapt/rdcuclwh.h` (whole); `src/include/rdcuclle.h` 160-200 and 360-395 (`RdcuClDevInfo`, `RdcuClDevControl`) and 539-545 (`RdcuClDevQuery`); `src/adapt/rdcuclaw.c` 1006-1023; `src/basic/storage/rdcumswd.c` 277-339 (the settings read), `rdcumswd.h`, `rdcumsis.h`, `rdcumsib.h` (whole), `rdcumsun.h` 1-210, `rdcumsco.c` 835-885 (the transport's selection); `scripts/arrival-uas/uas-ranges.json`, its rows of class W and B and its edits; `scripts/imports/rdcuas.imports`, `rdcuas.amd64.imports`, `win98-first.exports`, `win98-second.exports`; `docs/using/uas.md`.
- **xHCI98** 3.6.0.0, commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5` (the candidate `candidate/xhci98/uas` and the clone): `uas_iu.c` 958-1650 and `uas_iu.h` 343-560 (pass-through and SMART); `test/test_uas.c` 969-1793, 1794-1892 (`test_no_ata`) and 2261-2301 (`main`); `uas_pdo.c` 120-185 (`UasPdoCreate`, the named unit device), 200-296 (the ids with the serial, the capabilities), 660-725 (the device property with the serial), 755-1263 (device control, pass-through, SMART and their finish); `uas_fdo.c` 160-250 (`uasReadSerial`, the notes) and 680-700 (the start's order); `uas_mem.c` 95-140 (`UasLockBuffer`); `src/uas/xhciuas.inf` (SHA-256 `b5e19afb7a7bb0b325deb6e1fead13805341713bb8cf6df852c265e2da393455`), whole.
- **Not read:** Windows' own `disk.sys`, `classpnp.sys` and `cdrom.sys` (what they send is taken from the candidate's handling of it); the kits' `ntddscsi.h` beyond the values named in section 6, which are taken from WDK 7.1 where the Windows 2000 DDK lacks them; any guest.

## 1. What this record makes

| File | What |
|---|---|
| `src/basic/uas/rdcuaspd.c` | The queue's hold given to the engine (section 2); pass-through and SMART (section 6); the unit devices named on NT (section 6.3); the serial in the ids, the capabilities and the device property (section 5) |
| `src/basic/uas/rdcuasfd.c` | The settings read and given to the WDM host (section 4); the serial read on the executor (section 5); the front end's held lists gone from its stop |
| `src/basic/uas/rdcuasfe.h` | The records and extensions as the above need them |
| `src/basic/uas/rdcuasfm.c` | `RDCUUAS_RF_PAST_HOLD` mapped from the SRB part's plan |
| `src/basic/uas/rdcuaswp.c`, `rdcuaswp.h`, `rdcuasdc.c` | Pass-through and SMART arrived by the range map; `uasBytes` and `uasClear` given external linkage by a pinned edit (section 6.1) |
| `tests/host/rdcuastw.c` | Their vectors arrived; `test_no_ata`'s pass-through lines as a function of their own |
| `tests/host/rdcuaswt.c`, `tests/host/uaswdm/` | The front end's suite: the hold, the settings, the serial, pass-through, SMART, the names |
| `tests/host/rdcuastf.c` | The bypass flag mapped |
| `scripts/arrival-uas/uas-ranges.json`, `scripts/test-uas.ps1`, `scripts/test-uasfe.ps1` | The rows and edits; the suites' links; the altered copies |
| `scripts/imports/rdcuas.imports`, `rdcuas.amd64.imports` | The new imports, each in both Windows 98 lists for x86 |
| `src/basic/uas/rdcuas.inf`, `docs/using/uas.md` | The two settings written and documented |

## 2. The queue's hold (question 1018)

Record 0037, section 7, made the front end hold a locked unit's new requests itself until the engine had its hold, and named the difference: a request the engine had accepted before the lock ran ahead of the class driver's bypass commands. The engine now has the hold (`RdcuUasHoldLun`: from its return no request of the unit is started unless it carries `RDCUUAS_RF_PAST_HOLD`, those accepted before it included; `RdcuUasReleaseLun` lifts it; a flush, a close or an abort of a held request ends it as any queued one; `rdcuasif.h`).

`SRB_FUNCTION_LOCK_QUEUE` calls `RdcuUasHoldLun` and `SRB_FUNCTION_UNLOCK_QUEUE` `RdcuUasReleaseLun`, each in the caller's context (both may be called in deferred context and never wait) inside the function device's count of calls, the SRB answered `SUCCESS`, `INVALID_REQUEST` for `RDCUCL_E_PARAM` and `NO_DEVICE` with no instance; an `EXECUTE_SCSI` whose plan has `PastHold` (the SRB's `SRB_FLAGS_BYPASS_LOCKED_QUEUE`) carries `RDCUUAS_RF_PAST_HOLD` (the field map, `rdcuasfm.c`); every other request goes to the engine as before. The front end's held lists, its `Locked` flag and their endings at a flush, a close, a stop and a removal are removed: the engine ends a held request at its flush (`RdcuUasFlush`), its close (`RdcuUasCloseLun`, which also lifts the hold) and its detach. `ABORT_COMMAND` finds its victim in the unit's list of requests the engine holds, held or not, and gives it to `RdcuUasAbort` on the thread, which ends a request still queued `ABORTED` inside the call. Section 7's difference is closed: a request accepted before the lock no longer runs ahead of a bypass command sent after it.

**Power** (record 0037, section 10, "the power entries"): made by record 0037, section 15, the engine's `Suspend` and `Resume` called through the WDM host from the function device's power path; nothing changes here.

## 3. Which request is whose

The unit's list of requests the engine holds (`UAS_PDO.Active`) now carries SRBs and pass-through requests alike; a record says which (`UAS_CMD.Kind`). `ABORT_COMMAND` names an SRB (`NextSrb`), so it matches only records of kind `EXECUTE` whose SRB it is, and an abort with no `NextSrb` is answered `ABORT_FAILED` at once.

## 4. A drive's own settings (questions 1019 and 1020)

The engine reads `RdcUsbUasNoAtaPassThrough` and `RdcUsbUasFastReset` by `RdcuClConfigGet` once inside `Attach`; the front end passed no values, so every drive started with both 0 (`docs/using/uas.md` says so).

**Question 1019:** at each start, before `RdcuClWhCreate`, the front end opens the device's own key (`IoOpenDeviceRegistryKey` on the bus's device object with `PLUGPLAY_REGKEY_DEVICE`, `KEY_READ`: the devnode's hardware key on 98 and ME, its `Device Parameters` key on 2000 and later), reads each of the class table's settings by its name as a `REG_DWORD`, or a `REG_BINARY` of 4 bytes as a Windows 98 INF may write one (the storage front end's `WdReadOne`, `rdcumswd.c`), takes the setting's default for a value absent or of another form, and gives the values to `RdcuClWhCreate`, which copies them and holds each to its range; with no memory for the values the host takes every default, and a key that does not open reads every default. `rdcuas.inf` writes both values 0 in the hardware sections, with `FLG_ADDREG_NOCLOBBER` so that a value set by the user is kept over a reinstall: `[Uas.Dev.HW]`, which 98 and ME read, as a `REG_BINARY` of four bytes (flags `3`, `00,00,00,00`), the form Windows 98's INF engine takes for a number; `[Uas.Dev.NTx86.HW]` and `[Uas.Dev.NTamd64.HW]` as `REG_DWORD` (`0x00010003`, `0`). `HKR` in a hardware section is the key `PLUGPLAY_REGKEY_DEVICE` opens, on NT the `Device Parameters` key, as xHCI98's INF writes its own two values there for its driver to read with the same call (`xhciuas.inf`, `[Uas.Dev.NTx86.HW]`, and `uas_fdo.c` 377-404; inferred from those, not read on a running system here; the installed values are a guest reading, section 8). `docs/using/uas.md` documents both values with what the driver does with each. `IoOpenDeviceRegistryKey` and `ZwQueryValueKey` are in both Windows 98 lists.

**Question 1020:** the drive's own transfer limit (Windows's `MaximumTransferLength` under the `usbstor` key) and the five notes written back (`RdcUsbUasCommandBytes`, `...CommandSource`, `...CommandStatus`, `...DeviceLimit`, `...DeviceLimitWhy`) come with the B rows (record 0030, section 2.6: `uas_iu.c` 749-828 and `uas_iu.h` 205-262, the transfer policy and the device's own limit on the bus's private interface; telemetry 704-748 already arrived separately), not here: the limit's arithmetic (`UasDeviceLimit`) and the notes' values sit in that range with the bus's policy answer, and record 0030 has them arrive together by the range map. Until then the front end reads neither, writes no note and offers the engine's largest command (`RdcuUasLunInfo`'s `MaxTransfer`) as the adapter's `MaximumTransferLength`, as it does now; `docs/using/uas.md` says so.


**Made (1020, 1240):** the remaining policy B ranges arrived in
`rdcuaswp.c` and `rdcuaswp.h`, with their vectors in `rdcuastw.c`, by
`scripts/arrival-uas/uas-ranges.json`; telemetry was already arrived.
The bus's policy numbers and exact 48-byte layout are held in the pure
`rdcuasbp.h`, shared by `rdcuasbr.h`. Task 4.5 initially asked after
selection, when the engine and the adapter could already enforce 64 KiB.

**Changed by the maintainers (1240, task 4.7):** Both `rdcuas.sys` and the
UAS path of `rdcumsc.sys` use the same UAS policy code. The WDM adapter
calls it once it has the device and configuration descriptors, before
the first select. The policy helper asks `IOCTL_RDCU_TRANSFER_POLICY`
and reads `Control\usbstor\VVVVPPPP\MaximumTransferLength` by VID/PID.
`UasPolicyValue` starts at 64 KiB and keeps it if the policy request is
unsupported, refused, malformed or failed. A valid answer gives the bus
size up to 2 MiB. `UasDeviceLimit` accepts a four-byte REG_DWORD from
65535 to 2097152 only with a valid bus answer and rounds to the nearest
4 KiB with ties upward. This size replaces the bus size when accepted.

C is the smallest of that result, the engine's 2 MiB capacity and the
adapter's 2 MiB ceiling. On the I/O Supervisor side the existing VMM
probe holds C at 64 KiB. The answer is used for the configuration and
alternate selects, the lower edge's maximum-transfer query and pipe
admission, including the streamed data pipes. The engine applies the
same bound to a command, and reports it to the upper side. The storage
unit core uses it for UAS read/write splitting, without applying the
Bulk-Only command cap or its error retry at 64 KiB. The I/O Supervisor
keeps its 64 KiB buffer and scatter/gather bound. The legacy NT virtual
SCSI port has one untargeted capability query: it reports the largest C
of its active UAS targets, or its existing port limit when none are
active. Each UAS target uses its own C when splitting requests.

Read against xHCI98 3.6.0.0, commit
`044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`: `src/uas/uas.h`,
`uas_iu.h`, `uas_iu.c`, `uas_fdo.c`, `uas_streams.c` and `uas_pdo.c`.
The policy and the VID/PID override precede select. The resulting
command size is given to each pipe and to the class driver, and the
stream setup keeps its separate limit on the number of streams.

Read the host policy and notes with bus and device cases, both selections
and the maximum-transfer query, streamed transfers at C and above it,
the engine's request limit, and UAS splitting on the storage host. Use
the WDM image builds and both Windows 98 import lists. Task 4.7-R holds
the guest readings.

The internal request has two bounded waits of 5 s with cancel between
them. Request, reply, event and IRP are in an independent nonpaged
allocation, using the telemetry completion's lock and ownership handoff;
an unanswered cancel leaves that allocation to its late completion.
The status folds as the candidate's `uasAskPolicy`: success, unsupported
(`NOT_SUPPORTED` or `INVALID_DEVICE_REQUEST`), refused
(`INVALID_PARAMETER`), otherwise failed. `rdcuasbr.c` reports C, the
resulting source, and cumulative unsupported, malformed and transport
policy counts. A timed-out start query contributes a transport failure.

The five `REG_DWORD` notes are written with `KEY_WRITE` in the device's
own key, using the candidate's `uasNotePolicy` values and RDC names. The
command bytes note is C rather than the candidate's P, because C is the
size actually given to the drive's callers. Source and request NTSTATUS
are kept separately from the raw device value (zero when absent or not
four bytes) and its reason. A key that does not open writes nothing.
The three registry imports are on both Windows 98 export lists.
[Task 4.7-R](../testing/uas-front-end.md#guest-readings-task-47-r) read the policy answer, the device transfer limit and all five registry notes. Task 4.5-R tracks the remaining settings and pass-through cases.

## 5. The serial (question 1021)

Record 0037, section 4, left the serial for a route that is the core's or the host's, the front end calling `RdcuClDevControl` from its start path being a second caller beside the engine.

The WDM host's route: after `RdcuClWhStart` has answered `RDCUCL_OK` and before the units are made, the front end runs one function on the instance's executor by `RdcuClWhCall`, which runs it between two work entries with no other beside it; the function reads the device descriptor's `iSerialNumber` (`RdcuClDevInfo`, byte 16) and, where it is not 0, the string descriptor of that index in language 0409h by one `RdcuClDevControl` (GET_DESCRIPTOR, USB 2.0 9.4.3; its length at most 255 and at most `RDCUCL_Q_MAX_CONTROL` where the adapter states it; 5 s), and keeps it as xHCI98's `uasReadSerial` does: each UTF-16LE character above 20h and below 7Fh as it is, any other as `_`, at most 127 characters. A device with no serial, a read that fails and a call the host does not run leave the serial empty and the start goes on. The serial is read at every start, and each unit's device takes a copy of it when it is made and keeps that copy for its life, with `UniqueID` decided by the copy, so that a unit kept across a restart keeps the ids and the uniqueness of its making (question 697) whatever a later start reads, a start whose read failed followed by one whose read succeeded included. With a serial, `UasBuildId` builds the instance id from it and the unit number (the candidate's), `UniqueID` is TRUE, and the storage device property carries it (`SerialNumberOffset`), as `uas_pdo.c` 200-296 and 680-723; with none, as now.

## 6. Pass-through and SMART (questions 1022 to 1024)

### 6.1 The rows (question 1022)

The W rows of record 0030, section 2.6, for pass-through and SMART arrive by the range map, token for token: `uas_iu.c` 958-980 and 999-1650 into `rdcuaswp.c`, `uas_iu.h` 343-560 into `rdcuaswp.h`; their vectors `test_uas.c` 969-1793 into `tests/host/rdcuastw.c`, with `main`'s calls (2282-2291); and the W lines of `test_no_ata` (1810-1813, 1817-1821, 1823-1824, 1845-1890) as a function of their own in `rdcuastw.c`, the lines they read of its D part (its CDB `ata16`, the sense wanted, the sense buffer and `n`) repeated by pinned edits, as record 0030's table has it. `uasBytes` and `uasClear` (`uas_iu.c` 981-998), which pass-through reads and which arrived in `rdcuasdc.c` as `static` (question 163), keep their one destination: a linkage edit of each definition line there makes them external, as `uasGet16`'s was (`ranges.py`'s linkage rule names them), and `rdcuaswp.c` declares them by an insert edit; one copy of each, so record 0030's "a second destination" is not needed. `rdcuastw.c` then links `rdcuasdc.c` and `rdcuasiu.c`.

### 6.2 The requests (question 1023)

Device control on a unit's device (`IRP_MJ_DEVICE_CONTROL`), after the checks the unit's other requests have (the unit present, not gone):

- **`IOCTL_SCSI_PASS_THROUGH`, `_DIRECT`, `IOCTL_ATA_PASS_THROUGH`, `_DIRECT`:** the header planned by `UasPtPlan` from the system buffer, the layout the 32-bit one on x86, and on amd64 the 32-bit one for a request a 32-bit process sent (`IoIs32bitProcess` asked only of a request whose `RequestorMode` is `UserMode`, as the candidate asks it), the 64-bit one for every other; the plan's largest data the engine's `MaxTransfer`; a refusal completed at once (`STATUS_BUFFER_TOO_SMALL`, `STATUS_INVALID_DEVICE_REQUEST` for a request not this driver's, `STATUS_INVALID_PARAMETER` otherwise, as `uas_pdo.c`'s `uasPlanStatus`); the output past the input zeroed, so that no pool byte the caller did not write goes back. The data of a buffered form is in the system buffer at the plan's offset. The data of a direct form is the caller's own address: taken only at `PASSIVE_LEVEL` in the thread that sent the request (a user's request) and with no MDL already on the IRP, else `STATUS_INVALID_DEVICE_REQUEST`; described by an MDL of the front end's (`IoAllocateMdl`) and locked with the request's mode (`MmProbeAndLockPages` inside a structured exception handler, `IoWriteAccess` for data in, the device writing the pages, and `IoReadAccess` for data out; its raise answered `STATUS_INVALID_USER_BUFFER`), and its system address taken as an SRB's is (`MmMapLockedPages`, record 0037, section 5, with the same stated cost). The command goes to the engine as an `RDCUUAS_REQ`: the plan's CDB, direction, length and timeout, the attribute simple, sense room 252 bytes, never past the hold. At its completion, unless it is answered `RDCUUAS_SRB_KEPT` (below), `UasPtResult` writes the outcome into the system buffer, the direct form's pages are unlocked and its MDL freed, and the IRP completes with `uasPassStatus`'s status and, on success, the bytes the plan returns.
- **`IOCTL_SCSI_MINIPORT`:** the envelope checked by `UasSiocCheck` (any other signature `STATUS_INVALID_DEVICE_REQUEST`, as an unknown control code); `SMART_GET_VERSION` answered by `UasSmartVersion` at once, or `STATUS_NOT_SUPPORTED` for a drive whose `RdcUsbUasNoAtaPassThrough` is 1 (read from `RdcuUasStats`), as Windows's own `usbstor.sys` answers a drive that takes no ATA command (the candidate's reason, `uas_pdo.c` 1128-1135); any other code planned by `UasSmartPlan` into an ATA PASS-THROUGH (16), its data in a buffer of the front end's, given to the engine, and answered at its completion by `UasSmartResult` and the envelope's reply fields.
- **The drive's settings and refusals** are the engine's (class D): a pass-through or SMART command for a drive set `RdcUsbUasNoAtaPassThrough` 1, or one the drive has refused on its unit, is answered by the engine (CHECK CONDITION with the sense) and its outcome written by the same `UasPtResult` or `UasSmartResult`, which the candidate's `uasPassLocal` used for the same answer.
- **Kept:** a completion that carries `RDCUUAS_SRB_KEPT` writes no result, unlocks no page and frees nothing: the IRP stays pending, with no cancel routine, its record, its MDL and locked pages, its SMART data buffer and the unit's and the function device's devices kept for the rest of the run, as an SRB's (question 704; `rdcuaspd.c`, `PdDone`), and the request is never completed again: no later flush, close or detach reaches it, the engine having answered it.
- **Flushed, closed, detached, aborted:** a pass-through or SMART command still queued or held in the engine is ended by a flush, a close or the detach with their status, which `UasPtResult` or `UasSmartResult` maps, and completes as any other answer; `ABORT_COMMAND` names SRBs only (section 3).

The engine refuses a request whose length is above its largest (`RDCUCL_E_PARAM`), as the plan already does with the same bound.

### 6.3 The access check (question 1024)

A program reaches a unit's device by opening a name. `IOCTL_SCSI_PASS_THROUGH` and its kin are defined with `FILE_READ_ACCESS | FILE_WRITE_ACCESS` (`ntddscsi.h`), so the I/O manager refuses them on a handle not opened for both; the candidate names its unit devices (`\Device\XHCIUAS<n>`) with `FILE_DEVICE_SECURE_OPEN` on NT so that the device's own security descriptor, the default of a named device (administrators and the system for write), is checked for a name below it too (`uas_pdo.c` 161-169). The disk class driver forwards a program's pass-through from its own device, whose security is the disk's.

On NT (not VMM, where no unit device is made) a unit's device is named `\Device\RdcuUas<n>`, n a count of the driver's run from 1, with `FILE_DEVICE_SECURE_OPEN`; a name already held moves to the next number, at most 64 tries, and with none to be had the device is made with no name, as at record 0037's step, and logged. The name takes the project's prefix (`AGENTS.md`, "Names"; a device name is not a file name, so 8.3 does not bind it).

## 7. The units on Windows 98 and ME (question 1025; task 4.6)

Question 562 has the storage upper side to the I/O Supervisor (record 0034's `rdcumsis.c`, `rdcumsip.c`, `rdcumsiv.c`, with the port driver file `rdcumsio.pdr` that class batch 17 adds) serve the UAS core's units, "over the request the UAS core is to give in the unit core's form". The side is written over the unit core's interface (`rdcumsun.h`): it takes each unit from the unit core's notices (`RDCUMS_WD_SIDE`'s `Arrived`, `Left`, `Changed`), reads it by `RdcuMsUnitInfo` (its medium, its capacity, its write protection, its generation), sets its poll (`RdcuMsSetPoll`) and sends `RDCUMS_REQ` requests by `RdcuMsSubmit`; the unit core makes the media work behind those (TEST UNIT READY, READ CAPACITY, the protection, the poll of a removable medium, the medium watch of record 0022). The UAS engine gives none of this: its units are a number and INQUIRY bytes, and its request is `RDCUUAS_REQ`. And the port driver file asks one named device (`\Device\RdcuMscIos`, `rdcumsib.h`) for the side's table, which the storage image holds.

Option (a): the unit core takes a third transport beside Bulk-Only and CBI, the UAS engine's upward interface: in `rdcuas.sys` under VMM, the front end binds the engine as now and attaches over it an instance of the unit core whose command path (`MscCommandD`, `rdcumsco.c`) sends each command as an `RDCUUAS_REQ` to the engine's unit and waits for its completion, so that the unit core's media work, generation, poll and notices serve the UAS units unchanged and the side takes them as it takes a Bulk-Only drive's; the side and the port driver file built into the UAS image a second time with a named device and port driver file of its own (`\Device\RdcuUasIos`, `rdcuasio.pdr`, from the same sources with the name a build define), so that a machine with both images has two port drivers, each asking its own image. A change of `rdcumsco.c` by the storage range map (`scripts/arrival/storage-ranges.json`, its pinned edits), with its record (record 0016's or its own), the unit core's suites over a fake engine, and the readings of task 4.6 on 98 SE and ME with QEMU's `usb-uas`. (b) a unit layer of the UAS core's own in the unit core's form (`RdcuMsUnitInfo`, `RdcuMsSubmit`, `RdcuMsSetPoll` over the engine), its media work written a second time; (c) the side written over `RDCUUAS_REQ` beside its unit-core form. **Recommended: (a)**: question 7's one shared CDB and logical-unit layer and question 562's "in the unit core's form", the side and the media work written once; (b) writes the media work twice, (c) the side twice.

**What (a) needs settled before its code,** each in the step's own record:

- **Attachment over an engine.** The unit core's `Attach` today parses a Bulk-Only or CBI interface, opens its pipes and discovers a range of unit numbers by GET MAX LUN (`rdcumsco.c` 2319-2406). The UAS form attaches over an engine instance already bound, opens no pipe, takes its units from `RdcuUasLunInfo`'s list (numbers that need not be consecutive, at most 8) with their INQUIRY bytes, and takes its largest transfer from `MaxTransfer`.
- **Status and sense.** The unit core's command path answers its own statuses (`MSC_*`) with 18 bytes of sense; the engine answers SRB numbers with up to 252. The map between them, the `KEPT` answer to `MSC_KEPT`, and the sense cut to 18 bytes are the step's.
- **Ownership.** Resets (the engine's own recovery and device reset; the unit core's reset entries left unused), power (the engine's `Suspend` and `Resume` through the front end, as now; the unit core's instance given neither, or both in order), the detach order (the unit core's instance detached before the engine's) and the hold (none from the side).
- **Two executors.** The unit core's instance runs its `Work` on its own WDM host's executor, which waits for each command it sends; the engine completes that command on its own executor. One executor serving both would wait for itself, so the unit core's instance is given a host of its own, with no lower edge of its own bound.
- **The port driver file and its children.** A second named device and a second port driver file are not enough: the side's child ids (`rdcumsib.c`, `RDCUMS\GenDisk` and `RDCUMS\GenCdRom`) and `rdcumsio.inf`'s bindings and `PortDriver` value name the storage image's port driver, and `rdcumsiv.c` holds the device name a second time. The UAS build takes its own child ids (`RDCUUAS\IosDisk`, `RDCUUAS\IosCdRom` or names the step chooses), its INF sections binding them to `rdcuasio.pdr` in `rdcuas.inf`, and every one of those names from one build define.

**Settled by record 0047** (questions 1048 to 1054), the step's own record: the items above, the stop's order among them changed (the engine stopped before the unit core's instance, record 0047, section 5), and the side's INF bindings an INF of their own, `rdcuasio.inf` (section 7).

Record 0047 implements section 7 with changes to the unit core and the port driver file. The [I/O Supervisor test record](../testing/uas-98-units.md) links the single-disk passes on Windows 98 SE and ME and names the remaining cases under task 4.6-R.

## 8. How it is checked (question 1026)

- **The arrival:** `uas_arrival.py check` (the rows, the edits, the linkage edits, every destination by C tokens) and `tests/host/rdcuastw.c` with the pass-through and SMART vectors as they arrived, by `scripts/test-uas.ps1`, MSVC 6.0 and Open Watcom 2, and the WDK 7.1 amd64 leg where it is given.
- **The field map:** `tests/host/rdcuastf.c`, the bypass flag both ways.
- **The front end:** `tests/host/rdcuaswt.c` over its kernel, whose engine now holds a unit's queue as `rdcuasif.h` says (a request accepted before the hold or after it waits, one past it starts, the release starts the held ones in order, a flush, an abort and a close end held ones), whose kernel has a device key with values (`IoOpenDeviceRegistryKey`, `ZwQueryValueKey`) and a control transfer answering a serial string (`RdcuClWhCall`, `RdcuClWhDev`, `RdcuClDevInfo`, `RdcuClDevControl` of the test's), and whose IRPs carry device controls: the lock and unlock reaching the engine, the bypass flag, an abort of a held request; each setting read, absent, of another type, of a 4-byte `REG_BINARY`, a key that does not open, the values given to the host; the serial read, absent, failed, a failed read then a successful one at a restart with the unit kept (its ids and uniqueness those of its making), in the instance id, the capabilities and the device property; each pass-through form planned, refused, its direct buffer locked for writing or reading by its direction and unlocked, its lock raising, at an IRQL above passive, from another thread, the 32-bit and native layouts chosen by the request's origin, its result written, flushed, closed, kept (no result, no unlock, nothing freed, the devices kept through the unit's and the function device's removal); SMART's version, with the setting, an envelope of another signature, a plan refused, a command completed; the unit devices named, a name held, no name to be had. Altered copies of `rdcuasfd.c`, `rdcuaspd.c` and `rdcuasfm.c`, each of which must fail, in `scripts/test-uasfe.ps1`.
- **The WDM build:** `scripts/build-uasfe.ps1`, x86 and amd64, the imports held to `scripts/imports/rdcuas.imports` and `rdcuas.amd64.imports`, every x86 row in both Windows 98 lists.
- **Guest readings,** queued as jobs for the release round, none read with this record: on Windows XP and 10 with QEMU's `usb-uas` and a `scsi-hd` unit, a drive set `RdcUsbUasNoAtaPassThrough` 1 answering a program's ATA PASS-THROUGH itself and SMART's version not supported, a program's SCSI pass-through (INQUIRY) answered, the serial in the instance id; on 98 SE, 2000 and XP the two values the INF wrote read in the registry where the driver reads them (the hardware key on 98, `Device Parameters` on NT), which a host test with a fake registry cannot show. A later [Windows XP SP3 `uasf2` reading](../testing/uas-front-end.md#read-again-with-the-high-speed-fit-record-0052) covered the ATA refusal setting and its pass-through and SMART answers. Task 4.5-R tracks the remaining settings and pass-through cases.

## 9. Questions

Each is a question of `docs/roadmap.md` with the same number, decided under the maintainers' standing instruction (Decided): the recommended option taken, not a pick of the maintainers.

- **1018. The queue's hold** (section 2). (a) The engine's: `LOCK_QUEUE` and `UNLOCK_QUEUE` to `RdcuUasHoldLun` and `RdcuUasReleaseLun` in the caller's context, the bypass carried as `RDCUUAS_RF_PAST_HOLD`, the front end's held lists removed, an abort of a held request through `RdcuUasAbort`; (b) both holds, the front end's kept in front of the engine's; (c) the front end's alone, as record 0037, section 7. **Recommended: (a)**: the engine's hold also holds what it accepted before the lock, which closes record 0037's stated difference, and one hold has one set of endings; (b) keeps two places that end a held request, (c) keeps the difference.
- **1019. Where and how a drive's settings are read** (section 4). (a) At each start from the device's own key, `REG_DWORD` or a 4-byte `REG_BINARY`, the default for anything else, given to `RdcuClWhCreate`; the INF writes both 0 with `FLG_ADDREG_NOCLOBBER` in the hardware sections, a 4-byte `REG_BINARY` for 98 and ME and a `REG_DWORD` for NT; (b) as (a), read once at `AddDevice`; (c) as (a), the INF writing them over a user's value at each install. **Recommended: (a)**: question 599's key, read where the engine reads them (each `Attach`), so a changed value takes effect at the drive's next start, and a user's value survives a reinstall as in xHCI98's INF; (b) misses a change until the device is added again, (c) loses the user's value.
- **1020. The drive's own limit and the notes** (section 4). (a) With the B rows, as one range by the range map, the adapter's largest transfer the engine's until then; (b) the limit read now by code of the front end's own and the notes written from the engine's counters; (c) the limit read now, the notes with the B rows. **Recommended: (a)**: the limit's arithmetic and the notes' values are in the same range as the bus's policy, which question 598 has arrive token for token; (b) and (c) write that arithmetic anew beside the range that will arrive.
- **1021. The serial's route** (section 5). (a) On the instance's executor by `RdcuClWhCall` after the start and before the units are made, at every start, each unit's device keeping the copy it was made with and its uniqueness by that copy; (b) read by the front end's own control transfer before `RdcuClWhStart`; (c) no serial. **Recommended: (a)**: the host's route record 0037 asks for, with no caller beside the engine, and the ids kept across a restart; (b) needs a control route of the front end's outside the contract, (c) keeps `UniqueID` FALSE and a new instance at every port.
- **1022. The pass-through rows' arrival** (section 6.1). (a) By the range map as record 0030's table places them, `uasBytes` and `uasClear` made external in `rdcuasdc.c` by linkage edits and declared in `rdcuaswp.c`; (b) as (a), a second copy of the two in `rdcuaswp.c`, the map taught a second destination; (c) written new. **Recommended: (a)**: the token-for-token trace, with one copy of each helper and no change of rdc-usb-core's checker; (b) changes that checker, (c) loses the trace.
- **1023. The pass-through and SMART requests** (section 6.2). (a) Planned by the arrived pure part, the direct form's buffer locked under a structured exception handler at `PASSIVE_LEVEL` in the sender's thread, every command through the engine as an `RDCUUAS_REQ`, the drive's setting and refusals answered by the engine, a kept request held as an SRB's with no result written, nothing unlocked or freed and its devices kept; (b) as (a), the direct form refused; (c) as (a), the setting checked again in the front end before the engine. **Recommended: (a)**: the candidate's forms, every program's form served, the class D answers written once in the engine; (b) refuses what SMART and ATA tools send, (c) writes the setting's answer twice.
- **1024. The unit devices' names and the access check** (section 6.3). (a) `\Device\RdcuUas<n>` with `FILE_DEVICE_SECURE_OPEN` on NT, the next number for a name held, no name when none can be had; (b) no name, the access left to the class driver's device; (c) a name without `FILE_DEVICE_SECURE_OPEN`. **Recommended: (a)**: the candidate's rule, with the access checked against the named device's own security for an open of any name below it; (b) leaves a unit device reachable by its Plug and Play name with no check of its own, (c) lets an open below the name skip the check.
- **1025. The units on Windows 98 and ME** (section 7; task 4.6). (a) The unit core given a third transport over the UAS engine's upward interface, an instance of it attached over the engine in the UAS image under VMM, the side and its port driver file built into the image a second time with a device name, child ids, INF bindings and file name of its own, the unit core's instance on a host of its own; the attachment, status and sense, ownership and executors settled by the step's own record; (b) a unit layer of the UAS core's own in the unit core's form; (c) the side written over `RDCUUAS_REQ`. **Recommended: (a)**: question 562's "in the unit core's form", with the media work and the side written once; (b) writes the media work twice, (c) the side twice. Its code is a step of its own after this record.
- **1026. How this record is checked** (section 8). (a) The arrival's check and vectors, the field map's suite, the front end's suite with altered copies (the kept lifetime, the serial at a restart and the layouts among its cases), the WDM build with its import lists, the guest readings as queued jobs with the installed values read in the registry; (b) the build alone; (c) guest readings alone. **Recommended: (a)**: record 0037's form, every path a host can reach read before a guest.

## 10. Amendment to section 4

**Status: Agreed** (maintainers: "Agree").

Question 1240 puts commands up to 2 MiB in release 1. Both UAS front
ends choose the transfer size before selecting the interface, as
section 4 and the sized-bind notes in records 0031 and 0057 describe.
The adapter's ceiling and the engine's command capacity are 2 MiB.
The effective size follows a valid bus policy or its accepted
device override, with a 64 KiB fallback. The I/O Supervisor side
keeps 64 KiB.

The build-host reading recorded one 2 MiB streamed URB. Single xHCI
emulator readings recorded 1 MiB commands on Windows 2000, XP and 7.
Windows 98 Second Edition and ME reported a 64 KiB ceiling and
issued commands of up to 4 KiB in those readings. Keep the build-host
checks at 2 MiB and above the limit.

Task 4.7-R read the bus policy answer, the device limit and all five
registry notes. The RDC xHCI emulator traces showed completed 2 MiB
commands on Windows XP SP3 and Windows 7 after restart with the bus
set to 2048 KiB. The XP SP3 override run traced a completed 1 MiB
command with a 1 MiB device limit and the same bus setting. All three
runs passed the unbuffered content compare. The Windows 98 Second
Edition and ME repeats verified the 64 KiB ceiling and passed the
1 MiB I/O Supervisor copy and compare.
[UAS front-end test record](../testing/uas-front-end.md#the-2-mib-policy-and-command-trace).

Task 4.5-R tracks the remaining settings and pass-through cases.
The final round covers f2 on Windows XP SP3. The release 1 untested
list covers f1 on Windows XP SP3, f3 on Windows 98 Second Edition
and f4 on Windows 10 x64.

The Windows 95 OSR2 and Windows 98 First Edition ceiling checks and
the Windows NT 4.0 large-command reading are release 2 follow-ups over
RDC xHCI. [Release 2 readings](../testing/uas-front-end.md#the-2-mib-policy-and-command-trace).
