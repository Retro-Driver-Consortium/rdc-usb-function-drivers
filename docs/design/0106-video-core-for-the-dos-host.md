# 0106 - The video core for rdc-usb-dos's host: the time queued ahead, the plan before the first submit, and a frame read in pieces

**State.** Proposed. Roadmap task 8.1's core (`src/class/video/rdcuvdco.c`), for rdc-usb-dos's cameras. Asked by rdc-usb-dos's record 0036, section 11: its steps V2 and V3, and its questions 1032 and 1034. Questions 1451 to 1455 (section 6).

## What was read

- `src/class/video/rdcuvdco.h`, the upward calls and their contexts.
- `src/class/video/rdcuvdco.c`:
  - The transfers' figures: `NXFER`, `NPKT_HS`, `NPKT_FS`.
  - `StartNow`, the probe, the commit, the three frames, the alternate picked, the transfers allocated and the first submits.
  - `FrameDone`, a frame finished and its error flag.
  - `GetFrame`.
  - `StopNow` and `FreeBuffers`.
- `src/class/video/rdcuvdio.h` (`WINUSB_VID_FRAME_HDR`).
- `scripts/arrival-video/video-ranges.json`, the edits of the arrived file.
- rdc-usb-dos's record 0036, sections 2 and 11, and its question 851.

Nothing was run for this record.

## 1. The host's settings for an instance

A new upward call, `RdcuVdSetHost(inst, cfg)`, gives an instance the host's figures. Its context is work, outside the lock, and it never waits. It answers `RDCUCL_E_BUSY` while a stream runs. It is called between the attach and a start, or while stopped. An instance never given one keeps today's behaviour, and the WDM front end does not call it.

`RDCUVD_HOSTCFG` has five members:

- **`QueueMs`**, the time to queue ahead. 0 means the core's own figures, six transfers, or fewer when `XferMax` is smaller, of 32 packets at high speed and 16 at full speed.
- **`Pieces`**, 1 when the host reads frames by `RdcuVdReadFrame` (section 3). Then a frame in error never becomes the ready frame.
- **`Plan`**, which may be NULL.
- **`Context`**, the plan's context.
- **`XferMax`**, the maximum transfers in an isochronous queue. 0 uses `RDCUVD_XFER_MAX` (16). The core caps the limit at `RDCUVD_XFER_CEIL` (64), the hard bound for host arrays and the plan.

## 2. The time queued ahead, and the plan (V2; rdc-usb-dos question 1034)

**The queue.** With `QueueMs` 0, the core uses `NXFER` transfers of `NPKT_HS` or `NPKT_FS` packets, subject to the host transfer limit and the largest transfer the lower edge accepts. With `QueueMs` given, on an isochronous alternate:

1. The service interval is the endpoint's: 125 us at high speed and above, 1 ms at full speed, times 2 to the power of `bInterval` - 1.
2. The packets of a transfer start at the core's own figure, and the transfers are `QueueMs` over the span of one transfer, rounded up, at least `NXFER` when the host limit allows it.
3. While more transfers than the host's limit are needed, the packets double, up to `RDCUVD_PKT_MAX` (64), and within the largest transfer.
4. The transfer count is capped at the host's limit.

With the default transfer limit, at high speed and one microframe, 150 ms asks 1,200 packets. It gets 16 transfers of 64 packets, 1,024 packets, 128 ms, as WINUSB's 1,024-packet bound gives 127 ms (rdc-usb-dos record 0035, section 4). At full speed and one frame, 150 ms is 10 transfers of 16 packets. A bulk stream keeps its fixed queue.

Plans that fit use the instance's embedded table. Larger plans allocate a stream table on the heap sized by the planned transfer count and packets per transfer. The plan reports the transfers actually allocated.

**The plan.** When `Plan` is not NULL, `StartNow` calls it after the commit, the alternate's select, the pipe's open, the three frames' and every transfer's allocation, and before the first submit. It passes `RDCUVD_PLAN`:

- The negotiated `FourCC`, `Width`, `Height` and `Interval`.
- The frame's bytes as the core takes them, the bytes of each of its three buffers, and `Frames` (3).
- The negotiated payload.
- `Iso`; for an isochronous stream the `Alternate`, the endpoint's `bInterval`, the bytes a service interval and the packets a transfer.
- The transfers actually allocated, which may be fewer than asked, and their bytes.
- `QueuedUs`, the time they queue: transfers times packets times the service interval; 0 for bulk.
- The device's speed.
- The pipe's handle, so that the host can read its own adapter's limits for that pipe (rdc-usb-dos's `RdcuPipeIsoInfo`, kept by its adapter).

A status other than `RDCUCL_OK` refuses the plan. The core then closes the pipe, puts alternate 0 back, frees the transfers' buffers and the three frames, and `RdcuVdStart` answers that status, with nothing submitted. The plan is called in the start's context, work, outside the lock; it may not wait and may not call into the instance.

## 3. A frame read in pieces (V3; rdc-usb-dos question 1032)

A new upward call, `RdcuVdReadFrame(inst, Offset, Out, Size, Hdr)`, sits beside `RdcuVdGetFrame`, which stays as it is. Its context is the same as `GetFrame`'s, and it never waits. `Pieces` should be 1 for this reader, and the two readers are not mixed on one instance.

- **Offset 0.** It gives up a hold left by an earlier reader. It takes the newest ready frame whose sequence is newer than the last one taken by this call, and answers `RDCUCL_E_BUSY` where there is none. It holds that frame: the frame moves into the reader's buffer, the third of the three, as `GetFrame` moves it, so a hold costs no memory and the camera keeps filling and finishing frames into the other two. It writes `Hdr` (sequence, the frame's whole length in `Bytes`, the format, sides, time and flags), copies up to `Size` bytes from the start, and answers the bytes copied.
- **A later offset.** It copies from the held frame at that offset, and answers `RDCUCL_E_BUSY` where nothing is held. An offset past the end copies nothing.
- **The hold ends** when a copy reaches the frame's end, or at the next offset 0.
- **A frame finished during a hold** becomes the ready frame and is taken by the next offset 0, in its turn.
- **A stopped camera** answers `RDCUCL_E_PARAM`, as `GetFrame` does, and a stop ends the hold.

**Frames in error** (`Pieces` 1). `FrameDone` keeps a frame in error out of the ready slot: the ready frame stays the last good one, the error is counted, and the camera is not told of a frame. A frame is in error when:

- its length is not the uncompressed frame's, as now;
- it overflowed, as now;
- a packet of it failed, as now;
- for Motion-JPEG, it does not begin with SOI (FFh D8h), or no EOI (FFh D9h) lies within its last 64 bytes. Where an EOI lies within them, the frame's length ends right after it, so that EOI ends the frame, as rdc-usb-dos's question 851 holds a frame. WINUSB's `uvc.c` checks a frame the same way and does not give one in error.

With `Pieces` 0 a frame in error is given with its flag, as now.

## 4. What changes, what stays

These change. Each change to the arrived `rdcuvdco.c` and `rdcuvdco.h` is an edit of `scripts/arrival-video/video-ranges.json`, with its reason.

- The two new upward calls.
- The host's figures held by the instance.
- The transfer table's size.
- The queue's planning with `QueueMs`.
- The plan before the first submit.
- `FrameDone`'s rule with `Pieces` 1.

These stay:

- Everything the WDM front end and the viewer see: it never calls `RdcuVdSetHost`, so `QueueMs` is 0, `Pieces` 0 and `Plan` NULL.
- The contract (`src/include`).
- `rdcuvdio.h`.

## 5. Tests

All are host tests of the video core on the fake lower edge, in its suite (`scripts/test-video.ps1`), with altered copies where the suite has them.

- **V2:**
  - No host figures: the same transfers, packets and sizes as now, at full and high speed.
  - `QueueMs` 150 at full speed (10 transfers of 16 packets) and at high speed with one microframe (16 of 64).
  - A largest transfer that halves the packets.
  - An isochronous queue with host limits above and below the default, zero for the default, and a limit above the ceiling. Check both reaching the limit and meeting the requested time below it.
  - A plan that sees every figure, the transfers counted from those actually allocated (an allocation failing part way).
  - A refusal: nothing submitted, alternate 0 selected again, the pipe closed and every allocation freed.
  - A camera whose answer to the probe changes the format or the payload asked, the plan carrying the camera's choice.
- **V3:**
  - A frame read in pieces of several sizes, the bytes equal to the frame.
  - Offset 0 with no new frame answering busy.
  - A later offset with no hold answering busy.
  - A hold left, released by the next offset 0.
  - A good frame finished during a hold, taken next.
  - A frame in error (wrong length, a lost packet) never given, the last good frame still the one ready.
  - A Motion-JPEG frame without SOI or without EOI left out, and one with padding after EOI given cut at EOI.
- **The front end:** the video suites (`test-video.ps1`, `test-videofe.ps1`, `test-videofl.ps1`, `test-videopc.ps1`, `test-videosm.ps1`, `test-viewer.ps1`) passing unchanged, and the video arrival check.

Guest readings: none here. They come with rdc-usb-dos's steps C2 and C3, in its batches.

## 6. Questions

Each is decided under the maintainers' standing instruction (maintainers: "If agent raises a question or you need to make a decision, you may take the recommended option and consult [an independent review] with it."; the words in brackets stand for the reviewing tool the instruction names, which this repository does not name): the recommended option taken, not a pick of the maintainers, an independent review to check it.

- **1451. How a host gives its figures** (section 1). (a) An upward call of the core, `RdcuVdSetHost`, the WDM front end not calling it. (b) A setting of the class table, `RdcUsbVideo...`, with its INF line. (c) Members of `WINUSB_VID_START`. **Recommended: (a).** The figures are a host's facts, not a user's. (b) would add a registry value Windows reads for nothing, and (c) changes the arrived interface structure every client shares.
- **1452. How a long queue is reached** (section 2). (a) More transfers, then longer ones, up to 16 of 64 packets. (b) Longer transfers only, six kept. (c) The core's 24 ms kept. **Recommended: (a).** Six transfers of 200 packets would need transfers larger than a layer below takes, and (c) does not hold against rdc-usb-dos's service lateness (its record 0036, P3).
- **1453. When the plan is asked** (section 2). (a) After every allocation and the pipe's open, before the first submit. (b) Before the alternate's select, from figures computed ahead. (c) After the first submit. **Recommended: (a).** The plan carries the transfers actually allocated and the pipe whose limits the host reads, which exist only then. A refusal still sends no transfer. (b) would count transfers that may not be allocated, and (c) sends before the host may refuse.
- **1454. Frames in error for the piece reader** (section 3). (a) Kept out of the ready slot by `FrameDone` when the host asks it, the last good frame staying ready. (b) The reader skipping a ready frame in error. (c) Given with a flag. **Recommended: (a).** With (b) a good frame followed by a bad one before a read is lost to the reader, where WINUSB's DOS path keeps the good one. (c) is not what rdc-usb-dos's question 1032 asks.
- **1455. A Motion-JPEG frame's marks** (section 3). (a) SOI at the start and EOI within the last 64 bytes, the length cut after EOI. (b) EOI exactly at the end. (c) No check in the core, left to the host. **Recommended: (a).** It keeps the cameras that pad after EOI, as WINUSB does, and still gives a frame that EOI ends, as rdc-usb-dos's question 851 asks. (c) gives the host a frame it must refuse after the reader has taken it.
