# 0025 - The SCSI command helpers: the command blocks the storage cores send, built, and the answers they read, decoded, in one place

**Status: Agreed under the maintainers' decision on design records used by shipped code (roadmap, "Decided"). The independent review asked for by that decision checked the design and agrees. The record was written with its code; host tests only.** Four questions, roadmap 546 to 549, each decided under the maintainers' standing instruction by its recommended option, recorded as delegated and not as the maintainers' pick. The helpers are made (`src/common/rdcuscmd.c`, `rdcuscmd.h`) with their host test (`tests/host/rdcuscmt.c`, `scripts/test-scsicmd.ps1`; `docs/testing/scsi-command-helpers.md`). No core is moved onto them by this record's change (section 3). Since section 7, the storage core builds its command blocks and reads its sense data by them, with five questions more, roadmap 783 to 787, decided the same way; task 2.2 ticked on its host tests.

**Roadmap:** task 2.2, its last part, the SCSI command helpers shared by the storage cores; the moves of the cores onto them under tasks 3.1, 3.4, 4.2 and 13.1 (section 3).

## Decided

- **`src/common` holds the code the drivers share** (`README.md`, "What this repository holds"; `AGENTS.md`, "Repository layout"), and task 2.2 names the SCSI command helpers among it.
- **A core includes no operating system's header and calls no operating system** (question 2, decided by the maintainers; `AGENTS.md`, "The rules that define this repository"), and is built by MSVC 6.0, the WDK 7.1 for amd64 and Open Watcom 2 (question 17).
- **The layouts come from the class specification, not from memory, and the section is cited** (`AGENTS.md`, "Coding style"): here SPC-4 (T10/1731-D) and SBC-3 (T10/1799-D). Where an earlier record or core here already cites a section of either, the same section is cited; elsewhere the command is named.
- **A command block never carries less than it was asked to:** the CD and DVD command set's change C4 ("no read count the command block cannot carry", record 0007) and the storage core's READ(16) and WRITE(16) split (record 0009, change S6).

### What was read

- **This repository** at `bfe659d` (`dev`): `src/basic/storage/rdcumsco.c`, its command blocks (CBI's command block reset 648, a SEND DIAGNOSTIC filled with FFh as CBI has it, and CBI's REQUEST SENSE 696, both the transport's; REQUEST SENSE 867, READ(16) and WRITE(16) for a block past 32 bits 1108, MODE SENSE(10) 1178 and 1535, READ(10) and WRITE(10) for (6) 1300, SERVICE ACTION IN(16) 1467, READ CAPACITY(10) 1494, MODE SENSE(6) 1551, TEST UNIT READY 1575 and 1899, SYNCHRONIZE CACHE 1707, PREVENT ALLOW MEDIUM REMOVAL 1824, START STOP UNIT 1826, INQUIRY 1874) and its readings of sense data (`SyncSense` 531-552, and the key and code read in place at 971-983, 1361, 1477, 1500, 1546-1558, 1592-1599, 1837-1838 and 1909-1910); `src/basic/cdrom/rdcucdco.c` and `rdcucdmc.c`, their command blocks (16, each built in place) and `RdcuCdSenseParse` (`rdcucdmc.c` 94-113); `src/basic/uas/rdcuasiu.c` (now `src/basic/uas/rdcuasiu.c`), the SENSE IU's sense data cut to what arrived (210-239); `src/common/rdcuscbk.c` and `rdcuscbk.h` (record 0022, section 9), the target's side.
- **WINUSB 1.4-pre**, by a search of its tree for files named after SCSI or sense data and for files that name `REQUEST_SENSE` or `0x72`: no module of SCSI command helpers; its `src/nt/src/usbmsc.c` (SHA-256 `495758339f9777e0825abf49a2bb7420f41ad75b9246448b61517cc3c38ed799`) sets the operation code of a block in place 10 times, as the storage core that arrived from WINUSB 1.4 does; its `src/nt/src/ntscsi.c` takes the blocks of SRBs and builds none of that form.

**Not read:** SPC-4 and SBC-3 are not in this tree (`docs/references/README.md` records none yet); the layouts written here are the ones the cores above already send and read, and the host test spells each block out byte for byte from them.

## 1. What each core does today

Each core builds its command blocks in place, byte by byte, and reads sense data its own way:

| Core | Command blocks | Sense data |
|---|---|---|
| Storage (`rdcumsco.c`) | 12 commands of SPC-4 and SBC-3 (READ and WRITE of one size counted as one) at the 14 sites named above, besides CBI's two, each in place | `SyncSense` reads fixed and descriptor format, bounds the fixed format by its additional sense length, reads FFh for a code not given, reads a response code of none of the four as fixed, and tells a deferred error; every other site reads `Sense[2] & 0x0F` and `Sense[12]` of a fixed-format copy |
| CD and DVD (`rdcucdco.c`, `rdcucdmc.c`) | 16 sites (10 and 6), each in place, most of them MMC's commands | `RdcuCdSenseParse` reads both formats, 0 for a code not given, does not bound by the additional sense length, and refuses a response code of none of the four |
| UAS (`rdcuasiu.c`) | sent in the COMMAND IU by the engine (task 4.2) | the SENSE IU's sense data passed up, its length cut to what arrived |
| Card readers (`rdcuscbk.c`) | decoded, as a target | built, as a target: three bytes of key and code |

So the two readings of sense data that exist disagree on three points: a code not given, the additional sense length, and a response code of none of the four.

## 2. The design

### 2.1 The module (question 546)

One module, `src/common/rdcuscmd.c` with `rdcuscmd.h` (names proposed, under task 0.7's rule), beside `rdcuscbk.c`: it includes no header of any system, uses no type of one and keeps every value to 32 bits, so the same text builds under each kit and the host tests, as `rdcuscbk.h` does. It sends nothing: a builder writes a command block into the caller's buffer and returns its length; a decoder reads an answer's bytes. How a block is carried (in a Bulk-Only wrapper, a CBI control transfer, a UAS COMMAND IU, or a host's SRB) stays the core's and its transport's.

Builders: TEST UNIT READY, REQUEST SENSE (with DESC), INQUIRY (standard or a vital product data page, a 16-bit allocation length), MODE SENSE(6) and (10) (DBD, page control, page and subpage), START STOP UNIT, PREVENT ALLOW MEDIUM REMOVAL, READ CAPACITY(10) and (16), READ and WRITE (10), (12) and (16), SYNCHRONIZE CACHE(10). Only the command's own bytes are written, every field the caller does not set 0, the control byte included.

Decoders: sense data (section 2.3); standard INQUIRY data (qualifier, type, RMB, version, response data format, the length the device holds); READ CAPACITY(10) and (16) (SBC-3, 5.15 and 5.16); the mode parameter header of either MODE SENSE, with the write protection bit (SBC-3, 6.4.1), and a walk to a mode page by page and subpage in both page formats.

### 2.2 Values a command cannot carry (question 548)

A builder refuses a value past its field: it returns 0 and leaves the caller's buffer as it was, so a caller that does not check the length sends nothing it did not ask for. Refused: an allocation length past 8 bits in REQUEST SENSE and MODE SENSE(6), past 16 in INQUIRY and MODE SENSE(10); a page past 3Fh, a subpage past FFh, a page control past 3; an INQUIRY page without EVPD; PREVENT past 1; an address past 32 bits in READ and WRITE (10) and (12), a count past FFFFh in (10) and SYNCHRONIZE CACHE(10); a size other than 10, 12 and 16. The helper never picks the size: the storage core keeps READ(10) for a device that refuses (16), and the CD core sends READ(12) where it chooses to.

### 2.3 Sense data (question 547)

`RdcuScmdSense` returns the format (fixed, descriptor, none, or a response code of none of SPC-4's four, read as fixed and said so), whether the error is deferred (71h, 73h), and the key, the code and the qualifier, each with a mark saying whether the device gave it. Fixed format: the key in byte 2, the code in 12 and the qualifier in 13, each given only where received and, once byte 7 is received, within the 8 plus the additional sense length bytes it says. Descriptor format: the three in bytes 1, 2 and 3, each given where received. A field not given reads 0 and its mark is clear, so a caller tells "not given" from any value, which neither FFh (a vendor-specific code) nor 0 (NO ADDITIONAL SENSE INFORMATION) does alone. A caller that wants the CD core's refusal of other response codes reads the format; one that wants `SyncSense`'s FFh writes it where the mark is clear.

### 2.4 The other answers

Each decoder reads only bytes received: INQUIRY needs its first 5, READ CAPACITY(10) 8 and (16) 12, the mode parameter header 4 or 8, or answers so (0, or `RDCU_SCMD_CAP_SHORT`) with every field 0. READ CAPACITY(10)'s last block FFFFFFFFh answers `RDCU_SCMD_CAP_NEED16` with both values still given, as SBC-3, 5.15, has the device say that READ CAPACITY(16) is needed. The mode walk ends at the received bytes or the mode data length, whichever is less, and finds a page only when every byte of it lies before that end; block descriptors reaching past it leave no page.

## 3. The steps (question 549)

1. **This change:** the module and its host test; no core touched. Every core's files are in another branch's hands at this change (record 0016's step 6 has `rdcumsco.c`; the UAS engine has `src/basic/uas`; the CD command set's harness reads the CD core), so a move here would collide with each.
2. **Each core moved onto the helpers in its own later change, every one of its suites the same before and after:** the storage core after record 0016's step 6 (task 3.1), its command blocks and its readings of sense data, `SyncSense` keeping its FFh for a code not given by writing it where the mark is clear; the CD and DVD command set (task 3.4), `RdcuCdSenseParse` kept as the caller's refusal of other response codes and its one difference, the additional sense length now bounding the fixed format, recorded with a case; the UAS engine (task 4.2), the sense data of its SENSE IU read by `RdcuScmdSense`. `rdcuscbk.c` stays as it is: it is the target's side.
3. **Task 2.2** stays open until the storage core's command blocks and sense data are made and read by the helpers, the task's words being helpers "shared by the storage cores"; it is then ticked on that change's host tests.

## 4. Tests

`tests/host/rdcuscmt.c`, run by `scripts/test-scsicmd.ps1` with MSVC 6.0 (C twice with `/Za`, once as C++), Open Watcom 2 and the WDK 7.1 for amd64: every builder's block byte for byte against the layout written out in the test, and every byte past it untouched; every refusal of section 2.2 with the block left as it was; sense data in both formats, deferred, cut short at each field, bounded by the additional sense length and not by an unreceived byte 7, a response code of none of the four, none; INQUIRY, both capacities and both mode headers whole and short; the mode walk in both page formats, a page cut short, a header cut short, a page of length 0, descriptors past the end. Then the altered copies of `rdcuscmd.c`, each a change the test must catch. Two guards have none: byte 7 of fixed-format sense data read only once received, and a page header's bytes read only before the end of the mode data. Each keeps a read within the bytes received and changes no answer (fewer than 8 bytes can never be cut by the additional sense length; a header cut short is never a page found), so no test of the answers can catch their removal. Host-only: nothing here runs in a guest.

## 5. What changes, what stays

New: `src/common/rdcuscmd.c`, `rdcuscmd.h`; `tests/host/rdcuscmt.c`; `scripts/test-scsicmd.ps1`; the test record; `scripts/build.ps1` runs the suite as one more host suite step. Unchanged: every core, `rdcuscbk.c`, the contract.

## 6. Questions

Each is also a numbered question of `docs/roadmap.md`, decided not by the maintainers' own choice but under their standing instruction, by its recommended option.

- **546. Where the SCSI command helpers live and what they are** (section 2.1). (a) One module in `src/common`, `rdcuscmd.c` and `.h`, builders writing into the caller's buffer and returning the length, decoders over the bytes received, no system header; (b) helpers in each core's folder; (c) a layer that also sends each command over the contract's synchronous helper. **Recommended: (a)**: one text for every core and kit; (b) writes them once per core, which is what the task ends; (c) ties a block to one transport, where UAS carries it in an IU and a WDM host in an SRB. Decided: (a).
- **547. What a field of sense data the device did not give reads as** (section 2.3). (a) 0, with a mark per field saying whether it was given, the fixed format bounded by its additional sense length, a response code of none of the four read as fixed and said so; (b) FFh, as the storage core's `SyncSense`; (c) 0 with no mark, as the CD core's `RdcuCdSenseParse`, other response codes refused. **Recommended: (a)**: a caller tells "not given" from every value and keeps either core's rule on top; (b) and (c) each make one core's rule every core's. Decided: (a).
- **548. A value a command's field cannot carry** (section 2.2). (a) Refused: the builder returns 0 and leaves the block as it was; (b) cut to the field's width; (c) the helper picks a larger command. **Recommended: (a)**: a block never carries less than asked (record 0007's change C4, record 0009's change S6); (b) sends a shorter transfer than the buffer the caller holds; (c) takes from the cores a choice that depends on the device. Decided: (a).
- **549. When the cores move onto the helpers, and when task 2.2 is ticked** (section 3). (a) Each core in its own later change, its suites the same before and after; task 2.2 open until the storage core uses them; (b) task 2.2 ticked now, on the helpers and their host test; (c) the CD command set's sense decoding moved now. **Recommended: (a)**: the task's words are helpers shared by the storage cores, which none is yet, and every core's files are in another branch at this change; (b) ticks a sharing that has not happened; (c) collides with the CD harness's branch. Decided: (a).

## 7. The storage core on the helpers (section 3, step 2; questions 783 to 787)

Section 3's second step for the storage core: its unit core (`src/basic/storage/rdcumsco.c`) and its slot layer (`rdcumssl.c`) build their command blocks and read their sense data by `src/common/rdcuscmd.c`. Every changed line is an edit of `scripts/arrival/storage-ranges.json` with its reason (16 edits added, 19 earlier edits' texts changed; the range check 0 failures). Five questions, roadmap 783 to 787, each decided under the maintainers' standing instruction by its recommended option, recorded as delegated and not as the maintainers' pick.

### 7.1 The command blocks (question 783)

Built by the helpers, each the same bytes as before (test coverage is detailed in section 7.4):

| Where | Command | Builder |
|---|---|---|
| `MscRequestSense` | REQUEST SENSE, 18 bytes, DESC 0 | `RdcuScmdRequestSense` |
| `CbiSenseStatus` | CBI's REQUEST SENSE after a command with no completion interrupt, in a 12-byte block whose 6 bytes past its own are 0 (UFI 1.0, 4.11) | `RdcuScmdRequestSense` |
| `MscAttachLun` | INQUIRY of the standard data, 36 bytes; TEST UNIT READY, over INQUIRY's block | `RdcuScmdInquiry`, `RdcuScmdTestUnitReady` |
| `SlotPoll` | TEST UNIT READY | `RdcuScmdTestUnitReady` |
| `SlotCapacity`, `SlotCapacityRead` | READ CAPACITY(10); READ CAPACITY(16), 32 bytes | `RdcuScmdReadCapacity10`, `RdcuScmdReadCapacity16` |
| `SlotWriteProtect` | MODE SENSE(10), then MODE SENSE(6) where (10) is refused: current values of every page, 192 bytes | `RdcuScmdModeSense10`, `RdcuScmdModeSense6` |
| `RdcuMsFlush` | SYNCHRONIZE CACHE(10) of every block, IMMED 0 | `RdcuScmdSyncCache10` |
| `RdcuMsRemove` | PREVENT ALLOW MEDIUM REMOVAL with removal allowed; START STOP UNIT with LoEj 1 and Start 0 | `RdcuScmdPreventAllow`, `RdcuScmdStartStop` |
| `UnitExecute` | a host's READ(6) or WRITE(6) built anew as READ(10) or WRITE(10), its 21-bit address and its count | `RdcuScmdReadWrite` |
| `ModeSense6As10` | a host's MODE SENSE(6) to a unit that is not a disk built anew as MODE SENSE(10): the host's DBD, page control and page, its subpage not carried, as before | `RdcuScmdModeSense10` |
| `SlotReadWrite` | READ(16) or WRITE(16) for a block past FFFFFFFFh, the host's byte 1, group number and control byte copied in after the builder, as before | `RdcuScmdReadWrite` |
| `ReadBlocks` (the slot layer) | the partition read's READ(10) | `RdcuScmdReadWrite` |

Left as they are: CBI's Command Block Reset (`CbiResetRecovery`), the transport's own block filled with FFh (CBI 1.1, section 2.2), which no helper builds; a host's own READ or WRITE (10), (12) or (16) that `SlotReadWrite` splits, its address and count written into the host's block and its other bytes kept, as a host's command is sent as the host made it; and the sense data the core and the slot layer make as a target (`UnitSense`, `SetSense`), the target's side, as `rdcuscbk.c` is (section 3).

### 7.2 The sense data (question 784)

`SyncSense` decodes by `RdcuScmdSense` and writes FFh where its mark says a code or a qualifier was not given, as section 3 has it: every answer the same (both formats, the fixed format bounded by its additional sense length, a deferred error FALSE). Every other place the core read a sense key or an additional sense code read bytes 2 and 12 of the fixed format in place, as WINUSB 1.4 did; each now reads them by `SenseKey` over `RdcuScmdSense`, of the bytes received (`SenseLen`, which `MscRequestSense` sets from at least 8 and at most 18 bytes, or `got` in `CbiSenseStatus`): `CbiSenseStatus`, `CompleteFromDevice`, `UnitExecute`'s rule for a refused lock or eject, `SlotCapacityRead`, `SlotCapacity`, `SlotWriteProtect` (twice), `SlotPoll`, `RdcuMsRemove` and `MscAttachLun`; the slot layer's trace line too. Two answers change, each a departure from WINUSB 1.4 with its cases (section 7.4):

- **Sense data in descriptor format** (SPC-4, 4.5), which `SyncSense` already read, is read by its own layout: its key from byte 1 and its code from byte 2, where byte 2 was read as the key and byte 12 as the code.
- **A code past the fixed format's additional sense length** is not given and reads 0, which no code compared here is; byte 12 was read whatever the length said.

A deferred error is read as any other by `SenseKey`, as before. Fixed-format sense data whose additional sense length reaches byte 12 gives the same answers as before.

### 7.3 Refusals, the build and task 2.2 (questions 785 to 787)

Each value the core gives a builder is a constant of its own or bounded where it is made (a 21-bit address and a count of at most 256 for READ(6), an allocation length of at most 259 for MODE SENSE(10), a block past FFFFFFFFh in the sixteen-byte form, which takes every value), so no builder refuses one, and the length a builder returns is not read. The slot layer's partition read takes its count from its caller: a count past FFFFh, which was cut to its low 16 bits, is refused and read as a failed read (section 2.2); the partition reads ask one block, or at most what the slot layer's buffer of 16 KB holds, so no test reaches the refusal.

`src/common/rdcuscmd.c` is its own unit, linked wherever the core is built here: the storage suites (`scripts/test-storage.ps1`), the Bulk-Only proof (`scripts/test-urbad.ps1`), the NT side's suite, whose slot layer build includes `rdcumssl.c` (`scripts/test-msnt.ps1`), both images of `scripts/build-msfe.ps1` (the x86 image had it already, for the I/O Supervisor side) and the storage harness (`tests/storage/run_storage.py`). rdc-usb-dos builds the core from this repository at the commit its `src/dos/class.commit` names; its build lists `src/common`'s files by name, so its change that moves that commit past this one adds `rdcuscmd.c` to them.

Task 2.2 is ticked on this change's host tests (section 3, step 3; question 549): its last part, the SCSI command helpers shared by the storage cores, is used by the storage core, as by the storage upper side to the I/O Supervisor (record 0034). The CD and DVD command set and the UAS engine move onto them under tasks 3.4 and 4.2, each in its own change.

### 7.4 Tests

Host-only: the blocks a device takes are the same, so a guest reads nothing new of them, and the two departures need sense data in descriptor format or cut short by its length, which the host tests give and no guest reading is planned for. The storage suites (`rdcumstr`, `rdcumstw`, `rdcumstl`, `rdcumsct`, `rdcumslu`, `rdcumsts`, `rdcumste`) and the Bulk-Only proof (`rdcumsbw`) give the same answers before and after the change, as they stood, and so does the NT side's `rdcumsnt`, which builds the slot layer (`scripts/test-msnt.ps1`). `tests/host/rdcumste.c` then reads the change: its device model keeps every command block it takes and fails a chosen command with sense data of the test's own. Every block of section 7.1 but READ(16) and WRITE(16) is read byte for byte (each passes on the code before this change too); READ(16) and WRITE(16) past block FFFFFFFFh are read by `rdcumstl.c`'s checks of their operation code, address, count, byte 1, group number and control byte. Sense data in descriptor format is read at each place of section 7.2 but the slot layer's trace line, which no test reads, each case answering otherwise on the code before this change; a code past the fixed format's additional sense length at the attach's wait and at a host's failed read, so too; and a flush refused with its code past the additional sense length still reads that code and its qualifier as FFh, as `SyncSense` did. Then the altered copies of the changed code, under GCC, MSVC 6.0 and Open Watcom 2. `docs/testing/scsi-command-helpers.md` has the counts.

### 7.5 Questions

Each is also a numbered question of `docs/roadmap.md`, decided not by the maintainers' own choice but under their standing instruction, by its recommended option.

- **783. Which command blocks of the storage core the helpers build** (section 7.1). (a) Every SCSI command block the unit core and the slot layer build of their own, CBI's REQUEST SENSE included, and the blocks built anew from a host's (READ(6), WRITE(6), MODE SENSE(6) as (10), READ and WRITE (16)), the host's fields the builder does not take copied in after; a host's own block, CBI's Command Block Reset and the sense data made as a target left as they are; (b) the unit core's own commands alone, the blocks built from a host's left in place; (c) every block, a host's own rebuilt from its fields. **Recommended: (a)**: every SCSI block the core makes is made in one place, with its bytes unchanged; (b) leaves three blocks built by hand; (c) drops the fields of a host's block no builder takes (flags, group number, control byte). Decided: (a).
- **784. How the storage core reads sense data** (section 7.2). (a) Every reading by `RdcuScmdSense`, of the bytes received: descriptor format by its own layout, a code past the fixed format's additional sense length not read, `SyncSense`'s FFh kept, a deferred error read as before by each; (b) `SyncSense` alone moved, the other readings left at fixed-format bytes 2 and 12; (c) every reading by `RdcuScmdSense`, a deferred error now ignored everywhere. **Recommended: (a)**: one decoder for the core, and the two answers that change are the ones bytes 2 and 12 gave wrongly; (b) keeps two readings of one sense data that disagree; (c) changes what a deferred error does in places record 0004 did not decide. Decided: (a).
- **785. A value a builder could refuse** (section 7.3). (a) The core's values fit by construction, the length not read; the slot layer's partition read, whose count is its caller's, refuses a count past FFFFh as a failed read; (b) every length checked, a refusal answered as an error; (c) nothing checked anywhere. **Recommended: (a)**: a check that no value can reach adds code no test can read; (b) adds such checks at every place; (c) sends a block of zeros, TEST UNIT READY, with a read's data length where a caller's count is too large. Decided: (a).
- **786. How `rdcuscmd.c` reaches the builds of the core** (section 7.3). (a) Its own unit, added to each build of the core here; rdc-usb-dos's build list given it by rdc-usb-dos's own change that moves its class commit; (b) included as text by `rdcumsco.c`; (c) the helpers copied into the core. **Recommended: (a)**: one object for each image, as `rdcuclut.c` is; (b) builds it twice in the x86 storage image, which links it for the I/O Supervisor side; (c) is the copy the helpers end. Decided: (a).
- **787. Whether task 2.2 is ticked now** (section 7.3). (a) Ticked on this change's host tests, as question 549 (a) has it, the CD and UAS cores' moves left to tasks 3.4 and 4.2; (b) left open until every storage core uses them. **Recommended: (a)**: question 549, confirmed by the maintainers, ties the tick to the storage core's use; (b) reads a condition question 549 did not set. Decided: (a).
