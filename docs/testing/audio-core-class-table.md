# The audio core's class table, on the build host

Readings of design record 0043, section 11 (roadmap task 7.10, its second step): the class table `RdcuAuClass` (`src/class/audio/rdcuaucl.c`) over the stream engine. Host programs only: no device, no emulator, no driver loaded. Host-only, not visible in a guest: no driver links the table until the PortCls front end of record 0043, section 8.

## What was run

- **This repository:** branch `wt/audtab`, at `60c7da8`, which the records of this branch follow with no code change.
- **rdc-usb-core:** a checkout at `693e4f347d1db446a9875eec782d8fce12b30286`, for `rdcutypes.h` alone.
- **Compilers:** MSVC 6.0 for the readings of record. While writing, gcc 15.2.0 (`-m32 -std=c89`, with the address and undefined-behaviour sanitizers) on the same sources, and the same altered copies built with it: not a reading of record.
- **The runs:** `scripts/test-aucore.ps1 -Compiler msvc6 -Rebuild -CoreDir <rdc-usb-core>`, and `scripts/test-aues.ps1 -Compiler msvc6 -Rebuild` for the engine, which gains one call (`RdcuAuEsForget`). Open Watcom 2's leg of both scripts was not run on this branch: it is the batch's whole build's.

## The class table: `tests/host/rdcuautt.c` (`scripts/test-aucore.ps1`)

247 checks, 0 failures, no build warning, with MSVC 6.0. The cases are record 0043, section 11.6's. Among the readings:

| Case | Read |
|---|---|
| The table | Class 01, subclass 01, any protocol; five settings with their defaults (32, 0, 0, 200, 2,000); no `Deferred`, no `ResetRestore` |
| The attach | 2.0: version 2, interfaces 0 to 2, two runnable alternates; 1.0: version 1, interfaces 0 and 1, one alternate; no class request and no pipe at either; a streaming interface `RDCUCL_E_PARAM`, protocol 30h `RDCUCL_E_NOT_SUPPLIED`, broken framing `RDCUCL_E_PARAM`, each of the four allocations refused `RDCUCL_E_NOMEM`, nothing left |
| The rates | 2.0: 44,100, 48,000 and 96,000 from clock 30's three subranges, every request `A1h` to entity 30 of interface 0; a terminal with no clock `RDCUCL_E_PARAM`; 1.0: 48,000 from the alternate, nothing asked |
| A 2.0 start | The clock source set once to 48,000; alternate 1; 8 data and 2 feedback transfers, 32 packets each, 8 x 32 x 24 bytes filled; a pass retires one and submits it again; a second start of the running stream `RDCUCL_E_BUSY`; capture at 96,000 on the held clock `RDCUCL_E_BUSY`, at 48,000 shared; one pass runs both engines; after the stops the clock is taken at 96,000; the alternates kept 1,000 ms after the stop, a pass owed then, both at 0 at 2,000 ms; a start 500 ms after a stop keeps its alternate |
| Refusals of a start | A format not offered, no `Fill`, no `Data`, an interface the host did not give: each refused with nothing sent; a rate the clock does not carry: `RDCUCL_E_PARAM`, answered after the clock's requests find it out; the engine's memory refused: `RDCUCL_E_NOMEM`, nothing asked; a pipe refused after the select: `RDCUCL_E_NOMEM`, nothing open, the clock released, the alternate put back at 2,000 ms; a clock request timed out: `RDCUCL_E_TIMEOUT`, and a later start sends nothing |
| A stream that ends by itself | Every transfer back `RDCUCL_E_GONE`: told once, stopped by `Work`, no start of either direction from then; a cancel nobody asked for: told once, `RDCUCL_E_CANCELLED`, the clock released |
| Suspend and Resume | QUIET with two streams running, every pipe closed, each told once `RDCUCL_E_CANCELLED`; a start `RDCUCL_E_REFUSED`; no release sent 3,000 ms on while quiet; a second suspend tells nothing; `SAME`: the release owed sent by the next pass; `LOST`, `KEPT` and the hint 7: the alternate selected afresh where the device was put back to 0; no rates asked while quiet; a kept transfer: 0 at that suspend and the next, a new engine for the interface, the kept engine's two blocks held |
| A peer's reset | The reset closes every pipe and the drains do not end the halted stream; a peer's pipe opened at the old data pipe's handle is left open by the next pass; the stream told once, `RDCUCL_E_CANCELLED`; the next start selects alternate 1 again |
| Beside a reset, two threads | A stop waiting in its close while the peer's reset begins: the reset's `ResetBegin` returned only once the stop had returned; every pipe closed, the reset made; the stream its host stopped not told. A start begun while the reset is in its drains: it waits, nothing asked, then runs. A detach while the reset is in its drains: nothing closed or freed under it, the reset's end reaching the held instance; its five blocks held |
| A 1.0 start | The endpoint's `SET_CUR` of 48,000 (`22h`, `wIndex` 01h) made with alternate 1 selected and no pipe open, then its `GET_CUR` (`A2h`); no clock request; a pass; started again inside the hold, the rate set again; the rate refused: `RDCUCL_E_IO`, nothing open, alternate 1 put back at 2,000 ms |
| The settings | `RdcUsbAudioQueueMs` 64: 16 transfers; 1,000: 32 (128 ms); `RdcUsbAudioQueueGrow` 1: the pipe stated for 32; `RdcUsbAudioAltReleaseMs` 500: kept at 400 ms, a pass owed at 500, released then; hold and release 0: released at once; `RdcUsbAudioFeedbackLoss` 0: feedback lost ends the stream `RDCUCL_E_TIMEOUT`; 1: counted once, plays on |
| A detach with streams running | Three pipes running, every one closed, no memory left |

Every case ends with every pipe closed and no memory left but where a case holds memory by the contract's rule (a kept transfer's engine, the instance a detach beside a reset holds), no operation refused for its context or the lock, and no service called against its rules.

**Altered copies:** 36 of 36 caught with MSVC 6.0 (the list in `scripts/test-aucore.ps1`: 35 of `rdcuaucl.c`, one of `rdcuaues.c`'s `RdcuAuEsForget`). Two of them end the program by a fault rather than a failed check (`request-index`, `feedback-dropped`), which the script counts as caught.

## The stream engine (`scripts/test-aues.ps1`)

`tests/host/rdcuautp.c` 207 checks and `tests/host/rdcuclsft.c` 4 checks, 0 failures, no build warning, 33 of 33 altered copies caught, with MSVC 6.0, read at the tree between `4fafe34` and `dfb8d06` (the engine unchanged since), whose engine carried a second new call since taken out again, called by no test of the engine; the engine at `60c7da8` differs from it only by that call's absence, and `rdcuautp.c` was read again there with gcc, 207 checks, 0 failures.

## Since: the ring bound (record 0043, section 12.5; question 1047)

The host's ring bound in the table's start (`RingBytes`, checked by `RdcuAuEsCheck` before the clock or 1.0's alternate) adds cases to `tests/host/rdcuautt.c` and two altered copies to `scripts/test-aucore.ps1`: 259 checks, 0 failures, no build warning, and 38 of 38 altered copies caught with MSVC 6.0 and with Open Watcom 2, read on branch `wt/aufront` (`audio-front-end.md`, "The ring bound in the engine and the table"). With the rule of a detach beside a reset merged (record 0008, section 22), the case "detach beside" enters the Detach inside the reset on purpose and checks the two records the fake host makes of it; `tests/host/rdcuautt.c` then reads 262 checks, 0 failures, no build warning, with MSVC 6.0 and with Open Watcom 2.

## Not read

Anything on a running system or a device: the class requests answered by a real 2.0 clock source or a 1.0 endpoint, the table under the PortCls front end, which is not made, and the WDM host's executor around it. Open Watcom 2's legs. The host's lifetime across a detach beside a reset, which a core cannot keep and the host is to keep away (record 0043, question 1016): the case above reads only that the table holds its own state.
