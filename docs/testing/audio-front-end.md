# The audio core's PortCls front end

This record covers build-host checks for the audio core's PortCls front end `rdcuaud.sys` (roadmap task 7.10, step 3, and design record 0043, section 12). The single [X4 fix1 guest reading](x4-passthrough.md#windows-98-se-ich9-ehci-topology-first-reading-fix1) used Windows 98 SE under QEMU ICH9 EHCI with a physical Creative Sound Blaster X4. After restart both WinMM directions appeared and playback completed. Capture opened and started before timing out short of its byte target.

## What was run

- **This repository:** branch `wt/aufront`. The pure part's suite on the files as at `edc0bb16`, the glue's suite and the image as at `19e708db` (`edc0bb16` and `19e708db` differ in the glue, its test and its script alone); the engine's and the table's suites at `fd66f55c`, whose engine, table and their tests neither later commit changes.
- **rdc-usb-core:** a checkout at `96182dfc9a7e3967e2d711fdc2c6c2214ac838a4`, for `rdcutypes.h` alone (not the commit of `scripts/core.commit`; single reading, stated).
- **Compilers:** MSVC 6.0 and Open Watcom 2 (`wcl386`, version 2.0 beta) for the host tests; for the image MSVC 6.0 with the Windows 2000 DDK (x86) and WDK 7.1 (amd64), the Windows 98 DDK's import libraries for the x86 check. While writing, gcc (`-m32`) on the same sources: not a reading of record.
- **The runs:** `scripts/test-aues.ps1`, `scripts/test-aucore.ps1`, `scripts/test-aufe.ps1`, `scripts/test-aufw.ps1` and `scripts/build-aufe.ps1`, each with its default legs, exit 0 each.

## The pure part: `tests/host/rdcuautf.c` (`scripts/test-aufe.ps1`)

85 checks, 0 failures, no build warning, with MSVC 6.0 and with Open Watcom 2. The cases (record 0043, section 12.10), over functions of the test's own parsed by the core's parsers (a high-speed USB Audio 2.0 one with asynchronous OUT alternates of 16 and 24 bits and an IN one, a full-speed USB Audio 1.0 one with a PCM and an A-law alternate): the terminal and its jack; the formats offered, a rate a pick refuses dropped for one format and kept for the other, a converted format after the native one at the rate only it carries; the ranges' order and count; the intersection's answers, plain and extensible, a client range refused; the format parse and its refusals; the lookup; the start each format asks; the ring's cursors, its position and notifications across a wrap, a smaller buffer size, STOP, capture's writes; the ring's sizes and the bound given the engine; the conversion through the ring both ways against the core's own; the time arithmetic against a 64-bit reference; the graphs, the capture-only stub and the categories; the remove hold's three rules at their edges.

**Altered copies:** 26 of 26 caught with each compiler (the list in `scripts/test-aufe.ps1`). One, `parse-blockalign`, was not caught as the block align case was first written, as the byte rate of that case was wrong too and refused it alone; the case now keeps its byte rate agreeing with the wrong block align.

| Altered copy | What it changes |
|---|---|
| `rank-ascending` | Playback's ranges not 48 kHz and 44.1 kHz first |
| `rank-capture-48` | Capture's ranges ranked as playback's |
| `pick-pin-format` | A converted format picked by its pin format, not the wire's |
| `offer-skipped` | A converted format offered at a rate the native one carries |
| `lookup-mask-ignored` | A stream's positions not held to the device's |
| `lookup-capture-bits` | Capture taken with no room for the device's bits |
| `start-pin-subslot` | A start asking the pin's subslot, not the wire's |
| `extensible-24` | A 24-bit container answered as a plain WAVEFORMATEX |
| `admit-channels` | A client range of fewer channels admitted |
| `parse-blockalign` | A block align that does not fit taken |
| `parse-mask-count` | More positions than channels taken |
| `fill-not-cleared` | A byte taken from the ring not cleared |
| `position-completed` | Playback's completions reported as its position |
| `room-no-floor` | A ring under 16 KB |
| `notify-every` | Every completion notifies |
| `write-no-notify` | Capture's writes never notify |
| `setused-unaligned` | A buffer size of part frames taken |
| `bound-ring-bytes` | The engine's bound given in the ring's bytes, not the wire's |
| `conv-skipped` | A converted format filled as PCM |
| `progress-wire` | A converted transfer's wire bytes counted as the ring's |
| `time-no-rest` | The part second dropped from the time |
| `categories-render` | RENDER claimed by a capture-only device |
| `links-pin-to-pin` | Two filter pins joined with no node between taken |
| `hold-quiet` | The remove hold not waiting out a quiet time |
| `take-power` | The remove hold taken for a device powered down |
| `wake-surprised` | D0 asked after a surprise removal |

## The glue: `tests/host/rdcuaufw.c` (`scripts/test-aufw.ps1`)

`w-msvc6-c`, `w-msvc6-o2` and `w-ow`: 411 checks, 0 failures each (336 of them `tests/host/rdcuclwx.c`'s, run first; 75 the glue's), no build warning but Open Watcom's notes of `rdcuauwa.h`'s unused static helpers (W202), which the script excluded from the warning count for this reading. The Open Watcom leg now counts W202 as a build warning and fails if it occurs. The glue's altered copies, built with MSVC 6.0, each of which the glue's own cases must catch: 11 of 11 caught.

| Altered copy | What it changes |
|---|---|
| `notify-locked` | Playback's notification asked of PortCls with the ring's lock held |
| `take-no-wait` | The ring taken away without waiting for a callback inside it |
| `take-no-count` | A callback inside the ring not counted |
| `take-kept` | A ring taken away left in place |
| `halt-no-stop` | Leaving RUN without the table's stop on the executor |
| `run-twice` | A RUN of a running stream started again |
| `no-bound` | The ring's bound not passed to the table |
| `learn-no-rates` | The formats learned with no rates |
| `end-cleared-at-run` | RUN's publication clearing an end the core told after the start |
| `ended-not-marked` | A stream the core ended not marked |
| `data-give-early` | Capture's callback leaving the gate before its notification |

The cases (record 0043, section 12.10): the start (the formats learned on the executor, a setting passed and read, a function with no audio refused, nothing left); a RUN with no ring refused; a RUN, eight transfers filled at the fetch cursor, which is the position, the bytes taken cleared; a completion counted, its notification with no lock held reading the position; two completions in one pass, both refilled; leaving RUN, the position kept, and a RUN after it filling on from the cursor; a rate the format does not run at refused; a start frame refused, the transfer held, the frame read once every transfer is back and every transfer submitted again in one pass on a ring of ten transfers, the pass wrapping into bytes taken before and those not written again sent as silence; the core's end told on the executor after the start and before RUN publishes the stream (every transfer ended at its submission, the device gone), kept with its reason, the next RUN reaching the core; capture's writes and notifications; the ring taken away while a callback is inside its notification, and each callback after it touching nothing, for playback and capture; a stream closed while the shutdown runs; a ring under three transfers refused with nothing sent; a suspend and a resume; the device gone; the closed gate; no memory, lock, DPC or thread left.

## The ring bound in the engine and the table (question 1047)

`tests/host/rdcuautp.c` (`scripts/test-aues.ps1`): 238 checks, 0 failures, and `tests/host/rdcuclsft.c` 4 checks, 0 failures, no build warning but the W202 notes above, with each compiler; 37 of 37 altered copies caught with each, four of them this step's (`ring-grow-past`, `ring-not-lowered`, `ring-small-taken`, `ring-no-eighth`). `tests/host/rdcuautt.c` (`scripts/test-aucore.ps1`): 259 checks, 0 failures, no build warning, with each compiler; 38 of 38 altered copies caught with each, two of them this step's (`ring-not-passed`, `ring-checked-late`).

## The image (`scripts/build-aufe.ps1`)

Exit 0: `x86\rdcuaud.sys` (MSVC 6.0, the Windows 2000 DDK; subsystem 4.00) and `amd64\rdcuaud.sys` (WDK 7.1; subsystem 5.02), each with `rdcuaud.inf` beside it, every C and C++ file compiled at `/W3 /WX`; the x86 imports, 49 rows, each declared by the Windows 98 DDK's import libraries and within `scripts/imports/rdcuaud.imports` and both Windows 98 lists ("OK: import check: 1 binaries within their lists and both Windows 98 floors"); the amd64 imports, 43 rows, within `rdcuaud.amd64.imports` ("OK: import check: 1 amd64 binaries within their lists"). The two lists were drafted from these images. Sizes and SHA-256 as the script printed them:

| Image | Bytes | SHA-256 |
|---|---|---|
| `x86\rdcuaud.sys` | 67,264 | `d5f0c63f5c6a57d1f952f6a58122593da9559fd8b3dced1099c0728b970ee7df` |
| `amd64\rdcuaud.sys` | 87,040 | `8e0e3944f51467b6b06c1f359faaadba3312ef8e0f34b835067b516236d602ae` |

An image's bytes change from one link to the next, and the script packages nothing; the batch's build makes those that ship.

## PortCls registration order

`scripts/test-aufw.ps1` runs `tests/host/rdcuaups.cpp` on MSVC 6.0.
The fake ports run the same publication function as the Start callback.
The build-host reading passed all 21 cases.
The cases check Topology then Wave, followed by render and capture
links when present. They check failure at each registration, the
unregister interface IDs and arguments, and Wave-then-Topology
withdrawal. If capture fails after render is registered, the cases
require render withdrawal before either subdevice and check that
missing interfaces or a render withdrawal failure leave the
subdevices registered. They also check interface release and
preservation of the original registration error.

## Coverage still owed

The fake-port test starts at the publication function. The Start callback's
two port initializations and its argument order at the call site are
covered by source inspection, with successful publication observed in
fix1. The rollback itself needs a guest reading. The fix1 build predates
the rollback, and the run exercised successful registrations.

Task 7.2-R still owes QEMU usb-audio and dev-uac coverage, Windows 2000
and XP, and xHCI and UHCI or OHCI coverage for this driver. The guest
cases in record 0043, section 12.10, include dispatch and capture-pin removal
behavior beyond the fix1 run. Concurrent operation on two processors
also remains unread.

## VMM capture-pin removal

The mixed-function fixture starts WaveCyclic capture and a shared MIDI
capture stream, then stops the glue with interrupt time frozen and timed
kernel waits rejected. The fake bus ignores the first two aborts. Both
gates close, the drain retries, and both host threads exit. Capture PAUSE
and STOP are accepted by the closed MIDI glue. `scripts/test-aufw.ps1`
passed 879 checks in each of the MSVC 6.0, Open Watcom and WDK 7.1 legs
and caught all 16 altered copies.

`scripts/test-urbad.ps1` reads the shared pin accounting and state order,
including a WaveCyclic capture file and a MIDI capture file confirmed by a
read after replay. All legs passed and caught all altered copies.
The URB case holds an abort and its transfer with a stopped clock. Both timeout bounds expire by processor stalls and the
late replies do not complete the transfer twice. `scripts/test-aufe.ps1`
passed 167 checks per compiler after removal of the old hold cases.

`scripts/build-aufe.ps1` built both images. The x86 image passed both
Windows 98 import lists, and the amd64 image passed its import list.
These are build-host readings. PortCls and KS behavior during capture
unplug still needs guest readings on Windows ME and Windows 98 SE.
