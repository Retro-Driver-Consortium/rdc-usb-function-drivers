# The card readers' first step, on the build host

What was run for design record 0022, section 9 (task 13.1), on the build host: no guest, no machine, no emulator, no card reader. Sources: this branch, at the working files' bytes (CRLF):

| File | SHA-256 |
|---|---|
| `src/common/rdcuscbk.h` | `e1176036df4440dde3fb14afa12633949684b50fea6f4c8ea1424660fe63eb97` |
| `src/common/rdcuscbk.c` | `a4612ab6fab032d7a8cf8b4174fb37d41627a25ce229472b2be7882a95e4238f` |
| `src/basic/storage/rdcumscw.h` | `62f9d1bdaa72ae3a3de7ace3ab49ca9ac638327a338435c074d8bb5fb0f291d2` |
| `src/basic/storage/rdcumscw.c` | `6adf582f1568b7b34a34ceae036e38c462b500862b559950b19ce8302d77ef96` |
| `tests/host/rdcucrdt.c` | `c6975f24216b493dbc1b9ebf58ce2c50c66c33f34fe2a3ce6e5f88e118937de7` |

`scripts/test-cardrd.ps1`, one run, every leg built at the run:

| Leg | Result |
|---|---|
| MSVC 6.0 x86, C `/W4 /WX /Za /Od` | 95 checks, 0 failures |
| the same, C `/Za /O2` | 95 checks, 0 failures |
| the same, C++ `/TP /O2` | 95 checks, 0 failures |
| Open Watcom 2 `wcl386 -w3 -we -ox` | 95 checks, 0 failures |
| WDK 7.1 amd64 `/W4 /WX /O2` | 95 checks, 0 failures |
| altered copies (21 of `rdcuscbk.c`, 12 of `rdcumscw.c`), each built with MSVC 6.0 `/Za /Od` | 33 of 33 caught |

The length check against the test it replaces: `rdcucrdt.c` computes `SdScsi`'s test (`Len < cnt * 512` in 32 bits, WINUSB 1.4-pre `sdcard.c` 421) beside `RdcuScbkCheck`. That test passes 2^23 blocks into a buffer of 512 bytes and 2^23 + 1 blocks into 1,024 bytes, where the product wraps; `RdcuScbkCheck` refuses both, and lets 2^23 - 1 blocks into exactly their bytes go. This is a reading of the check and of a computation of the old expression, not of `sdcard.c`, which has not arrived.

The watch's queued requests: two requests stamped at generation 7 and run at 8 are both answered CHANGED, a look with the old stamp too, and a request stamped after the change runs; a request stamped at a generation older than one already told is refused. The altered copies `stamp-ignored` (the stamp not compared) and `stamp-at-run` (a stamp that is not the generation told) are among the 33.

Earlier runs: the first had two altered copies (`no-buffer`, `init-zero`) not built, each leaving a parameter unused, which `/W4 /WX` refuses; both were changed to keep the parameter read, and the next run gave 86 checks, 0 failures on every leg and 31 of 31 caught. The watch then took a request's stamp (record 0022, section 4), and the run above is the one after that change. The header `rdcumscw.h` was changed after that run in its comment alone (what the watch guarantees and what its host must add); its hash above is of the file as changed.

**Not read:** any system; the watch inside the storage core, which did not call it yet at step 1 (record 0022, section 10, step 2); any card reader, real or modelled.

## Step 2: the watch on the unit core

What was run for design record 0022, section 13 (task 13.1), on build hosts: no guest, no machine, no emulator, no card reader. Each script below was run once at each commit named (single runs). The MSVC 6.0, Open Watcom 2 and WDK 7.1 legs ran on the second build host, in a clone of this branch whose head was logged with each run (on the first host the scripts found no kit: `RDCU_MSVC6` not set and no `tools\` link); the GCC legs under WSL on the first. The logs are kept with the step's working files, outside the repository.

**At `ac2a433`**, the step as it stands but for wording (rdc-usb-core at `ff006f8`):

| Script | Legs | Result |
|---|---|---|
| `scripts/test-cardrd.ps1` | MSVC 6.0 C `/Za /Od`, C `/Za /O2`, C++ `/TP /O2`; Open Watcom 2; WDK 7.1 amd64 | 113 checks, 0 failures each; altered copies 39 of 39 caught |
| `scripts/test-storage.ps1 -Rebuild` | MSVC 6.0 and Open Watcom 2, each suite | `rdcumstr` 730, `rdcumstw` 269, `rdcumstl` 294, `rdcumsct` 5,851, `rdcumslu` 922, `rdcumsts` 279, `rdcumste` 272 checks, 0 failures and 0 build warnings each |
| `scripts/test-msis.ps1` | MSVC 6.0 C twice, Open Watcom 2, WDK 7.1 amd64 | `rdcumsit` 191 checks, 0 failures each; altered copies 66 of 66 caught |
| `scripts/test-msnt.ps1` | MSVC 6.0 C twice, Open Watcom 2 | `rdcumsnt` 2,714 checks, 0 failures each; altered copies 54 of 54 caught |
| `scripts/test-mswd.ps1` | MSVC 6.0 C twice, Open Watcom 2; WDK 7.1 amd64 | `rdcumswt` 1,084 checks (1,018 on amd64), 0 failures each; altered copies 61 of 61 caught |
| `scripts/test-urbad.ps1` | MSVC 6.0 (C twice, C++), Open Watcom 2, WDK 7.1 amd64 | `rdcuclwt` 561, `rdcuclwx` 240, `rdcumsbw` 356 checks, 0 failures each; altered copies 74, 47 and 8, all caught |
| `scripts/arrival/storage_arrival.py check` | - | `rdcumsco.c`, `rdcumssl.c`, `rdcumssc.h`: 0 differences; 296 edits; 0 failures |

**Earlier runs.** At `6dd0192`, before an independent review's two findings were fixed in `ac2a433` (signs of a change taken by READ CAPACITY(16), a second READ CAPACITY(10), MODE SENSE's 29h and the removal's commands, then not counted): the same scripts, `rdcumste` 265 checks, the arrival check 295 edits, every other count as above, 0 failures; `test-cardrd.ps1` then had one altered copy (`sign-29-fixed`) not built, its parameter left unread, which `/W4 /WX` refuses; it was changed to read it (`ba61733`), and at `ba61733` the scripts gave the counts of `6dd0192` with 39 of 39 copies caught.

**What the suites read** (record 0022, section 13, "Tests"). `rdcumsts`' `TestWatch` and the changed cases of the other suites: a reader's units never fixed and a stick fixed in fixed mode; each sign of a change told once, by the device's own 28h or by the core's 06h/28h at the next request with nothing sent; requests queued across a change refused, one after it run; a host's stamp; a quiet request; each device reset's end, failed ones too; a change dropped at the removal. Cases whose answer changed with the watch, each now read as the record has it: a flush's 29h, the poll's card put in and taken out and fixed mode's poll (`rdcumstw`); a medium gone and come on both transports (`rdcumsct`); each reset's end, a reader's units and an empty slot in fixed mode, the fixed-medium poll moved to a stick (`rdcumslu`); a reset beside a command, and the unit attentions the core's own READ CAPACITY(10), READ CAPACITY(16), MODE SENSE and removal commands take (`rdcumste`, at `ac2a433`).

**Altered copies of the core's change**, each alone, in a copy of the sources:

- GCC 15.2 (`-m32`) under WSL, the seven storage suites and `rdcumsit`: 29 copies of `rdcumsco.c`, `rdcumssl.c` and `rdcumsis.c` at `d61df38`, 28 caught; a reset's end counted only when the reset succeeded was not, the failed end being followed in the suite by a successful one; `rdcumslu` then read a failed end's change (`6dd0192`), and that copy was caught. Five more for `ac2a433`'s fixes (READ CAPACITY(16)'s sign, a second READ CAPACITY(10)'s, MODE SENSE(10)'s and (6)'s 29h, the removal's sign), 5 of 5 caught.
- MSVC 6.0 and Open Watcom 2 on the second build host, `scripts/test-storage.ps1 -Rebuild` for each copy: the 27 copies of `rdcumsco.c` and `rdcumssl.c` at `ba61733`, 27 of 27 caught; at `ac2a433` 32, of which 31 applied and caught; the one whose fragment `ac2a433` had changed (the media work's reading moving the generation) was written again for it and caught under GCC alone.
- The 9x side's two copies (its stamp not given, a CD stamped by the side) are also in `scripts/test-msis.ps1`, with a third, a wrong stamp: among its 66.

**Not read:** any system or guest; a card reader, real or modelled; the slot layer's queue across a change (its requests are stamped when run); the 9x side answering a core's CHANGED (two `IORS_UNCERTAIN_MEDIA` for one change, inferred from the code, record 0022, section 13); rdc-usb-dos's build with `rdcumscw.c` (its own change).

## Steps 4 and 5: the target unit and the Realtek USB readers

Record 0022, section 14 (roadmap task 13.1; questions 854 and 995 to 998). On the build host only, at `302c2cf`, rdc-usb-core at `85fbb29` (`scripts/core.commit`).

**The suite.** `scripts/test-rtsx.ps1 -CoreDir <rdc-usb-core at 85fbb29>`: `tests/host/rdcurtst.c` on the fake reader `tests/host/rdcurtfk.c`, linked with `src/manufacturer/storage/rtsxusb/rdcurtsx.c` and `rdcusdcd.c`, the unit core `src/basic/storage/rdcumsco.c` and `rdcumscw.c`, and `src/common`'s `rdcuscbk.c`, `rdcuscmd.c`, `rdcuclut.c` and `rdcuclsx.c`:

| Leg | Result |
|---|---|
| MSVC 6.0, C, `/W3 /WX /Za /Od` | 536 checks, 0 failures |
| MSVC 6.0, C, `/W3 /WX /Za /O2` | 536 checks, 0 failures |
| Open Watcom 2, `wcl386 -w3 -we -ox` | 536 checks, 0 failures |
| WDK 7.1 amd64, `/W3 /WX /O2` | 536 checks, 0 failures |
| Altered copies, MSVC 6.0 `/Od` | 32 of 32 caught |

The warning level is the driver images' (`scripts/build-msfe.ps1`, `/W3 /WX`): at `/W4` MSVC 6.0 reports the arriving files' narrowing of an int to a UCHAR (C4244), which is left as it arrived; at `/W3` it reported four int conditionals passed for a UCHAR (C4761), each given a cast by an edit of the map. There is no C++ leg: the files are C, as a core is (`AGENTS.md`, "Coding style").

**What it reads.** Through the unit core, as a host makes each request (`RdcuMsExecute`, `RdcuMsSubmit` and the reader's work entry): the class table (its three ids, vendor-specific, its entries); the attach of an RTS5129, an RTS5139 and an RTS5179 and their names, the identity with and without a serial number, another product refused; the unit a target unit (`Protocol` FEh), a reader's (`Reader`), removable, its card's capacity from the CSD, 64 KB a command, the card set up once with a 4-bit bus; READ(10) and WRITE(10) and their data on the card, a read of 200 blocks split as 128 and 72 (the unit core's split at 64 KB; `Rw`'s own split at 128 blocks is not reached past it), READ(6) of 256 blocks, READ(12), READ(16), WRITE(16), WRITE(12) and WRITE(6), a card addressed by bytes (SDSC); a count of 0, a block past the last and a run past it (21h), the last block, a buffer a byte short (24h, no data stage); READ(12) of 2^23 and of 2^23 + 1 blocks into 512 bytes, READ(16) of 2^23 into 1,024 and WRITE(12) of 2^23 from 512, each ILLEGAL REQUEST 24h with no data stage and nothing written past the buffer, then a read past block 2^23 of the card; a protected card (MODE SENSE), a write refused DATA PROTECT 27h; a card pulled (the host told, 06h/28h once, then 02h/3Ah) and put in (set up, 06h/28h once, then its blocks, and again with no second attention); two requests queued before a pull both refused 06h/28h and the write not run, the card's coming told at the next request, a request queued after it run on the new card; a card pulled during a write answered 02h/3Ah (`SD_ENOMEDIUM` read through the fake device's register packets), the next request too; a device reset's three steps under a gate that refuses every transfer from its begin to its end (the pipes closed and opened again, the restore sending no transfer, the end asking for the work, a request before it answered NOT READY 04h/02h, the work setting the card up again, then a change told once), a failed restore (the second pipe's open refused), its end closing what was opened, a change, then NOT READY 04h/02h, the work's next pass not at once; an empty slot at attach, then a card; the detach, a queued request answered as a device gone, the unit leaving once; the device gone (`RDCUMS_S_NO_DEVICE`), the instance then gone for good (an INQUIRY answered so, a request refused); a transfer kept by the layer below, its buffer not written again by the read or the work's poll and not freed at the detach, and then a transfer kept at each of the first 12 steps of a read and of the first 60 of an attach in turn, no kept buffer written again or freed and no attach standing on one; each allocation of the attach failing in turn, the attach keeping no memory, no pipe and no unit, then one succeeding and the detach giving all back; each of the chip's four register answers cut short in turn, its set-up failing each time; a peer's reset begun inside the work's set-up after an earlier reset, the earlier set-up not told to the card and the later one's told once; a target of the test's own whose bound (256 bytes) is below a block, its read refused 24h with nothing sent, its module's change told once; a request queued as a card comes, told the change before a due media poll and the next request not told again; the lock never taken twice; and a card exchanged between two polls, the host not told and the next request no 06h/28h (record 0022, section 11, risk 8, the limit read as it stands).

**Altered copies** (each alone, in a copy of its file; caught by a failed check, or by a fault where the copy breaks the reader's attach or the unit core's transport): the old length test emulated (`Len < cnt * 512`); a cut answer taken; a card with no unit kept; the reset's set-up not owed to the work; the work asked for again at once; a stale set-up told to the card; the package read left unchecked; the check's refusal dropped; a failed reset's end no change; an SDSC card addressed by blocks; the poll's change not told; the target's work not run; a pulled card answered MEDIUM ERROR; the presence read dropped; a gone device answered as an error; any product taken; no serial number in the identity; the RTS5139 named RTS5179; a short response refused; the restore's pipes not opened; a failed reset's end keeping the pipes; and in the unit core: a target unit not a reader's, its sense not kept, its gone device an error, its change not moving the generation, its card's coming counted twice, the Bulk-Only transport in its place, its queue not answered at the detach, its REQUEST SENSE sent to the module, its gone device not kept, a medium the poll finds come counted, a block above its bound sent.

**The arrival checks**, at `302c2cf`: `python scripts/arrival/storage_arrival.py check` (rdc-usb-core's tools from its checkout): 114 ranges, 315 edits, 0 failures; `python scripts/arrival-rtsx/rtsx_arrival.py self-test`: 0 failures; `python scripts/arrival-rtsx/rtsx_arrival.py check --winusb14-dir <a copy of WINUSB 1.4-pre>`: the three candidate files compared byte for byte, 13 ranges, 20 renames, 77 edits, 0 failures.

**The storage suites**, with the unit core changed: `tests/host/rdcumstr.c`, `rdcumstw.c`, `rdcumstl.c`, `rdcumsct.c`, `rdcumslu.c`, `rdcumsts.c` and `rdcumste.c`, built as `scripts/test-storage.ps1` links them, with GCC (`-m32`) under WSL, warnings not stopping the build: 730, 269, 294, 5,851, 922, 279 and 272 checks, each 0 failures, the same counts as at `c7a0087`, at `302c2cf` as at `65650e1` and `3aa0e6b`. Their MSVC 6.0 and Open Watcom 2 legs (`scripts/test-storage.ps1`), `scripts/test-urbad.ps1` and the storage images were not run on this branch: they are the batch's whole build.

**Earlier runs.** At `65650e1`, before an independent review's fixes, the same legs gave 220 checks, 0 failures, with 23 of 23 altered copies caught, the storage map 313 edits and the card reader map 67; at `3aa0e6b`, after the first fixes, 315 checks, 0 failures, 31 of 31 caught, the maps 315 and 69 edits.

**Not read:** any system or guest; a real reader; QEMU's `usb-rtsx` (record 0022, section 7, step 6: no host binds `RdcuRtsxClass` yet); the readers' INF (none yet); the fake device's model of the RTCR packets is the driver's own reading of them (the register numbers and values of `rtsxusb.c`), so a reader that answers otherwise is not read here.

## Step 7: the storage front end binding

Record 0022, section 15, question 1230. These are build-host readings of the binding added by `2e001ef9`, with fake devices and class entries; no guest or physical reader was run.

`scripts/build-msfe.ps1` built the x86 and amd64 `rdcumsc.sys` with `rdcurtsx.c`, `rdcusdcd.c` and `rdcuscbk.c`, and the x86 `rdcumsio.pdr`. Every image check passed. The x86 imports passed both Windows 98 floors and the loader checks; the amd64 imports passed their list. Neither import list changed. The probe uses the same source list; a separate probe build was not run.

| Suite and leg | Result |
|---|---|
| `scripts/test-mswd.ps1`, MSVC 6.0 C `/Od` and `/O2`, Open Watcom 2 | 1,456 checks, 0 failures, each |
| `scripts/test-mswd.ps1`, WDK 7.1 amd64 | 1,248 checks, 0 failures |
| Front end and matcher altered copies, MSVC 6.0 | 81 of 81 caught |
| I/O Supervisor side and port driver source checks | Read; 7 of 7 and 5 of 5 altered copies caught |
| `scripts/test-msnt.ps1`, MSVC 6.0 C `/Od` and `/O2`, Open Watcom 2 | 2,821 checks, 0 failures, each |
| NT side altered copies, MSVC 6.0 | 60 of 60 caught |
| `scripts/test-rtsx.ps1`, MSVC 6.0 C `/Od` and `/O2`, Open Watcom 2, WDK 7.1 amd64 | 536 checks, 0 failures, each; 32 of 32 altered copies caught |
| `scripts/test-uasfe.ps1`, MSVC 6.0 C `/Od` and `/O2`, Open Watcom 2 | `rdcuastf` 73, `rdcuaswt` 4,663, `rdcuastb` 81 checks, 0 failures, each |
| `scripts/test-uasfe.ps1`, WDK 7.1 amd64 | `rdcuastf` 73, `rdcuaswt` 4,418, `rdcuastb` 81 checks, 0 failures; 197 of 197 altered copies caught, 0 timed out |

The front end test uses the real interface matcher over descriptors: a vendor-specific 0BDAh:0129h interface refuses the storage table with E_PARAM, that host is deleted before the reader host is made, and the reader's Attach succeeds and tells its unit to the side. A class 08h device binds only storage. A storage Attach answering E_NOMEM ends the turn with the mapped status. When neither table matches, both hosts are deleted and no host remains. The side's Class is asked once for each base tried, in order, and each returned table is the one created. A notice sent during deletion reaches no side, reading that the failed host pointer was cleared. The altered copies include reversed bases, continuation after another status, stopping after the first base, always asking Class for storage, a failed host kept and its pointer kept.

The NT side test reads distinct wrappers for storage and the reader, and an unknown table returned unchanged. Separate reader entries count Attach, Detach and Work; each runs on its executor with the slot layer gate held, its unit notices under the instance hold, and a carried call served by the reader wrapper. The reader's match, settings, deferred, reset and power entries are preserved. Altered copies route each reader entry to storage, leave the reader wrapper unfilled at Begin, return the storage wrapper for every base, or select it for the reader.

The reader module and its suite were unchanged. The UAS test's reference to the storage NT side is a comment; its suite compiles neither storage front end source and needed no new reader definition. The search of `scripts/` and `tests/host/` found no other suite compiling `rdcumswd.c` or `rdcumsnp.c`. No available compiler leg was skipped. The NT side has no amd64 leg because it is x86 only. Faulting altered copies were allowed to terminate without an interactive error dialog; final readings used no forced termination. These readings do not exercise the real WDM host or a guest's upper side.

## Step 6: the QEMU readings on Windows 98 SE and ME

Record 0022, sections 7 and 15; task 13.1. Emulator readings, each single, called so: the storage rig's case `rtsx` (`tests/guests/winwdm`, `run_clswdm.py wdm --system 98se|me --controller uhci --case rtsx`) at this repository's `0ea125b2`, on a QEMU 11.1.2 build that carries WINUSB 1.4-pre's `usb-rtsx` model (an RTS5129, 0BDA:0129, with an SD card of 512 MB on its bus; `qemu-system-x86_64.exe` SHA-256 `13799e8fa06728f822cc38b50ca0f110ee0aab05051085c635143278c2799dee`), with the system's own UHCI driver below. The image was `rdcumsc.sys` built from `99b59379` by `scripts/build-msfe.ps1 -LogE9` (x86, SHA-256 `ec5e680f7e8ee5e46ee6cc7f255e789a5db74c5fbd2c324c494fcda31ef61c3c`), with `rdcumsio.pdr` (`3657f894ad85fcef1b8499d6bf7b09ce5fac0d72a20ad3b2f4fff3f4a8d2a19c`), bound by the rig's test INF `RDCUMST.INF`.

A check run of the model alone, with no system, came first: `usb-rtsx` and `sd-card` realised, and QEMU's `info usb` listing the reader.

| Reading | Result |
|---|---|
| Windows 98 SE over UHCI | Exit 0 in 614 s; every evaluated check of the case passed (25 pass, 2 not read by design) |
| Windows ME over UHCI | Exit 0 in 904 s; every evaluated check of the case passed (25 pass, 2 not read by design) |

On each system: the image loaded with the I/O Supervisor side; the front end bound the readers' table (`rtsx 0bda:0129: Realtek RTS5129 card reader (QFN24 package)`), with no `no storage core was bound` line; the card set up (`SDSC card QEMU!, 512 MB, 4-bit, high speed`); the port driver file and the child INF installed; the card given a drive letter, a file of 1,048,576 bytes written to it and compared in the guest, and the medium's own file read back; the card taken out by QMP while Windows ran, the module's `card removed` line, the slot then holding no readable file; the card put back, `card inserted` and its set-up again, the drive readable again, a second file written and compared; both files read back from the SD image on the host after the shutdown, byte for byte; the reader started (problem 0) in the device tree before the pull, while the card was out and after it came back; no fault logged. The two checks not read are the unit's arrival and sense lines, which the I/O Supervisor side does not log, and the side's own lines, which are observed only.

**Earlier runs.** The earlier guest runs did not read the case: one on each system stopped at its start, the QEMU build not finding its firmware (the job's wrapper, outside the repository, then gave it its folder); the next on each system stopped at the card's return, the guest silent after the card was put back. A scratch build that logged every answer of the I/O Supervisor side showed the side answering NO MEDIA to the guest's first probe of the slot, made before the card was back, then the change told once the card was set up again, and no further request from the system. This is consistent with COMMAND.COM waiting at its not-ready prompt for a key; the prompt itself was not recorded. The rig was changed so that the guest waits and probes under `COMMAND.COM /F` after the card is put back (`0ea125b2`); the readings above are the runs after that change. No line of the driver changed.

**Not read:** Windows 95 under `WINWDM.386` and Windows NT 3.1 to 4.0 under `WDMHOST.SYS` (their installation rows are rdc-usb-windows's, not yet written); OHCI and EHCI below the reader; the other two product ids; a card exchanged for a different card while the drive's directory is held (record 0022, section 7, the data-loss reading); a card pulled during a write; the reader unplugged and plugged back; QEMU's `usb-bot` with four units (the class readers of section 7); a physical reader.

## Bounded and ordered I/O Supervisor transfers

Single emulator readings for each system with the x86 storage image built with port E9 logging at `82986bde` (SHA-256 `9b943ddcbe4c6e9a480e43ee3f5f8e6fc60e0d1abcbdc170a2394b6cbddb99e5`): Windows 98 SE with QEMU EHCI and the modelled Realtek 0bda:0140, and Windows ME with QEMU EHCI and the modelled 0bda:0139.

On both systems the manufacturer path bound the reader. The guest wrote and compared a 1 MiB file on each card. After QMP removed the first card the guest detected an empty slot. It found the replacement card without the first card's file. Both files read back byte for byte from their respective images on the host. The run recorded 26 passing checks on each system. The unit log and I/O Supervisor diagnostics were unread. An earlier ME attempt with the same image stopped during setup before reaching the reader. These readings use the branch before the disk-only continuation restriction and the integration of the CD sense acknowledgement.
