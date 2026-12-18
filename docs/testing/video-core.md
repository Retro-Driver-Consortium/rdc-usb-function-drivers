# The video core, on the build host

Open Watcom commands recorded without -we are from earlier runs. Current host-test scripts use `-we`.

Readings of design record 0041: the video core (`src/class/video`), its arrival and its host test, then its move onto the class-driver contract (section 7). Host tests only: no controller, no system, no camera and no emulator, so nothing here streams from a device.

## On the contract (record 0041, section 7)

- **This repository:** branch `wt/vdct`, the commit that adds this section (cut from `wt/video81` at `1aef26e`).
- **rdc-usb-core:** its `src/include/rdcutypes.h`, read in place from the checkout named by `-CoreDir`, at `7ebfbb6`.
- **The test:** `tests/host/rdcuvdtc.c` with `src/class/video/rdcuvdco.c` and `src/common/rdcuclut.c`, on the fake lower edge bound to the fake host (`tests/host/rdcuclfl.c`, `rdcuclfb.c`, `rdcuclfh.c`, `rdcuclfw.c`), by `scripts/test-video.ps1`. The camera is the test's: its control transfers answered through the fake lower edge's `Answer` hook (GET_DEF defaults, the longest SET_CUR of the probe it takes, a refused commit, a format it chooses, its dwMaxVideoFrameSize and dwMaxPayloadTransferSize, the processing unit's brightness), its isochronous packets set through `IsoPackets`, its bulk transfers filled before the fake completes them. The configuration descriptors are built in the test (four formats and three isochronous settings, or a bulk endpoint), not captured from a device; the device is at high speed.
- **The arrival check:** `python scripts/arrival-video/video_arrival.py check --winusb14-dir <WINUSB 1.4-pre>`: the candidate's 4 files, 1,748 lines, 12 held ranges left out, 0 differences; the map's 14 ranges, 0 renames and 147 edits at 0 failures; the three destinations equal to the text the map builds. Its `self-test`: 0 failures.

| Compiler | Checks | Failures | Build warnings | Altered copies caught |
|---|---|---|---|---|
| gcc 32-bit in WSL | 502 | 0 | 0 | the new copies of this change, each caught |
| MSVC 6.0 (`cl -W3`), x86 | 502 | 0 | 0 | 58 of 58 |
| Open Watcom 2 | 502 | 0 | 0 | 58 of 58 |

Single readings; the test is deterministic, with no timing and no device. This change replaced the stop-taken-during-the-restore case with the reset held before its end while a stop is taken on another thread, and a later change held the stop to every reset begun (record 0044, section 16): a stop that finds a reset running waits until every reset begun has ended (`ResetsEnded` equal to `ResetGen`), then takes the stream only if nothing else holds it, answering busy otherwise, so a reset that ends while `Work`'s recovery holds the stream, or a second reset begun and ended before the stop looks again, never has the stop answered as if the camera had stopped. `scripts/test-video.ps1` ran both compilers and every altered copy (502 checks, 0 failures; 58 of 58 caught on each), and gcc under WSL, not one of the project's compilers, the baseline and the new copies: a stop answered busy taken as done, a stop not waiting for every reset begun, a stop in a reset that loses the restore's stream, a stop whose close a later reset refused answered done, a stop whose alternate 0 was refused answered done, a stop with a kept transfer answered done, and (in `rdcuvdtw.c`, below in `video-sm.md`) a failed start joined once only. A copy that would leave a reset never ending ends it in the test's hook, so the copy fails rather than hanging the suite.

What the checks hold the core to besides the arrival's (below, kept against the instance's calls):

- **Attach:** a streaming interface that is not a control interface, a control interface not among the interfaces given, and a streaming interface not among them, refused; the camera's name from its vendor and product, its id and device number 0 (the host's); nothing opened or sent at the attach.
- **Isochronous:** the pipe stated with six transfers of 32 packets of the setting's bytes; 32 packets back to back, one a service interval; each transfer as soon as possible (`RDCUCL_XF_ISO_ASAP`, the fake's `LastStartFrame`); 8 packets of 512 bytes where the layer below takes 4,096 bytes at most; a start whose transfer the layer below refuses ends with every pipe closed and alternate 0.
- **Bulk:** the pipe stated with six transfers no longer than the layer below's largest, six given, a short one no error; a payload over two transfers; every transfer given again.
- **The host:** told of each frame, nine in the frames case, in a completion's context with no lock held; the frame read 0 when there is none and `RDCUCL_E_PARAM` from a camera that does not stream.
- **The stream:** a refused resubmit given again by `Work`, which asks again 10 ms on while it is refused; a kept transfer: the stop frees nothing it may hold, no stream again, the detach frees nothing of the instance; a close refused at a reset's gate leaves the pipe and the buffers and the stop answers busy, not done, the next stop closing and freeing them; a reset whose gate refuses the close of a stop that has already taken the stream: the stop answers busy, `Work` starts and gives nothing, and asked again once the gate is open the stop ends the pipe and answers done; the pipe closed but alternate 0 refused by the layer below (out of memory, as the adapter's request that cannot be allocated, the fake lower edge's `SelectFails`): the stop answers that refusal, not done, and asked again takes alternate 0 and answers done; a kept transfer: the stop closes the pipe and answers `RDCUCL_E_KEPT`, not done, the streaming alternate still selected, and again when asked again; a device reset while streaming sets the control again, negotiates again, opens the pipe with no transfer given, and `Work` gives them after it, frames following; a reset while not streaming starts nothing; a failed restore leaves no stream; a detach with six transfers in flight.
- **The order of completions:** two transfers completed in the reverse order, the later one's end of frame held until the earlier one's payload is in, the frame in the order given; a completion that comes while another is put together (made from the host's frame notice) left to it, the frames in order; every frame put together after refused resubmits, none held for a place left empty.
- **Resets and calls:** a restart whose stop finds a kept transfer sends, opens, frees and allocates nothing; a stop taken while the reset is held before its end (its restore has restarted the stream, on another thread, the fake host's stall hook running the reset's end) waits for the reset's end, which ends what the restore started (the stream read at the reset's end, before the stop takes it), `Work` gives nothing, and the camera starts again at once; a stop taken during a reset that ends and a whole second reset begun and ended before the stop looks again: the stop ends with the camera stopped and it starts again at once; `Work`'s recovery holding the stream, a reset begun under it at each of its first four control transfers and ended well or failed while a stop waits: the stop answers busy, not done, and asked again once `Work` has let the stream go it stops the camera (after a failed reset a start answers busy); a peer's reset made inside a control call while the stream runs and a control is set, as a call parked beneath it on a host with no thread: nothing waits, the control is answered, nothing is restored inside the call and `Work` is asked, and `Work` sets the control again and starts the stream again, frames following; a second reset before that `Work` is not held up by the pipe the first marked, and its end recovers the control and the stream; a detach whose close a reset's gate refuses stalls until the gate lifts (the fake host's stall hook lifts it) and returns with every pipe closed and no memory left.
- **Descriptors cut short:** an uncompressed format of 21 bytes and an MJPEG format of 3 refused, a whole MJPEG format after them read; a processing unit whose bControlSize runs past it read to its end only (no control), the bytes after each set so that a read past it would show.
- **Every case** ends with no operation refused by the fake lower edge for its context or the lock, no service called against the fake host's rules, every pipe closed and no memory left, but the kept case, whose memory stays.

The altered copies (`scripts/test-video.ps1`): the arrival's 22 (below), `def-required` now returning the contract's status and `probe-none-taken` found by the comment after `ProbeSet`; and 30 of the move's rules: the transfer not as soon as possible, the packets on top of each other, the largest transfer ignored for packets and for bulk, a short bulk transfer an error, the bulk pipe stated with one transfer, a refused resubmit lost, `Work` not asked again, a kept transfer's buffers freed at the stop and its instance at the detach, a close at a reset's gate taken as done, the transfers given inside the reset's restore, `Work` not asked after it, the controls not set again, the host not told of a frame, told with the lock held, a streaming or control interface not given taken, a frame read from a camera that does not stream, completions put together in the order they come, a completion during another's assembly put together at once, a refused submit's place not given back, a restart after a kept transfer going on, a stop taken during a reset not ended at its end, the stream and controls a reset left owed under a call not recovered by `Work`, a detach not waiting out a reset's gate, the controls not set again by the recovery, an uncompressed or MJPEG format or a processing unit read past its length.

## At the arrival, on the interim seam

The readings below were of `wt/video81`, before the move; its test, on a fake of the seam, was rewritten for the contract (above).

### What was run

- **This repository:** branch `wt/video81`, the commit that adds this record.
- **The source:** WINUSB 1.4-pre, a folder with no commit, `src/nt/src/usbvideo.c` (SHA-256 `c719df0d36da91bb19b897cf25e6a44f00764871d87d2808a58fc483cd26af78`), `usbvideo.h`, `winusbioc.h` and `src/core/uvc.c`, by `candidate/winusb-1.4-pre/video` and `scripts/arrival-video`.
- **rdc-usb-core:** its `src/include` (`usbnt.h`, `usbos.h`, `rdcutypes.h`) read in place, from the checkout named by `-CoreDir`.
- **The test:** `tests/host/rdcuvdtc.c` with `src/class/video/rdcuvdco.c`, by `scripts/test-video.ps1`. The seam's calls the core makes are the test's fakes: `UsbControl` answers a scripted camera (its GET_DEF defaults, the longest SET_CUR of the probe it takes, a refused commit, a format it chooses, its dwMaxVideoFrameSize and dwMaxPayloadTransferSize), `UsbSubmit` keeps the transfers, which the test completes by hand with payloads it builds. The configuration descriptors are built in the test (a UVC camera of four formats and three isochronous settings, and one with a bulk endpoint), not captured from a device.
- **Compilers:** MSVC 6.0 (`cl -W3`, with `-MT` since the race below); Open Watcom 2 (`wcl386 -w3 -bt=nt`, with `-bm` since the race). Both x86.

### The arrival check

`python scripts/arrival-video/video_arrival.py check --winusb14-dir <WINUSB 1.4-pre>`: the candidate's four files equal their sources less the held ranges (4 files, 1,748 lines, 12 held ranges left out), the map's 14 ranges, 1 rename and 14 edits at 0 failures, and the three destinations equal to the text the map builds. Its `self-test`: 21 cases of the engine's code it shares, and the plan's and the map's own rows, 0 failures.

### The host test

| Compiler | Checks | Failures | Build warnings | Altered copies caught |
|---|---|---|---|---|
| MSVC 6.0 | 81 | 0 | 0 | 22 of 22 |
| Open Watcom 2 | 81 | 0 | 0 | 22 of 22 |

Single readings; the test is deterministic, with no timing and no device. What the checks hold the core to:

- **Formats:** the formats and frames of a configuration read by `UvcAttach`: uncompressed by GUID, MJPEG, frame based (a GUID of `mjpg` taken as MJPG), the frame-interval lists sorted shortest first, a continuous range as its minimum, default and maximum, a frame descriptor too short ignored, the processing unit's controls as selectors, a camera with only isochronous settings refused on a controller with none.
- **Probe** (the changes carried from `uvc.c`): the requests in order and at their lengths for a UVC 1.0, 1.1 and 1.5 camera; the structure starting from the camera's GET_DEF defaults, and zero, not what a hostile camera wrote before it refused (the seam writes nothing on a refused read), when GET_DEF is refused; a 1.5 camera sent 48, 34 and 26 bytes in turn and taking the first it can, a 1.1 camera never sent 48; the GET_CUR and the commit at the length taken; a camera that takes no length failing with the answer to its last try (the fake answers each length differently) and nothing started; every request on the streaming interface; a refused commit starting nothing; the interval asked for; a format the camera chose taken as it is.
- **Setting:** the smallest isochronous setting that carries the payload, the largest when none does, the transfers' size, a stop returning to setting 0, a bulk endpoint when there is no setting.
- **Frames:** whole frames from payloads with their headers taken off; the header's error bit; a short frame; a lost packet; a new frame id ending the frame before it with no end bit; the newest frame given; a read cut short flagged; a frame larger than its buffer cut and flagged; a bulk payload that spans two transfers with its end bit held to the last.
- **Controls** (a later fix): a processing unit control read through `RdcuVdControl` and the core's `ControlNow` answers the camera's GET_CUR, GET_MIN, GET_MAX, GET_DEF and GET_RES when every GET answered its whole value; a refused GET is answered by its status, a short GET by `RDCUCL_E_IO`, neither read as a value; a set writes the value and reads it back, and a refused set is refused.

The altered copies (`scripts/test-video.ps1`): nine of the two carried changes (the probe from GET_CUR, the garbage of a refused GET_DEF kept, a refused GET_DEF ending the start, the probe at one length, a longer form than the version names, the length taken not used, the shortest form first, the shortest never tried, a probe none of whose lengths was taken answered as taken); and thirteen of rules of the file as it came (a refused commit taken as done, the camera's chosen format ignored, the largest fit and the first setting for a payload, an interval list unsorted, the end bit of a payload that goes on taken at once, a bulk payload not followed across transfers, a new frame id, the error bit, the wrong size, a lost packet, an overflow and a read cut short not flagged). At first the overflow copy was not caught, because a frame of a format with a fixed size is flagged for its size anyway; the test then took an MJPEG stream, whose frames have none.

Later fixes of the core, each with its cases and altered copies, on the contract core (section 7; `tests/host/rdcuvdtc.c`):

- **Descriptors read within their length:** an uncompressed format descriptor is taken only with its whole 27-byte fixed part, a frame-based one with 28 and an MJPEG one with 11 (UVC 1.1), and a processing unit's control bitmap is read only as far as its descriptor holds; a descriptor whose length runs past the configuration ends the walk, which `RdcuClUtNextDesc` (`src/common/rdcuclut.c`) already refuses, so the walks carry no check of their own for it. Cases: `TestShort` (an uncompressed descriptor of 21 bytes, an MJPEG descriptor of 3 and a processing unit of 8 bytes naming a 3-byte bitmap, each read only as far as it goes) and `TestOverrun` (a processing unit that claims 20 bytes and has 8 at the end of the control interface, a format that claims 27 and has 5 at the end of the streaming interface, the bytes after the end set so that a read past it would show); altered copies `format-21-byte-taken`, `mjpeg-short-taken` and `short-pu`, each the file as it arrived.
- **Control reads answered whole:** `ControlNow` answers done only when each of its five GETs answered its whole value, returning the refused GET's status or `RDCUCL_E_IO` for a short answer, where the file as it arrived ignored each GET's result and answered done, so the controls map (record 0044, section 6) read cleared fields as the camera's. Cases: `TestControls` (a read of the five values, a refused GET_MIN, a short GET_MAX, a set and a refused set); altered copies `control-get-refused-read` and `control-get-short-read`.
- **Not carried:** the seam core's worker queue, which two earlier branches of this repository fixed (a request claimed under the lock before it runs, with a threaded race test of it), does not exist on the contract core, whose requests run on the host's work entry (section 7); neither change nor test applies. The SuperSpeed endpoint companion read within its length has no case of its own: `RdcuClUtNextDesc` refuses an overrunning companion too.

With these the test is 526 checks and 59 altered copies, on the fake lower edge as in section 7:

| Compiler | Checks | Failures | Build warnings | Altered copies caught |
|---|---|---|---|---|
| MSVC 6.0 | 526 | 0 | 0 | 59 of 59 |
| Open Watcom 2 | 526 | 0 | 0 | 59 of 59 |

Single readings. The format part's own test, `scripts/test-videofe.ps1` (`tests/host/rdcuvdtf.c` with `src/class/video/rdcuvdfm.c`): 38 checks, 0 failures, 0 build warnings and 8 of 8 altered copies caught with each of MSVC 6.0 and Open Watcom 2.

## Failed video transfers

Issue 0008 was found by reading the code. There was no field report.
The tests ran on the fake lower edge. There was no guest or camera
reading.

`tests/host/rdcuvdtc.c` ran against a copy of the unfixed core first.
Both compilers reported 1,334 checks and 18 failures with zero build
warnings. The failures included damaged MJPEG frames with no error flag
and a continuation taken for a new frame. No existing test assertion
changed.

The added cases cover I/O and stall errors, a failed first, middle or
last transfer of a split payload, and a failure that consumes only some
of the requested USB packets. The continuation bytes look like a frame
header. The cases check recovery at a short transfer, at a short packet
in a full transfer, and at the discard bound. They also check a loss
across a frame ID toggle on bulk and isochronous streams, a single lost
isochronous packet, a deferred end bit, a short-transfer error and a
stop followed by a start.

The stop-time reset tests ran with the earlier bulk fix still in place
and before halt clearing was added. Each compiler reported 1,482
checks, two failures and zero build warnings. The stop made no pipe
reset and the fake's configured reset refusal went unused.

The tests now check one reset before closing a failed bulk pipe, a
successful restart that delivers a clean frame, and no reset for a
clean bulk stream, a short-transfer error alone or an isochronous gap.
They also check that a refused pipe reset leaves the close and stop
answer intact, and that a stop refused by a device reset's gate can be
retried after the gate opens. The altered copy that leaves the mark set
tries to reset again at that second stop and fails the test.

A short completion of 512 bytes out of 1,024 and a zero-byte completion
both end the discard. Both cases fail in a copy that ignores short
completions made of whole packets. With no short packets, another case
has the failing request consume one packet, leaving later requests offset
from the payload starts. It checks resumed frame delivery at the bound
without asserting the error flag. That case fails in a copy with an
unbounded discard.

The stop also clears the halt when a stall completes during its wait
for a submit. Before the fix, that case failed one of 1,506 checks on
each compiler, with zero build warnings. A peer device reset during
the pipe reset's wait invalidates the pipe. The stop selects alternate
0 by number, makes no close call on the dead handle, answers done and
allows the next start to stream. Each new case catches its altered copy.

| Host script | Checks per compiler | Failures | Altered copies caught per compiler |
|---|---:|---:|---:|
| `test-video.ps1` | 1,506 | 0 | 130 of 130 |
| `test-videofe.ps1` | 96 | 0 | 28 of 28 |
| `test-videofl.ps1` | 2,224,125 | 0 | 25 of 25 |
| `test-videopc.ps1` | 154 | 0 | 42 of 42 |
| `test-videosm.ps1` | 583 | 0 | 59 of 59 |

Each suite ran with MSVC 6.0 and Open Watcom 2, with zero build
warnings. The core and Stream Class suites were rerun after the
stop-time reset change. The NT 4.0 DDK x86 and WDK 7.1 amd64
compile-only legs passed for both `rdcuvdco.c` and `rdcuvdfm.c`.
The Stream Class front end compiled against the Windows 2000 DDK
with no warnings. Its 58 externals passed the check against the image,
both Windows 98 export lists and the Windows 98 DDK's `STREAM.LIB`.
The request policy's stand-alone build checks also caught both altered
copies with each compiler.

`test-viewer.ps1` ran with MSVC 6.0. Its JPEG and snapshot test
passed 58 checks, all four render and save checks passed, and the
copy with insertion disabled failed five checks as expected.

`video_arrival.py check` found zero differences in four candidate
files (1,748 lines and 12 held ranges). The map check covered 14
ranges and 140 edits with zero failures. All three destinations
matched. The arrival self-test passed 28 shared cases and the video
checks. `check-lists.ps1` passed the provenance and roadmap checks
and reported 74 ticked tasks.
