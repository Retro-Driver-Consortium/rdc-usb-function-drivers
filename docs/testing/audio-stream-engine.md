# The audio stream engine and draft 0.3's bus frame query, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0043 (roadmap task 7.10, step 1) and of record 0008, section 20, and record 0031, section 15 (draft 0.3's bus frame query and the isochronous completion). Host programs only: no device, no emulator, no driver loaded. Host-only, not visible in a guest: no driver links the engine or sends the frame query until the PortCls front end of record 0043, section 8.

## What was run

- **This repository:** branch `wt/austr`. The stream engine's suite and the contract's suite at `c6de2d4`; the URB adapter's suite at `88c138e`, the lane's adapter files as they stand at `c6de2d4`, with the one altered copy of `scripts/test-urbad.ps1` changed since (`iso-end-frame-lost`, which as first written left a parameter unused and so failed to compile under `/WX`, now caught). At `c6de2d4` the URB adapter's kernel legs do not build: `src/adapt/rdcuclwh.c` and `tests/host/rdcuclwx.c` call the class table's `Suspend` and `Resume` in the form before record 0033, which the merge of `dev` brought into `rdcuclen.h`; neither file's power calls are this change's.
- **rdc-usb-core:** a clone at the dev head of the second build machine, for `rdcutypes.h`.
- **Compilers:** MSVC 6.0 and Open Watcom 2 (`wcl386 -w3`) for every script; for `scripts/test-urbad.ps1` also MSVC 6.0 at `/O2` and as C++, and WDK 7.1 amd64. While writing, gcc (`-m32`), not a reading of record.
- **The runs:** `scripts/test-aues.ps1`, `scripts/test-contract.ps1` and `scripts/test-urbad.ps1`, each with `-CoreDir`, every leg each names.

## The stream engine: `tests/host/rdcuautp.c` (`scripts/test-aues.ps1`)

207 checks, 0 failures, with MSVC 6.0 and with Open Watcom 2, no warning but Open Watcom's notes of `rdcuauwa.h`'s unused static deadline helpers (W202), which the script excluded from the warning count for this reading. The current Open Watcom leg builds with `-w3 -we`. See [host suites with warnings as errors](host-warnings.md). The cases are record 0043, section 7's. Among the readings:

| Case | Read |
|---|---|
| The start on the test's high-speed function | `SET_INTERFACE` to alternate 1, one request paced; the data pipe stated for 8 transfers of 32 packets, 6,400 bytes, the feedback pipe for 2 of 8 packets, 32 bytes; 8 and 2 transfers queued; the bus frame read (`0x1000`); 8 x 32 x 24 bytes filled; ASAP with `RDCUCL_FRAME_UNKNOWN`, packets of 24 bytes back to back |
| Feedback of 6.25 frames a microframe | The next transfer longer than 768 bytes and at most 896; a value of 16.0 refused, the faster cadence kept |
| Lost intervals (4 ms each) | One ridden out, the position moved on by its 768 bytes and its 32 failed packets; 249 in a row ridden out; the 250th ends the stream only after the cancel's work has ended what was out; `Ended` once, `RDCUCL_E_IO` |
| A refused start frame | Held, not submitted again; no frame read while a transfer is out; once all are back one read, every data transfer at frame + 8 + 4k in submission order, feedback at frame + 8; audio back, ASAP again; four resyncs with no audio, the fifth ends it `RDCUCL_E_BAD_FRAME` |
| The hold | A pass at 400 ms owes 601 ms; not ended at 1,000 ms, ended `RDCUCL_E_TIMEOUT` at 1,001; a frame read taking 65 ms never used, read again until the hold ends it; a fresh frame read (20 ms) crossing the deadline, no resync after it |
| A transfer within the layer below's largest | A 3,072-byte endpoint over a 64 KB layer: 16 packets, 2 ms, 16 transfers, the pipe stated for 16 x 3,072 bytes |
| A chain behind the bus | One frame read a pass while the lag is suspected (8 reads over 8 passes); the first transfer placed behind its frame read begins a resync, which runs |
| Feedback lost | Under the default policy ended `RDCUCL_E_TIMEOUT`, one loss; under the other counted once, playing on |
| Feedback refused for its start frame | Two a round for four rounds: four resyncs, the eighth refusal in a row stops feedback, data going on |
| Capture | 720 bytes in 30 calls, whole frames only, a failed and an empty packet passed; an empty transfer arms the frame read, audio disarms it |
| The growing queue | On: a lost transfer and one with a failed packet add two, then up to 32 and no more; off: 8 |
| The pacing | The release waits 2,000 ms after the stop; a start within it sends nothing; alternate 0 at 2,000 ms, one request; bandwidth refused `RDCUCL_E_NOBW`, nothing open or allocated, counted refused; a silent device refused `RDCUCL_E_TIMEOUT` |
| No route for the frame | Started with no frame; ASAP alone; the resync ends the stream `RDCUCL_E_NOT_SUPPLIED` |
| Ends | A device gone, `RDCUCL_E_GONE`; a cancel nobody asked for, `RDCUCL_E_CANCELLED`; a kept transfer: the stop answers `RDCUCL_E_KEPT`, the engine's memory held, a later start answers `RDCUCL_E_KEPT` with nothing sent |

Every case but the kept one ends with every pipe closed and no memory left; in the kept one the engine's memory is held, as the contract asks. No operation was refused for its context or the lock, and no service was called against its rules.

**Altered copies:** 33 of 33 caught with MSVC 6.0 and 33 of 33 with Open Watcom 2 (the list in `scripts/test-aues.ps1`).

`tests/host/rdcuclsft.c`: 4 checks, 0 failures with both compilers: over the seam the frame is not supplied, the frame 0.

## The fake lower edge: `tests/host/rdcucltl.c` (`scripts/test-contract.ps1`)

348 checks, 0 failures with both compilers; the script's other programs as before (`rdcuclth` 953, `rdcuclnt` 1,647, `rdcuclct` 1,497 checks, 0 failures), and 197 of 197 altered copies caught with each compiler, five of them the frame query's (the range of an explicit frame, late packets not marked, each packet's status, the frame given back, the reset's gate). Its `test_frame`: the frame across its wrap; refused outside work context; not supplied; packets of their own status and length summed; an ASAP transfer at the bus frame + 1, the next after it, one placed behind the bus once the clock overtook the chain, a restarted chain; an ASAP refusal; explicit frames 1,024 ahead and behind refused, 1,023 ahead taken, one begun a frame behind run with its two late packets failed, one all late not run; the query gated in a reset's steps 1 and 2 and `RDCUCL_E_GONE` once the device left.

## The URB adapter (`scripts/test-urbad.ps1`)

`tests/host/rdcuclwt.c` 573 checks and `tests/host/rdcuclwx.c` 283 checks, 0 failures, on MSVC 6.0 (C, `/O2`, and the pure part as C++), Open Watcom 2 and WDK 7.1 amd64; the Bulk-Only proof (399 checks) and the MIDI glue (342 checks) over the same files, 0 failures on each. Altered copies: the pure part's 78 of 78, the kernel part's 60 of 60, the proof's 8 of 8, the glue's 13 of 13, caught. The new readings are record 0031, section 15's.

## Since: the ring bound (record 0043, section 12.5; question 1047)

The host's ring bound (`RingBytes`, `RdcuAuEsCheck`) adds cases to `tests/host/rdcuautp.c` and four altered copies to `scripts/test-aues.ps1`: 238 checks, 0 failures, and 37 of 37 altered copies caught with MSVC 6.0 and with Open Watcom 2, read on branch `wt/aufront` (`audio-front-end.md`, "The ring bound in the engine and the table").

## Not read

Anything on a running system: the frame answered by Windows 98, ME, 2000 and XP's stacks and its unit at high speed, `USBD_STATUS_BAD_START_FRAME` and the `StartFrame` an ASAP URB comes back with (record 0031, section 15); the engine against a device or QEMU's `usb-audio`, which needs the front end; the figures of question 360 and of the queue.

The engine's close refused by a device reset's gate (`RDCUCL_E_BUSY` from `RdcuClPipeClose`: the buffers held as for a kept transfer, since the reset closes the pipe and its lifecycle is the front end's, a later step) and the contract form's `StartFrame` write-back and start-frame statuses (record 0008, section 20) were written at the batch that merged this branch with the contract form; they are built, not read by a host test.

## USB Audio 1.0 forms (record 0043, section 14)

Single runs with the forms added: `scripts/test-aues.ps1` (`rdcuautp`), 1,656 checks, 0 failures and 62 of 62 altered copies caught with MSVC 6.0 and with Open Watcom 2; `scripts/test-aucore.ps1` (`rdcuautt`), 603 checks, 0 failures and 49 of 49 with each before the branch was brought up to date with dev, 680 checks, 0 failures and 51 of 51 with each after; `scripts/test-audio.ps1` every test exit 0, 184 of 184 after; `scripts/test-aufe.ps1`, `test-aufw.ps1` and `test-aufn.ps1` passing; `scripts/build-aufe.ps1` with `rdcuaud.sys` x86 and amd64 within their import lists and both Windows 98 floors. The readings above remain the readings of their own earlier versions. Host tests and the build only; not read in a guest.

- `rdcuautp.c` (`scripts/test-aues.ps1`): full-speed and high-speed
  adaptive sources at 44.1 kHz, every Ff packet's bytes and stride,
  Ff as the MPO IN cadence's rate and its effect on audio packet counts;
  partial delivery, startup failure reset and the eighth failure before
  delivery, failures after delivery, no incoming-feedback watchdog,
  including 251 capture completions over 1,004 ms at both speeds with
  the dormant incoming watchdog seeded through its helpers: clock and
  bus deadlines exceeded, capture and OUT synch still queued, no loss
  or end callback. This isolates the watchdog check from the separate
  feed-forward exclusion of incoming bus-time accounting.
  Other cases read a refused synch start frame, unasked cancel, device
  gone and kept memory.
  Synchronous MPO IN reads silence, a nonzero tail and carried balance,
  failed and null packets, a whole lost transfer and a refused one.
  MPO OUT reads wire lengths and offsets, zero padding, audio-only fill,
  position and byte counts, and lost-interval position. A fake-row
  below-one-frame cadence reads null packets preserved beside padded
  nonempty packets; the URB adapter still refuses zero-length packets.
  Start checks read version gating, synch capacity, format and sync type.
  Twenty-five additional altered copies read these rules.
- `rdcuautt.c` (`scripts/test-aucore.ps1`): actual USB Audio 1.0
  descriptor rows start padded OUT and an adaptive MPO IN source through
  the class table, observing the OUT synch payload and captured audio
  count. Four additional altered copies remove the version, endpoint
  controls, wire tag or synch endpoint from the start.
- The runs are recorded above.
