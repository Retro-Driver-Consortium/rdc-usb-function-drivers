# 0105 - The sound engine, the stream engine and USB MIDI for rdc-usb-dos's host

**State.** Proposed. Roadmap task 7.10 (its DOS glue, release 2 work) and task 7.12's MIDI through the sound engine. Asked by rdc-usb-dos's record 0035, section 13 (its steps A1, A2, A2b and A3; its questions 1029 and 1031). Questions 1444 to 1450 (section 7).

## What was read

`src/class/audio/rdcuauet.h` (`WINRING_MAGIC`, `struct aehost`), `rdcuauen.h` (the device operations, the contexts), `rdcuauen.c` (`ringp`, `aeng_ds_open`, `aeng_dev_midi`, `hw_start`, `out_service`), `rdcuaugl.h` and `rdcuaugl.c` (the glue of question 218), `rdcuaues.h` and `rdcuaues.c` (`EsPlan`, `EsRingLimit`, the growing queue in the retire path), `rdcuaupl.h` and `rdcuaupl.c` (`RdcuUacPlanQueue`, `RdcuUacPlanQueueMs`), `rdcuaucl.h` (`RDCUAU_CL_START`, the settings), `rdcuaufe.h` (`RdcuAuFeLearn`), `src/class/midi/rdcumden.h` and `rdcumdco.h` (the ports, `RdcuMdWrite`, `RdcuMdRead`, `RdcuMdBind`, `RdcuMdSetState`); rdc-usb-dos's record 0035, sections 3, 4 and 13. Nothing was run for this record.

## 1. The ring's magic (A1; rdc-usb-dos question 1029)

`struct aehost` gains a last member, `u32 magic`: the magic a ring given to the engine carries, 0 meaning `WINRING_MAGIC`. The engine compares it where it compared the constant (`ringp` and `aeng_ds_open`). Every host that zeroes or fills the table as before keeps the engine's behaviour; rdc-usb-dos gives `RDRG`, its record 0001's name. The edit is pinned in the engine's range map (`scripts/arrival-audio/engine-ranges.json`).

## 2. The stream engine's queue set by the host (A2)

`RdcUsbAudioQueueMs` stays as it is: 32 ms by default, held to 16 to 128 ms, read by the WDM front end. A host that needs more asks for it with the start itself, not by a setting: `RDCUAU_CL_START` and `RDCUAU_ES_CFG` gain three members, each 0 for today's behaviour.

- **`TargetMs`**, the time to queue. 0: `QueueMs` as now. Otherwise the target in milliseconds, held to no 128 ms bound. The engine keeps the packets of one transfer from `RdcuUacPlanQueue` and doubles them, each doubling doubling the span, while the target needs more than half of `RDCUAU_ES_DATA_MAX` transfers and a transfer stays within `RDCUAU_ES_PACKETS_MAX` packets and the layer below's largest transfer. The queue is then the target over the span, rounded up. The other half of the slots is room to grow. At full speed and an interval of one frame, 150 ms gives 16 packets a transfer (16 ms) and 10 transfers. At high speed and an interval of one microframe the packets stay at 32 (4 ms) and 150 ms is held to 32 transfers, 128 ms, the slots' bound; WINUSB's own 1,024 packets give 127 ms there (rdc-usb-dos record 0035, section 4).
- **`GrowMs`**, the growth after a late restart. 0: the growth as now (`RdcUsbAudioQueueGrow`, one transfer). Otherwise, the queue grows by `GrowMs` over the span, rounded up and at least one transfer, at each late restart, whatever `Grow` says. A late restart is the first data transfer, since the start or since the last transfer that ran clean, that is lost whole or comes back with a packet failed: the same events as the growth now, counted once a run of failures, as WINUSB's `usb_iso_late` counts once for each time the schedule ran dry.
- **`LimitMs`**, the most the host's pipe holds. 0: no bound but the slots and the ring. Otherwise neither the target nor the growth passes `LimitMs` over the span, rounded down, at least two transfers. rdc-usb-dos reads it from `RdcuPipeIsoInfo` at the open (its record 0035, section 4.1).

The ring bound (`RingBytes`, question 1047) and `RDCUAU_ES_DATA_MAX` bound everything as before. A target or a limit the queue cannot reach is not refused: the queue is what the bounds allow, and the plan below says so.

**The plan before the first submit.** `RDCUAU_CL_START` and `RDCUAU_ES_CFG` gain `Admit`, which may be NULL, and its context is the start's `Context`. All starts follow the same class-table order: the clock (and Audio 3.0 power domains first), Audio 1.0's alternate and endpoint rate, the pending mixer levels, then `RdcuAuEsStart`. After allocating memory, selecting the alternate under the pacing and opening the data and any feedback pipe, the stream engine calls `Admit` before the first submit. `RDCUAU_ES_PLAN` gives the packets of one transfer, the span, the transfers queued, the most they may grow to, the bytes of one transfer, the bytes allocated, the endpoint's `bInterval` and capacity a packet, the high-speed flag and the open `DataPipe` and `FbPipe` handles (`FbPipe` is NULL without a feedback pipe). The host may read the open pipes' limits here. A refusal passes back its status, submits nothing, closes both pipes, frees the buffers, and gives back the alternate under the pacing and the clock through the class table's start failure path. Context: work, outside the lock, never waits.

## 3. The bridge between the glue and the class table (A2b)

A new module, `src/class/audio/rdcuaubr.c` and `.h`, gives one function of the audio class table (`RdcuAuClass`) to the sound engine through the glue. It holds no operating system's header and calls no operating system; it is built only by rdc-usb-dos's image, and the WDM front end does not include it.

- **`RdcuAuBrAttach`** (work context, may wait; called outside the engine's calls and serialized with them). It reads the function with `RdcuAuClGetInfo`. For each direction, it takes the terminal (`RdcuAuFeTerminal`), its rates (`RdcuAuClRates`) and its formats (`RdcuAuFeLearn`). It picks one format and one rate: 48,000, else 44,100, else the highest at or below 48,000, else the lowest. It prefers two channels, then one, then more, and a 16-bit container, then 24, then 32. It prepares the mixer (`RdcuAuClMixerPrepare`) and attaches the glue with the function's side below. The `RDCU_AUBR` holds its `RDCU_AUGL` and is owned by the caller until `aeng_shutdown`, as the glue asks. A function that comes back is attached again with the same `RDCU_AUBR`. Attach clears the bridge's gone flag, rebuilds the glue's capabilities and restores the device under its previous number.
- **The function's side** (`RDCU_AUGL_FUNC`). The engine calls it from inside its own calls, so none of it waits.
  - `Start(dir)` marks the direction wanted and answers 0. Work observes any remaining retry hold. This lets the engine stop the direction after its idle time even when the program opened it during the hold.
  - `Stop(dir)` clears the wanted flag and marks a stop owed.
  - `SetVolume` and `SelectInput` keep the newest value, owed. `MX_MASTER` goes to the device only where the playback side has a volume control (`HwVolume`); otherwise the engine mixes it, as now. `MX_INGAIN` goes to the capture volume. Each value becomes the class table's 1/256 dB from `aeng_att_cdb`, held to the control's range.
  - A source goes to the selector's input whose terminal type is the one asked: `AS_MIC` 0x0201, `AS_LINE` 0x0603, `AS_CD` 0x0703, every other type `AS_AUX`.
- **`RdcuAuBrWork`** (work context, may wait; outside the engine's calls and serialized with them). It carries out what is owed, the stops first. A stop is `RdcuAuClStop`. A start is `RdcuAuClStart`:
  - The start carries the format picked, the host's `TargetMs`, `GrowMs`, `LimitMs` and `Admit` from `RDCU_AUBR_CFG`, and `RingBytes` (the glue's ring counted in wire frames).
  - Its `Fill` and `Data` convert between the glue's 16-bit stereo and the wire through `RdcuAuGlFill` and `RdcuAuGlData`, in pieces of 256 frames held in the bridge. One channel is the mean of the pair, and a third channel and above are silence. A wider container carries the sample in its top bytes. A Type I format that is converted (PCM8, A-law, mu-law, IEEE float) goes through `RdcuUacConvOut` and `RdcuUacConvIn`.
  - A device that stays present but refuses a start is retried silently every 1,000 ms while a stream wants the direction. `AC_START` answers `WINE_OK` and the glue's playback cursor does not move during the hold. A stalled clock request or a busy alternate can clear, and the engine's calls have no way to report a later failure to a program that already started. An ended stream whose status is other than `RDCUCL_E_GONE` starts the same hold and the next pass stops the class stream.
  - The engine's direction stays running through the hold. Its idle stop calls `BrStop` to clear `Wanted` after the last stream closes. After `AC_CLOSE`, up to two retries can occur before the idle stop, at about +1 s and +2 s. With the ring position fixed during the hold, the engine sees no playback progress and cannot accumulate lateness. If the lead was underfilled, `out_service` may still read application bytes into the unused lead. `stream_limit` bounds that fill, `zero_ahead` starts after it, and `out_positions` subtracts the bytes still queued. `BrFill` resumes at the frozen glue position and sends the mixed bytes in order.
  - At the end of the hold, work starts a direction that is still wanted. Initial playback submissions carry silence without advancing the glue position. A successful start continues at the existing ring position with its accounting intact. A refusal starts another 1,000 ms hold.
  - `RDCUCL_E_GONE` from `RdcuAuClStart`, `RdcuAuClStop` or `Ended` marks the whole function gone. After stops and mixer work, and before starting, the bridge reads the class table's removal latch with `RdcuAuClGone` (same context as `RdcuAuClGains`). A failed mixer control may have latched removal while answering `RDCUCL_E_IO`. `Ended` marks it during class work, and `RdcuAuBrWork` reports it through `RdcuAuGlGone` outside the class table's calls. The engine stops both directions, sets `RF_GONE` on the streams' rings and answers `WINE_NODEV` for `AC_START` until reattach. The bridge stops any running class streams and issues no more starts until reattach.

  - The stream engine latches `RDCUCL_E_GONE` when retiring a data or feedback transfer, including during a stop drain. `RdcuAuClGone` reads the latch from every allocated stream engine as well as the class table's own latch. The bridge can therefore publish removal before a pending start in the same pass. The latch leaves the stream failure reason, stop status and WDM behaviour unchanged.

  It answers the milliseconds until a retry is owed, `0xFFFFFFFF` when none is.
- **`RdcuAuBrDetach`** (work context, may wait): the streams stopped, then `RdcuAuGlDetach`. The bridge is detached before the audio class instance and before attaching the same bridge again.

`Fill` and `Data` run inside the class table's `Work` and `RdcuAuClStart` (the stream engine's work context). They read the glue's rings, which `aeng_poll` writes. So the host makes the class table's calls, the bridge's and the engine's one at a time, as rdc-usb-dos's question 1030 (a) has it on its worker. The glue's header already says so.

## 4. USB MIDI through the engine (A3; rdc-usb-dos question 1031)

**The engine's MIDI operation answers.** `struct adevops`' `midi` and `RDCU_AUGL_FUNC`'s `MidiOut` return an `int`:

| Return | Meaning | `aeng_dev_midi` answers |
|---|---|---|
| 0 | the message was taken whole | `WINE_OK` |
| 1 | the message does not fit now | `WINE_BUSY` |
| 2 | the message can never fit | `WINE_BADFN` |

The synthesizer's path is unchanged. The edit is pinned in the engine's range map. The glue's `GlMidi` passes the answer through, and a NULL `MidiOut` answers 2.

**A second module, `src/class/audio/rdcuaumb.c` and `.h`**, gives the ports of one MIDI core instance (`RdcuMdClass`, `rdcumden.h`) to the engine. It holds no operating system's header and calls no operating system.

- **`RdcuAuMbAttach`** (work context, may wait). It makes one engine device for each of the MIDI core's port pairs, filter n pairing output port n with input port n (`RdcuMdMapPorts`; question 1448). Each device has no audio direction. Its caps are `WINAC_MIDI` where the pair has an output and `WINAC_MIDIIN` where it has an input. Its name comes from `RdcuMdGetName`, ASCII, each code unit above 7Eh written `?`, at most 47 characters.
  - At most `RDCU_AUMB_PORTS` (8) pairs are made. A pair the engine has no room for is left out and logged.
  - Each output port is bound to the bridge's notification and set to `RDCUMD_RUN` at the attach.
  - The `RDCU_AUMB` is the caller's until `aeng_shutdown`. A function that comes back is attached again with it, so its devices keep their numbers. A retained device stays gone and has no MIDI binding until its output RUN and registration succeed. A failed attach stops and unbinds any ports it brought up and leaves every retained device gone.
- **The output.** Each pair has a queue of `RDCU_AUMB_QUEUE` (1,024) bytes.
  - The `midi` operation takes a message whole into the queue and answers 0, or answers 1 when it does not fit now, or 2 when it is longer than the queue.
  - It then drains the queue into `RdcuMdWrite` at once (which never waits). Whatever `RdcuMdWrite` does not take stays at the head of the queue, so no byte is sent twice or dropped.
  - `RdcuAuMbWork` drains every queue again. The output port's notification may run in deferred context, so it only sets a flag. The host calls work again while bytes are queued or a revive is owed. Work answers 0 after a room notification or drain progress, 10 ms (`RDCU_AUMB_POLL_MS`) when bytes remain queued without progress, the time until a revive is due for a failed port, or `0xFFFFFFFF` when no pass is owed. With multiple ports it answers the shortest wait.
  - When a write answers `RDCUCL_E_GONE`, the pipe may have given up after a run of errors. The bridge keeps the queued bytes and accepts further messages that fit, answering busy when the queue is full. Work tries `RDCUMD_RUN` after 1,000 ms and paces further attempts at the same interval. After RUN answers `RDCUCL_OK`, a zero-byte write probes whether the pipe is live. A successful probe clears the revive request and work drains the queue. A RUN that answers `RDCUCL_E_GONE` marks the port gone at once. Otherwise `RDCU_AUMB_REVIVES` (10) consecutive unsuccessful attempts mark it gone. The bridge drops the queue and further messages answer 2.
  - On revive, a message whose head the core took before the pipe died goes out as a fragment after RUN because the bridge cannot recall bytes taken into the core's ring.
- **The input.** The `midiin` operation's open (1) and close (2) mark the input port's `RDCUMD_RUN` or `RDCUMD_STOP` owed, with its binding. `RdcuAuMbWork` carries them out, since `RdcuMdBind` and `RdcuMdSetState` may wait. Its read (0) is `RdcuMdRead`, which never waits, while the port runs. It answers -1 when the port is not open.
- **`RdcuAuMbDetach`** (work context, may wait). The queues are dropped, which is a removal with bytes queued. Every port is set to `RDCUMD_STOP` and unbound, then each device goes to `aeng_remove`. The bridge is detached before the MIDI class instance and before attaching the same bridge again.

## 5. What changes, what stays

These change:

- `struct aehost` gains one member at its end.
- The engine compares the magic from it.
- The MIDI operation answers.
- `RDCUAU_CL_START` and `RDCUAU_ES_CFG` gain four members at their ends. `RDCUAU_CL_START` passes them to the engine.
- The stream engine plans a host's target, growth and limit, and calls `Admit`.
- Two new modules, `rdcuaubr` and `rdcuaumb`.

These stay:

- The WDM front end's behaviour. It zeroes its start (`RDCUAU_CL_START`) and gives no `Admit`, so `TargetMs`, `GrowMs` and `LimitMs` are 0. The queue it gets is today's, byte for byte, and its suites stay as they are.
- The settings and their INF lines.
- The contract (`src/include`).
- The synthesizer.
- The engine's mixing.

## 6. Tests

All are host tests on the build host, with altered copies where a suite has them.

- **`tests/host/rdcuaute.c`:** a ring with the host's magic taken and one with WINUSB's refused when the host gives its own; 0 keeping WINUSB's; `aeng_ds_open` the same; the MIDI operation's three answers through `aeng_dev_midi`.
- **`tests/host/rdcuautp.c`** (the stream engine on the fake lower edge):
  - With the three members 0, the plan is today's at each speed and interval.
  - 150 ms at full speed: 16 packets and 10 transfers. At high speed, interval 1: 32 transfers.
  - A limit holding the target and the growth.
  - A ring bound under the target.
  - Growth of `GrowMs` once a run of failures, not once a transfer, up to the bound.
  - `Admit` seeing the plan, and a refusal: open data and feedback handles, nothing submitted, pipes closed, memory freed, alternate released under pacing and the clock claim released.
- **`tests/host/rdcuautg.c`:** `MidiOut`'s answers.
- **A new `tests/host/rdcuautb.c`** for the bridge, over the class table on the fake lower edge with an Audio 1.0 and an Audio 2.0 function:
  - The format and rate picked.
  - Starts and stops parked while the engine's calls go on, and carried out by the work entry.
  - A refused start leaves the engine running, with attempts held 1,000 ms apart until the wanted direction starts.
  - An ended stream stopping and then restarting after 1,000 ms with no new start request, with frames flowing again. An altered copy drops the automatic restart.
  - An underfilled lead takes new application data during a hold, and the fake pipe receives every byte in order after restart.
  - An ended stream closed with `AC_CLOSE` stops retrying after the engine idles, with no further starts over several seconds of fake time. An altered copy clears the engine's running flag on `Ended`.
  - A start on a removed device and a stream ending with `RDCUCL_E_GONE` both set `RF_GONE` on open rings and make `AC_START` answer `WINE_NODEV`. Neither direction starts again across several seconds of work. An altered copy retries after GONE. Detach and reattach of the same bridge restores its capabilities and device number.
  - Fill and Data converting mono, stereo, 24 and 32 bits and a converted 1.0 format.
  - The volume and the source. A source write that delivers `Ended(RDCUCL_E_GONE)` after the stop pass must set `RF_GONE`, make `AC_START` answer `WINE_NODEV` and stop the class stream before bridge work returns. An altered copy drops the return to the stop pass.
  - A source SET returning `RDCUCL_E_GONE` through the lower edge marks the engine device gone and prevents a pending start in the same bridge work call.
  - Playback transfers retire with `RDCUCL_E_GONE` during a stop drain while capture is waiting to start. The bridge reports removal in the same work pass, sets `RF_GONE` and makes `AC_START` answer `WINE_NODEV`. The class lock count matches a pass with no pending start. An altered copy ignores GONE during the drain.
  - Detach and attach again keeping the number.
- **A new `tests/host/rdcuautm.c`** for the MIDI bridge, over the MIDI core on the fake lower edge:
  - The engine's device limit.
  - A device that comes back keeping its numbers. A failed RUN during reattach leaves those numbers gone with no MIDI calls reaching the failed instance.
  - A full queue answering busy. With the core ring full, repeated work passes answer 10 ms. After room is notified, work drains the queue and answers 0. An altered copy asks for immediate work whenever bytes are queued.
  - A part taken by `RdcuMdWrite` and the rest sent once, with no byte twice.
  - A long system exclusive message taken whole, and one longer than the queue refused.
  - Ten consecutive failures giving up a pipe, busy while the queue is full, and ordered output resuming after a paced RUN. An actual removal answers 2 after RUN answers gone. Altered copies latch gone on a write or try RUN early.
  - A kept output pipe stays dead after RUN. A zero-byte probe detects this, retries stay one second apart, and ten tries latch the port gone.
  - Input opened, read and closed through the work entry.
  - A teardown parked, and a removal with bytes queued.
- **The audio suites of the WDM front end:** `scripts/test-aucore.ps1`, `test-aufe.ps1`, `test-aufw.ps1`, `test-aues.ps1` and `test-audio.ps1` passing unchanged, and the audio arrival check.

Guest readings: none here. They come with rdc-usb-dos's steps S2a to S2e, in its batches.

## 7. Questions

Each is decided under the maintainers' standing instruction (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, not a pick of the maintainers, an independent review to check it.

- **1444. Where the host's queue figures come from** (section 2). (a) Members of the start, 0 meaning today's behaviour. (b) New settings of the class table, `RdcUsbAudio...`, with their INF lines and documents. (c) A wider range for `RdcUsbAudioQueueMs`. **Recommended: (a).** The figures are facts of a host's service, not a user's choice. (b) and (c) would add registry values that the WDM front end would read and must document for no Windows use.
- **1445. How a target above the slots is reached** (section 2). (a) Longer transfers, the packets doubled up to 32 a transfer, half the slots kept for growth. (b) More slots than `RDCUAU_ES_DATA_MAX`. (c) The target held to 128 ms. **Recommended: (a).** It needs no bigger engine and no more memory than the time queued. (b) enlarges every instance, Windows' included. (c) does not meet rdc-usb-dos's question 833.
- **1446. What a late restart is** (section 2). (a) The first transfer lost whole or with a packet failed after one that ran clean. (b) Every such transfer. (c) Each resync. **Recommended: (a).** It counts each time the schedule ran dry once, as `usb_iso_late` does. (b) grows by the number of transfers in flight at one gap. (c) misses a gap that the layer below recovers by itself.
- **1447. The plan before the first request** (section 2). (a) `Admit` called with the plan before the select, refusal unwinding. (b) A separate planning call the host makes before the start. (c) None: the host reads the stats after the start. **Recommended: (a).** Only the class table knows the alternate it picks, so a separate call would repeat its choice. (c) sends to the device before the host may refuse. Amended (record 0105, section 2): Admit is called after the pipes are open and before the first submit, with their handles in the plan, as the video core's plan (question 1453); a refusal has selected the alternate and set the clock but submitted nothing, and both are given back. Reason: rdc-usb-dos reads a pipe's limits from the open pipe (RdcuPipeIsoInfo), which did not exist when Admit ran before the select.
- **1448. How MIDI ports are paired into engine devices** (section 4). (a) The MIDI core's filter pairing, output port n with input port n, as the WDM front end shows them. (b) Pairing by cable number, as WINUSB 1.4-pre's `midi_plan_cables` does for its one endpoint each way. (c) One device a port, unpaired. **Recommended: (a).** It equals (b) for a device with one endpoint each way and its cables numbered from 0 in both directions, which covers the devices read so far (the UM-ONE mk2, the rig's shapes). It keeps one rule across hosts and needs no change of the MIDI core. (c) doubles the devices against the engine's eight. Where a device's input cables differ from its output cables, the pairs differ from WINUSB's. That difference is recorded here, and rdc-usb-dos's question 1031 is answered with it.
- **1449. A message longer than the queue** (section 4). (a) Refused as `WINE_BADFN`. (b) Taken in pieces. (c) The queue made as large as the longest message a host may send. **Recommended: (a).** A message is taken whole or not at all, as rdc-usb-dos's step S2e asks. 1,024 bytes holds the system exclusive dumps of common devices. A host that needs longer sends them in parts.
- **1450. A start that fails** (section 3). (a) The direction stopped in the engine without its `Stop`, the start not retried for 1,000 ms. (b) Retried at the engine's next ask. (c) The function detached. **Recommended: (a).** (b) sends a refused start to the device at every pass, and (c) loses its number and settings for a passing refusal. Amended (record 0105, section 3): the engine's direction is no longer stopped; it stays running through the hold, the hold and the retry live in the bridge's work entry, BrStart always answers 0, and the stop reaches the bridge through the engine's idle stop (its BrStop). Reason: with the direction stopped, no stop could reach the bridge after the program closed its stream, so a refusing device was asked again every second until detach.

## 8. Release 1 of rdc-usb-dos: what this repository gives for Phase 8 (amendment)

Asked by rdc-usb-dos's record 0035, section 14 (its steps S2a to S2e). Nothing here changes sections 1 to 7; it lands them on the release line and compares them with USBWIN 1.3, which the maintainers name as the code to speed Phase 8 up.

### 8.1 Landing on the release line

Sections 1 to 7 were built on the line of release 1 (0.1.8.0). They are re-applied here, commit by commit, to 0.2.0.0, with the shared lists (the design index and the roadmap's question list) kept on both sides; no source file conflicted. The host suites `test-aucore` and the quick checks (lists, text, provenance, suite coverage) pass at the landed head. The question numbers 1444 to 1450 stay as written; the questions of this section start at 1469.

### 8.2 What USBWIN 1.3 adds to the audio core: nothing to arrive

USBWIN 1.3's `src/core` files named for Phase 8 were compared with what the audio core carries (record 0017, section 10; `scripts/arrival-audio/engine-files.json`):

| USBWIN 1.3 file | Against the arrival of WINUSB 1.4-pre | Result |
|---|---|---|
| `synth.c`, `synthtab.h`, `srctab.h` | SHA-256 | the same bytes as the arrival |
| `aeng.c`, `audio.h` | the arrival's text, the product name aside | `audio.h` the same; `aeng.c` differs only by insertions in the nine ranges the arrival holds (`HELD.tsv`: the WINAUDIO Sound Blaster emulation and the sound bridge, question 213), in no other line |
| `uaudio.c` (4,114 lines) | not an arrival: the correspondence model of the glue (question 218) | no new arrival; its behaviours are what record 0017 already merged with usb-wdm-free's `uac1` and `uac2` |
| `uaquirk.h`, `uavnd.h` | held by question 210 (Linux-derived) | unchanged by this record; question 1470 |

So no file arrives from USBWIN 1.3 for the sound engine, the synthesizer or the stream packing, and no provenance row is added: the comparison is this table (the hashes are those of the arrival manifest). Sound Blaster emulation is WINAUDIO's (its `sbemu.h`, behind `WIN_AUDIO`) and is not built; the USB side of the bridge AUDIOWIN plays through is another matter and arrives (section 9).

### 8.3 What the DOS host takes from this repository

The folders `src/class/audio` and `src/class/midi` (with the common and include folders it already takes), at a commit that carries sections 1 to 7; the audio class table's attach and detach, the glue's bridge and the MIDI bridge are called by rdc-usb-dos's host as record 0035, section 13.3 (A2b, A3) says. The MIDI pairing and the device limit are as section 4. The engine is driven on the host's worker (rdc-usb-dos question 1030); the host's table sets the queue target, growth and limit (section 2). This repository changes nothing else for those steps; a defect the host's steps show is fixed here, with a test, before the pin moves.

### 8.4 Isochronous on the contract

The class core opens its isochronous pipes through the adapter's contract row (record 0008, section 21; `RdcuPipeIsoInfo` read at the open for the packets a pipe holds) and paces its queue from the completions, with an explicit start frame where the controller has a frame axis. Nothing is added here. Two limits come from rdc-usb-core, not from this core: the xHCI core refuses an isochronous endpoint above one 4,096-byte page of payload (UAC at the usual rates fits; a SuperSpeed endpoint above it is the core's lift, in progress there), and no isochronous reading yet exists in a guest on any controller (rdc-usb-dos's step S2d and its final-round readings).

### 8.5 Tests

The landed suites as they are. New cases come only with a fix a host step needs. Altered copies keep failing as before.

### 8.6 Questions

1470. **USBWIN 1.3's `uavnd.h` stream packers and `uaquirk.h`** (section 8.2; question 210; task 7.8). USBWIN 1.3 carries them as generated from the Linux ALSA USB audio driver, Linux 7.4-rc3, a newer snapshot than the arrival's; the file's own words say they follow that driver. (a) Held as question 210 decided: the device tables as facts where used, the stream packers' bodies out; (b) the packers arrive as GPL-2.0-only files under a recorded exception, if the maintainers allow Linux-derived bodies here; (c) the packers written new from the device's documented layouts. **Recommended: (a)**: a USB audio device's standard classes play without them, the vendor devices they serve (caiaq, line6, usx2y, 6fire, hiface, bcd2000, ua101) are a few families, and the rule on Linux-derived bodies is the maintainers' to change. Decided: (a); the files are GPL-2.0-only and do not enter this or-later repository.

## 9. The sound bridge for a separately installed AUDIOWIN (amendment; question 1471)

The maintainers' decision: sound matches USBWIN. A user who wants Sound Blaster 16 for DOS programs installs AUDIOWIN (WINAUDIO) separately; this project builds no emulator. USBWIN's USB side offers the bridge AUDIOWIN plays through, so the USB side of the bridge comes here. Section 8.2's statement about the held ranges is corrected accordingly.

### 9.1 What arrives, and what stays out

USBWIN 1.3 is GPL-2.0-or-later by the maintainers' statement, so the consumer half of its bridge may arrive, cited: `usbwin:src/core/aeng.c` lines 1183-1204 (`br_own`, `br_peer_ok` and the bridge constants), 1397-1515 (the consumer: `brc_close`, `brc_in_close`, `brc_midi`, `brc_poll`), and the three small edits in the engine's poll and shutdown (lines 744-749 and 772-778, the non-WIN_AUDIO branches), with `struct winbridge`, `struct winbrmidi` and `struct winbrmidiin` of `usbwin:src/inc/winapi.h` (lines 374-419). It arrives as a candidate with its range map in `scripts/arrival-audio` like the engine did (record 0017, section 4.1): the held-range list shrinks by those ranges, each moved range recorded with its SHA-1. The producer half (lines 1205-1396 and the `WIN_AUDIO` branches: the bridge device, the MPU-401 queue writer, `sb_*`) is AUDIOWIN's own and stays out, with AUDIOWIN's emulator (question 213 stands for them).

### 9.2 What the consumer does, as USBWIN 1.3 has it

The consumer finds the producer's block (`plat_bridge_peer`), checks its magic `WBRG`, and while the producer's state is 1 and a sound output exists, plays the producer's ring (`struct winring` plus data, 16-bit stereo at the producer's rate) as a stream of the first output device with a rate converter, the ring read in place (`direct`), keyed by the producer's `seq`; it reports its outputs (`outs`: the count in bits 6-0, bit 7 for a MIDI output), its state and a `beat` the producer reads. When the ring's `rsv[0]` is `MIDI` it drains the producer's MIDI byte queue into the first MIDI output, and when the queue's `rsv` is `MIDN` it fills the producer's input queue from the first MIDI input (AUDIOWIN's `/USBMIDI` and `/USBMIDIIN`, the MPU-401 at 330h). The default output is the first sound device in the engine's list, as USBWIN's.

### 9.3 The three host calls, and how AUDIOWIN finds the consumer

The consumer takes three calls from its host, USBWIN's `plat_bridge_peer`, `plat_bridge_ring` and `plat_bridge_publish`; here they join `struct aehost` as members (0 for no bridge, which keeps every other host as it is), so the engine knows no platform. How each host finds the other side differs, and in USBWIN it is by USBWIN's own identity: DOS, INT 2Fh `D4h` answering `AL` `FFh`, `BX` `3357h` with `ES:DI` USBWIN's control block (the bridge block at offset 2272 of it, `OPT_USB` in its options word), where AUDIOWIN's multiplex `D5h` links back; Windows 95, 98 and ME, `Get_DDB` of USBWIN.VXD's device id `3D34h`, then the two dwords at offset 80 of the DDB (the DDB's size in the Windows 95 layout): `WBRG` and the linear address of the bridge block, nonzero; Windows 3.x with the DOS drivers, the control blocks the DOS drivers linked. AUDIOWIN has no knowledge of this project's drivers, and answering `D4h`, `3357h` and USBWIN's VxD id as USBWIN would is the identity of another product; section 9.6 records how it is done (question 1470).

### 9.4 Tests

The consumer is tested on the host against an emulated stand-in for AUDIOWIN: a test program that builds a producer block and a ring with the layouts above, runs the poll with a fake output and fake MIDI devices, and checks the stream it opens, the rate, `seq` changes, the beat, the MIDI byte flow in both directions, a full input queue, a producer that goes away and one that never comes. Altered copies of each rule. The reading with a real AUDIOWIN install is owed until a copy exists; it is listed among the untested parts of rdc-usb-dos's first release.

**As built.** The consumer runs inside the engine's serialized poll and closes playback and any open MIDI input at shutdown. The three optional `aehost` calls expose the producer, map its ring and publish the consumer block. The mapping call supplies the verified byte extent from the start of the ring header, with zero meaning no mapping. The host keeps the producer block and mapping valid through service, including timer ticks between polls. The consumer checks that the header and PCM region fit, and checks each advertised queue separately before accessing it. PCM sizes are powers of two from one four-byte stereo frame through 1 MiB inclusive. These sizes divide the 32-bit cursor range, so ring offsets agree across cursor rollover whether frames are decoded together or in separate batches. USBWIN uses a 64 KiB ring. Playback checks the ring magic and size on polls and timer service, uses the validated size for ring offsets, and rebuilds the stream on a sequence or device change. A misaligned read cursor supplies no frames. When the producer has advanced by more than the ring holds, playback rounds the oldest retained byte position up to the next frame boundary and decodes only complete frames. The MIDI output queue advances when the device accepts its bytes. When no MIDI output exists, the consumer discards the queued bytes by advancing the read cursor. The input queue is filled while requested and only up to its available room. The stand-in producer in `rdcuaubq.c` exercises mapping limits, the first sample after a partial overwrite, PCM and MIDI cursor rollover, MIDI input request and capacity checks, invalid occupancy and shutdown. The source excerpts and engine range map record the arrival and adaptations. Question 1470 is decided (b), section 9.6.

### 9.5 Question

**The interface reference.** The lookup above is the same one the public WINAUDIO project's header states (github.com/ages2001/WINAUDIO, `src/inc/winapi.h`, SHA-256 `cb8e3b90338137ced20e389f63fd6b51f9c1199bb67aefe2dcd9ca0609c3dcdb`, GPL-3.0 as its LICENSE says) under the older product names: the multiplex ids `D4h` (the USB driver) and `D5h` (the sound driver), the VxD ids `3D34h` and `3D35h`, `WIN_MAGIC` `42433357h`, `WIN_BROFF` 2,272, `struct winbridge` at the same offsets 0 to 28 with `WBRG`, `WINRING_MAGIC` `47523357h`; and that project's `winstor.asm` (`br_link`, `br_usbdos`, `br_wait`) and `platvxd.c` (`plat_bridge_peer`) read exactly the fields listed here and in USBWIN 1.3's. One answer therefore serves both AUDIOWIN and WINAUDIO. Nothing is copied from that project: its files are read as the interface reference, for layouts, constants and the order of calls. Its `struct winbridge` has no MIDI bit in `outs` and no MIDI queue; a producer without them never sets the queue's marker, and the consumer's MIDI paths stay idle.

**Two cases of the clash rule.**
- **USBWIN.SYS loaded after this driver.** USBWIN hooks INT 2Fh at its start with no check for an earlier answerer, so its hook sits in front of ours and answers `D4h` itself: the later USBWIN wins. This driver detects it at link time and at every service pass (about once a second) by asking `AX` `D400h` through the chain and comparing the `ES:DI` that comes back with its own block: a different block means another answerer is in front. The driver then releases its bridge: it clears `OPT_USB`, `state` and `outs` and the `WBRG` magic in its block, zeroes the block's `peer`, and has its `peer` host call answer none, so the engine closes any stream it plays from a producer's ring. An AUDIOWIN that already linked to this driver's block keeps the address of a block that now reads as a USB driver that is not running USB; it finds no bridge and stays silent until it is loaded again after USBWIN. The step-back is logged. Nothing is written into USBWIN's block.
- **`AL` `04h` (a V86 monitor becoming a VCPI client).** WINAUDIO's V86 monitor calls `D4h` `AL` `04h` (`ES:DI` three descriptors, `EBX` a protected-mode entry) on every answerer of `3357h`; USBWIN copies the descriptors and the entry into its own GDT for its standard-mode VCPI server. This driver has no VCPI client and no GDT to give them to: it does not answer `AL` `04h`, or any `AL` but `00h`, and passes the call down the chain with every register and all memory unchanged (it reads neither `ES:DI` nor `EBX`). The monitor's call is then a no-op for this driver, which is correct, since the driver takes nothing from the monitor; where USBWIN is in front it handles `04h` itself.

1471. **Who the bridge answers to** (section 9.3). (a) The bridge is this project's: its own ids, so that AUDIOWIN learns to look for this project's driver; (b) the driver answers as USBWIN does (`D4h`, `3357h`, USBWIN's device id), so an unchanged AUDIOWIN finds it; (c) (a) on every host and, in DOS only, the optional WINUSB-interface program carrying the bridge block as well. **Recommended: (a)**. **Decided by the maintainers: (b)**, as a compatibility answer only, with the clash rule of section 9.6.

### 9.6 The maintainers' decision: answer as USBWIN, and the clash rule

The maintainers decided that an unchanged AUDIOWIN must find this project's USB side, so the hosts answer as USBWIN does. The engine's side is unchanged by it (the three host calls of section 9.3 stay the whole interface); what changes is each host's answer, set out in rdc-usb-dos's record 0035, section 14.7: in DOS the driver itself answers INT 2Fh `D4h` (`AL` `FFh`, `BX` `3357h`, `ES:DI` a control block in USBWIN's layout, the bridge block at offset 2,272, `OPT_USB` in the options word at offset 20) at CONFIG.SYS time; in 386 enhanced mode the VxD side answers `Get_DDB` for USBWIN.VXD's device id.

**The clash rule.** This is compatibility only. A host that finds USBWIN already present does not answer: in DOS, when `AX` `D400h` is already answered with `BX` `3357h` by a program that is not this driver; in a VxD host, when a device with USBWIN's id is already loaded. It logs that it stepped back and leaves the bridge to USBWIN; this driver's own interface and its other functions are unaffected. Where this driver answers, it answers only the bridge's needs and the installation check; it does not answer WINUSB's other calls as a USBWIN would (record 0007, section 14 keeps that for the optional WINUSB-interface program). The reading with a real AUDIOWIN install is owed on box 3 and waits until a copy exists; the stand-in producer of section 9.4 is the host-test proof until then.

## 10. As built

The shared PCM byte counters wrap at 32 bits. As in USBWIN 1.3's winsound.c, the first byte of a frame is at its counter modulo the ring size. Carrying the physical offset through counter wrap would differ by 2^32 modulo the ring size. A frame can straddle the end of a ring when that wrap shifts the frame alignment. Playback, including the sound bridge, gathers a split frame before decoding. Capture encodes a split frame before scattering it, and real-time padding writes silence by the same split. The temporary storage fits one frame of up to eight 32-bit samples. Each stream advances its counter by whole frames and recomputes the offset from that counter. Playback overrun recovery rounds the skip up to a whole number of frames relative to the prior read counter.

OPEN clears RF_GONE on a valid ring so it can be reused after removal. START answers WINE_NODEV for a gone device or ring, including when the bridge reports the class table's removal latch. Removal retires existing stream handles even if the same device number returns. CLOSE releases those handles. Host fixtures check exact playback and capture samples through counter wrap and the physical end of a 61,440-byte ring with 3-, 4- and 6-byte frames. They check the bytes around the ring, real-time padding and START before and after re-registration.

### 10.1 Synchronous start failure and host admission

A device operation that fails to start its direction makes OPEN or START
answer WINE_BUSY. OPEN releases its stream number and START clears the
stream's running flag. The bridge's deferred start and retry still follow
section 3.

The admission callback may lower Queue and QueueMax to fit a controller's
packet budget and may never raise them. The engine caps both at the original
plan. It refuses a Queue below three transfers (or below the plan's own Queue
when it is smaller), or a QueueMax below Queue, with RDCUCL_E_PARAM. The
buffers and open pipe capacities use the original allocation. A refusal
still unwinds before submission.

The host suites exercise a failing device start, the reuse of its stream
number, silence after a failed START when the direction runs again, the
admitted queue and growth limit, and the refusal path. Each altered copy
must fail the assertion for the rule it breaks.
