# 0033 - Power in the class-driver contract: what Suspend answers and what Resume is told

**Status: Agreed by the maintainers' answer to roadmap question 1341. Written before its code, made with it in the same branch: `rdcuclen.h`, the MIDI and serial cores' entries and their suites (section 3); the UAS engine's power entries written to it by their own change (record 0012, section 14, step 4, the fourth sub-step; roadmap questions 651 to 655; `docs/testing/uas-engine.md`).** A change of `src/include/rdcuclen.h`, the entries' header, under the contract's one draft mark (`RDCUCL_CONTRACT_DRAFT`, record 0002, section 11). Four questions, roadmap 647 to 650, each decided under the maintainers' standing instruction by its recommended option, recorded as delegated and not as the maintainers' pick; an independent review to check them.

**Roadmap:** task 4.2, the UAS engine's power entries (record 0012, section 14, step 4, the sub-step after the device reset), and task 4.3, whose record names this change as a prerequisite of the front end's power path (record 0030, section 2.1, item 4). It answers record 0002's open choice 7.

## Decided

- **Power between the UAS core and its front end** (record 0012, question 125, decided under the maintainers' standing instruction): the engine's sleep steps and wake check as `cls_suspend` and `cls_resume` in the core; the bus's resume requests (withdraw, declare, query, report) in the WDM front end, sent between those entries from what `cls_suspend` answered; no `dev_request` in the lower edge. Record 0012, section 8: `cls_suspend` answers "whether quiescent with every identity one the wake check could pass", and `cls_resume` is given "the host's hint whether the layer below kept the device across the sleep"; "A host without power management calls neither."
- **A change of the contract needs a design record here** (`AGENTS.md`, "How work is done"), and the repositories that build the cores are updated with it. Neither rdc-usb-windows nor rdc-usb-dos binds a class table yet (read: no `RDCUCL_CLASS` in their `src` at their `dev`), so the change is this repository's alone.
- **The entries' contexts** (record 0002, section 4; `rdcuclen.h`): every entry but `Deferred` in work context, outside every lock, one at a time for an instance, each free to wait.

### What was read

- **This repository** at `de093b8` (`dev`) and on `wt/clsnext20`: `src/include/rdcuclen.h` (the class table, 140-190); record 0002, sections 3, 4 and 7 (open choice 7); record 0012, sections 8 and 15 (question 125); record 0030, sections 2.1 and 2.3; the class tables and their power entries: `src/class/midi/rdcumden.c` (`MdSuspend`, `MdResume`, 1128-1157; the table 1404-1411), `src/class/serial/rdcusrcl.c` (`SrSuspend`, `SrResume`, 190-207; the table 208-212), `src/basic/hid/rdcuhdco.c` (2041-2045), `src/basic/storage/rdcumsco.c` (2402-2406), `src/basic/uas/rdcuasxp.c` (`RdcuUasClass`), `tests/host/rdcuclth.c` (`SampleClass`) and `tests/host/rdcuclhs.c` (`Class`, `Other`), the last five giving `NULL` for both; the suites that call the two entries, `tests/host/rdcumdte.c` (`TestSuspend`) and `tests/host/rdcusrte.c`.
- **xHCI98** 3.6.0.0, commit `044021d0178de83f8c6b0818bc3aa1ecc10cc2f5`, in `candidate/xhci98/uas`: `uas_xport.c` `UasEngineSleep` (3773-3893), `UasEngineWake` (3922-3941), `uasMediumCheck` (3945-3969) and `uasWakeWorker` (3980-4088); `uas_iu.c` `UasWakeDecide` (936-956) and `uas_iu.h` its answers (333-337); `uas_fdo.c` `uasWakeDone` and `UasFdoPower` (928-980).

The first readings were on the build host. Section 4 records the later guest readings.

## 1. What the contract has, and what it lacks

`rdcuclen.h` declares `void (*Suspend)(RDCUCL_INST *inst)` and `void (*Resume)(RDCUCL_INST *inst)` (188-189), each may be `NULL`, with the note that which of them a host without power management calls, and what a resume keeps, is record 0002's open choice 7. Two cores give them: MIDI (`MdSuspend` pauses, settles and cancels every pipe, so every transfer has ended when it returns and none is submitted until `MdResume`) and serial (`SrSuspend` suspends, settles and quiets every port; `SrResume` resumes each, restoring its line state). HID, storage and UAS give `NULL`.

Neither entry says anything back, and `Resume` is told nothing. xHCI98's power path needs both:

- **The sleep phase** (`UasEngineSleep`): the hold (the pump starts only internal commands), the drain of every command within 30 s (`UAS_POWER_PHASE_MS`), each logical unit's identity read (unless a hold from an earlier sleep still stands, 3806-3817) and its cache flushed by SYNCHRONIZE CACHE (10) (3854); it then declares to the bus that the drive may be kept across a re-initialization of the controller only when the drain ended, the hold is not a stacked one, every identity is one the wake check could match, every flush was answered (GOOD, or CHECK CONDITION, counted as refused), the deadline has not passed, and, in one hold of the lock with the declaration's seal, nothing of the engine's is in flight (3840, 3871-3889).
- **The wake check** (`uasWakeWorker`): after the system's return to the working state has completed below (`uasWakeDone`), the declaration withdrawn, the bus asked until its pass has ended, and its answer decided by `UasWakeDecide` (class B, the front end's): `UAS_WAKE_RELEASE` (the bus has no resume state, or nothing was declared), `UAS_WAKE_SAME` (the bus's epoch is the one last verified: not re-initialized), `UAS_WAKE_CHECK` (kept across a re-initialization: every unit's identity read again and compared, `uasMediumCheck`), `UAS_WAKE_FAIL` (the query failed, the bus's pass failed, or ran out of the deadline; a refused withdrawal too, 4016-4023). Released, the held requests start; failed, the engine is Dead, its requests fail `NO_DEVICE` and the port is cycled (4064-4085). The outcome goes to the bus's log (report), and a check that passed records the bus's epoch as verified (4051-4058).

With question 125 the decision of the declaration and the reading of the bus's answer move to the front end, so the front end needs from `cls_suspend` whether it may declare, and `cls_resume` needs from the front end which of the bus's answers came; the front end then needs from `cls_resume` whether the device is still the instance's, for its report and its verified epoch.

## 2. The design

### 2.1 What Suspend answers (question 647)

**Proposed:**

```
ULONG (*Suspend)(RDCUCL_INST *inst);

#define RDCUCL_SUSPEND_QUIET  0x00000001UL
#define RDCUCL_SUSPEND_KEEP   0x00000002UL
```

Each bit is proven at `Suspend`'s return, not at some step before it. `RDCUCL_SUSPEND_QUIET`: every transfer of the instance has ended and none will be submitted until `Resume`, `Detach` or a later `Suspend`; a core that cannot prove it (a drain or a flush that ran out of time, a command still the layer below's) answers 0. `RDCUCL_SUSPEND_KEEP`, given only with `QUIET`: the instance may be kept across a re-initialization of the layer below, because its `Resume` checks, when told `RDCUCL_RESUME_KEPT` (section 2.2), that the device is the one it had; until that `Resume` the instance starts nothing that would reach the device (the seal). Any other bit is reserved, 0. A host may keep a device across a re-initialization only for an instance that answered `KEEP`; how it does so is the host's and its bus's (on rdc-usb-windows's bus, the declaration).

The UAS core answers `QUIET | KEEP` where xHCI98 declares, after the same proof in one hold of the lock (3871-3889); `QUIET` where a final proof of the same kind finds nothing in flight and nothing admitted but it would not declare; and 0 where the drain did not end or that proof fails. A later `Suspend` ends the earlier answer's promise at its entry: as xHCI98's stacked hold lifts its seal and sends the new phase's flushes (3806-3812, 3854), the core may reach the device again, and the host takes only the new answer. The counts of flushes answered and refused, which xHCI98 puts in the declaration's value, are the engine's counters, read through the UAS core's own interface (`RdcuUasStats`), not the contract's.

Amended by [record 0078](0078-uas-removable-resume-identity.md) (maintainers' D2).
The original xHCI98 rule failed the identity check for a removable LUN with
a medium. Record 0078 permits that LUN to qualify for KEEP on a strong
identity and adds the LBA 0 check for every present medium, fixed included.

### 2.2 What Resume is told, and what it answers (question 648)

**Proposed:**

```
RDCUCL_STATUS (*Resume)(RDCUCL_INST *inst, ULONG hint);

#define RDCUCL_RESUME_SAME    0UL
#define RDCUCL_RESUME_KEPT    1UL
#define RDCUCL_RESUME_LOST    2UL
```

The host chooses the hint from what it knows of the whole hold that `Resume` ends, not from the last `Suspend`'s answer alone: a host that declared during the hold keeps that state across a stacked sleep, as xHCI98 keeps `BusKnown`, `WithdrawOk` and `DeclareTried` (3820-3827), and maps its bus's answer as below.

- `RDCUCL_RESUME_SAME`: nothing below says the device was re-initialized while kept: the host has no word from its bus, nothing was declared to be kept during the hold (and its withdrawal was taken), or the bus says the device was not re-initialized. The core releases what it held. xHCI98's `UAS_WAKE_RELEASE` and `UAS_WAKE_SAME`.
- `RDCUCL_RESUME_KEPT`: the device was kept across a re-initialization of the layer below. The core checks that it is the device it had (the UAS core: every unit's identity read again and compared) before releasing. xHCI98's `UAS_WAKE_CHECK`.
- `RDCUCL_RESUME_LOST`: the layer below did not bring the device back as it was (its pass failed or ran out of time, or a withdrawal was refused). The core ends the instance as a failed device reset does (record 0012, section 4.7, step 5: its requests failing, the cycle owed by `RdcuClDevReset` of kind `RDCUCL_RESET_CYCLE`). xHCI98's `UAS_WAKE_FAIL`, a refused withdrawal included (4016-4023).
- Any other value is taken as `RDCUCL_RESUME_LOST`.

The answer: `RDCUCL_OK` when the instance runs on (released, or checked and released); `RDCUCL_E_GONE` when it does not (the check failed, or `LOST`), the instance then taking no request until the host detaches it. One exception, stated in the header: a core that never answers `KEEP` may resume the same way whatever the hint and answer `RDCUCL_OK` (section 2.3, question 649). A host that keeps a record of a check that passed (rdc-usb-windows's verified epoch) updates it only on `RDCUCL_OK` after `KEPT`.

### 2.3 The MIDI and serial cores (question 649)

**Proposed:** their `Suspend` answers `RDCUCL_SUSPEND_QUIET`, which each already makes true before it returns (section 1), except while a transfer of the instance is kept (`RDCUCL_E_KEPT`, by the suspend's cancel or before: the MIDI core's `AnyKept`, a serial port's `KeepMem`), when the layer below may still reach it and the answer is 0, at this and every later `Suspend`; and never `KEEP`, since neither checks that a device kept across a re-initialization is the one it had; their `Resume` does what it does now whatever the hint and answers `RDCUCL_OK`. A device lost below shows to them as it does today, by their transfers' ends and the host's detach. No behaviour of either changes; their suites call the entries in the new form and check the answers.

### 2.4 Which calls a host makes (question 650)

**Proposed**, the first half of open choice 7:

- A host without power management calls neither entry (record 0012, section 8).
- `Resume` is called only after a `Suspend` of the same instance.
- `Suspend` may be called again before `Resume`, as a second sleep with no wake check between (xHCI98's stacked hold, 3806-3817); the earlier answer's promise ends at its entry, and the core answers it from the hold that still stands, with its own proof.
- `Detach` may follow a `Suspend` with no `Resume` (a device removed while asleep); the core's `Detach` ends what the hold kept as it ends everything else.
- Neither is called inside another entry of the same instance (as every work entry, `rdcuclen.h`), and neither once the detach has begun.

The second half, what a resume keeps, is sections 2.1 and 2.2: the core says whether it may be kept, the host says whether it was.

## 3. What changes, what stays, and how it will be tested

Changes: `src/include/rdcuclen.h`, the two entries' types and comment, the five constants; `src/class/midi/rdcumden.c` and `src/class/serial/rdcusrcl.c`, the entries' new forms (section 2.3); `tests/host/rdcumdte.c` and `tests/host/rdcusrte.c`, the calls in the new form with their answers checked; record 0002's open choice 7 and record 0030's section 2.1, item 4, pointing here. Stays: every other entry; the tables giving `NULL` (HID, storage, UAS, the test tables), whose initializers do not change; the lower edge and the services; the UAS engine, whose power entries are the next change of record 0012, section 14, step 4, written to this record.

Tested on the build host: `scripts/test-contract.ps1` (the fake host and its tables), `scripts/test-midi.ps1` and `scripts/test-serial.ps1` with MSVC 6.0 and Open Watcom 2, with their broken copies, the MIDI and serial suites checking `Suspend`'s answer and `Resume`'s answer under each hint. Host-only: no host of the contract runs in a guest yet, so nothing of this is visible in one.

Read, with the change made, by each script with `-Rebuild` on the build host, with MSVC 6.0 and Open Watcom 2, single readings: `scripts/test-contract.ps1`: `rdcuclth` 953 checks, `rdcuclnt` 1,647, `rdcucltl` 323, `rdcuclct` 1,497, 0 failures, no build warning, 192 of 192 broken copies caught on each; `scripts/test-midi.ps1`: `rdcumdte` 8,857 checks, `rdcumdtu` 6,826, `rdcumdtp` 461,436, 0 failures, no build warning, 104 of 104 broken copies caught on each (`suspend-quiet-kept` new) and 28 of 28 in `rdcumdtu`; `scripts/test-serial.ps1`: `rdcusrte` 1,236 checks, 0 failures, no build warning, 61 of 61 broken copies caught on each (`suspend-quiet-kept` new); and, for the tables that give `NULL`, `scripts/test-hid.ps1`, `scripts/test-storage.ps1` and `scripts/test-uas.ps1` with 0 failures and no build warning (`rdcuastx` 1,362 checks, 55 of 55 engine and 29 of 29 decision broken copies caught on each). `rdcumdte` with gcc 15.2.0 `-m32`: 8,857 checks, 0 failures, no warning. The MIDI and serial readings were taken at the commit that adds the kept case and its broken copies; the contract, HID, storage and UAS readings at the record's first commit, before the later changes, which touch their files only in `rdcuclen.h`'s comments. The MIDI suite runs `TestSuspend` once with each hint, `SAME`, `KEPT` and `LOST`, checking the answer and the transfers resumed after it, and gives `LOST` in its race scenarios; the serial suite gives the hints `SAME`, `KEPT` and `LOST` in turn at each resume; both suites keep a transfer at the suspend's cancel and read 0 from two suspends.

## 4. The WDM power path

The maintainers' answer on completing the WDM path (maintainers: "real fix")
is to carry out the decision above. The shared WDM executor returns the two
class entries' answers. The UAS function driver and the storage driver's
UAS path use the answer on their existing power workers, before sending the
power-down IRP below. A core that does not promise KEEP makes no bus request.

The WDM front ends share the bus exchange over the bound device. It uses
the resume state request in rdc-usb-windows's src/include/rdcu_xfer.h
(commit 7d527575819211146c48fc6e114d79774ed6e282). A withdrawal before the
declaration establishes support and the epoch before sleep. Under
roadmap question 1334 the request must
recognize a bus that does not supply a resume answer. The IRP starts with
STATUS_NOT_SUPPORTED. A stack that returns that status,
STATUS_INVALID_DEVICE_REQUEST, STATUS_INVALID_PARAMETER, or
success without writing the request's status has supplied no answer.
Without a successful declaration, the hint is SAME. The bus owns removal
of any function it drops.

After the successful wake below, the worker polls an acknowledged
declaration until the bus is running, fails, or reaches the 30 s polling
deadline. It leaves the declaration in place while the bus can still use
it, then withdraws it before it releases the core's seal. An unchanged
epoch gives SAME, a changed epoch gives KEPT, and a failed query, failed
bus state, expired deadline or refused withdrawal gives LOST. The LOST
path asks the core to cycle the port, which clears the bus's mark. The core
alone compares the unit identities and accounts for a lost device. Its
identity check has its own 30 s bound, so the two phases can take up to
60 s plus the time to finish outstanding bus requests, withdraw and
report. REPORT carries the outcome constant in Value as the bus header
defines it, after the core returns.

The UAS function worker takes a wake that has completed below in both
power states before forwarding a queued power-down. The next sleep then
has its own Suspend and declaration.

The calls can wait at PASSIVE_LEVEL with no spin lock held. The workers
serialize the exchanges with their power steps. The UAS function driver
withdraws any outstanding declaration after joining its worker, and
storage withdraws as its worker exits. Both finish withdrawing before
detaching the engine, with no Resume.

The host checks cover both class entries' answers, bus request order, an
unchanged and a changed epoch, unsupported completions, a failed
declaration, a failed bus state, a failed query and the polling bound.
The front-end tests check declaration before forwarding and withdrawal
before detach, including a sleep queued behind a completed wake.
The UAS engine checks the identities on the KEPT path.

### Guest readings

The original guest-reading gate was recorded as follows.

The record stays Proposed (maintainers: "it stays Proposed unless every leg the record requires has passed").
One required guest reading keeps the UAS unit across controller
re-initialization. The other leaves the epoch unchanged. Both must
suspend and resume through the WDM host. Read the declaration before sleep, the epoch and bus
report after wake, and data I/O before and after wake on the kept unit
(task 4.3-R).

The maintainers confirmed the gate (maintainers: "The records stay proposed until those pass").

The later answer to question 1341 (maintainers: "Accept hibernation result")
agrees this record and closes task 4.3-R on the S4 evidence below.

Single S4 emulator readings on Windows XP SP3, Windows 2000 SP4,
Windows Vista and Windows 7 passed the kept-unit path across controller
re-initialization. Each bus accepted WITHDRAW and DECLARE before sleep,
then WITHDRAW and REPORT VERIFIED after wake. VERIFIED establishes a
RUNNING QUERY reply with a changed epoch and a successful unit identity
check. The StoreJet traces show the identity commands completing before
new file I/O. Both file readbacks matched their source in each run.

Question 1341 accepts S4 with the unchanged-epoch S3 wake still listed
in the [release 1 test gaps](../testing/untested-release-1.md). The S3 reading would
show an accepted declaration before sleep, then a RUNNING QUERY reply
at the declared epoch, REPORT SAME and matching kept-unit I/O across
wake. The saved S4 traces omit QUERY and the numeric epochs. See
[the task 4.3-R readings](../testing/uas-front-end.md#guest-power-readings-task-43-r)
for the controller, StoreJet and disk evidence.

No emulator fixture keeps xHCI state across S3. The
[fixture evidence](../testing/uas-front-end.md#unchanged-epoch-wake)
records absent S1 support, refused or unavailable S3 entry in the
guests, and the xHCI cold reset on the S3 wake path. The reading needs
(maintainers: "a physical machine with a state-retaining xHCI and
working S3, or an emulator model that keeps xHCI state on wake").

## 5. Questions

Each also in `docs/roadmap.md`, "Open questions", decided there under the maintainers' standing instruction.

- **647. What Suspend answers** (section 2.1). (a) A word of flags, `RDCUCL_SUSPEND_QUIET` and `RDCUCL_SUSPEND_KEEP`; (b) a `BOOLEAN`, whether the device may be kept; (c) an `RDCUCL_STATUS`. **Recommended: (a)**: a host can tell an instance that has stopped from one that may also be kept, and a later bit costs no change of type; (b) gives no answer for a host that only needs to know the instance is quiet, and (c) gives a status where no failure is meant.
- **648. What Resume is told and answers** (section 2.2). (a) `RDCUCL_STATUS Resume(inst, hint)`, the hint `SAME`, `KEPT` or `LOST`, answering `RDCUCL_OK` or `RDCUCL_E_GONE`; (b) a `BOOLEAN` kept and no answer, the host reading the outcome from the core's own interface; (c) the hint as a new query of the lower edge the core asks. **Recommended: (a)**: the three hints are the three things a core does differently (release, check, end), the answer is what the front end's report and verified epoch need, and the hint is the host's knowledge from its bus, which question 125 keeps out of the lower edge; (b) loses the failed case and puts a kind's interface in the host's power path, and (c) adds to the lower edge what rdc-usb-dos would have to answer.
- **649. The MIDI and serial cores** (section 2.3). (a) `Suspend` answers `QUIET` only (0 while a transfer is kept); `Resume` as now whatever the hint, answering `RDCUCL_OK`; (b) `KEEP` too; (c) `LOST` taken as a failed device reset. **Recommended: (a)**: it changes no behaviour of two cores whose readings stand; (b) promises a check neither makes, and (c) adds logic their records did not design.
- **650. Which calls a host makes** (section 2.4). (a) A host without power management calls neither; `Resume` only after `Suspend`; `Suspend` again before `Resume` allowed; `Detach` after `Suspend` with no `Resume` allowed; (b) every `Suspend` paired with a `Resume` before any other entry, `Detach` included; (c) left to each core's record. **Recommended: (a)**: xHCI98 carries a stacked hold and a removal while asleep comes with no return to the working state, so (b) asks of a host what Windows does not give it, and (c) leaves a host unable to call a core it does not know.
